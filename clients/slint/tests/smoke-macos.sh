#!/usr/bin/env bash
# SPDX-FileCopyrightText: 2026 SnapeTech contributors
# SPDX-License-Identifier: GPL-3.0-only
set -euo pipefail

binary=${1:?usage: smoke-macos.sh PATH_TO_CLIENT}
binary=$(cd "$(dirname "$binary")" && pwd)/$(basename "$binary")
if [[ ! -x "$binary" ]]; then
    echo "Slint client executable is missing: $binary" >&2
    exit 1
fi

log_file=$(mktemp "${RUNNER_TEMP:-${TMPDIR:-/tmp}}/kwing-macos-smoke.XXXXXX")
app_pid=
cleanup() {
    if [[ -n "$app_pid" ]] && kill -0 "$app_pid" 2>/dev/null; then
        kill -TERM "$app_pid" 2>/dev/null || true
        wait "$app_pid" 2>/dev/null || true
    fi
    rm -f -- "$log_file"
}
trap cleanup EXIT

"$binary" >"$log_file" 2>&1 &
app_pid=$!
for _ in $(seq 1 20); do
    if ! kill -0 "$app_pid" 2>/dev/null; then
        wait "$app_pid" || true
        cat "$log_file" >&2
        echo "Slint client exited before its macOS event loop stayed active" >&2
        exit 1
    fi
    sleep 0.25
done
echo "Slint macOS window event loop stayed active for 5 seconds."
