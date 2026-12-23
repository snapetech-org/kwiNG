#!/usr/bin/env python3
# SPDX-FileCopyrightText: 2026 SnapeTech contributors
# SPDX-License-Identifier: CC0-1.0
"""Print the user-facing changelog section for a release tag."""

import argparse
from pathlib import Path
import re

parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument("tag")
parser.add_argument("--changelog", type=Path, default=Path("CHANGELOG.md"))
args = parser.parse_args()
if not re.fullmatch(r"v\d+\.\d+\.\d+", args.tag):
    parser.error("expected a vMAJOR.MINOR.PATCH release tag")

version = re.escape(args.tag[1:])
content = args.changelog.read_text(encoding="utf-8")
heading = re.compile(rf"^## \[{version}\](?:\([^)]+\))? - \d{{4}}-\d{{2}}-\d{{2}}\s*$", re.M)
matches = list(heading.finditer(content))
if len(matches) != 1:
    parser.error(f"add one dated [{args.tag[1:]}] section to {args.changelog}")
body = re.split(r"^## ", content[matches[0].end():], maxsplit=1, flags=re.M)[0].strip()
if not re.search(r"^\s*[-*]\s+\S", body, re.M):
    parser.error("the release section needs at least one change")
print(body)
