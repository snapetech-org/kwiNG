# SPDX-License-Identifier: MIT
"""Real isolated interactive shell PTY fixture; no user startup or history files."""
import argparse
import errno
import fcntl
import os
from pathlib import Path
import pty
import re
import select
import shlex
import shutil
import signal
import struct
import termios
import tempfile
import time

ROOT = Path(__file__).resolve().parent
SHELLS = {
    "bash": (["--noprofile", "--norc", "-i"], "bash.sh"),
    "zsh": (["-f", "-i"], "zsh.zsh"),
    "fish": (["--no-config", "-i", "-C", "function fish_prompt; builtin printf 'KWI_FIXTURE_READY> '; end"], "fish.fish"),
    "powershell": (["-NoLogo", "-NoProfile", "-NoExit"], "powershell.ps1"),
    "tcsh": (["-f", "-i"], "tcsh.tcsh"),
    "xonsh": (["--no-rc", "-i", "-DPROMPT=KWI_FIXTURE_READY> ", "-DXONSH_SUPPRESS_WELCOME=True"], "xonsh.xsh"),
    "nushell": (["--no-config-file", "-i"], "nushell.nu"),
    "elvish": (["-norc"], "elvish.elv"),
}
OPTIONAL_SHELLS = {"powershell", "tcsh", "xonsh", "nushell", "elvish"}
OSC_END = rb"(?:\x07|\x1b\\)"
PROMPT = re.compile(rb"\x1b\]133;A(?:;[^\x07\x1b]*)?" + OSC_END)
PROMPT_END = re.compile(rb"\x1b\]133;B(?:;[^\x07\x1b]*)?" + OSC_END)
START = re.compile(rb"\x1b\]133;C(?:;[^\x07\x1b]*)?" + OSC_END)
RESULT = re.compile(rb"\x1b\]133;D;([0-9]+)(?:;[^\x07\x1b]*)?" + OSC_END)
COMMAND = re.compile(rb"\x1b\]633;E;([^\x07\x1b]*)" + OSC_END)
# Fish probes the actual terminal on first startup (including a DA barrier).
# A bare PTY has no emulator to reply. Answer only these standard requests,
# without ever manufacturing shell-integration markers or command results.
QUERIES = (
    (b"\x1b[?u", b"\x1b[?0u"),  # kitty keyboard flags: none
    (b"\x1b[>0q", b"\x1bP>|kwing-fixture\x1b\\"),
    (b"\x1b]11;?\x1b\\", b"\x1b]11;rgb:0000/0000/0000\x1b\\"),
    (b"\x1bP+q696e646e\x1b\\", b"\x1bP0+r696e646e\x1b\\"),
    (b"\x1bP+q71756572792d6f732d6e616d65\x1b\\", b"\x1bP0+r71756572792d6f732d6e616d65\x1b\\"),
    (b"\x1b[0c", b"\x1b[?1;2c"),
    (b"\x1b[c", b"\x1b[?1;2c"),
    (b"\x1b[6n", b"\x1b[1;1R"),
)



def qualify(name):
    executable = {"powershell": "pwsh", "nushell": "nu"}.get(name, name)
    path = shutil.which(executable)
    if not path:
        raise FileNotFoundError(name)
    arguments, source = SHELLS[name]
    with tempfile.TemporaryDirectory(prefix="kwing-shell-fixture-") as home:
        pid, fd = pty.fork()
        if pid == 0:
            env = {"HOME": home, "ZDOTDIR": home, "XDG_CONFIG_HOME": home,
                   "XDG_DATA_HOME": home, "XDG_CACHE_HOME": home,
                   "HISTFILE": os.devnull, "PATH": os.environ["PATH"],
                   "TERM": "xterm-256color", "LC_ALL": "C",
                   "USER": "fixture", "LOGNAME": "fixture"}
            os.execve(path, [path, *arguments], env)
        fcntl.ioctl(fd, termios.TIOCSWINSZ, struct.pack("HHHH", 24, 80, 0, 0))

        def read_prompt(marker=PROMPT):
            out = bytearray()
            deadline = time.monotonic() + 15
            answered = [0] * len(QUERIES)
            while time.monotonic() < deadline and len(out) <= 128 * 1024:
                if not select.select([fd], [], [], 0.2)[0]:
                    continue
                try:
                    chunk = os.read(fd, 8192)
                except OSError as exc:
                    if exc.errno == errno.EIO:
                        break
                    raise
                if not chunk:
                    break
                out.extend(chunk)
                if name in {"fish", "powershell", "xonsh", "nushell", "elvish"}:
                    for index, (query, response) in enumerate(QUERIES):
                        count = out.count(query)
                        for _ in range(count - answered[index]):
                            os.write(fd, response)
                        answered[index] = count
                found = marker.search(out) if isinstance(marker, re.Pattern) else marker in out
                if found:
                    return bytes(out)
            raise AssertionError(f"{name}: no marked prompt: {bytes(out)!r}")

        def settle_fish_prompt(output):
            if not PROMPT_END.search(output):
                output = read_prompt(PROMPT_END)
            # Fish can emit cursor-position redraw bytes just after OSC 133;B.
            # Let the editor finish that redraw before sending the next line.
            deadline = time.monotonic() + 0.5
            while time.monotonic() < deadline:
                ready = select.select([fd], [], [], 0.05)[0]
                if not ready:
                    return
                try:
                    os.read(fd, 8192)
                except OSError as exc:
                    if exc.errno == errno.EIO:
                        return
                    raise

        def wait_for_shell_exit(timeout):
            deadline = time.monotonic() + timeout
            while time.monotonic() < deadline:
                try:
                    waited, _ = os.waitpid(pid, os.WNOHANG)
                except ChildProcessError:
                    return True
                if waited == pid:
                    return True
                time.sleep(0.05)
            return False

        def run(command, expected):
            os.write(fd, command.encode() + (b"\r" if name in {"powershell", "xonsh", "nushell", "elvish", "fish"} else b"\n"))
            result = read_prompt()
            marker_count = 2 if name == "fish" else 1  # Fish and the hook each emit OSC 133 C/D.
            assert len(START.findall(result)) == marker_count, (name, command, result)
            expected_results = [] if expected is None else [str(expected).encode()] * marker_count
            assert RESULT.findall(result) == expected_results, (name, command, result)
            if name in {"powershell", "xonsh", "elvish"}:
                encoded = COMMAND.findall(result)
                assert len(encoded) == 1, (name, command, result)
                decoded = re.sub(rb"\\\\|\\x([0-9a-fA-F]{2})",
                    lambda match: b"\\" if match.group(0) == b"\\\\" else bytes([int(match.group(1), 16)]), encoded[0])
                assert decoded == command.encode(), (name, command, decoded)
            if name == "fish":
                settle_fish_prompt(result)

        try:
            if name == "fish":
                initial_prompt = read_prompt(b"KWI_FIXTURE_READY> ")
                settle_fish_prompt(initial_prompt)
            elif name == "powershell":
                read_prompt(b"> ")
                os.write(fd, b"Import-Module PSReadLine\r")
                read_prompt(b"> ")
            elif name == "tcsh":
                # tcsh uses a different default prompt for root and regular users.
                read_prompt(re.compile(rb"(?:# |> )"))
            elif name == "xonsh":
                read_prompt(b"KWI_FIXTURE_READY> ")
            elif name == "nushell":
                read_prompt()
            elif name == "elvish":
                read_prompt(b"> ")
            setup = "source " + shlex.quote(str(ROOT / source))
            if name == "powershell":
                setup = ". " + shlex.quote(str(ROOT / source))
            elif name == "elvish":
                setup = "eval (slurp < " + shlex.quote(str(ROOT / source)) + ")"
            os.write(fd, setup.encode() + (b"\r" if name in {"powershell", "xonsh", "nushell", "elvish", "fish"} else b"\n"))
            setup_result = read_prompt()
            if name == "fish":
                settle_fish_prompt(setup_result)
            if name not in {"elvish", "fish"}:
                if name == "tcsh":
                    # tcsh's postcmd alias also observes commands inside a sourced
                    # file, so verify idempotence at the returned prompt instead.
                    os.write(fd, setup.encode() + b"\n")
                    result = read_prompt()
                    assert b"already enabled" in result, (name, result)
                    assert RESULT.findall(result) == [b"0"], (name, result)
                    assert len(PROMPT.findall(result)) == 1, (name, result)
                else:
                    run(setup, 0)  # idempotent, no duplicate markers on future commands
            if name == "powershell":
                run("& /usr/bin/false", 1)
                run("$ErrorActionPreference = 'Stop'; Get-Item /kwing-fixture-missing", None)
                run("Write-Output 'KWI_FIXTURE; command'", 0)
            elif name == "xonsh":
                run("false", 1)
                run("true", 0)
                run("echo 'KWI_FIXTURE; command'", 0)
            elif name == "nushell":
                run("^false", 1)
                run("^true", 0)
                run("echo KWI_FIXTURE", 0)
            elif name in {"bash", "zsh", "fish"}:
                run("false", 1)
                run("true", 0)
                run("printf KWI_FIXTURE", 0)
            elif name == "tcsh":
                run("false", 1)
                run("true", 0)
                run("echo KWI_FIXTURE", 0)
            elif name == "elvish":
                run("false", None)
                run("true", 0)
                run("echo KWI_FIXTURE", 0)
            print(f"{name}: real interactive start/result/prompt verified")
        finally:
            os.close(fd)
            try:
                os.kill(pid, signal.SIGHUP)
            except ProcessLookupError:
                pass
            if not wait_for_shell_exit(0.5):
                try:
                    os.kill(pid, signal.SIGTERM)
                except ProcessLookupError:
                    pass
                if not wait_for_shell_exit(0.5):
                    try:
                        os.kill(pid, signal.SIGKILL)
                    except ProcessLookupError:
                        pass
                    try:
                        os.waitpid(pid, 0)
                    except ChildProcessError:
                        pass


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("--shell", action="append", choices=SHELLS)
    args = parser.parse_args()
    for shell in args.shell or SHELLS:
        try:
            qualify(shell)
        except FileNotFoundError:
            if args.shell or shell not in OPTIONAL_SHELLS:
                raise
            print(f"{shell}: not installed; skipped")
