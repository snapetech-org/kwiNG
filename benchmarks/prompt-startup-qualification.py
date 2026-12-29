#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""Measure the controlled interactive shell prompt and its next app frame."""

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


def summarize(records: list[dict[str, object]]) -> dict[str, object]:
    if not records or any(record.get("status") != "ok" for record in records):
        raise ValueError("every prompt trial must complete successfully")
    summary: dict[str, object] = {}
    for metric in ("first_prompt_ms", "first_prompt_to_frame_ms"):
        try:
            values = [float(record[metric]) for record in records]
        except (KeyError, TypeError, ValueError) as error:
            raise ValueError(f"every prompt trial must include a numeric {metric}") from error
        if any(value <= 0 for value in values):
            raise ValueError(f"{metric} observations must be positive")
        summary[metric] = {
            "p50_ms": statistics.median(values),
            "p95_ms": nearest_rank(values, 95),
            "min_ms": min(values),
            "max_ms": max(values),
            "trials": len(values),
        }
    return summary


def run_one(binary: Path, timeout: int) -> dict[str, object]:
    try:
        return _qualification.run(
            "kwing-prompt",
            [str(binary), "-e", "{child}"],
            "prompt",
            1,
            timeout,
            attributable=True,
            trace_prompt=True,
        )
    except (OSError, ValueError, subprocess.SubprocessError) as error:
        return {"status": "error", "reason": str(error)}


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--binary", type=Path, required=True)
    parser.add_argument("--repeats", type=int, default=30)
    parser.add_argument("--timeout", type=int, default=15)
    parser.add_argument("--out", type=Path, required=True)
    options = parser.parse_args()
    binary = options.binary.resolve()
    if not binary.is_file() or not binary.stat().st_mode & 0o111:
        parser.error(f"application executable is missing or not executable: {binary}")
    if not 1 <= options.repeats <= 30 or not 5 <= options.timeout <= 60:
        parser.error("repeats must be in 1–30 and timeout in 5–60 seconds")

    records = []
    for iteration in range(1, options.repeats + 1):
        measured = run_one(binary, options.timeout)
        record = {"iteration": iteration, **measured}
        records.append(record)
        print(json.dumps(record), flush=True)

    try:
        summary = summarize(records)
    except ValueError:
        summary = None
    output = {
        "protocol": "One controlled /bin/sh -i prompt per fresh application process. The prompt is PS1=KWI_FIRST_PROMPT_READY>; the benchmark worker forwards the nested shell PTY bytes to kwiNG's PTY. The app records raw outputChunkReceived marker time from process entry and elapsed time to the next QQuickWindow::frameSwapped. P95 uses the nearest-rank method.",
        "platform": platform.platform(),
        "machine": platform.machine(),
        "python": sys.version,
        "repeats": options.repeats,
        "timeout_seconds": options.timeout,
        "binary": {"path": str(binary), "sha256": sha256(binary)},
        "records": records,
        "summary": summary,
        "caveat": "The prompt time ends when the app receives the prompt bytes, not when prompt glyphs are physically presented. Prompt-to-frame ends at the app-internal frameSwapped signal and does not measure compositor presentation or first usable input.",
    }
    options.out.parent.mkdir(parents=True, exist_ok=True)
    options.out.write_text(json.dumps(output, indent=2) + "\n")
    return 0 if summary is not None and len(records) == options.repeats else 1


if __name__ == "__main__":
    sys.exit(main())
