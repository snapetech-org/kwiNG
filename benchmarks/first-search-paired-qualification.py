#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""Compare first Find readiness in adjacent randomized application-test pairs."""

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

SEARCH_PATTERN = re.compile(r"kwing-first-search latency_ms=\s*([0-9]+(?:\.[0-9]+)?)")


def sha256(path: Path) -> str:
    digest = hashlib.sha256()
    with path.open("rb") as source:
        for block in iter(lambda: source.read(1024 * 1024), b""):
            digest.update(block)
    return digest.hexdigest()


def first_search_elapsed_ms(output: str) -> float:
    matches = SEARCH_PATTERN.findall(output)
    if len(matches) != 1:
        raise ValueError(f"expected one first-search timing, found {len(matches)}")
    elapsed_ms = float(matches[0])
    if elapsed_ms <= 0:
        raise ValueError("first-search interval must be positive")
    return elapsed_ms


def run_one(test_binary: Path, timeout: int) -> dict[str, object]:
    with tempfile.TemporaryDirectory(prefix="kwing-first-search-") as directory:
        root = Path(directory)
        environment = os.environ.copy()
        environment["KWI_FIRST_SEARCH_BENCHMARK"] = "1"
        paths = {
            "HOME": root / "home",
            "XDG_CONFIG_HOME": root / "config",
            "XDG_DATA_HOME": root / "data",
            "XDG_CACHE_HOME": root / "cache",
            "XDG_STATE_HOME": root / "state",
        }
        for name, path in paths.items():
            path.mkdir()
            environment[name] = str(path)
        try:
            completed = subprocess.run(
                [str(test_binary), "firstSearchLatency"],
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
            return {"status": "error", "reason": f"firstSearchLatency exited {completed.returncode}: {detail}"}
        try:
            elapsed_ms = first_search_elapsed_ms(completed.stdout)
        except ValueError as error:
            detail = "\n".join(completed.stdout.splitlines()[-40:])
            return {"status": "invalid", "reason": f"{error}: {detail}"}
        return {"status": "ok", "first_search_ms": elapsed_ms}


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--before-test", type=Path, required=True, help="baseline applicationtest executable")
    parser.add_argument("--after-test", type=Path, required=True, help="candidate applicationtest executable")
    parser.add_argument("--before-revision", default="unspecified")
    parser.add_argument("--after-revision", default="unspecified")
    parser.add_argument("--test-harness-revision", default="unspecified")
    parser.add_argument("--repeats", type=int, default=30, help="adjacent pairs (1–30)")
    parser.add_argument("--timeout", type=int, default=90)
    parser.add_argument("--seed", type=int, default=49_211)
    parser.add_argument("--out", type=Path, required=True)
    options = parser.parse_args()
    if not 1 <= options.repeats <= 30 or not 5 <= options.timeout <= 300:
        parser.error("repeats must be in 1–30 and timeout in 5–300 seconds")

    binaries = {"before": options.before_test.resolve(), "after": options.after_test.resolve()}
    for label, binary in binaries.items():
        if not binary.is_file() or not os.access(binary, os.X_OK):
            parser.error(f"{label} test executable is missing or not executable: {binary}")

    rng = random.Random(options.seed)
    order = ["before", "after"]
    rng.shuffle(order)
    warmups = []
    for label in order:
        warmups.append({"revision": label, **run_one(binaries[label], options.timeout)})
    failure = any(row.get("status") != "ok" for row in warmups)

    first_label = rng.choice(("before", "after"))
    pairs = []
    records = []
    if not failure:
        for iteration in range(1, options.repeats + 1):
            order = _analysis.order_for_trial(first_label, iteration)
            pair: dict[str, object] = {"iteration": iteration, "order": list(order)}
            for label in order:
                measured = run_one(binaries[label], options.timeout)
                pair[label] = measured
                records.append({"iteration": iteration, "revision": label, **measured})
                if measured.get("status") != "ok":
                    failure = True
                    break
            if failure:
                break
            pairs.append(pair)

    summary = None
    if pairs:
        summary = _analysis.summarize_metric(
            [float(pair["before"]["first_search_ms"]) for pair in pairs],
            [float(pair["after"]["first_search_ms"]) for pair in pairs],
            lower_is_better=True,
            seed=options.seed + 1,
        )

    output = {
        "protocol": "One excluded randomized warmup per build, then adjacent before/after pairs with alternating first position; 15/15 order balance at 30 pairs.",
        "measurement": "A fresh application test process starts the timer immediately before Ctrl+Shift+F and stops when the Find field owns active focus. This measures app-internal input-to-ready time and excludes physical keyboard delivery and compositor presentation.",
        "platform": platform.platform(),
        "machine": platform.machine(),
        "python": sys.version,
        "seed": options.seed,
        "requested_pairs": options.repeats,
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
