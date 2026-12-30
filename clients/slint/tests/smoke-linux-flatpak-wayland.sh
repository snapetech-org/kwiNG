#!/usr/bin/env bash
# SPDX-FileCopyrightText: 2026 SnapeTech contributors
# SPDX-License-Identifier: GPL-3.0-only
set -euo pipefail

app_id=${1:?usage: smoke-linux-flatpak-wayland.sh APP_ID}
for tool in dbus-run-session flatpak weston; do
    if ! command -v "$tool" >/dev/null 2>&1; then
        echo "Flatpak Wayland smoke-test tool is missing: $tool" >&2
        exit 127
    fi
done

runtime_dir=$(mktemp -d "${RUNNER_TEMP:-${TMPDIR:-/tmp}}/kwing-flatpak-wayland.XXXXXX")
chmod 700 "$runtime_dir"
cleanup_runtime() {
    rm -rf -- "$runtime_dir"
}
trap cleanup_runtime EXIT

XDG_RUNTIME_DIR="$runtime_dir" dbus-run-session -- bash -c '
    set -euo pipefail
    app_id=$1
    runtime_dir=$2
    socket_name=wayland-0
    weston_log="$runtime_dir/weston.log"
    app_log="$runtime_dir/client.log"
    weston_pid=
    app_pid=
    cleanup() {
        flatpak kill --user "$app_id" >/dev/null 2>&1 || true
        if [[ -n "$app_pid" ]] && kill -0 "$app_pid" 2>/dev/null; then
            kill -TERM "$app_pid" 2>/dev/null || true
            wait "$app_pid" 2>/dev/null || true
        fi
        if [[ -n "$weston_pid" ]] && kill -0 "$weston_pid" 2>/dev/null; then
            kill -TERM "$weston_pid" 2>/dev/null || true
            wait "$weston_pid" 2>/dev/null || true
        fi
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

    XDG_RUNTIME_DIR="$runtime_dir" WAYLAND_DISPLAY="$socket_name" WINIT_UNIX_BACKEND=wayland \
        flatpak run --user --no-session-bus --no-a11y-bus --no-documents-portal \
        --socket=wayland --env=WINIT_UNIX_BACKEND=wayland \
        --env=WAYLAND_DEBUG=1 "$app_id" >"$app_log" 2>&1 &
    app_pid=$!
    for _ in $(seq 1 40); do
        if grep -Eq "wl_compositor[#@][^ ]*\\.create_surface|wl_surface[#@][^ ]*\\.commit" "$app_log" 2>/dev/null \
            && kill -0 "$app_pid" 2>/dev/null; then
            echo "Flatpak Slint client created and committed a Wayland surface under Weston."
            exit 0
        fi
        if ! kill -0 "$app_pid" 2>/dev/null; then
            wait "$app_pid" || true
            cat "$app_log" "$weston_log" 2>/dev/null || true
            echo "Flatpak Slint client exited before creating a Wayland surface" >&2
            exit 1
        fi
        sleep 0.25
    done
    cat "$app_log" "$weston_log" 2>/dev/null || true
    echo "Flatpak Slint client did not commit a Wayland surface within 10 seconds" >&2
    exit 1
' bash "$app_id" "$runtime_dir"
