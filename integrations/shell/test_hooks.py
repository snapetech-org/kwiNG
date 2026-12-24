# SPDX-License-Identifier: MIT
"""Real isolated interactive shell PTY fixture; no user startup or history files."""
import argparse
import errno
import os
from pathlib import Path
import pty
import re
import select
import shlex
import shutil
import signal
import tempfile
import time

ROOT = Path(__file__).resolve().parent
SHELLS = {
    "bash": (["--noprofile", "--norc", "-i"], "bash.sh"),
    "zsh": (["-f", "-i"], "zsh.zsh"),
    "fish": (["--no-config", "-i"], "fish.fish"),
}
PROMPT = b"\x1b]133;A\x07"
START = b"\x1b]133;C\x07"
RESULT = re.compile(rb"\x1b\]133;D;([0-9]+)\x07")


def qualify(name):
    path = shutil.which(name)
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

        def read_prompt():
            out = bytearray()
            deadline = time.monotonic() + 8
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
                if PROMPT in out:
                    return bytes(out)
            raise AssertionError(f"{name}: no marked prompt: {bytes(out)!r}")

        def run(command, expected):
            os.write(fd, command.encode() + b"\n")
            result = read_prompt()
            assert result.count(START) == 1, (name, command, result)
            assert RESULT.findall(result) == [str(expected).encode()], (name, command, result)

        try:
            setup = "source " + shlex.quote(str(ROOT / source))
            os.write(fd, setup.encode() + b"\n")
            read_prompt()
            run(setup, 0)  # idempotent, no duplicate markers on future commands
            run("false", 1)
            run("true", 0)
            run("printf KWI_FIXTURE", 0)
            print(f"{name}: real interactive start/result/prompt and idempotence verified")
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
        qualify(shell)
