#!/usr/bin/env bash
# SPDX-FileCopyrightText: 2026 SnapeTech contributors
# SPDX-License-Identifier: GPL-3.0-only
set -euo pipefail

binary=${1:?usage: smoke-linux-openbox.sh PATH_TO_CLIENT}
binary=$(cd "$(dirname "$binary")" && pwd)/$(basename "$binary")
if [[ ! -x "$binary" ]]; then
    echo "Slint client executable is missing: $binary" >&2
    exit 1
fi
for tool in openbox xdotool xprop xvfb-run; do
    if ! command -v "$tool" >/dev/null 2>&1; then
        echo "Openbox smoke-test tool is missing: $tool" >&2
        exit 127
    fi
done

runtime_dir=$(mktemp -d "${RUNNER_TEMP:-${TMPDIR:-/tmp}}/kwing-openbox.XXXXXX")
wm_pid=
app_pid=
cleanup() {
    if [[ -n "$app_pid" ]] && kill -0 "$app_pid" 2>/dev/null; then
        kill -TERM "$app_pid" 2>/dev/null || true
        wait "$app_pid" 2>/dev/null || true
    fi
    if [[ -n "$wm_pid" ]] && kill -0 "$wm_pid" 2>/dev/null; then
        kill -TERM "$wm_pid" 2>/dev/null || true
        wait "$wm_pid" 2>/dev/null || true
    fi
    rm -rf -- "$runtime_dir"
}
trap cleanup EXIT

xvfb-run --auto-servernum --server-args='-screen 0 1280x800x24' bash -c '
    set -euo pipefail
    unset WAYLAND_DISPLAY WAYLAND_SOCKET
    binary=$1
    runtime_dir=$2
    openbox --sm-disable >"$runtime_dir/openbox.log" 2>&1 &
    wm_pid=$!
    app_pid=
    cleanup() {
        if [[ -n "$app_pid" ]] && kill -0 "$app_pid" 2>/dev/null; then
            kill -TERM "$app_pid" 2>/dev/null || true
            wait "$app_pid" 2>/dev/null || true
        fi
        if [[ -n "$wm_pid" ]] && kill -0 "$wm_pid" 2>/dev/null; then
            kill -TERM "$wm_pid" 2>/dev/null || true
            wait "$wm_pid" 2>/dev/null || true
        fi
    }
    trap cleanup EXIT

    ready=false
    for _ in $(seq 1 40); do
        if ! kill -0 "$wm_pid" 2>/dev/null; then
            cat "$runtime_dir/openbox.log" >&2 || true
            echo "Openbox exited before advertising its X11 window manager." >&2
            exit 1
        fi
        if xprop -root _NET_SUPPORTING_WM_CHECK 2>/dev/null | grep -q "window id"; then
            ready=true
            break
        fi
        sleep 0.25
    done
    if [[ "$ready" != true ]]; then
        cat "$runtime_dir/openbox.log" >&2 || true
        echo "Openbox did not advertise itself as the X11 window manager." >&2
        exit 1
    fi

    "$binary" >"$runtime_dir/client.log" 2>&1 &
    app_pid=$!
    for _ in $(seq 1 40); do
        window=$(xdotool search --onlyvisible --name "^kwiNG$" 2>/dev/null | head -n 1 || true)
        if [[ -n "$window" ]]; then
            geometry=$(xdotool getwindowgeometry --shell "$window")
            width=$(sed -n "s/^WIDTH=//p" <<<"$geometry")
            height=$(sed -n "s/^HEIGHT=//p" <<<"$geometry")
            if [[ "$width" =~ ^[1-9][0-9]*$ && "$height" =~ ^[1-9][0-9]*$ ]]; then
                printf "Slint X11 window appeared under Openbox at %sx%s.\n" "$width" "$height"
                exit 0
            fi
        fi
        if ! kill -0 "$app_pid" 2>/dev/null; then
            wait "$app_pid" || true
            cat "$runtime_dir/client.log" "$runtime_dir/openbox.log" >&2 || true
            echo "Slint client exited before creating a visible Openbox window." >&2
            exit 1
        fi
        sleep 0.25
    done
    cat "$runtime_dir/client.log" "$runtime_dir/openbox.log" >&2 || true
    echo "Slint client did not create a visible Openbox window within 10 seconds." >&2
    exit 1
' bash "$binary" "$runtime_dir"
