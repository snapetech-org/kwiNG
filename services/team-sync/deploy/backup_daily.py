# SPDX-License-Identifier: GPL-3.0-only
"""Run as the dedicated service user; retain 14 daily verified snapshots."""
from datetime import datetime, timezone
from pathlib import Path
import os
import sys
sys.path.insert(0, str(Path(__file__).resolve().parent))
from server import backup

state = Path("/var/lib/kwing-relay")
directory = state / "backups"
directory.mkdir(mode=0o700, exist_ok=True)
name = datetime.now(timezone.utc).strftime("relay-%Y%m%dT%H%M%SZ.db")
backup(str(state / "relay.db"), str(directory / name))
fd = os.open(directory, os.O_RDONLY | os.O_DIRECTORY)
try:
    os.fsync(fd)
finally:
    os.close(fd)
for old in sorted(directory.glob("relay-????????T??????Z.db"), reverse=True)[14:]:
    old.unlink()
