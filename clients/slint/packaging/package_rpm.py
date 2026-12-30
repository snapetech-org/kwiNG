# SPDX-FileCopyrightText: 2026 SnapeTech contributors
# SPDX-License-Identifier: GPL-3.0-only
"""Build an RPM package for the Slint desktop client."""

from __future__ import annotations

import argparse
import re
import shutil
import subprocess
import tempfile
from pathlib import Path

from package_desktop import APP_ID, REPO_ROOT, read_version


def package_rpm(binary: Path, architecture: str, output_dir: Path, version: str | None = None) -> Path:
    binary = binary.resolve()
    if not binary.is_file():
        raise FileNotFoundError(f"desktop executable does not exist: {binary}")

    architecture = normalize_architecture(architecture)
    version = version or read_version()
    if re.fullmatch(r"[0-9]+(?:\.[0-9]+){2}", version) is None:
        raise ValueError(f"unsupported RPM package version: {version}")
    output_dir.mkdir(parents=True, exist_ok=True)

    with tempfile.TemporaryDirectory(prefix="kwing-slint-rpm-", dir=output_dir) as temporary:
        root = Path(temporary)
        topdir = root / "rpmbuild"
        source_dir = topdir / "SOURCES"
        rpmdb = topdir / "rpmdb"
        for directory in (
            topdir / "BUILD",
            topdir / "BUILDROOT",
            topdir / "RPMS",
            source_dir,
            topdir / "SPECS",
            topdir / "SRPMS",
            rpmdb,
        ):
            directory.mkdir(parents=True)
        subprocess.run(["rpm", "--dbpath", str(rpmdb), "--initdb"], check=True)

        shutil.copy2(binary, source_dir / "kwing-slint")
        shutil.copy2(
            REPO_ROOT / "clients/slint/packaging/kwing-slint.desktop",
            source_dir / "kwing-slint.desktop",
        )
        shutil.copy2(
            REPO_ROOT / f"data/icons/48-apps-{APP_ID}.png",
            source_dir / "kwing-slint.png",
        )
        shutil.copy2(REPO_ROOT / "LICENSES/GPL-3.0-only.txt", source_dir / "GPL-3.0-only.txt")
        shutil.copy2(REPO_ROOT / "clients/slint/packaging/README.md", source_dir / "README")

        spec = REPO_ROOT / "clients/slint/packaging/kwing-slint.spec"
        subprocess.run(
            [
                "rpmbuild",
                "-bb",
                "--target",
                f"{architecture}-redhat-linux",
                "--define",
                f"_topdir {topdir}",
                "--define",
                f"_dbpath {rpmdb}",
                "--define",
                f"_kwing_version {version}",
                str(spec),
            ],
            check=True,
        )
        packages = list((topdir / "RPMS" / architecture).glob("kwing-slint-*.rpm"))
        if len(packages) != 1:
            raise RuntimeError(f"expected one RPM package, found {len(packages)}")
        destination = output_dir / packages[0].name
        shutil.copy2(packages[0], destination)

    return destination


def normalize_architecture(value: str) -> str:
    normalized = value.strip().lower()
    aliases = {"x64": "x86_64", "amd64": "x86_64", "arm64": "aarch64", "aarch64": "aarch64"}
    normalized = aliases.get(normalized, normalized)
    if normalized not in {"x86_64", "aarch64"}:
        raise ValueError(f"unsupported RPM package architecture: {value}")
    return normalized


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--binary", required=True, type=Path)
    parser.add_argument("--architecture", required=True)
    parser.add_argument("--output", required=True, type=Path)
    parser.add_argument("--version")
    arguments = parser.parse_args()
    package = package_rpm(arguments.binary, arguments.architecture, arguments.output, arguments.version)
    print(f"Created RPM package: {package}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
