# SPDX-FileCopyrightText: 2026 SnapeTech contributors
# SPDX-License-Identifier: GPL-3.0-only
"""Build a Debian package for the Slint desktop client."""

from __future__ import annotations

import argparse
import re
import shutil
import subprocess
import tempfile
from pathlib import Path

from package_desktop import APP_ID, REPO_ROOT, read_version


def package_deb(binary: Path, architecture: str, output_dir: Path, version: str | None = None) -> Path:
    binary = binary.resolve()
    if not binary.is_file():
        raise FileNotFoundError(f"desktop executable does not exist: {binary}")

    architecture = normalize_architecture(architecture)
    version = version or read_version()
    if re.fullmatch(r"[0-9]+(?:\.[0-9]+){2}", version) is None:
        raise ValueError(f"unsupported Debian package version: {version}")
    output_dir.mkdir(parents=True, exist_ok=True)
    destination = output_dir / f"kwing-slint_{version}_{architecture}.deb"

    with tempfile.TemporaryDirectory(prefix="kwing-slint-deb-", dir=output_dir) as temporary:
        stage = Path(temporary) / "root"
        control_dir = stage / "DEBIAN"
        executable_dir = stage / "usr/bin"
        desktop_dir = stage / "usr/share/applications"
        icon_dir = stage / f"usr/share/icons/hicolor/48x48/apps"
        docs_dir = stage / "usr/share/doc/kwing-slint"
        for directory in (control_dir, executable_dir, desktop_dir, icon_dir, docs_dir):
            directory.mkdir(parents=True, exist_ok=True)

        shutil.copy2(binary, executable_dir / "kwing-slint")
        (executable_dir / "kwing-slint").chmod(0o755)
        shutil.copy2(REPO_ROOT / f"data/icons/48-apps-{APP_ID}.png", icon_dir / f"{APP_ID}.png")
        shutil.copy2(REPO_ROOT / "LICENSES/GPL-3.0-only.txt", docs_dir / "copyright")
        shutil.copy2(REPO_ROOT / "clients/slint/packaging/README.md", docs_dir / "README")
        desktop_entry = desktop_dir / f"{APP_ID}.desktop"
        shutil.copy2(REPO_ROOT / "clients/slint/packaging/kwing-slint.desktop", desktop_entry)
        desktop_entry.write_text(
            desktop_entry.read_text(encoding="utf-8").replace(
                "Exec=kwing-slint\n", "Exec=/usr/bin/kwing-slint\n", 1
            ),
            encoding="utf-8",
        )
        (control_dir / "control").write_text(
            "Package: kwing-slint\n"
            f"Version: {version}\n"
            f"Architecture: {architecture}\n"
            "Section: utils\n"
            "Priority: optional\n"
            "Maintainer: kwiNG contributors <noreply@github.com>\n"
            "Depends: libc6, libfontconfig1\n"
            "Description: Cross-platform terminal client\n"
            " Native terminal sessions, pinned SSH connections, searchable\n"
            " scrollback and portable workspaces in a Slint desktop client.\n",
            encoding="utf-8",
        )

        temporary_package = Path(temporary) / destination.name
        subprocess.run(
            ["dpkg-deb", "--build", "--root-owner-group", str(stage), str(temporary_package)],
            check=True,
        )
        shutil.copy2(temporary_package, destination)

    return destination


def normalize_architecture(value: str) -> str:
    normalized = value.strip().lower()
    aliases = {
        "amd64": "amd64",
        "x64": "amd64",
        "x86_64": "amd64",
        "arm64": "arm64",
        "aarch64": "arm64",
    }
    try:
        return aliases[normalized]
    except KeyError as error:
        raise ValueError(f"unsupported Debian package architecture: {value}") from error


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--binary", required=True, type=Path)
    parser.add_argument("--architecture", required=True)
    parser.add_argument("--output", required=True, type=Path)
    parser.add_argument("--version")
    arguments = parser.parse_args()
    package = package_deb(arguments.binary, arguments.architecture, arguments.output, arguments.version)
    print(f"Created Debian package: {package}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
