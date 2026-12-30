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
import re
import statistics
import subprocess
import sys
import tempfile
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


def require_candidate_prelaunch_path(label: str, measured: dict[str, object]) -> dict[str, object]:
    phases = measured.get("startup_phase_order", [])
    if not isinstance(phases, list):
        phases = []
    session_index = phases.index("terminal-session-created") if "terminal-session-created" in phases else -1
    qml_index = phases.index("main-qml-loaded") if "main-qml-loaded" in phases else -1
    verified = session_index >= 0 and qml_index >= 0 and session_index < qml_index
    result = {**measured, "prelaunch_session_before_main_qml": verified}
    if label == "after" and measured.get("status") == "ok" and not verified:
        result["status"] = "invalid"
        result["reason"] = "candidate startup trace did not show the initial session created before Main.qml loaded"
    return result


def first_input_elapsed_ms(output: str) -> float:
    matches = re.findall(r"kwing-first-input latency_ms=\s*([0-9]+(?:\.[0-9]+)?)", output)
    if len(matches) != 1:
        raise ValueError(f"expected one first-input timing, found {len(matches)}")
    elapsed_ms = float(matches[0])
    if elapsed_ms <= 0:
        raise ValueError("non-positive first-input interval")
    return elapsed_ms


def first_shortcut_elapsed_ms(output: str) -> float:
    matches = re.findall(r"kwing-first-shortcut latency_ms=\s*([0-9]+(?:\.[0-9]+)?)", output)
    if len(matches) != 1:
        raise ValueError(f"expected one first-shortcut timing, found {len(matches)}")
    elapsed_ms = float(matches[0])
    if elapsed_ms <= 0:
        raise ValueError("non-positive first-shortcut interval")
    return elapsed_ms


def first_shortcut_ready_elapsed_ms(output: str) -> float:
    matches = re.findall(r"kwing-first-shortcut-ready latency_ms=\s*([0-9]+(?:\.[0-9]+)?)", output)
    if len(matches) != 1:
        raise ValueError(f"expected one first-shortcut-ready timing, found {len(matches)}")
    elapsed_ms = float(matches[0])
    if elapsed_ms <= 0:
        raise ValueError("non-positive first-shortcut-ready interval")
    return elapsed_ms


def second_window_elapsed_ms(output: str) -> float:
    matches = re.findall(r"kwing-second-window latency_ms=\s*([0-9]+(?:\.[0-9]+)?)", output)
    if len(matches) != 1:
        raise ValueError(f"expected one second-window timing, found {len(matches)}")
    elapsed_ms = float(matches[0])
    if elapsed_ms <= 0:
        raise ValueError("non-positive second-window interval")
    return elapsed_ms


def second_window_first_shortcut_elapsed_ms(output: str) -> float:
    matches = re.findall(r"kwing-second-window-first-shortcut latency_ms=\s*([0-9]+(?:\.[0-9]+)?)", output)
    if len(matches) != 1:
        raise ValueError(f"expected one second-window first-shortcut timing, found {len(matches)}")
    elapsed_ms = float(matches[0])
    if elapsed_ms <= 0:
        raise ValueError("non-positive second-window first-shortcut interval")
    return elapsed_ms


def second_window_first_shortcut_ready_elapsed_ms(output: str) -> float:
    matches = re.findall(r"kwing-second-window-first-shortcut-ready latency_ms=\s*([0-9]+(?:\.[0-9]+)?)", output)
    if len(matches) != 1:
        raise ValueError(f"expected one second-window first-shortcut-ready timing, found {len(matches)}")
    elapsed_ms = float(matches[0])
    if elapsed_ms <= 0:
        raise ValueError("non-positive second-window first-shortcut-ready interval")
    return elapsed_ms


def run_first_input(test_binary: Path, timeout: int) -> dict[str, object]:
    """Run the same frame-held Qt input probe against either build."""
    with tempfile.TemporaryDirectory(prefix="kwing-first-input-") as directory:
        marker = Path(directory)
        environment = os.environ.copy()
        environment["KWI_FIRST_INPUT_BENCHMARK"] = "1"
        for name in ("XDG_CACHE_HOME", "XDG_CONFIG_HOME", "XDG_DATA_HOME", "XDG_STATE_HOME"):
            path = marker / name.lower()
            path.mkdir()
            environment[name] = str(path)
        try:
            completed = subprocess.run(
                [str(test_binary), "firstInputLatency"],
                stdin=subprocess.DEVNULL,
                stdout=subprocess.PIPE,
                stderr=subprocess.STDOUT,
                text=True,
                timeout=timeout,
                env=environment,
                check=False,
            )
        except (OSError, subprocess.SubprocessError) as error:
            return {"status": "error", "reason": str(error)}
        if completed.returncode:
            detail = "\n".join(completed.stdout.splitlines()[-30:])
            return {"status": "error", "reason": f"first-input Qt test exited {completed.returncode}: {detail}"}
        try:
            elapsed_ms = first_input_elapsed_ms(completed.stdout)
        except ValueError as error:
            detail = "\n".join(completed.stdout.splitlines()[-30:])
            return {"status": "invalid", "reason": f"{error}: {detail}"}
        return {"status": "ok", "first_input_ms": elapsed_ms}


def run_first_shortcut(test_binary: Path, timeout: int) -> dict[str, object]:
    """Run the same frame-held Qt shortcut probe against either build."""
    with tempfile.TemporaryDirectory(prefix="kwing-first-shortcut-") as directory:
        marker = Path(directory)
        environment = os.environ.copy()
        environment["KWI_FIRST_SHORTCUT_BENCHMARK"] = "1"
        for name in ("XDG_CACHE_HOME", "XDG_CONFIG_HOME", "XDG_DATA_HOME", "XDG_STATE_HOME"):
            path = marker / name.lower()
            path.mkdir()
            environment[name] = str(path)
        try:
            completed = subprocess.run(
                [str(test_binary), "firstShortcutLatency"],
                stdin=subprocess.DEVNULL,
                stdout=subprocess.PIPE,
                stderr=subprocess.STDOUT,
                text=True,
                timeout=timeout,
                env=environment,
                check=False,
            )
        except (OSError, subprocess.SubprocessError) as error:
            return {"status": "error", "reason": str(error)}
        if completed.returncode:
            detail = "\n".join(completed.stdout.splitlines()[-30:])
            return {"status": "error", "reason": f"first-shortcut Qt test exited {completed.returncode}: {detail}"}
        try:
            elapsed_ms = first_shortcut_elapsed_ms(completed.stdout)
            ready_elapsed_ms = first_shortcut_ready_elapsed_ms(completed.stdout)
        except ValueError as error:
            detail = "\n".join(completed.stdout.splitlines()[-30:])
            return {"status": "invalid", "reason": f"{error}: {detail}"}
        return {
            "status": "ok",
            "first_shortcut_ms": elapsed_ms,
            "first_shortcut_ready_ms": ready_elapsed_ms,
        }


def run_second_window(test_binary: Path, timeout: int) -> dict[str, object]:
    """Measure a second window's first frame after the shared manager is warm."""
    with tempfile.TemporaryDirectory(prefix="kwing-second-window-") as directory:
        marker = Path(directory)
        environment = os.environ.copy()
        environment["KWI_SECOND_WINDOW_BENCHMARK"] = "1"
        for name in ("XDG_CACHE_HOME", "XDG_CONFIG_HOME", "XDG_DATA_HOME", "XDG_STATE_HOME"):
            path = marker / name.lower()
            path.mkdir()
            environment[name] = str(path)
        try:
            completed = subprocess.run(
                [str(test_binary), "secondWindowLatency"],
                stdin=subprocess.DEVNULL,
                stdout=subprocess.PIPE,
                stderr=subprocess.STDOUT,
                text=True,
                timeout=timeout,
                env=environment,
                check=False,
            )
        except (OSError, subprocess.SubprocessError) as error:
            return {"status": "error", "reason": str(error)}
        if completed.returncode:
            detail = "\n".join(completed.stdout.splitlines()[-30:])
            return {"status": "error", "reason": f"second-window Qt test exited {completed.returncode}: {detail}"}
        try:
            elapsed_ms = second_window_elapsed_ms(completed.stdout)
        except ValueError as error:
            detail = "\n".join(completed.stdout.splitlines()[-30:])
            return {"status": "invalid", "reason": f"{error}: {detail}"}
        return {"status": "ok", "second_window_first_frame_ms": elapsed_ms}


def run_second_window_first_shortcut(test_binary: Path, timeout: int) -> dict[str, object]:
    """Measure the second window's first shortcut with frame-triggered loading held."""
    with tempfile.TemporaryDirectory(prefix="kwing-second-window-shortcut-") as directory:
        marker = Path(directory)
        environment = os.environ.copy()
        environment["KWI_SECOND_WINDOW_FIRST_SHORTCUT_BENCHMARK"] = "1"
        for name in ("XDG_CACHE_HOME", "XDG_CONFIG_HOME", "XDG_DATA_HOME", "XDG_STATE_HOME"):
            path = marker / name.lower()
            path.mkdir()
            environment[name] = str(path)
        try:
            completed = subprocess.run(
                [str(test_binary), "secondWindowFirstShortcutLatency"],
                stdin=subprocess.DEVNULL,
                stdout=subprocess.PIPE,
                stderr=subprocess.STDOUT,
                text=True,
                timeout=timeout,
                env=environment,
                check=False,
            )
        except (OSError, subprocess.SubprocessError) as error:
            return {"status": "error", "reason": str(error)}
        if completed.returncode:
            detail = "\n".join(completed.stdout.splitlines()[-30:])
            return {"status": "error", "reason": f"second-window first-shortcut Qt test exited {completed.returncode}: {detail}"}
        try:
            elapsed_ms = second_window_first_shortcut_elapsed_ms(completed.stdout)
            ready_elapsed_ms = second_window_first_shortcut_ready_elapsed_ms(completed.stdout)
        except ValueError as error:
            detail = "\n".join(completed.stdout.splitlines()[-30:])
            return {"status": "invalid", "reason": f"{error}: {detail}"}
        return {
            "status": "ok",
            "second_window_first_shortcut_ms": elapsed_ms,
            "second_window_first_shortcut_ready_ms": ready_elapsed_ms,
        }


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--before", type=Path, required=True, help="installed baseline kwiNG executable")
    parser.add_argument("--after", type=Path, required=True, help="installed candidate kwiNG executable")
    parser.add_argument("--before-test", type=Path, required=True, help="baseline applicationtest executable")
    parser.add_argument("--after-test", type=Path, required=True, help="candidate applicationtest executable")
    parser.add_argument("--before-revision", default="unspecified")
    parser.add_argument("--after-revision", default="unspecified")
    parser.add_argument("--test-harness-revision", default="unspecified")
    parser.add_argument("--repeats", type=int, default=30, help="paired trials per workload (1–30)")
    parser.add_argument("--lines", type=int, default=100_000)
    parser.add_argument("--timeout", type=int, default=90)
    parser.add_argument("--seed", type=int, default=49_031)
    parser.add_argument("--out", type=Path, required=True)
    options = parser.parse_args()
    if not 1 <= options.repeats <= 30 or not 1 <= options.lines <= 2_000_000 or not 5 <= options.timeout <= 300:
        parser.error("bounded positive repeat, line and timeout values required")

    binaries = {"before": options.before.resolve(), "after": options.after.resolve()}
    test_binaries = {"before": options.before_test.resolve(), "after": options.after_test.resolve()}
    for label, binary in binaries.items():
        if not binary.is_file() or not os.access(binary, os.X_OK):
            parser.error(f"{label} executable is missing or not executable: {binary}")
    for label, binary in test_binaries.items():
        if not binary.is_file() or not os.access(binary, os.X_OK):
            parser.error(f"{label} applicationtest executable is missing or not executable: {binary}")

    rng = random.Random(options.seed)
    first_by_workload = {workload: rng.choice(("before", "after")) for workload in WORKLOADS}
    records: list[dict[str, object]] = []
    pairs_by_workload: dict[str, list[dict[str, object]]] = {workload: [] for workload in WORKLOADS}
    first_input_pairs: list[dict[str, object]] = []
    first_input_warmups: list[dict[str, object]] = []
    first_input_records: list[dict[str, object]] = []
    first_shortcut_pairs: list[dict[str, object]] = []
    first_shortcut_warmups: list[dict[str, object]] = []
    first_shortcut_records: list[dict[str, object]] = []
    second_window_pairs: list[dict[str, object]] = []
    second_window_warmups: list[dict[str, object]] = []
    second_window_records: list[dict[str, object]] = []
    second_window_shortcut_pairs: list[dict[str, object]] = []
    second_window_shortcut_warmups: list[dict[str, object]] = []
    second_window_shortcut_records: list[dict[str, object]] = []
    warmups: list[dict[str, object]] = []
    failure = False

    # Prime both installed builds once per workload, in randomized order. Warmups
    # are retained in the artifact but excluded from the reported comparison.
    for workload in WORKLOADS:
        order = ["before", "after"]
        rng.shuffle(order)
        for label in order:
            measured = require_candidate_prelaunch_path(
                label, run_one(binaries[label], workload, options.lines, options.timeout)
            )
            warmups.append({"revision": label, "workload": workload, **measured})
            if measured.get("status") != "ok":
                failure = True
                break
        if failure:
            break

    if not failure:
        order = ["before", "after"]
        rng.shuffle(order)
        for label in order:
            for runner, history in (
                (run_first_input, first_input_warmups),
                (run_first_shortcut, first_shortcut_warmups),
                (run_second_window, second_window_warmups),
                (run_second_window_first_shortcut, second_window_shortcut_warmups),
            ):
                measured = runner(test_binaries[label], options.timeout)
                history.append({"revision": label, **measured})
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
                    measured = require_candidate_prelaunch_path(
                        label, run_one(binaries[label], workload, options.lines, options.timeout)
                    )
                    pair[label] = measured
                    records.append({"iteration": iteration, "workload": workload, "revision": label, **measured})
                    if measured.get("status") != "ok":
                        failure = True
                        break
                if failure:
                    break
                pairs_by_workload[workload].append(pair)
                if workload == "plain":
                    input_pair: dict[str, object] = {
                        "iteration": iteration,
                        "workload": "first-input",
                        "order": list(order),
                    }
                    for label in order:
                        measured = run_first_input(test_binaries[label], options.timeout)
                        input_pair[label] = measured
                        first_input_records.append({"iteration": iteration, "revision": label, **measured})
                        if measured.get("status") != "ok":
                            failure = True
                            break
                    if failure:
                        break
                    first_input_pairs.append(input_pair)

                    shortcut_pair: dict[str, object] = {
                        "iteration": iteration,
                        "workload": "first-shortcut",
                        "order": list(order),
                    }
                    for label in order:
                        measured = run_first_shortcut(test_binaries[label], options.timeout)
                        shortcut_pair[label] = measured
                        first_shortcut_records.append({"iteration": iteration, "revision": label, **measured})
                        if measured.get("status") != "ok":
                            failure = True
                            break
                    if failure:
                        break
                    first_shortcut_pairs.append(shortcut_pair)

                    second_window_pair: dict[str, object] = {
                        "iteration": iteration,
                        "workload": "second-window",
                        "order": list(order),
                    }
                    for label in order:
                        measured = run_second_window(test_binaries[label], options.timeout)
                        second_window_pair[label] = measured
                        second_window_records.append({"iteration": iteration, "revision": label, **measured})
                        if measured.get("status") != "ok":
                            failure = True
                            break
                    if failure:
                        break
                    second_window_pairs.append(second_window_pair)

                    second_window_shortcut_pair: dict[str, object] = {
                        "iteration": iteration,
                        "workload": "second-window-first-shortcut",
                        "order": list(order),
                    }
                    for label in order:
                        measured = run_second_window_first_shortcut(test_binaries[label], options.timeout)
                        second_window_shortcut_pair[label] = measured
                        second_window_shortcut_records.append({"iteration": iteration, "revision": label, **measured})
                        if measured.get("status") != "ok":
                            failure = True
                            break
                    if failure:
                        break
                    second_window_shortcut_pairs.append(second_window_shortcut_pair)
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
    if first_input_pairs:
        summary["first_input"] = {
            "pairs": len(first_input_pairs),
            "metric": summarize_metric(
                [float(pair["before"]["first_input_ms"]) for pair in first_input_pairs],
                [float(pair["after"]["first_input_ms"]) for pair in first_input_pairs],
                lower_is_better=True,
                seed=options.seed + 300,
            ),
        }
    if first_shortcut_pairs:
        summary["first_shortcut"] = {
            "pairs": len(first_shortcut_pairs),
            "metric": summarize_metric(
                [float(pair["before"]["first_shortcut_ms"]) for pair in first_shortcut_pairs],
                [float(pair["after"]["first_shortcut_ms"]) for pair in first_shortcut_pairs],
                lower_is_better=True,
                seed=options.seed + 400,
            ),
        }
        summary["first_shortcut_ready"] = {
            "pairs": len(first_shortcut_pairs),
            "metric": summarize_metric(
                [float(pair["before"]["first_shortcut_ready_ms"]) for pair in first_shortcut_pairs],
                [float(pair["after"]["first_shortcut_ready_ms"]) for pair in first_shortcut_pairs],
                lower_is_better=True,
                seed=options.seed + 450,
            ),
        }
    if second_window_pairs:
        summary["second_window"] = {
            "pairs": len(second_window_pairs),
            "metric": summarize_metric(
                [float(pair["before"]["second_window_first_frame_ms"]) for pair in second_window_pairs],
                [float(pair["after"]["second_window_first_frame_ms"]) for pair in second_window_pairs],
                lower_is_better=True,
                seed=options.seed + 500,
            ),
        }
    if second_window_shortcut_pairs:
        summary["second_window_first_shortcut"] = {
            "pairs": len(second_window_shortcut_pairs),
            "metric": summarize_metric(
                [float(pair["before"]["second_window_first_shortcut_ms"]) for pair in second_window_shortcut_pairs],
                [float(pair["after"]["second_window_first_shortcut_ms"]) for pair in second_window_shortcut_pairs],
                lower_is_better=True,
                seed=options.seed + 550,
            ),
        }
        summary["second_window_first_shortcut_ready"] = {
            "pairs": len(second_window_shortcut_pairs),
            "metric": summarize_metric(
                [float(pair["before"]["second_window_first_shortcut_ready_ms"]) for pair in second_window_shortcut_pairs],
                [float(pair["after"]["second_window_first_shortcut_ready_ms"]) for pair in second_window_shortcut_pairs],
                lower_is_better=True,
                seed=options.seed + 600,
            ),
        }

    output = {
        "protocol": "One excluded randomized warmup per build and workload, plus excluded first-input, first-shortcut, second-window and second-window-first-shortcut warmups per build; measured before/after trials are adjacent pairs with 15/15 order balance per workload at 30 repeats. Input and shortcut comparisons reuse the randomized order for the plain workload's 30 pairs. Both revisions use the same applicationtest.cpp source from the recorded test-harness revision.",
        "measurement": "Launcher process start to identical child-process start, app-internal process-entry-to-first-frame trace, first QTest key event to PTY echo, first QTest shortcut to action-picker open and then to available deferred action-loader readiness while the window's frameSwapped signal is blocked, warm-manager second-window launch to its QQuickWindow::frameSwapped signal, and a second window's first QTest shortcut to action-picker open and available action-loader readiness while that window's frameSwapped signal is blocked. Frame signals are app-internal and are not compositor-present measurements; input, shortcut and second-window measures do not represent physical-device, IME or first-usable-prompt latency.",
        "platform": platform.platform(),
        "machine": platform.machine(),
        "python": sys.version,
        "seed": options.seed,
        "repeats_per_workload": options.repeats,
        "lines": options.lines,
        "timeout_seconds": options.timeout,
        "before": {"revision": options.before_revision, "path": str(binaries["before"]), "sha256": sha256(binaries["before"])},
        "after": {"revision": options.after_revision, "path": str(binaries["after"]), "sha256": sha256(binaries["after"])},
        "test_harness_revision": options.test_harness_revision,
        "application_tests": {
            label: {"path": str(binary), "sha256": sha256(binary)} for label, binary in test_binaries.items()
        },
        "warmups": warmups,
        "first_input_warmups": first_input_warmups,
        "first_input_records": first_input_records,
        "first_shortcut_warmups": first_shortcut_warmups,
        "first_shortcut_records": first_shortcut_records,
        "second_window_warmups": second_window_warmups,
        "second_window_records": second_window_records,
        "second_window_first_shortcut_warmups": second_window_shortcut_warmups,
        "second_window_first_shortcut_records": second_window_shortcut_records,
        "records": records,
        "summary": summary,
        "caveat": "The first-frame metrics are app-internal and do not measure compositor presentation or first usable prompt. First-input holds the QQuickWindow frameSwapped callback to exercise text input before deferred action setup; it measures QTest event to PTY echo and is not physical keyboard, IME, compositor presentation or first usable prompt latency. First-shortcut-open measures QTest shortcut to action-picker open, while first-shortcut-ready also waits for the deferred action loaders available in that revision to finish; neither measures first visual presentation. Second-window timing starts before WindowManager creates a new window after the first window and shared manager are ready, and ends at that window's first frameSwapped signal. Second-window-first-shortcut measures a QTest shortcut after the first window and shared manager are warm, with the second window's frame callback held; it measures picker open and action-loader readiness, not physical input or first visual presentation. CPU/RSS are sampled process-tree observations and can vary with the runner.",
    }
    options.out.parent.mkdir(parents=True, exist_ok=True)
    options.out.write_text(json.dumps(output, indent=2) + "\n")
    print(json.dumps({"warmups": len(warmups), "completed_pairs": len(flat_pairs), "summary": summary}, indent=2))
    if failure or any(len(pairs_by_workload[workload]) != options.repeats for workload in WORKLOADS):
        return 1
    if (
        len(first_input_pairs) != options.repeats
        or len(first_shortcut_pairs) != options.repeats
        or len(second_window_pairs) != options.repeats
        or len(second_window_shortcut_pairs) != options.repeats
    ):
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
