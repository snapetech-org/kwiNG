#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""Compare two kwiNG builds on randomized adjacent interactive prompt pairs."""

import argparse
import hashlib
import importlib.util
import json
import platform
import random
import sys
from collections import Counter
from pathlib import Path


def load_module(name: str, filename: str):
    path = Path(__file__).with_name(filename)
    spec = importlib.util.spec_from_file_location(name, path)
    if spec is None or spec.loader is None:
        raise RuntimeError(f"could not load {filename}")
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


_prompt = load_module("prompt_startup_qualification", "prompt-startup-qualification.py")
_startup_pair = load_module("startup_pair_qualification", "startup-pair-qualification.py")

BASE_METRICS = (
    "first_prompt_ms",
    "first_prompt_to_frame_ms",
    "process_to_worker_input_response_ms",
    "worker_prompt_to_input_response_ms",
    "first_input_round_trip_ms",
)
WAYLAND_METRIC = "wayland_frame_callback_ms"
PROCESS_TO_PROMPT_FRAME_METRIC = "process_to_prompt_frame_ms"
PROCESS_TO_WAYLAND_CALLBACK_METRIC = "process_to_wayland_frame_callback_ms"


def sha256(path: Path) -> str:
    digest = hashlib.sha256()
    with path.open("rb") as source:
        for block in iter(lambda: source.read(1024 * 1024), b""):
            digest.update(block)
    return digest.hexdigest()


def trial_orders(repeats: int, seed: int) -> list[tuple[str, str]]:
    if repeats < 2 or repeats > 30 or repeats % 2:
        raise ValueError("repeats must be an even number from 2 through 30")
    first_labels = ["before"] * (repeats // 2) + ["after"] * (repeats // 2)
    random.Random(seed).shuffle(first_labels)
    return [(first, "after" if first == "before" else "before") for first in first_labels]


def metric_names(wayland_frame_callback: bool) -> tuple[str, ...]:
    return BASE_METRICS + ((WAYLAND_METRIC,) if wayland_frame_callback else ())


def validate_trial(record: dict[str, object], wayland_frame_callback: bool) -> None:
    if record.get("status") != "ok":
        raise ValueError(f"prompt trial failed: {record.get('reason', record.get('status'))}")
    for metric in metric_names(wayland_frame_callback):
        try:
            value = float(record[metric])
        except (KeyError, TypeError, ValueError) as error:
            raise ValueError(f"prompt trial is missing numeric {metric}") from error
        if metric == "prompt_to_input_dispatch_ms":
            if value < 0:
                raise ValueError("prompt_to_input_dispatch_ms must not be negative")
        elif value <= 0:
            raise ValueError(f"{metric} must be positive")
    try:
        input_dispatch = float(record["prompt_to_input_dispatch_ms"])
    except (KeyError, TypeError, ValueError) as error:
        raise ValueError("prompt trial is missing numeric prompt_to_input_dispatch_ms") from error
    if input_dispatch < 0:
        raise ValueError("prompt_to_input_dispatch_ms must not be negative")


def summarize_pairs(
    pairs: list[dict[str, object]], *, wayland_frame_callback: bool, seed: int
) -> dict[str, object]:
    summary: dict[str, object] = {}
    raw_metrics = metric_names(wayland_frame_callback)
    for offset, metric in enumerate(raw_metrics):
        before = [float(pair["before"][metric]) for pair in pairs]
        after = [float(pair["after"][metric]) for pair in pairs]
        summary[metric] = _startup_pair.summarize_metric(
            before,
            after,
            lower_is_better=True,
            seed=seed + offset,
        )

    derived_metrics = [
        (PROCESS_TO_PROMPT_FRAME_METRIC, "first_prompt_to_frame_ms"),
    ]
    if wayland_frame_callback:
        derived_metrics.append((PROCESS_TO_WAYLAND_CALLBACK_METRIC, WAYLAND_METRIC))
    for offset, (name, after_prompt_metric) in enumerate(derived_metrics, start=len(raw_metrics)):
        before = [
            float(pair["before"]["first_prompt_ms"]) + float(pair["before"][after_prompt_metric])
            for pair in pairs
        ]
        after = [
            float(pair["after"]["first_prompt_ms"]) + float(pair["after"][after_prompt_metric])
            for pair in pairs
        ]
        summary[name] = _startup_pair.summarize_metric(
            before,
            after,
            lower_is_better=True,
            seed=seed + offset,
        )
    return summary


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--before", type=Path, required=True, help="baseline kwiNG executable")
    parser.add_argument("--after", type=Path, required=True, help="candidate kwiNG executable")
    parser.add_argument("--before-revision", default="unspecified")
    parser.add_argument("--after-revision", default="unspecified")
    parser.add_argument("--repeats", type=int, default=30)
    parser.add_argument("--timeout", type=int, default=20)
    parser.add_argument("--input-dwell-ms", type=int, default=0)
    parser.add_argument("--seed", type=int, default=49_031)
    parser.add_argument("--wayland-frame-callback", action="store_true")
    parser.add_argument("--out", type=Path, required=True)
    options = parser.parse_args()
    try:
        orders = trial_orders(options.repeats, options.seed)
    except ValueError as error:
        parser.error(str(error))
    if not 5 <= options.timeout <= 60 or not 0 <= options.input_dwell_ms <= 5000:
        parser.error("timeout must be in 5–60 seconds and input dwell in 0–5000 ms")

    binaries = {"before": options.before.resolve(), "after": options.after.resolve()}
    for label, binary in binaries.items():
        if not binary.is_file() or not binary.stat().st_mode & 0o111:
            parser.error(f"{label} executable is missing or not executable: {binary}")

    rng = random.Random(options.seed + 1)
    warmups: list[dict[str, object]] = []
    pairs: list[dict[str, object]] = []
    failure = False
    warmup_order = ["before", "after"]
    rng.shuffle(warmup_order)
    for label in warmup_order:
        measured = _prompt.run_one(
            binaries[label],
            options.timeout,
            wayland_frame_callback=options.wayland_frame_callback,
            input_dwell_ms=options.input_dwell_ms,
            trace_input_response=False,
        )
        warmups.append({"revision": label, **measured})
        try:
            validate_trial(measured, options.wayland_frame_callback)
        except ValueError as error:
            warmups[-1]["validation_error"] = str(error)
            failure = True
            break

    if not failure:
        for iteration, order in enumerate(orders, start=1):
            pair: dict[str, object] = {"iteration": iteration, "order": list(order)}
            for label in order:
                measured = _prompt.run_one(
                    binaries[label],
                    options.timeout,
                    wayland_frame_callback=options.wayland_frame_callback,
                    input_dwell_ms=options.input_dwell_ms,
                    trace_input_response=False,
                )
                pair[label] = measured
                try:
                    validate_trial(measured, options.wayland_frame_callback)
                except ValueError as error:
                    pair["failure"] = {"revision": label, "reason": str(error)}
                    failure = True
                    break
            pairs.append(pair)
            print(json.dumps(pair), flush=True)
            if failure:
                break

    summary = {}
    complete = len(pairs) == options.repeats and not failure
    if complete:
        summary = summarize_pairs(
            pairs,
            wayland_frame_callback=options.wayland_frame_callback,
            seed=options.seed + 100,
        )
    output = {
        "protocol": (
            "Each pair runs the baseline and candidate sequentially in randomized order. "
            f"The {options.repeats}-pair design balances first-run order "
            f"{options.repeats // 2}/{options.repeats // 2}. One randomized warmup per "
            "binary is retained and excluded. Each fresh kwiNG process receives one "
            f"controlled interactive /bin/sh prompt and controlled command after a {options.input_dwell_ms} ms dwell; "
            "the worker leaves the shell open for 100 ms after response so the app can emit its next frame trace."
        ),
        "measurement": (
            "first_prompt_ms ends when kwiNG receives prompt bytes; "
            "first_prompt_to_frame_ms is the app's next QQuickWindow::frameSwapped; "
            "process_to_worker_input_response_ms ends when the worker observes the unique output marker "
            "from the first controlled shell command; worker_prompt_to_input_response_ms starts when the worker "
            "observes the prompt; after the configured dwell, it sends the command and records "
            "prompt_to_input_dispatch_ms; first_input_round_trip_ms begins at worker dispatch. These worker-side "
            "metrics use the same measurement boundary for both builds, including builds without app input tracing; "
            "wayland_frame_callback_ms is the matched wl_surface.frame callback after commit. "
            "process_to_prompt_frame_ms adds first_prompt_ms and first_prompt_to_frame_ms within each trial; "
            "process_to_wayland_frame_callback_ms adds first_prompt_ms and wayland_frame_callback_ms within each trial."
        ),
        "platform": platform.platform(),
        "machine": platform.machine(),
        "python": sys.version,
        "seed": options.seed,
        "repeats": options.repeats,
        "timeout_seconds": options.timeout,
        "input_dwell_ms": options.input_dwell_ms,
        "post_response_frame_settle_ms": 100,
        "wayland_frame_callback": options.wayland_frame_callback,
        "before": {
            "revision": options.before_revision,
            "path": str(binaries["before"]),
            "sha256": sha256(binaries["before"]),
        },
        "after": {
            "revision": options.after_revision,
            "path": str(binaries["after"]),
            "sha256": sha256(binaries["after"]),
        },
        "warmup_order": warmup_order,
        "warmups": warmups,
        "first_run_order_counts": dict(Counter(pair["order"][0] for pair in pairs)),
        "pairs": pairs,
        "summary": summary,
        "complete": complete,
        "caveat": (
            "The first command response is a headless functional-use proxy after the configured dwell "
            "(zero by default) and dispatch when the benchmark worker observes the prompt; paired response and "
            "dispatch metrics are worker-observed on both builds. "
            "not proof that prompt glyphs were physically presented. "
            "frameSwapped is app-internal. A Wayland frame callback is compositor pacing acknowledgment, "
            "not wp_presentation feedback or physical scanout. Cumulative metrics are paired sums of "
            "separately measured intervals; the frame totals are composites, not one end-to-end clock "
            "sample. A headless Weston result does not qualify a named reference display or native hardware."
        ),
    }
    options.out.parent.mkdir(parents=True, exist_ok=True)
    options.out.write_text(json.dumps(output, indent=2) + "\n")
    print(json.dumps({"completed_pairs": len(pairs), "summary": summary}, indent=2), flush=True)
    return 0 if complete else 1


if __name__ == "__main__":
    sys.exit(main())
