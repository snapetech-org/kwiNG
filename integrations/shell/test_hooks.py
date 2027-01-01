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
    "xonsh": (["--no-rc", "-i"], "xonsh.xsh"),
    "nushell": (["--no-config-file", "-i"], "nushell.nu"),
    "elvish": (["-norc"], "elvish.elv"),
}
OPTIONAL_SHELLS = {"powershell", "tcsh", "xonsh", "nushell", "elvish"}
PROMPT = b"\x1b]133;A\x07"
START = b"\x1b]133;C\x07"
RESULT = re.compile(rb"\x1b\]133;D;([0-9]+)\x07")
COMMAND = re.compile(rb"\x1b\]633;E;([^\x07]*)\x07")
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
                if marker in out:
                    return bytes(out)
            raise AssertionError(f"{name}: no marked prompt: {bytes(out)!r}")

        def run(command, expected):
            os.write(fd, command.encode() + (b"\r" if name in {"powershell", "xonsh", "nushell", "elvish"} else b"\n"))
            result = read_prompt()
            assert result.count(START) == 1, (name, command, result)
            expected_results = [] if expected is None else [str(expected).encode()]
            assert RESULT.findall(result) == expected_results, (name, command, result)
            if name in {"powershell", "xonsh", "elvish"}:
                encoded = COMMAND.findall(result)
                assert len(encoded) == 1, (name, command, result)
                decoded = re.sub(rb"\\\\|\\x([0-9a-fA-F]{2})",
                    lambda match: b"\\" if match.group(0) == b"\\\\" else bytes([int(match.group(1), 16)]), encoded[0])
                assert decoded == command.encode(), (name, command, decoded)

        try:
            if name == "fish":
                read_prompt(b"KWI_FIXTURE_READY> ")
            elif name == "powershell":
                read_prompt(b"> ")
                os.write(fd, b"Import-Module PSReadLine\r")
                read_prompt(b"> ")
            elif name == "tcsh":
                read_prompt(b"% ")
            elif name == "elvish":
                read_prompt(b"> ")
            setup = "source " + shlex.quote(str(ROOT / source))
            if name == "powershell":
                setup = ". " + shlex.quote(str(ROOT / source))
            os.write(fd, setup.encode() + (b"\r" if name in {"powershell", "xonsh", "nushell", "elvish"} else b"\n"))
            read_prompt()
            if name != "elvish":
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
            os.waitpid(pid, 0)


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
