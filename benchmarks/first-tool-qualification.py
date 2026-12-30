#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""Measure first-use latency for on-demand UI tools in fresh app processes."""

import argparse
import hashlib
import json
import math
import os
import platform
import re
import statistics
import subprocess
import sys
import tempfile
from pathlib import Path

TEST_CASES = {
    "firstToolLatency": ("KWI_FIRST_TOOL_BENCHMARK", "kwing-first-tool"),
    "keyToolBarFirstUseLatency": ("KWI_KEY_TOOLBAR_BENCHMARK", "kwing-first-key-toolbar"),
}


def sha256(path: Path) -> str:
    digest = hashlib.sha256()
    with path.open("rb") as source:
        for block in iter(lambda: source.read(1024 * 1024), b""):
            digest.update(block)
    return digest.hexdigest()


def first_tool_elapsed_ms(output: str, marker: str = "kwing-first-tool") -> float:
    pattern = re.compile(re.escape(marker) + r" latency_ms=\s*([0-9]+(?:\.[0-9]+)?)")
    matches = pattern.findall(output)
    if len(matches) != 1:
        raise ValueError(f"expected one first-tool timing, found {len(matches)}")
    elapsed_ms = float(matches[0])
    if elapsed_ms <= 0:
        raise ValueError("first-tool interval must be positive")
    return elapsed_ms


def nearest_rank(values: list[float], percentile: float) -> float:
    if not values or not 0 < percentile <= 100:
        raise ValueError("a non-empty sample and percentile in (0, 100] are required")
    return sorted(values)[math.ceil(percentile * len(values) / 100) - 1]


def summarize(records: list[dict[str, object]]) -> dict[str, object]:
    if not records or any(record.get("status") != "ok" for record in records):
        raise ValueError("every first-tool trial must complete successfully")
    values = [float(record["first_tool_ms"]) for record in records]
    if any(value <= 0 for value in values):
        raise ValueError("first-tool observations must be positive")
    return {
        "p50_ms": statistics.median(values),
        "p95_ms": nearest_rank(values, 95),
        "min_ms": min(values),
        "max_ms": max(values),
        "trials": len(values),
    }


def profile_environment(root: Path) -> dict[str, str]:
    paths = {
        "HOME": root / "home",
        "XDG_CONFIG_HOME": root / "config",
        "XDG_DATA_HOME": root / "data",
        "XDG_CACHE_HOME": root / "cache",
        "XDG_STATE_HOME": root / "state",
    }
    for path in paths.values():
        path.mkdir(parents=True, exist_ok=True)
    return {name: str(path) for name, path in paths.items()}


def run_one(test_binary: Path, timeout: int, test_case: str = "firstToolLatency") -> dict[str, object]:
    if test_case not in TEST_CASES:
        return {"status": "error", "reason": f"unsupported application test case: {test_case}"}
    environment_variable, marker = TEST_CASES[test_case]
    with tempfile.TemporaryDirectory(prefix="kwing-first-tool-") as directory:
        environment = os.environ.copy()
        environment.update(profile_environment(Path(directory)))
        environment[environment_variable] = "1"
        try:
            completed = subprocess.run(
                [str(test_binary), test_case],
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
            detail = "\n".join(completed.stdout.splitlines()[-40:])
            return {"status": "error", "reason": f"{test_case} exited {completed.returncode}: {detail}"}
        try:
            elapsed_ms = first_tool_elapsed_ms(completed.stdout, marker)
        except ValueError as error:
            detail = "\n".join(completed.stdout.splitlines()[-40:])
            return {"status": "invalid", "reason": f"{error}: {detail}"}
        return {"status": "ok", "first_tool_ms": elapsed_ms}


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--test-binary", type=Path, required=True)
    parser.add_argument("--test-case", choices=TEST_CASES, default="firstToolLatency")
    parser.add_argument("--repeats", type=int, default=30)
    parser.add_argument("--timeout", type=int, default=60)
    parser.add_argument("--out", type=Path, required=True)
    options = parser.parse_args()
    test_binary = options.test_binary.resolve()
    if not test_binary.is_file() or not test_binary.stat().st_mode & 0o111:
        parser.error(f"application test executable is missing or not executable: {test_binary}")
    if not 1 <= options.repeats <= 30 or not 10 <= options.timeout <= 120:
        parser.error("repeats must be in 1–30 and timeout in 10–120 seconds")

    records: list[dict[str, object]] = []
    for iteration in range(1, options.repeats + 1):
        measured = run_one(test_binary, options.timeout, options.test_case)
        records.append({"iteration": iteration, **measured})
        print(json.dumps(records[-1]), flush=True)
        if measured.get("status") != "ok":
            break

    try:
        summary = summarize(records) if len(records) == options.repeats else None
    except (KeyError, TypeError, ValueError):
        summary = None
    output = {
        "protocol": {
            "firstToolLatency": (
                "Each fresh application test process opens the Appearance settings module through the main window's "
                "openSettings route. Timing starts at that user-action route and ends when the Appearance page is "
                "visible in the settings window."
            ),
            "keyToolBarFirstUseLatency": (
                "Each fresh application test process enables the key toolbar while its loader is empty. Timing ends "
                "after the toolbar is visible and a subsequent app frame has been swapped."
            ),
        }[options.test_case] + " Each trial uses fresh HOME and XDG config/data/cache/state directories.",
        "platform": platform.platform(),
        "machine": platform.machine(),
        "python": sys.version,
        "requested_repeats": options.repeats,
        "test_case": options.test_case,
        "timeout_seconds": options.timeout,
        "test_binary": {"path": str(test_binary), "sha256": sha256(test_binary)},
        "records": records,
        "summary": summary,
        "caveat": (
            "This measures the app-internal module-ready condition, not the module's first physical presentation. "
            "It uses a fresh application process and profile for every trial, but does not flush the operating-system "
            "file cache or represent physical keyboard input."
        ),
    }
    options.out.parent.mkdir(parents=True, exist_ok=True)
    options.out.write_text(json.dumps(output, indent=2) + "\n")
    return 0 if summary is not None else 1


if __name__ == "__main__":
    sys.exit(main())
