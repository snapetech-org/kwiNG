#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""Measure startup and interactive prompt with fresh and warmed app profiles."""

import argparse
import hashlib
import importlib.util
import json
import math
import platform
import random
import statistics
import subprocess
import sys
import tempfile
from pathlib import Path

_qualification_path = Path(__file__).with_name("terminal-qualification.py")
_spec = importlib.util.spec_from_file_location("terminal_qualification", _qualification_path)
_qualification = importlib.util.module_from_spec(_spec)
_spec.loader.exec_module(_qualification)

METRICS = (
    "startup_to_child_ms",
    "first_frame_ms",
    "first_prompt_ms",
    "first_prompt_to_frame_ms",
)


def sha256(path: Path) -> str:
    digest = hashlib.sha256()
    with path.open("rb") as source:
        for block in iter(lambda: source.read(1024 * 1024), b""):
            digest.update(block)
    return digest.hexdigest()


def nearest_rank(values: list[float], percentile: float) -> float:
    if not values or not 0 < percentile <= 100:
        raise ValueError("a non-empty sample and percentile in (0, 100] are required")
    return sorted(values)[math.ceil(percentile * len(values) / 100) - 1]


def trial_orders(repeats: int, seed: int) -> list[tuple[str, str]]:
    if not 2 <= repeats <= 30 or repeats % 2:
        raise ValueError("repeats must be even and in 2–30 for balanced randomized order")
    orders = [("fresh_profile", "warm_profile"), ("warm_profile", "fresh_profile")] * (repeats // 2)
    random.Random(seed).shuffle(orders)
    return orders


def profile_environment(profile: Path) -> dict[str, str]:
    paths = {
        "HOME": profile / "home",
        "XDG_CONFIG_HOME": profile / "config",
        "XDG_DATA_HOME": profile / "data",
        "XDG_CACHE_HOME": profile / "cache",
        "XDG_STATE_HOME": profile / "state",
    }
    for path in paths.values():
        path.mkdir(parents=True, exist_ok=True)
    return {name: str(path) for name, path in paths.items()}


def validate_record(record: dict[str, object], *, wayland_frame_callback: bool) -> None:
    if record.get("status") != "ok":
        raise ValueError(f"startup trial failed: {record.get('reason', record.get('status'))}")
    metrics = (*METRICS, "wayland_frame_callback_ms") if wayland_frame_callback else METRICS
    for metric in metrics:
        try:
            value = float(record[metric])
        except (KeyError, TypeError, ValueError) as error:
            raise ValueError(f"startup trial is missing numeric {metric}") from error
        if value <= 0:
            raise ValueError(f"{metric} must be positive")


def summarize(records: list[dict[str, object]], *, wayland_frame_callback: bool) -> dict[str, object]:
    if not records:
        raise ValueError("at least one successful record is required")
    metrics = (*METRICS, "wayland_frame_callback_ms") if wayland_frame_callback else METRICS
    summary: dict[str, object] = {}
    for condition in ("fresh_profile", "warm_profile"):
        condition_records = [record for record in records if record.get("condition") == condition]
        if not condition_records:
            raise ValueError(f"no records for {condition}")
        condition_summary: dict[str, object] = {}
        for metric in metrics:
            try:
                values = [float(record[metric]) for record in condition_records]
            except (KeyError, TypeError, ValueError) as error:
                raise ValueError(f"every {condition} record must include numeric {metric}") from error
            if any(value <= 0 for value in values):
                raise ValueError(f"{condition} {metric} values must be positive")
            condition_summary[metric] = {
                "p50_ms": statistics.median(values),
                "p95_ms": nearest_rank(values, 95),
                "min_ms": min(values),
                "max_ms": max(values),
                "trials": len(values),
            }
        summary[condition] = condition_summary
    return summary


def run_one(
    binary: Path,
    profile: Path,
    timeout: int,
    *,
    wayland_frame_callback: bool,
) -> dict[str, object]:
    try:
        return _qualification.run(
            "kwing-startup-profile",
            [str(binary), "-e", "{child}"],
            "prompt",
            1,
            timeout,
            attributable=True,
            trace_prompt=True,
            trace_wayland_frame=wayland_frame_callback,
            extra_environment=profile_environment(profile),
        )
    except (OSError, ValueError, subprocess.SubprocessError) as error:
        return {"status": "error", "reason": str(error)}


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--binary", type=Path, required=True)
    parser.add_argument("--repeats", type=int, default=30)
    parser.add_argument("--timeout", type=int, default=20)
    parser.add_argument("--seed", type=int, default=61901)
    parser.add_argument("--wayland-frame-callback", action="store_true")
    parser.add_argument("--out", type=Path, required=True)
    options = parser.parse_args()
    binary = options.binary.resolve()
    if not binary.is_file() or not binary.stat().st_mode & 0o111:
        parser.error(f"application executable is missing or not executable: {binary}")
    if not 5 <= options.timeout <= 60:
        parser.error("timeout must be in 5–60 seconds")
    try:
        orders = trial_orders(options.repeats, options.seed)
    except ValueError as error:
        parser.error(str(error))

    warmups: list[dict[str, object]] = []
    records: list[dict[str, object]] = []
    failure: str | None = None
    with tempfile.TemporaryDirectory(prefix="kwing-k01-profiles-") as directory:
        root = Path(directory)
        warm_profile = root / "warm-profile"
        warmup = run_one(binary, warm_profile, options.timeout,
                         wayland_frame_callback=options.wayland_frame_callback)
        warmup_record = {"condition": "warm_profile", **warmup}
        warmups.append(warmup_record)
        try:
            validate_record(warmup, wayland_frame_callback=options.wayland_frame_callback)
        except ValueError as error:
            failure = f"warm-profile preconditioning failed: {error}"

        for pair_number, order in enumerate(orders, start=1):
            if failure:
                break
            for condition in order:
                profile = root / f"fresh-profile-{pair_number}" if condition == "fresh_profile" else warm_profile
                measured = run_one(binary, profile, options.timeout,
                                   wayland_frame_callback=options.wayland_frame_callback)
                record = {"pair": pair_number, "condition": condition, "order": list(order), **measured}
                records.append(record)
                try:
                    validate_record(measured, wayland_frame_callback=options.wayland_frame_callback)
                except ValueError as error:
                    failure = f"pair {pair_number} {condition} failed: {error}"
                    break

    summary = None
    if failure is None and len(records) == options.repeats * 2:
        summary = summarize(records, wayland_frame_callback=options.wayland_frame_callback)
    output = {
        "protocol": (
            "Each fresh-profile trial uses a new HOME and XDG config/data/cache/state directory. "
            "Warm-profile trials reuse one isolated profile after one excluded prompt-startup preconditioning run. "
            "Each trial starts a new kwiNG process; pair order is randomized and balanced. "
            "This controls application profile state but does not flush or qualify the operating-system file cache."
        ),
        "platform": platform.platform(),
        "machine": platform.machine(),
        "python": sys.version,
        "seed": options.seed,
        "repeats_per_condition": options.repeats,
        "timeout_seconds": options.timeout,
        "binary": {"path": str(binary), "sha256": sha256(binary)},
        "wayland_frame_callback": options.wayland_frame_callback,
        "warmups": warmups,
        "records": records,
        "summary": summary,
        "failure": failure,
        "caveat": (
            "Fresh-profile launch is not a cold operating-system-cache launch. first_prompt_ms ends at app receipt "
            "of the shell prompt bytes; first_frame_ms and first_prompt_to_frame_ms use app frameSwapped. "
            "The optional Wayland frame callback is compositor pacing acknowledgment, not physical presentation. "
            "This harness does not measure first usable keyboard input or first opened tool."
        ),
    }
    options.out.parent.mkdir(parents=True, exist_ok=True)
    options.out.write_text(json.dumps(output, indent=2) + "\n")
    if failure:
        print(failure, file=sys.stderr)
    return 0 if summary is not None else 1


if __name__ == "__main__":
    sys.exit(main())
