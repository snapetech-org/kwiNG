#!/usr/bin/env python3
# SPDX-FileCopyrightText: 2026 SnapeTech contributors
# SPDX-License-Identifier: CC0-1.0
"""Set bundle-local ELF search paths without altering the shell's environment."""

import os
from pathlib import Path
import subprocess
import sys

usr = Path(sys.argv[1]) / "usr"
lib = usr / "lib/x86_64-linux-gnu"
library_dirs = {}
for path in sorted(lib.rglob("*.so*")):
    if path.is_file():
        library_dirs.setdefault(path.name, path.parent)

for path in (usr / "bin/kwing", *lib.rglob("*"), *(usr / "libexec").rglob("*")):
    if path.is_symlink() or not path.is_file():
        continue
    with path.open("rb") as stream:
        if stream.read(4) != b"\x7fELF":
            continue
    needed = subprocess.check_output(["patchelf", "--print-needed", path], text=True).splitlines()
    directories = dict.fromkeys([path.parent, lib])
    for name in needed:
        if name in library_dirs:
            directories[library_dirs[name]] = None
    runpath = ":".join("$ORIGIN/" + os.path.relpath(directory, path.parent) for directory in directories)
    subprocess.run(["patchelf", "--set-rpath", runpath, path], check=True)
