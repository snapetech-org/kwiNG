#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""Measure two kwiNG builds in randomized, adjacent workload pairs."""

import argparse
import ctypes
import ctypes.util
import hashlib
import importlib.util
import json
import os
import platform
import random
import select
import statistics
import subprocess
import sys
import tempfile
import time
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


def first_input_elapsed_ms(receipt: str, start_ns: int) -> float:
    fields = receipt.split()
    if len(fields) != 2 or bytes.fromhex(fields[1]) != b"z":
        raise ValueError("expected the first PTY byte to be z")
    elapsed_ms = (int(fields[0]) - start_ns) / 1_000_000
    if elapsed_ms <= 0:
        raise ValueError("non-positive first-input interval")
    return elapsed_ms


def run_first_input(binary: Path, timeout: int) -> dict[str, object]:
    """Measure first X11 key event to receipt by a raw PTY child."""
    x11_name = ctypes.util.find_library("X11")
    xtst_name = ctypes.util.find_library("Xtst")
    if not x11_name or not xtst_name:
        return {"status": "unavailable", "reason": "X11 or XTest library not found"}
    try:
        x11 = ctypes.CDLL(x11_name)
        xtst = ctypes.CDLL(xtst_name)
    except OSError as error:
        return {"status": "unavailable", "reason": str(error)}

    with tempfile.TemporaryDirectory(prefix="kwing-first-input-") as directory:
        marker = Path(directory)
        ready = marker / "ready"
        received = marker / "received"
        child = (
            "import os,pathlib,sys,time,tty; "
            "tty.setraw(0); "
            "p=pathlib.Path(sys.argv[1]); t=p.with_suffix('.tmp'); "
            "t.write_text('ready'); t.replace(p); "
            "value=os.read(0,1); "
            "p=pathlib.Path(sys.argv[2]); t=p.with_suffix('.tmp'); "
            "t.write_text(f'{time.monotonic_ns()} {value.hex()}'); t.replace(p)"
        )
        environment = os.environ.copy()
        environment["KWI_STARTUP_TRACE"] = "1"
        for name in ("XDG_CACHE_HOME", "XDG_CONFIG_HOME", "XDG_DATA_HOME", "XDG_STATE_HOME"):
            path = marker / name.lower()
            path.mkdir()
            environment[name] = str(path)

        process = subprocess.Popen(
            [str(binary), "-e", sys.executable, "-c", child, str(ready), str(received)],
            stdin=subprocess.DEVNULL,
            stdout=subprocess.DEVNULL,
            stderr=subprocess.PIPE,
            text=False,
            env=environment,
        )
        display = None
        try:
            deadline = time.monotonic() + timeout
            first_frame = False
            trace = bytearray()
            while time.monotonic() < deadline:
                if process.poll() is not None:
                    return {"status": "error", "reason": f"kwing exited {process.returncode} before first input"}
                if process.stderr and select.select([process.stderr], [], [], 0)[0]:
                    chunk = os.read(process.stderr.fileno(), 4096)
                    trace.extend(chunk)
                    try:
                        _qualification.startup_trace_elapsed_ms(trace.decode("utf-8", errors="replace"), "first-frame")
                        first_frame = True
                    except ValueError:
                        pass
                if ready.is_file() and first_frame:
                    break
                time.sleep(0.01)
            else:
                return {"status": "timeout", "reason": "no ready PTY child and first-frame trace"}

            try:
                windows = subprocess.check_output(
                    ["xdotool", "search", "--onlyvisible", "--pid", str(process.pid)],
                    text=True,
                    timeout=5,
                ).split()
            except (OSError, subprocess.CalledProcessError, subprocess.TimeoutExpired) as error:
                return {"status": "error", "reason": f"could not locate kwing window: {error}"}
            if len(windows) != 1:
                return {"status": "invalid", "reason": f"expected one visible kwing window, found {len(windows)}"}
            try:
                subprocess.run(["xdotool", "windowfocus", "--sync", windows[0]], check=True, timeout=5)
            except (OSError, subprocess.CalledProcessError, subprocess.TimeoutExpired) as error:
                return {"status": "error", "reason": f"could not focus kwing window: {error}"}

            x11.XOpenDisplay.argtypes = [ctypes.c_char_p]
            x11.XOpenDisplay.restype = ctypes.c_void_p
            x11.XCloseDisplay.argtypes = [ctypes.c_void_p]
            x11.XKeysymToKeycode.argtypes = [ctypes.c_void_p, ctypes.c_ulong]
            x11.XKeysymToKeycode.restype = ctypes.c_ubyte
            x11.XSync.argtypes = [ctypes.c_void_p, ctypes.c_int]
            xtst.XTestFakeKeyEvent.argtypes = [ctypes.c_void_p, ctypes.c_uint, ctypes.c_int, ctypes.c_ulong]
            xtst.XTestFakeKeyEvent.restype = ctypes.c_int
            display = x11.XOpenDisplay(None)
            if not display:
                return {"status": "error", "reason": "could not open X display"}
            keycode = x11.XKeysymToKeycode(display, ord("z"))
            if not keycode:
                return {"status": "error", "reason": "X11 has no keycode for z"}

            start = time.monotonic_ns()
            pressed = xtst.XTestFakeKeyEvent(display, keycode, 1, 0)
            released = xtst.XTestFakeKeyEvent(display, keycode, 0, 0)
            x11.XSync(display, 0)
            if not pressed or not released:
                return {"status": "error", "reason": "XTest rejected the first key event"}

            while time.monotonic() < deadline and not received.is_file():
                if process.poll() is not None:
                    return {"status": "error", "reason": "kwing exited before the PTY child received input"}
                time.sleep(0.001)
            if not received.is_file():
                return {"status": "timeout", "reason": "PTY child did not receive first input"}
            try:
                elapsed_ms = first_input_elapsed_ms(received.read_text(encoding="ascii"), start)
            except (OSError, ValueError) as error:
                return {"status": "invalid", "reason": f"invalid PTY receipt: {error}"}
            return {"status": "ok", "first_input_ms": elapsed_ms}
        finally:
            if display:
                x11.XCloseDisplay(display)
            if process.poll() is None:
                process.terminate()
                try:
                    process.wait(timeout=3)
                except subprocess.TimeoutExpired:
                    process.kill()
                    process.wait()
            if process.stderr:
                process.stderr.close()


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
    first_input_pairs: list[dict[str, object]] = []
    first_input_warmups: list[dict[str, object]] = []
    first_input_records: list[dict[str, object]] = []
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
        order = ["before", "after"]
        rng.shuffle(order)
        for label in order:
            measured = run_first_input(binaries[label], options.timeout)
            first_input_warmups.append({"revision": label, **measured})
            if measured.get("status") != "ok":
                failure = True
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
                if workload == "plain":
                    input_pair: dict[str, object] = {
                        "iteration": iteration,
                        "workload": "first-input",
                        "order": list(order),
                    }
                    for label in order:
                        measured = run_first_input(binaries[label], options.timeout)
                        input_pair[label] = measured
                        first_input_records.append({"iteration": iteration, "revision": label, **measured})
                        if measured.get("status") != "ok":
                            failure = True
                            break
                    if failure:
                        break
                    first_input_pairs.append(input_pair)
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

    output = {
        "protocol": "One excluded randomized warmup per build and workload, plus one excluded first-input warmup per build; measured before/after trials are adjacent pairs with 15/15 order balance per workload at 30 repeats. The first-input comparison reuses the randomized order for the plain workload's 30 pairs.",
        "measurement": "Launcher process start to identical child-process start, app-internal process-entry-to-first-frame trace, and first X11 key event to raw PTY child receipt. The first-frame trace follows QQuickWindow::frameSwapped and is not a compositor-present measurement; first-input uses XTest under Xvfb and is not physical-device or compositor key-to-present latency.",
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
        "first_input_warmups": first_input_warmups,
        "first_input_records": first_input_records,
        "records": records,
        "summary": summary,
        "caveat": "The first-frame metric is app-internal and does not measure compositor presentation or first usable prompt. First-input measures XTest event to raw PTY child receipt under Xvfb, not a physical keyboard, IME, compositor presentation or first usable prompt. CPU/RSS are sampled process-tree observations and can vary with the runner.",
    }
    options.out.parent.mkdir(parents=True, exist_ok=True)
    options.out.write_text(json.dumps(output, indent=2) + "\n")
    print(json.dumps({"warmups": len(warmups), "completed_pairs": len(flat_pairs), "summary": summary}, indent=2))
    return 1 if failure or any(len(pairs_by_workload[workload]) != options.repeats for workload in WORKLOADS) else 0


if __name__ == "__main__":
    sys.exit(main())
