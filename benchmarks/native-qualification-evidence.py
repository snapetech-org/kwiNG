#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""Prepare and validate manual native-device acceptance evidence without inventing results."""
import argparse
import hashlib
import json
import os
import platform
import re
import subprocess
import sys
from pathlib import Path

READERS = {"Windows": "NVDA", "Darwin": "VoiceOver", "Linux": "Orca"}
SCENARIOS = {
    "A01": "Menu, toolbar, command palette and focus restoration",
    "A02": "Three tabs, vertical/horizontal splits and pane focus",
    "A03": "Shell input, output, prompt, review and cursor",
    "A04": "Unicode, emoji, combining characters and bidi",
    "A05": "Alternate buffer and history restoration",
    "A06": "Search, match count, copy and terminal focus",
    "A07": "Settings, theme, font, shortcut and preset controls",
    "A08": "SSH/SFTP paths, pause/resume and progress",
    "A09": "Credential consent, masked value and private target",
    "A10": "Profile merge conflict and reviewed account recovery",
    "A11": "Multi-participant sharing, text alternative and revocation",
    "A12": "Sandbox module review, output and copy-only draft",
    "A13": "Disconnect, mux attach and unavailable provider",
    "A14": "Scale, contrast, motion and keyboard layout",
    "A15": "Foreground close/cancel and focus restoration",
}
MODES = ("normal", "enlarged", "maximum", "high-contrast")
HARDWARE = ("cold-start", "keyboard-to-photon", "frame-pacing", "idle-active-resource",
            "heavy-workspaces", "power-thermal")
SHA = re.compile(r"[0-9a-f]{40}\Z")
DIGEST = re.compile(r"[0-9a-f]{64}\Z")


def sha256(path):
    if not path.is_file():
        raise ValueError("candidate must be a regular installer/package file")
    h = hashlib.sha256()
    with path.open("rb") as f:
        for block in iter(lambda: f.read(1024 * 1024), b""):
            h.update(block)
    return h.hexdigest()


def bounded_command(args):
    try:
        result = subprocess.run(args, capture_output=True, text=True, timeout=15, check=True)
        return result.stdout[:32000].strip()
    except (OSError, subprocess.SubprocessError, UnicodeError):
        return "unavailable"


def hardware_metadata(system):
    if system == "Windows":
        gpu = bounded_command(["powershell.exe", "-NoProfile", "-Command",
                               "Get-CimInstance Win32_VideoController | Select-Object Name,DriverVersion | ConvertTo-Json -Compress"])
    elif system == "Darwin":
        raw = bounded_command(["system_profiler", "-json", "SPDisplaysDataType"])
        # Select only GPU/driver model fields; no display serial numbers.
        try:
            gpu = [{k: v for k, v in item.items() if k in ("_name", "sppci_model", "spdisplays_vendor",
                                                           "spdisplays_metal", "spdisplays_vram")}
                   for item in json.loads(raw).get("SPDisplaysDataType", [])]
        except (ValueError, AttributeError):
            gpu = "unavailable"
    else:
        raw = bounded_command(["lspci", "-nn"])
        gpu = [line for line in raw.splitlines() if any(x in line.lower() for x in
                ("vga compatible", "3d controller", "display controller"))] or "unavailable"
    return {"os": system, "release": platform.release(), "architecture": platform.machine(),
            "logical_cpus": os.cpu_count(), "gpu": gpu}


def prepare(candidate, build_sha, system=None):
    system = system or platform.system()
    if system not in READERS or not SHA.fullmatch(build_sha):
        raise ValueError("supported native OS and full 40-character lowercase build SHA required")
    return {"schema": 1, "candidate": candidate.name, "candidate_sha256": sha256(candidate),
            "build_sha": build_sha, "host": hardware_metadata(system),
            "physical_device_verified": False, "operator": "", "reader": READERS[system],
            "reader_version": "", "mode_configuration": {mode: "" for mode in MODES},
            "accessibility": [{"id": key, "scenario": label, "mode": mode, "status": "not_run",
                               "observation": "", "evidence": ""}
                              for mode in MODES for key, label in SCENARIOS.items()],
            "native_desktop_hardware": [{"id": key, "status": "not_run", "observation": "", "evidence": ""}
                                        for key in HARDWARE],
            "credential_interactive": {"status": "not_run", "observation": "", "evidence": ""},
            "installer_signature_and_clean_install": {"status": "not_run", "observation": "", "evidence": ""}}


def validate(doc, candidate, expected_sha):
    errors = []
    if (doc.get("schema") != 1 or doc.get("build_sha") != expected_sha or not SHA.fullmatch(expected_sha)
            or doc.get("candidate_sha256") != sha256(candidate) or doc.get("candidate") != candidate.name):
        errors.append("candidate identity/hash/build mismatch")
    if doc.get("physical_device_verified") is not True or not str(doc.get("operator", "")).strip():
        errors.append("physical-device/operator record missing")
    system = doc.get("host", {}).get("os")
    if system != platform.system() or READERS.get(system) != doc.get("reader") or not str(doc.get("reader_version", "")).strip():
        errors.append("native OS or screen reader version missing/mismatched")
    for mode in MODES:
        if not str(doc.get("mode_configuration", {}).get(mode, "")).strip():
            errors.append("actual mode configuration missing: " + mode)
    def check_row(row, label):
        if not isinstance(row, dict) or row.get("status") != "pass" or not str(row.get("observation", "")).strip():
            errors.append("not passed with observed result: " + label)
    rows = doc.get("accessibility", [])
    for mode in MODES:
        for key in SCENARIOS:
            hits = [row for row in rows if row.get("id") == key and row.get("mode") == mode]
            if len(hits) != 1:
                errors.append("missing/duplicate accessibility scenario: " + mode + "/" + key)
            else:
                check_row(hits[0], mode + "/" + key)
    if len(rows) != len(MODES)*len(SCENARIOS):
        errors.append("unexpected accessibility rows")
    hardware = doc.get("native_desktop_hardware", [])
    for key in HARDWARE:
        hits = [row for row in hardware if row.get("id") == key]
        if len(hits) != 1:
            errors.append("missing/duplicate native hardware measurement: " + key)
        else:
            check_row(hits[0], key)
            if not str(hits[0].get("evidence", "")).strip():
                errors.append("measurement capture reference missing: " + key)
    for key in ("credential_interactive", "installer_signature_and_clean_install"):
        check_row(doc.get(key), key)
        if not str((doc.get(key) or {}).get("evidence", "")).strip():
            errors.append("evidence reference missing: " + key)
    return errors


def main():
    p = argparse.ArgumentParser(description=__doc__)
    sub = p.add_subparsers(dest="command", required=True)
    for command in ("prepare", "validate"):
        item = sub.add_parser(command)
        item.add_argument("--candidate", type=Path, required=True)
        item.add_argument("--build-sha", required=True)
        item.add_argument("--record", type=Path, required=True)
    args = p.parse_args()
    try:
        if args.command == "prepare":
            doc = prepare(args.candidate, args.build_sha)
            # Never overwrite observations from an existing run.
            with args.record.open("x", encoding="utf8") as out:
                json.dump(doc, out, indent=2)
                out.write("\n")
            print("Created NOT-RUN evidence template. Execute the manual scenarios on this physical device.")
            return 0
        errors = validate(json.loads(args.record.read_text(encoding="utf8")), args.candidate, args.build_sha)
        if errors:
            print("\n".join(errors), file=sys.stderr)
            return 1
        print("Evidence record complete for this candidate; operator observations still require reviewer sign-off.")
        return 0
    except (OSError, ValueError, TypeError, AttributeError) as exc:
        print(f"Qualification record rejected: {exc}", file=sys.stderr)
        return 2


if __name__ == "__main__":
    sys.exit(main())
