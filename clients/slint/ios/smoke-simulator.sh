#!/usr/bin/env bash
# SPDX-FileCopyrightText: 2026 SnapeTech contributors
# SPDX-License-Identifier: GPL-3.0-only
set -euo pipefail

app=${1:?usage: smoke-simulator.sh PATH_TO_SIMULATOR_APP}
if [[ ! -d "$app" || ! -f "$app/Info.plist" ]]; then
    echo "iOS simulator app is missing: $app" >&2
    exit 1
fi

simulator_udid=
cleanup() {
    local result=$?
    if [[ -n "$simulator_udid" ]]; then
        if (( result != 0 )); then
            xcrun simctl spawn "$simulator_udid" log show --last 2m --style compact \
                --predicate "process == 'kwiNG'" 2>/dev/null || true
        fi
        xcrun simctl shutdown "$simulator_udid" 2>/dev/null || true
        xcrun simctl delete "$simulator_udid" 2>/dev/null || true
    fi
    return "$result"
}
trap cleanup EXIT

read -r device_type runtime < <(python3 - <<'PY'
import json
import subprocess
import sys

inventory = json.loads(
    subprocess.check_output(
        ["xcrun", "simctl", "list", "devices", "available", "--json"], text=True
    )
)
for runtime, devices in inventory.get("devices", {}).items():
    for device in devices:
        if device.get("isAvailable") and device.get("name", "").startswith("iPhone"):
            print(device["deviceTypeIdentifier"], runtime)
            raise SystemExit(0)
sys.exit("No available iPhone simulator type was found")
PY
)
if [[ -z "${device_type:-}" || -z "${runtime:-}" ]]; then
    echo "Could not select an available iPhone simulator" >&2
    exit 1
fi

simulator_udid=$(xcrun simctl create "kwing-slint-ci-$$" "$device_type" "$runtime")
xcrun simctl boot "$simulator_udid"
xcrun simctl bootstatus "$simulator_udid" -b

codesign --force --deep --sign - "$app"
xcrun simctl install "$simulator_udid" "$app"
bundle_id=$(python3 -c 'import plistlib, sys; print(plistlib.load(open(sys.argv[1], "rb"))["CFBundleIdentifier"])' "$app/Info.plist")
launch_result=$(xcrun simctl launch "$simulator_udid" "$bundle_id")
pid=$(sed -nE 's/.*: ([0-9]+)$/\1/p' <<<"$launch_result")
if [[ ! "$pid" =~ ^[1-9][0-9]*$ ]]; then
    echo "iOS simulator launch did not return a process ID: $launch_result" >&2
    exit 1
fi
sleep 2
survived_result=$(xcrun simctl launch "$simulator_udid" "$bundle_id")
survived_pid=$(sed -nE 's/.*: ([0-9]+)$/\1/p' <<<"$survived_result")
if [[ ! "$survived_pid" =~ ^[1-9][0-9]*$ ]]; then
    echo "iOS simulator app relaunch check did not return a process ID: $survived_result" >&2
    exit 1
fi
if [[ "$survived_pid" != "$pid" ]]; then
    echo "iOS simulator app restarted after launch (PID $pid became $survived_pid)" >&2
    exit 1
fi
printf 'iOS simulator app launched and remained running as PID %s.\n' "$pid"
