#!/usr/bin/env bash
# SPDX-FileCopyrightText: 2026 SnapeTech contributors
# SPDX-License-Identifier: GPL-3.0-only
set -euo pipefail

binary=${1:?usage: smoke-linux-x11.sh PATH_TO_CLIENT}
binary=$(cd "$(dirname "$binary")" && pwd)/$(basename "$binary")
if [[ ! -x "$binary" ]]; then
    echo "Slint client executable is missing: $binary" >&2
    exit 1
fi
for tool in xdotool xvfb-run; do
    if ! command -v "$tool" >/dev/null 2>&1; then
        echo "X11 smoke-test tool is missing: $tool" >&2
        exit 127
    fi
done

xvfb-run --auto-servernum --server-args='-screen 0 1280x800x24' bash -c '
    set -euo pipefail
    unset WAYLAND_DISPLAY WAYLAND_SOCKET
    binary=$1
    app_pid=
    cleanup() {
        if [[ -n "$app_pid" ]] && kill -0 "$app_pid" 2>/dev/null; then
            kill -TERM "$app_pid" 2>/dev/null || true
            wait "$app_pid" 2>/dev/null || true
        fi
    }
    trap cleanup EXIT

    "$binary" &
    app_pid=$!
    for _ in $(seq 1 40); do
        window=$(xdotool search --onlyvisible --name "^kwiNG$" 2>/dev/null | head -n 1 || true)
        if [[ -n "$window" ]]; then
            geometry=$(xdotool getwindowgeometry --shell "$window")
            width=$(sed -n "s/^WIDTH=//p" <<<"$geometry")
            height=$(sed -n "s/^HEIGHT=//p" <<<"$geometry")
            if [[ "$width" =~ ^[1-9][0-9]*$ && "$height" =~ ^[1-9][0-9]*$ ]]; then
                printf "Slint X11 window appeared at %sx%s.\n" "$width" "$height"
                exit 0
            fi
        fi
        if ! kill -0 "$app_pid" 2>/dev/null; then
            wait "$app_pid"
            echo "Slint client exited before creating a visible X11 window" >&2
            exit 1
        fi
        sleep 0.25
    done
    echo "Slint client did not create a visible X11 window within 10 seconds" >&2
    exit 1
' bash "$binary"
