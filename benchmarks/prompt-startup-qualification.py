#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""Measure a controlled shell prompt, immediate first input, and app frame."""

import argparse
import hashlib
import importlib.util
import json
import math
import platform
import statistics
import subprocess
import sys
from pathlib import Path

_qualification_path = Path(__file__).with_name("terminal-qualification.py")
_spec = importlib.util.spec_from_file_location("terminal_qualification", _qualification_path)
if _spec is None or _spec.loader is None:
    raise RuntimeError("could not load terminal-qualification.py")
_qualification = importlib.util.module_from_spec(_spec)
_spec.loader.exec_module(_qualification)


def sha256(path: Path) -> str:
    digest = hashlib.sha256()
    with path.open("rb") as source:
        for block in iter(lambda: source.read(1024 * 1024), b""):
            digest.update(block)
    return digest.hexdigest()


def nearest_rank(values: list[float], percentile: float) -> float:
    if not values or not 0 < percentile <= 100:
        raise ValueError("a non-empty sample and percentile in (0, 100] are required")
    ordered = sorted(values)
    return ordered[math.ceil(percentile * len(ordered) / 100) - 1]


def summarize(records: list[dict[str, object]], *, wayland_frame_callback: bool = False) -> dict[str, object]:
    if not records or any(record.get("status") != "ok" for record in records):
        raise ValueError("every prompt trial must complete successfully")
    summary: dict[str, object] = {}
    metrics = [
        "first_prompt_ms",
        "first_prompt_to_frame_ms",
        "process_to_first_input_response_ms",
        "process_to_worker_input_response_ms",
        "prompt_to_input_dispatch_ms",
        "first_prompt_to_input_response_ms",
        "worker_prompt_to_input_response_ms",
        "first_input_round_trip_ms",
    ]
    if wayland_frame_callback:
        metrics.append("wayland_frame_callback_ms")
    for metric in metrics:
        try:
            values = [float(record[metric]) for record in records]
        except (KeyError, TypeError, ValueError) as error:
            raise ValueError(f"every prompt trial must include a numeric {metric}") from error
        invalid = (
            any(value < 0 for value in values)
            if metric == "prompt_to_input_dispatch_ms"
            else any(value <= 0 for value in values)
        )
        if invalid:
            requirement = "non-negative" if metric == "prompt_to_input_dispatch_ms" else "positive"
            raise ValueError(f"{metric} observations must be {requirement}")
        summary[metric] = {
            "p50_ms": statistics.median(values),
            "p95_ms": nearest_rank(values, 95),
            "min_ms": min(values),
            "max_ms": max(values),
            "trials": len(values),
        }
    return summary


def run_one(
    binary: Path,
    timeout: int,
    *,
    wayland_frame_callback: bool = False,
    input_dwell_ms: int = 0,
    trace_input_response: bool = True,
) -> dict[str, object]:
    try:
        return _qualification.run(
            "kwing-prompt",
            [str(binary), "-e", "{child}"],
            "prompt",
            1,
            timeout,
            attributable=True,
            trace_prompt=True,
            trace_input_response=trace_input_response,
            trace_wayland_frame=wayland_frame_callback,
            prompt_input_dwell_ms=input_dwell_ms,
        )
    except (OSError, ValueError, subprocess.SubprocessError) as error:
        return {"status": "error", "reason": str(error)}


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--binary", type=Path, required=True)
    parser.add_argument("--repeats", type=int, default=30)
    parser.add_argument("--timeout", type=int, default=15)
    parser.add_argument(
        "--input-dwell-ms",
        type=int,
        default=0,
        help="Minimum time after prompt observation before controlled input; zero sends immediately",
    )
    parser.add_argument(
        "--wayland-frame-callback",
        action="store_true",
        help="Measure the compositor's Wayland wl_surface.frame callback after the prompt commit",
    )
    parser.add_argument("--out", type=Path, required=True)
    options = parser.parse_args()
    binary = options.binary.resolve()
    if not binary.is_file() or not binary.stat().st_mode & 0o111:
        parser.error(f"application executable is missing or not executable: {binary}")
    if not 1 <= options.repeats <= 30 or not 5 <= options.timeout <= 60 or not 0 <= options.input_dwell_ms <= 5000:
        parser.error("repeats must be in 1–30, timeout in 5–60 seconds, and input dwell in 0–5000 ms")

    records = []
    for iteration in range(1, options.repeats + 1):
        measured = run_one(
            binary,
            options.timeout,
            wayland_frame_callback=options.wayland_frame_callback,
            input_dwell_ms=options.input_dwell_ms,
        )
        record = {"iteration": iteration, **measured}
        records.append(record)
        print(json.dumps(record), flush=True)

    try:
        summary = summarize(records, wayland_frame_callback=options.wayland_frame_callback)
    except ValueError:
        summary = None
    output = {
        "protocol": f"One controlled /bin/sh -i prompt per fresh application process. The prompt is PS1=KWI_FIRST_PROMPT_READY>; after an input dwell of {options.input_dwell_ms} ms, the benchmark worker sends one controlled printf command as soon as its PTY read observes the prompt. It records the worker's prompt-to-dispatch and prompt-to-response intervals plus the unique command response marker, which is absent from the echoed command text. The worker leaves the shell open for 100 ms after the response so the app can emit its next frame trace before clean exit. The app records the prompt and first command-response markers, the prompt-to-next-QQuickWindow::frameSwapped interval, and the app-process-to-first-command-response interval. With --wayland-frame-callback, WAYLAND_DEBUG records the initial kwiNG surface's next attached-buffer commit and matching compositor wl_surface.frame callback. P95 uses the nearest-rank method.",
        "platform": platform.platform(),
        "machine": platform.machine(),
        "python": sys.version,
        "repeats": options.repeats,
        "timeout_seconds": options.timeout,
        "input_dwell_ms": options.input_dwell_ms,
        "post_response_frame_settle_ms": 100,
        "binary": {"path": str(binary), "sha256": sha256(binary)},
        "records": records,
        "summary": summary,
        "caveat": "The first command-response marker shows that a controlled shell accepted and completed input after the configured dwell (zero by default) once the benchmark worker observed the prompt. Worker-observed and app-traced response intervals are reported separately; this remains a headless functional-use proxy, not proof that prompt glyphs were physically presented. frameSwapped is app-internal. Wayland frame callback completion is compositor pacing/acknowledgment after the corresponding buffer commit, not wp_presentation feedback or proof of physical scanout. A headless Weston result does not qualify a native display, named reference, or physical scanout.",
    }
    options.out.parent.mkdir(parents=True, exist_ok=True)
    options.out.write_text(json.dumps(output, indent=2) + "\n")
    return 0 if summary is not None and len(records) == options.repeats else 1


if __name__ == "__main__":
    sys.exit(main())
