#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-only
set -euo pipefail
# Only run this in disposable qualification environment. All server sockets
# are in a private runtime directory and no existing user sessions are touched.
[[ -f /.dockerenv ]] || { echo "Run in a disposable CI container"; exit 2; }
binary="$(realpath "${1:-build}/bin/sessionmodeltest")"
base="$(mktemp -d /tmp/kwi-provider-XXXXXX)"
export HOME="$base/home" XDG_RUNTIME_DIR="$base/run" XDG_CACHE_HOME="$base/cache" XDG_CONFIG_HOME="$base/config" XDG_DATA_HOME="$base/data"
export TMUX_TMPDIR="$base/tmux" SCREENDIR="$base/screen" ZELLIJ_SOCKET_DIR="$base/zellij" TERM=xterm-256color
unset TMUX STY ZELLIJ ZELLIJ_SESSION_NAME
# A fresh isolated HOME triggers Zellij's first-run overlays. They consume
# keyboard input, so ensure this is a shell fixture rather than a tutorial
# dismissal test. This file is disposable and never touches user settings.
export ZELLIJ_CONFIG_FILE="$base/zellij.kdl"
cat > "$ZELLIJ_CONFIG_FILE" <<'KDL'
show_startup_tips false
show_release_notes false
show_setup_screen false
KDL
mkdir -m 700 "$HOME" "$XDG_RUNTIME_DIR" "$XDG_CACHE_HOME" "$XDG_CONFIG_HOME" "$XDG_DATA_HOME" "$TMUX_TMPDIR" "$SCREENDIR" "$ZELLIJ_SOCKET_DIR"
cleanup() {
    tmux kill-server >/dev/null 2>&1 || true
    screen -S kwi-fixture-screen -X quit >/dev/null 2>&1 || true
    zellij kill-session kwi-fixture-zellij >/dev/null 2>&1 || true
    rm -rf "$base"
}
trap cleanup EXIT
git init -q "$base/project"
git -C "$base/project" -c user.name=Fixture -c user.email=fixture@example.invalid commit --allow-empty -qm initial
git -C "$base/project" worktree add -q -b fixture-branch "$base/project with spaces"
tmux new-session -d -s kwi-fixture-tmux "/bin/sh -i"
screen -dmS kwi-fixture-screen /bin/sh -i
timeout 20s zellij --config "$ZELLIJ_CONFIG_FILE" attach --create-background kwi-fixture-zellij -- /bin/sh -i
tmux -V; screen --version; zellij --version; git --version
# Synthetic fixture output helps diagnose upstream protocol changes.
tmux list-panes -a -F "#{session_id}|#{window_id}|#{pane_id}|#{pane_active}|#{pane_current_command}"
screen -ls || true
zellij list-sessions --short --no-formatting
dbus-run-session -- env QT_QPA_PLATFORM=offscreen QT_QUICK_BACKEND=software KWI_PROVIDER_FIXTURE="$base/project" "$binary" liveProjectProviders

# Dedicated existing tmux session: two real panes, an ANSI colored marker and
# separate stable IDs. The control-mode test must not resize or kill it.
tmux new-session -d -s kwi-control-fixture -x 240 -y 30 '/bin/sh -i'
control_session="$(tmux display-message -p -t kwi-control-fixture '#{session_id}')"
control_left="$(tmux display-message -p -t kwi-control-fixture '#{pane_id}')"
control_right="$(tmux split-window -h -d -P -F '#{pane_id}' -t "$control_left" '/bin/sh -i')"
tmux send-keys -t "$control_left" -l "printf '\\033[31mKWI_CONTROL_LEFT\\033[0m\\n'"
tmux send-keys -t "$control_left" Enter
tmux send-keys -t "$control_right" -l "printf 'KWI_CONTROL_RIGHT\\n'"
tmux send-keys -t "$control_right" Enter
# Log only fixture-generated geometry and synthetic captures; this never
# inspects an existing user's server or history.
tmux list-panes -s -t "$control_session" -F '#{session_id}|#{window_id}|#{pane_id}|#{pane_left}|#{pane_top}|#{pane_width}|#{pane_height}|#{window_width}|#{window_height}|#{pane_active}|#{window_active}|#{cursor_x}|#{cursor_y}|#{cursor_flag}|#{window_zoomed_flag}|#{pane_in_mode}'
tmux capture-pane -p -e -t "$control_left" | od -An -tx1
cat > "$base/project/kwi-mouse-fixture.py" <<'PYFIXTURE'
import os, select, sys, termios, time, tty
fd = 0
previous = termios.tcgetattr(fd)
data = b""
mode = sys.argv[1] if len(sys.argv) > 1 else "sgr"
classic = mode == "classic"
utf8 = mode == "utf8"
label = b"KWI_CLASSIC" if classic else b"KWI_UTF8" if utf8 else b"KWI_HORIZONTAL" if mode == "horizontal" else b"KWI_MOUSE"
try:
    tty.setraw(fd)
    os.write(1, b"\x1b[?1000h" + (b"\x1b[?1006l\x1b[?1005l" if classic else b"\x1b[?1006l\x1b[?1005h" if utf8 else b"\x1b[?1006h") + b"\r\n" + label + b"_READY\r\n")
    deadline = time.monotonic() + 12
    while time.monotonic() < deadline and len(data) < 128:
        readable, _, _ = select.select([fd], [], [], 0.25)
        if readable:
            data += os.read(fd, 128 - len(data))
            if (classic and len(data) >= 6) or (utf8 and len(data) >= 7) or (not classic and not utf8 and data.endswith(b"M")):
                break
    os.write(1, b"\x1b[?1000l\x1b[?1006l\x1b[?1005l\r\n" + label + b"_HEX_" + data.hex().encode() + b"\r\n")
finally:
    termios.tcsetattr(fd, termios.TCSANOW, previous)
PYFIXTURE
cat > "$base/project/kwi-key-fixture.py" <<'PYFIXTURE'
import os, select, sys, termios, time, tty
fd = 0
previous = termios.tcgetattr(fd)
data = b""
mode = sys.argv[1] if len(sys.argv) > 1 else "classic"
label = b"KWI_KEYS" if mode == "classic" else b"KWI_EXT_XTERM" if mode == "xterm" else b"KWI_EXT_CSIU"
try:
    tty.setraw(fd)
    if mode != "classic":
        os.write(1, b"\x1b[>4;2m")
    os.write(1, b"\r\n" + label + b"_READY\r\n")
    deadline = time.monotonic() + 10
    while time.monotonic() < deadline and len(data) < 64:
        readable, _, _ = select.select([fd], [], [], 0.25)
        if readable:
            data += os.read(fd, 64)
            if (mode == "classic" and len(data) >= 5) or (mode == "xterm" and data.count(b"~") >= 2) or (mode == "csi-u" and data.count(b"u") >= 2):
                break
    if mode != "classic":
        os.write(1, b"\x1b[>4m")
    os.write(1, b"\r\n" + label + b"_HEX_" + data.hex().encode() + b"\r\n")
finally:
    termios.tcsetattr(fd, termios.TCSANOW, previous)
PYFIXTURE
cat > "$base/project/kwi-graphics-fixture.py" <<'PYFIXTURE'
import os, select, termios, tty
def wrap(payload):
    return b"\x1bPtmux;" + payload.replace(b"\x1b", b"\x1b\x1b") + b"\x1b\\"
def wait_for(expected):
    if not select.select([0], [], [], 15)[0] or os.read(0, 1) != expected:
        raise RuntimeError("graphics fixture input mismatch")
previous = termios.tcgetattr(0)
try:
    tty.setraw(0)
    os.write(1, b"\r\nKWI_GRAPHICS_READY\r\n")
    wait_for(b"g")
    # The real provider receives inline media, not files or clipboard.
    os.write(1, b"\x1b[2J\x1b[H" + wrap(b"\x1b_Ga=T,i=76,s=1,v=1,f=32,c=2,r=1,C=1;AP8A/w==\x1b\\") + b"\x1b[2;1HKWI_GRAPHICS_DRAWN")
    wait_for(b"q")
    os.write(1, wrap(b"\x1b_Ga=d,d=I,i=76\x1b\\") + b"\r\nKWI_GRAPHICS_DONE\r\n")
    wait_for(b"l")
    os.write(1, b"\x1b[2J\x1b[H" + wrap(b"\x1bP7;1q#1;2;100;0;0~\x1b\\") +
             b"\x1b[2;4H" + wrap(b"\x1b]1337;File=inline=1;width=2;height=1:iVBORw0KGgoAAAANSUhEUgAAAAEAAAABCAYAAAAfFcSJAAAADUlEQVR4nGNgYPj/HwADAgH/5ncLrgAAAABJRU5ErkJggg==\x07") +
             b"\x1b[4;1HKWI_LEGACY_DRAWN")
    wait_for(b"x")
    os.write(1, wrap(b"\x1b_Ga=d,d=A\x1b\\") + b"\r\nKWI_LEGACY_DONE\r\n")
finally:
    termios.tcsetattr(0, termios.TCSANOW, previous)
PYFIXTURE
cat > "$base/project/kwi-paste-fixture.py" <<'PYFIXTURE'
import os, select, termios, time, tty
fd = 0
previous = termios.tcgetattr(fd)
data = b""
try:
    tty.setraw(fd)
    os.write(1, b"\x1b[?2004h\r\nKWI_PASTE_READY\r\n")
    deadline = time.monotonic() + 10
    while time.monotonic() < deadline and len(data) < 256:
        readable, _, _ = select.select([fd], [], [], 0.25)
        if readable:
            data += os.read(fd, 256)
            if data.endswith(b"\x1b[201~"):
                break
    os.write(1, b"\x1b[?2004l\r\nKWI_PASTE_HEX_" + data.hex().encode() + b"\r\n")
    # Stay in this foreground program so the interactive shell cannot
    # immediately request bracketed paste again during the disable test.
    after = b""
    deadline = time.monotonic() + 12
    while time.monotonic() < deadline and len(after) < 256:
        readable, _, _ = select.select([fd], [], [], 0.25)
        if readable:
            after += os.read(fd, 256 - len(after))
            if after.endswith(b"q"):
                break
    os.write(1, b"\r\nKWI_PASTE_AFTER_" + after.hex().encode() + b"\r\n")
finally:
    termios.tcsetattr(fd, termios.TCSANOW, previous)
PYFIXTURE
dbus-run-session -- env QT_QPA_PLATFORM=offscreen QT_QUICK_BACKEND=software \
    KWI_TMUX_PASTE_SCRIPT="$base/project/kwi-paste-fixture.py" \
    KWI_TMUX_GRAPHICS_SCRIPT="$base/project/kwi-graphics-fixture.py" \
    KWI_TMUX_KEY_SCRIPT="$base/project/kwi-key-fixture.py" \
    KWI_TMUX_MOUSE_SCRIPT="$base/project/kwi-mouse-fixture.py" \
    KWI_TMUX_CONTROL_SESSION="$control_session" KWI_TMUX_CONTROL_LEFT="$control_left" \
    KWI_TMUX_CONTROL_RIGHT="$control_right" "$binary" liveTmuxControl
