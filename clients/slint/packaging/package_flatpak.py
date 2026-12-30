# SPDX-FileCopyrightText: 2026 SnapeTech contributors
# SPDX-License-Identifier: GPL-3.0-only
"""Build an installable Flatpak bundle for the Slint desktop client."""

from __future__ import annotations

import argparse
import platform
import shutil
import subprocess
import tempfile
from pathlib import Path

from package_desktop import read_version


REPO_ROOT = Path(__file__).resolve().parents[3]
FLATPAK_DIR = REPO_ROOT / "clients/slint/packaging/flatpak"
APP_ID = "org.snapetech.kwing"


def package_flatpak(binary: Path, output_dir: Path) -> Path:
    binary = binary.resolve()
    if not binary.is_file():
        raise FileNotFoundError(f"desktop executable does not exist: {binary}")
    if shutil.which("flatpak") is None or shutil.which("flatpak-builder") is None:
        raise RuntimeError("flatpak and flatpak-builder are required to create the Flatpak bundle")

    version = read_version()
    architecture = normalize_architecture(platform.machine())
    output_dir.mkdir(parents=True, exist_ok=True)
    destination = output_dir / f"kwing-slint-{version}-linux-{architecture}.flatpak"

    with tempfile.TemporaryDirectory(prefix="kwing-slint-flatpak-", dir=output_dir) as temporary:
        root = Path(temporary)
        sources = root / "sources"
        sources.mkdir()
        shutil.copy2(binary, sources / "kwing-slint")
        (sources / "kwing-slint").chmod(0o755)
        for filename in (
            "org.snapetech.kwing.json",
            "org.snapetech.kwing.desktop",
            "org.snapetech.kwing.metainfo.xml",
            "org.snapetech.kwing.png",
        ):
            shutil.copy2(FLATPAK_DIR / filename, sources / filename)
        shutil.copy2(REPO_ROOT / "LICENSES/GPL-3.0-only.txt", sources / "GPL-3.0-only.txt")
        shutil.copy2(REPO_ROOT / "clients/slint/packaging/README.md", sources / "README.md")

        repo = root / "repo"
        build = root / "build"
        state = root / "state"
        subprocess.run(
            [
                "flatpak-builder",
                "--user",
                "--force-clean",
                "--install-deps-from=flathub",
                f"--repo={repo}",
                f"--state-dir={state}",
                str(build),
                str(sources / "org.snapetech.kwing.json"),
            ],
            check=True,
        )
        subprocess.run(
            ["flatpak", "build-bundle", str(repo), str(destination), APP_ID, "stable"],
            check=True,
        )

    return destination


def normalize_architecture(value: str) -> str:
    normalized = value.strip().lower()
    aliases = {"amd64": "x86_64", "x64": "x86_64", "arm64": "aarch64"}
    normalized = aliases.get(normalized, normalized)
    if normalized not in {"x86_64", "aarch64"}:
        raise ValueError(f"unsupported Flatpak architecture: {value}")
    return normalized


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--binary", type=Path, required=True)
    parser.add_argument("--output", type=Path, required=True)
    args = parser.parse_args()
    print(package_flatpak(args.binary, args.output))


if __name__ == "__main__":
    main()
