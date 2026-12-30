#!/usr/bin/env bash
# SPDX-FileCopyrightText: 2026 SnapeTech contributors
# SPDX-License-Identifier: GPL-3.0-only
set -euo pipefail

binary=${1:?usage: smoke-linux-wayland.sh PATH_TO_CLIENT}
binary=$(cd "$(dirname "$binary")" && pwd)/$(basename "$binary")
if [[ ! -x "$binary" ]]; then
    echo "Slint client executable is missing: $binary" >&2
    exit 1
fi
if ! command -v weston >/dev/null 2>&1; then
    echo "Wayland smoke-test compositor is missing: weston" >&2
    exit 127
fi

runtime_dir=$(mktemp -d "${RUNNER_TEMP:-${TMPDIR:-/tmp}}/kwing-wayland.XXXXXX")
chmod 700 "$runtime_dir"
socket_name="kwing-wayland-$$"
weston_log="$runtime_dir/weston.log"
app_log="$runtime_dir/client.log"
weston_pid=
app_pid=
cleanup() {
    if [[ -n "$app_pid" ]] && kill -0 "$app_pid" 2>/dev/null; then
        kill -TERM "$app_pid" 2>/dev/null || true
        wait "$app_pid" 2>/dev/null || true
    fi
    if [[ -n "$weston_pid" ]] && kill -0 "$weston_pid" 2>/dev/null; then
        kill -TERM "$weston_pid" 2>/dev/null || true
        wait "$weston_pid" 2>/dev/null || true
    fi
    rm -rf -- "$runtime_dir"
}
trap cleanup EXIT

XDG_RUNTIME_DIR="$runtime_dir" weston --backend=headless --use-pixman --no-config --idle-time=0 \
    --width=1280 --height=800 --socket="$socket_name" --log="$weston_log" \
    >"$runtime_dir/weston.stderr" 2>&1 &
weston_pid=$!
for _ in $(seq 1 40); do
    if [[ -S "$runtime_dir/$socket_name" ]]; then
        break
    fi
    if ! kill -0 "$weston_pid" 2>/dev/null; then
        cat "$weston_log" "$runtime_dir/weston.stderr" 2>/dev/null || true
        echo "Weston exited before creating its Wayland socket" >&2
        exit 1
    fi
    sleep 0.25
done
if [[ ! -S "$runtime_dir/$socket_name" ]]; then
    cat "$weston_log" "$runtime_dir/weston.stderr" 2>/dev/null || true
    echo "Weston did not create its Wayland socket within 10 seconds" >&2
    exit 1
fi

XDG_RUNTIME_DIR="$runtime_dir" WAYLAND_DISPLAY="$socket_name" \
    WINIT_UNIX_BACKEND=wayland WAYLAND_DEBUG=1 "$binary" >"$app_log" 2>&1 &
app_pid=$!
for _ in $(seq 1 40); do
    if grep -Eq 'wl_compositor[#@][^ ]*\.create_surface|wl_surface[#@][^ ]*\.commit' "$app_log" 2>/dev/null \
        && kill -0 "$app_pid" 2>/dev/null; then
        echo "Slint created and committed a Wayland surface under Weston."
        exit 0
    fi
    if ! kill -0 "$app_pid" 2>/dev/null; then
        wait "$app_pid" || true
        cat "$app_log" "$weston_log" 2>/dev/null || true
        echo "Slint client exited before creating a Wayland surface" >&2
        exit 1
    fi
    sleep 0.25
done
cat "$app_log" "$weston_log" 2>/dev/null || true
echo "Slint client did not commit a Wayland surface within 10 seconds" >&2
exit 1
