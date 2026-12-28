#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""Measure two kwiNG builds in randomized, adjacent workload pairs."""

import argparse
import hashlib
import importlib.util
import json
import os
import platform
import random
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

WORKLOADS = ("plain", "unicode", "styled", "rewrite")
METRICS = (
    ("startup_to_child_ms", True),
    ("first_frame_ms", True),
    ("writer_ms", True),
    ("writer_mib_s", False),
    ("peak_sampled_tree_rss_mib", True),
    ("sampled_tree_cpu_s", True),
)


def sha256(path: Path) -> str:
    digest = hashlib.sha256()
    with path.open("rb") as source:
        for block in iter(lambda: source.read(1024 * 1024), b""):
            digest.update(block)
    return digest.hexdigest()


def order_for_trial(first_label: str, iteration: int) -> tuple[str, str]:
    if first_label not in ("before", "after") or iteration < 1:
        raise ValueError("a valid first label and positive iteration are required")
    first = first_label if iteration % 2 == 1 else ("after" if first_label == "before" else "before")
    return first, "after" if first == "before" else "before"


def bootstrap_median_interval(values: list[float], seed: int, samples: int = 10_000) -> tuple[float, float]:
    if not values:
        raise ValueError("at least one paired observation is required")
    rng = random.Random(seed)
    bootstrapped = [statistics.median(rng.choices(values, k=len(values))) for _ in range(samples)]
    bootstrapped.sort()
    return bootstrapped[int(0.025 * (samples - 1))], bootstrapped[int(0.975 * (samples - 1))]


def summarize_metric(
    before: list[float],
    after: list[float],
    *,
    lower_is_better: bool,
    seed: int,
    minimum_pairs: int = 30,
) -> dict[str, object]:
    if len(before) != len(after) or not before:
        raise ValueError("paired samples must be non-empty and the same length")
    if any(value <= 0 for value in before):
        raise ValueError("baseline observations must be positive")

    deltas = [candidate - baseline for baseline, candidate in zip(before, after)]
    percentage_changes = [(candidate / baseline - 1) * 100 for baseline, candidate in zip(before, after)]
    interval = bootstrap_median_interval(percentage_changes, seed)
    median_change = statistics.median(percentage_changes)
    direction_passes = interval[1] < 0 and median_change <= -10 if lower_is_better else interval[0] > 0 and median_change >= 10

    return {
        "pairs": len(before),
        "before_median": statistics.median(before),
        "after_median": statistics.median(after),
        "paired_median_delta": statistics.median(deltas),
        "paired_median_percent_change": median_change,
        "paired_median_percent_change_bootstrap_95_ci": list(interval),
        "at_least_10_percent_better_with_95_ci": len(before) >= minimum_pairs and direction_passes,
    }


def summarize_pairs(pairs: list[dict[str, object]], seed: int) -> dict[str, object]:
    result: dict[str, object] = {"pairs": len(pairs), "metrics": {}}
    metric_results = result["metrics"]
    for offset, (metric, lower_is_better) in enumerate(METRICS):
        before = [float(pair["before"][metric]) for pair in pairs]
        after = [float(pair["after"][metric]) for pair in pairs]
        metric_results[metric] = summarize_metric(before, after, lower_is_better=lower_is_better, seed=seed + offset)
    return result


def run_one(binary: Path, workload: str, lines: int, timeout: int) -> dict[str, object]:
    try:
        return _qualification.run(
            f"kwing-{binary.name}",
            [str(binary), "-e", "{child}"],
            workload,
            lines,
            timeout,
            attributable=True,
            trace_startup=True,
        )
    except (OSError, ValueError, subprocess.SubprocessError) as error:
        return {"status": "error", "reason": str(error)}


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--before", type=Path, required=True, help="installed baseline kwiNG executable")
    parser.add_argument("--after", type=Path, required=True, help="installed candidate kwiNG executable")
    parser.add_argument("--before-revision", default="unspecified")
    parser.add_argument("--after-revision", default="unspecified")
    parser.add_argument("--repeats", type=int, default=30, help="paired trials per workload (1–30)")
    parser.add_argument("--lines", type=int, default=100_000)
    parser.add_argument("--timeout", type=int, default=90)
    parser.add_argument("--seed", type=int, default=49_031)
    parser.add_argument("--out", type=Path, required=True)
    options = parser.parse_args()
    if not 1 <= options.repeats <= 30 or not 1 <= options.lines <= 2_000_000 or not 5 <= options.timeout <= 300:
        parser.error("bounded positive repeat, line and timeout values required")

    binaries = {"before": options.before.resolve(), "after": options.after.resolve()}
    for label, binary in binaries.items():
        if not binary.is_file() or not os.access(binary, os.X_OK):
            parser.error(f"{label} executable is missing or not executable: {binary}")

    rng = random.Random(options.seed)
    first_by_workload = {workload: rng.choice(("before", "after")) for workload in WORKLOADS}
    records: list[dict[str, object]] = []
    pairs_by_workload: dict[str, list[dict[str, object]]] = {workload: [] for workload in WORKLOADS}
    warmups: list[dict[str, object]] = []
    failure = False

    # Prime both installed builds once per workload, in randomized order. Warmups
    # are retained in the artifact but excluded from the reported comparison.
    for workload in WORKLOADS:
        order = ["before", "after"]
        rng.shuffle(order)
        for label in order:
            measured = run_one(binaries[label], workload, options.lines, options.timeout)
            warmups.append({"revision": label, "workload": workload, **measured})
            if measured.get("status") != "ok":
                failure = True
                break
        if failure:
            break

    if not failure:
        for iteration in range(1, options.repeats + 1):
            for workload in WORKLOADS:
                order = order_for_trial(first_by_workload[workload], iteration)
                pair: dict[str, object] = {"iteration": iteration, "workload": workload, "order": list(order)}
                for label in order:
                    measured = run_one(binaries[label], workload, options.lines, options.timeout)
                    pair[label] = measured
                    records.append({"iteration": iteration, "workload": workload, "revision": label, **measured})
                    if measured.get("status") != "ok":
                        failure = True
                        break
                if failure:
                    break
                pairs_by_workload[workload].append(pair)
            if failure:
                break

    flat_pairs = [pair for workload in WORKLOADS for pair in pairs_by_workload[workload]]
    summary: dict[str, object] = {}
    if flat_pairs:
        summary["all_workloads"] = summarize_pairs(flat_pairs, options.seed + 100)
    summary["by_workload"] = {
        workload: summarize_pairs(pairs, options.seed + 200 + index * 10)
        for index, (workload, pairs) in enumerate(pairs_by_workload.items())
        if pairs
    }

    output = {
        "protocol": "One excluded randomized warmup per build and workload; measured before/after trials are adjacent pairs with 15/15 order balance per workload at 30 repeats.",
        "measurement": "Launcher process start to identical child-process start, plus the app-internal process-entry-to-first-frame trace. The first-frame trace follows QQuickWindow::frameSwapped and is not a compositor-present or first-prompt measurement.",
        "platform": platform.platform(),
        "machine": platform.machine(),
        "python": sys.version,
        "seed": options.seed,
        "repeats_per_workload": options.repeats,
        "lines": options.lines,
        "timeout_seconds": options.timeout,
        "before": {"revision": options.before_revision, "path": str(binaries["before"]), "sha256": sha256(binaries["before"])},
        "after": {"revision": options.after_revision, "path": str(binaries["after"]), "sha256": sha256(binaries["after"])},
        "warmups": warmups,
        "records": records,
        "summary": summary,
        "caveat": "The first-frame metric is app-internal and does not measure compositor presentation or first usable prompt. CPU/RSS are sampled process-tree observations and can vary with the runner.",
    }
    options.out.parent.mkdir(parents=True, exist_ok=True)
    options.out.write_text(json.dumps(output, indent=2) + "\n")
    print(json.dumps({"warmups": len(warmups), "completed_pairs": len(flat_pairs), "summary": summary}, indent=2))
    return 1 if failure or any(len(pairs_by_workload[workload]) != options.repeats for workload in WORKLOADS) else 0


if __name__ == "__main__":
    sys.exit(main())
