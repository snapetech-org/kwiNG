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
    "fish": (["--no-config", "-i", "-C", "function fish_prompt; builtin printf 'KWI_FIXTURE_READY> '; end"], "fish.fish"),
}
PROMPT = b"\x1b]133;A\x07"
START = b"\x1b]133;C\x07"
RESULT = re.compile(rb"\x1b\]133;D;([0-9]+)\x07")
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
                if name == "fish":
                    for index, (query, response) in enumerate(QUERIES):
                        count = out.count(query)
                        for _ in range(count - answered[index]):
                            os.write(fd, response)
                        answered[index] = count
                if marker in out:
                    return bytes(out)
            raise AssertionError(f"{name}: no marked prompt: {bytes(out)!r}")

        def run(command, expected):
            os.write(fd, command.encode() + b"\n")
            result = read_prompt()
            assert result.count(START) == 1, (name, command, result)
            assert RESULT.findall(result) == [str(expected).encode()], (name, command, result)

        try:
            if name == "fish":
                read_prompt(b"KWI_FIXTURE_READY> ")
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
