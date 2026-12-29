#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""Compare repeated clean-row terminal snapshot edits in adjacent headless pairs."""

import argparse
import hashlib
import importlib.util
import json
import os
import platform
import random
import re
import subprocess
import sys
import tempfile
from pathlib import Path

_analysis_path = Path(__file__).with_name("startup-pair-qualification.py")
_spec = importlib.util.spec_from_file_location("startup_pair_qualification", _analysis_path)
if _spec is None or _spec.loader is None:
    raise RuntimeError("could not load paired analysis helpers")
_analysis = importlib.util.module_from_spec(_spec)
_spec.loader.exec_module(_analysis)


def sha256(path: Path) -> str:
    digest = hashlib.sha256()
    with path.open("rb") as source:
        for block in iter(lambda: source.read(1024 * 1024), b""):
            digest.update(block)
    return digest.hexdigest()


def moved_row_elapsed_us(output: str) -> float:
    matches = re.findall(
        r"kwing-moved-row-snapshot cycles=(\d+) snapshots=(\d+) capture_ms=([0-9]+(?:\.[0-9]+)?) "
        r"us_per_snapshot=([0-9]+(?:\.[0-9]+)?)",
        output,
    )
    if len(matches) != 1:
        raise ValueError(f"expected one moved-row timing, found {len(matches)}")
    cycles, snapshots, elapsed_ms, elapsed_us = matches[0]
    if int(cycles) <= 0 or int(snapshots) != 2 * int(cycles):
        raise ValueError("moved-row timing has an invalid edit or snapshot count")
    result = float(elapsed_us)
    if result <= 0 or float(elapsed_ms) <= 0:
        raise ValueError("moved-row timing must be positive")
    return result


def run_one(binary: Path, timeout: int) -> dict[str, object]:
    with tempfile.TemporaryDirectory(prefix="kwing-row-snapshot-") as directory:
        marker = Path(directory)
        environment = os.environ.copy()
        for name in ("XDG_CACHE_HOME", "XDG_CONFIG_HOME", "XDG_DATA_HOME", "XDG_STATE_HOME"):
            path = marker / name.lower()
            path.mkdir()
            environment[name] = str(path)
        try:
            completed = subprocess.run(
                [str(binary), "movedRowSnapshotReuse"],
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
            return {"status": "error", "reason": f"Qt test exited {completed.returncode}: {detail}"}
        try:
            return {"status": "ok", "us_per_edit_snapshot": moved_row_elapsed_us(completed.stdout)}
        except ValueError as error:
            detail = "\n".join(completed.stdout.splitlines()[-30:])
            return {"status": "invalid", "reason": f"{error}: {detail}"}


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--before-test", type=Path, required=True, help="baseline performancequalificationtest executable")
    parser.add_argument("--after-test", type=Path, required=True, help="candidate performancequalificationtest executable")
    parser.add_argument("--before-revision", default="unspecified")
    parser.add_argument("--after-revision", default="unspecified")
    parser.add_argument("--test-harness-revision", default="unspecified")
    parser.add_argument("--repeats", type=int, default=30, help="adjacent pairs (1–30)")
    parser.add_argument("--timeout", type=int, default=90)
    parser.add_argument("--seed", type=int, default=49_107)
    parser.add_argument("--out", type=Path, required=True)
    options = parser.parse_args()
    if not 1 <= options.repeats <= 30 or not 5 <= options.timeout <= 300:
        parser.error("bounded positive repeat and timeout values required")

    binaries = {"before": options.before_test.resolve(), "after": options.after_test.resolve()}
    for label, binary in binaries.items():
        if not binary.is_file() or not os.access(binary, os.X_OK):
            parser.error(f"{label} test executable is missing or not executable: {binary}")

    rng = random.Random(options.seed)
    warmups = []
    order = ["before", "after"]
    rng.shuffle(order)
    for label in order:
        warmups.append({"revision": label, **run_one(binaries[label], options.timeout)})

    first_label = rng.choice(("before", "after"))
    records = []
    pairs = []
    failure = any(row.get("status") != "ok" for row in warmups)
    if not failure:
        for iteration in range(1, options.repeats + 1):
            order = _analysis.order_for_trial(first_label, iteration)
            pair = {"iteration": iteration, "order": list(order)}
            for label in order:
                measured = run_one(binaries[label], options.timeout)
                record = {"iteration": iteration, "revision": label, **measured}
                records.append(record)
                pair[label] = measured
                if measured.get("status") != "ok":
                    failure = True
                    break
            if failure:
                break
            pairs.append(pair)

    summary = None
    if pairs:
        summary = _analysis.summarize_metric(
            [float(pair["before"]["us_per_edit_snapshot"]) for pair in pairs],
            [float(pair["after"]["us_per_edit_snapshot"]) for pair in pairs],
            lower_is_better=True,
            seed=options.seed + 1,
        )

    output = {
        "protocol": "One excluded randomized warmup per build, then adjacent before/after trials with alternating first position; 15/15 order balance at 30 pairs.",
        "measurement": "Headless GhosttyQt terminal test, 160 columns by 60 rows, 512 styled and wrapped input lines, 512 insert/delete cycles and 1,024 snapshots per run. The timer accumulates only the duration of each snapshot() call after a line edit; it excludes feed time and does not measure GPU work or compositor presentation.",
        "platform": platform.platform(),
        "machine": platform.machine(),
        "python": sys.version,
        "seed": options.seed,
        "repeats": options.repeats,
        "timeout_seconds": options.timeout,
        "test_harness_revision": options.test_harness_revision,
        "before": {"revision": options.before_revision, "path": str(binaries["before"]), "sha256": sha256(binaries["before"])},
        "after": {"revision": options.after_revision, "path": str(binaries["after"]), "sha256": sha256(binaries["after"])},
        "warmups": warmups,
        "records": records,
        "pairs": pairs,
        "summary": summary,
        "status": "failed" if failure or len(pairs) != options.repeats else "ok",
    }
    options.out.parent.mkdir(parents=True, exist_ok=True)
    options.out.write_text(json.dumps(output, indent=2) + "\n")
    print(json.dumps({"status": output["status"], "completed_pairs": len(pairs), "summary": summary}, indent=2))
    return 0 if output["status"] == "ok" else 1


if __name__ == "__main__":
    sys.exit(main())
