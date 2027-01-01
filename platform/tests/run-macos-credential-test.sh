#!/usr/bin/env bash
# SPDX-License-Identifier: BSD-2-Clause
set -euo pipefail
umask 077

# Security.framework keychains need local APFS. RUNNER_TEMP may be an NFS
# workspace, where keychain access and deletion can stall for many minutes.
stage="$(mktemp -d /private/tmp/kwing-credential-test.XXXXXXXX)"
keychain="$stage/qualification.keychain-db"
state="$stage/keychain-state.json"

security_limited() {
    python3 - "$@" <<'PY'
import subprocess
import sys

args = sys.argv[1:]
try:
    result = subprocess.run(["security", *args], check=False, timeout=20)
except subprocess.TimeoutExpired:
    print(f"security {' '.join(args[:2])} timed out", file=sys.stderr)
    raise SystemExit(124)
raise SystemExit(result.returncode)
PY
}

cleanup() {
    result=$?
    trap - EXIT
    cleanup_result=0
    if [[ -f "$state" ]]; then
        python3 - "$state" "$keychain" <<'PY' || cleanup_result=$?
import json
import os
import subprocess
import sys

state_path, keychain = sys.argv[1:]
with open(state_path, encoding="utf-8") as handle:
    state = json.load(handle)

cleanup_result = 0

def run(args):
    try:
        result = subprocess.run(["security", *args], check=False, timeout=20)
    except subprocess.TimeoutExpired:
        print(f"security {' '.join(args[:2])} timed out during keychain cleanup", file=sys.stderr)
        return 124
    return result.returncode

if state.get("default"):
    cleanup_result = run(["default-keychain", "-d", "user", "-s", state["default"]])
if cleanup_result == 0 and state.get("search"):
    cleanup_result = run(["list-keychains", "-d", "user", "-s", *state["search"]])
if cleanup_result == 0:
    if os.path.exists(keychain):
        cleanup_result = run(["delete-keychain", keychain])
sys.exit(cleanup_result)
PY
    fi
    if [[ "$cleanup_result" -eq 0 ]]; then
        rm -f "$stage/native-credential-test" "$state"
        rmdir "$stage"
    else
        printf 'Keychain cleanup failed; retained local task directory: %s\n' "$stage" >&2
    fi
    if [[ "$result" -ne 0 ]]; then
        exit "$result"
    fi
    exit "$cleanup_result"
}
trap cleanup EXIT

python3 - "$state" <<'PY'
import json
import shlex
import subprocess
import sys

def values(args):
    try:
        result = subprocess.run(["security", *args], check=False, capture_output=True, text=True, timeout=20)
    except subprocess.TimeoutExpired:
        print(f"security {' '.join(args[:2])} timed out while saving keychain state", file=sys.stderr)
        raise SystemExit(124)
    if result.returncode:
        return []
    return shlex.split(result.stdout)

default = values(["default-keychain", "-d", "user"])
search = values(["list-keychains", "-d", "user"])
with open(sys.argv[1], "w", encoding="utf-8") as handle:
    json.dump({"default": default[0] if default else "", "search": search}, handle)
PY

password="$(openssl rand -hex 32)"
security_limited create-keychain -p "$password" "$keychain"
security_limited unlock-keychain -p "$password" "$keychain"
security_limited default-keychain -d user -s "$keychain"
security_limited list-keychains -d user -s "$keychain"
unset password

install -m 700 "$1" "$stage/native-credential-test"
"$stage/native-credential-test"
