# SPDX-FileCopyrightText: 2026 SnapeTech contributors
# SPDX-License-Identifier: GPL-3.0-only
"""Stage portable desktop bundles for the Slint client."""

from __future__ import annotations

import argparse
import plistlib
import re
import shutil
import stat
import tarfile
import tempfile
import zipfile
from pathlib import Path


REPO_ROOT = Path(__file__).resolve().parents[3]
APP_ID = "io.github.snapetech_org.kwing"
UNIX_DESKTOP_PLATFORMS = {"linux", "freebsd", "netbsd", "openbsd"}


def package_desktop(
    binary: Path,
    platform: str,
    architecture: str,
    output_dir: Path,
    version: str | None = None,
) -> Path:
    binary = binary.resolve()
    if not binary.is_file():
        raise FileNotFoundError(f"desktop executable does not exist: {binary}")

    platform = normalize_platform(platform)
    architecture = normalize_architecture(architecture)
    version = normalize_version(version if version is not None else read_version())
    output_dir.mkdir(parents=True, exist_ok=True)

    suffix = ".tar.gz" if platform in UNIX_DESKTOP_PLATFORMS else ".zip"
    package_name = f"kwing-slint-{version}-{platform}-{architecture}"
    destination = output_dir / f"{package_name}{suffix}"

    with tempfile.TemporaryDirectory(prefix="kwing-slint-package-", dir=output_dir) as temporary:
        stage = Path(temporary) / package_name
        stage.mkdir()
        if platform in UNIX_DESKTOP_PLATFORMS:
            create_unix_bundle(binary, stage)
            with tarfile.open(destination, "w:gz") as archive:
                archive.add(stage, arcname=package_name, filter=unix_archive_mode)
        elif platform == "windows":
            create_windows_bundle(binary, stage, version)
            zip_directory(stage, destination)
        else:
            create_macos_bundle(binary, stage, version)
            zip_directory(stage, destination)

    return destination


def unix_archive_mode(member: tarfile.TarInfo) -> tarfile.TarInfo:
    """Keep launcher permissions in Unix bundles across host platforms."""
    if member.name.endswith("/bin/kwing-slint") or member.name.endswith("/install.sh"):
        member.mode = 0o755
    return member


def normalize_platform(value: str) -> str:
    normalized = value.strip().lower()
    aliases = {
        "macos": "macos",
        "darwin": "macos",
        "windows": "windows",
        "linux": "linux",
        "freebsd": "freebsd",
        "netbsd": "netbsd",
        "openbsd": "openbsd",
    }
    try:
        return aliases[normalized]
    except KeyError as error:
        raise ValueError(f"unsupported desktop platform: {value}") from error


def normalize_architecture(value: str) -> str:
    normalized = value.strip().lower()
    aliases = {"x64": "x86_64", "amd64": "x86_64", "arm64": "aarch64", "aarch64": "aarch64"}
    normalized = aliases.get(normalized, normalized)
    if normalized not in {"x86_64", "aarch64"}:
        raise ValueError(f"unsupported desktop architecture: {value}")
    return normalized


def read_version() -> str:
    cargo_toml = (REPO_ROOT / "clients/slint/Cargo.toml").read_text(encoding="utf-8")
    package_section = re.search(r"(?ms)^\[package\]\s*(.*?)(?=^\[|\Z)", cargo_toml)
    if package_section is None:
        raise ValueError("could not find the Slint Cargo package section")
    version = re.search(r'^version\s*=\s*"([0-9]+(?:\.[0-9]+){2})"\s*$', package_section.group(1), re.M)
    if version is None:
        raise ValueError("could not read the Slint client version")
    return version.group(1)


def normalize_version(value: str) -> str:
    if re.fullmatch(r"[0-9]+(?:\.[0-9]+){2}", value) is None:
        raise ValueError(f"invalid desktop bundle version: {value}")
    return value


def copy_common_files(stage: Path) -> None:
    shutil.copy2(REPO_ROOT / "clients/slint/packaging/README.md", stage / "README.md")
    shutil.copy2(REPO_ROOT / "LICENSES/GPL-3.0-only.txt", stage / "GPL-3.0-only.txt")


def create_unix_bundle(binary: Path, stage: Path) -> None:
    copy_common_files(stage)
    bin_dir = stage / "bin"
    app_dir = stage / "share/applications"
    icon_dir = stage / f"share/icons/hicolor/48x48/apps"
    bin_dir.mkdir()
    app_dir.mkdir(parents=True)
    icon_dir.mkdir(parents=True)
    executable = bin_dir / "kwing-slint"
    shutil.copy2(binary, executable)
    executable.chmod(executable.stat().st_mode | stat.S_IXUSR | stat.S_IXGRP | stat.S_IXOTH)
    shutil.copy2(
        REPO_ROOT / f"data/icons/48-apps-{APP_ID}.png",
        icon_dir / f"{APP_ID}.png",
    )
    shutil.copy2(
        REPO_ROOT / "clients/slint/packaging/kwing-slint.desktop",
        app_dir / f"{APP_ID}.desktop",
    )
    (stage / "install.sh").write_text(
        "#!/bin/sh\n"
        "set -eu\n"
        'root=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)\n'
        'prefix=${1:-"$HOME/.local"}\n'
        'install -d "$prefix"\n'
        'prefix=$(CDPATH= cd -- "$prefix" && pwd)\n'
        'install -d "$prefix/bin" "$prefix/share/applications" "$prefix/share/icons/hicolor/48x48/apps"\n'
        'install -m 0755 "$root/bin/kwing-slint" "$prefix/bin/kwing-slint"\n'
        f'desktop="$prefix/share/applications/{APP_ID}.desktop"\n'
        "exec_path=$(printf '%s' \"$prefix/bin/kwing-slint\" | sed -e 's/\\\\/\\\\\\\\/g' -e 's/\"/\\\\\"/g' -e 's/%/%%/g' -e 's/`/\\\\`/g' -e 's/\\$/\\\\$/g')\n"
        "sed_value=$(printf '%s' \"$exec_path\" | sed -e 's/\\\\/\\\\\\\\/g' -e 's/[|&]/\\\\&/g')\n"
        f'sed "s|^Exec=kwing-slint$|Exec=\\"$sed_value\\"|" "$root/share/applications/{APP_ID}.desktop" > "$desktop"\n'
        f'install -m 0644 "$root/share/icons/hicolor/48x48/apps/{APP_ID}.png" "$prefix/share/icons/hicolor/48x48/apps/{APP_ID}.png"\n'
        'printf "Installed kwiNG Slint client under %s\\n" "$prefix"\n',
        encoding="utf-8",
    )
    (stage / "install.sh").chmod(0o755)


def create_windows_bundle(binary: Path, stage: Path, version: str) -> None:
    copy_common_files(stage)
    shutil.copy2(binary, stage / "kwing-slint.exe")
    shutil.copy2(
        REPO_ROOT / "clients/slint/packaging/install-windows.ps1",
        stage / "install.ps1",
    )
    shutil.copy2(
        REPO_ROOT / "clients/slint/packaging/uninstall-windows.ps1",
        stage / "uninstall.ps1",
    )
    (stage / "version.txt").write_bytes((version + "\n").encode("utf-8"))


def create_macos_bundle(binary: Path, stage: Path, version: str) -> None:
    copy_common_files(stage)
    app = stage / "kwiNG.app"
    contents = app / "Contents"
    macos = contents / "MacOS"
    resources = contents / "Resources"
    macos.mkdir(parents=True)
    resources.mkdir()
    executable = macos / "kwing-slint"
    shutil.copy2(binary, executable)
    executable.chmod(executable.stat().st_mode | stat.S_IXUSR | stat.S_IXGRP | stat.S_IXOTH)
    shutil.copy2(stage / "README.md", resources / "README.md")
    shutil.copy2(stage / "GPL-3.0-only.txt", resources / "GPL-3.0-only.txt")
    (stage / "README.md").unlink()
    (stage / "GPL-3.0-only.txt").unlink()

    info = {
        "CFBundleDevelopmentRegion": "en",
        "CFBundleExecutable": "kwing-slint",
        "CFBundleIdentifier": "org.snapetech.kwing.slint",
        "CFBundleInfoDictionaryVersion": "6.0",
        "CFBundleName": "kwiNG",
        "CFBundlePackageType": "APPL",
        "CFBundleShortVersionString": version,
        "CFBundleVersion": version,
        "NSHighResolutionCapable": True,
    }
    with (contents / "Info.plist").open("wb") as plist:
        plistlib.dump(info, plist, sort_keys=True)


def zip_directory(directory: Path, destination: Path) -> None:
    with zipfile.ZipFile(destination, "w", compression=zipfile.ZIP_DEFLATED, compresslevel=9) as archive:
        for path in sorted(directory.rglob("*")):
            if not path.is_file():
                continue
            info = zipfile.ZipInfo.from_file(path, path.relative_to(directory.parent).as_posix())
            info.compress_type = zipfile.ZIP_DEFLATED
            archive.writestr(info, path.read_bytes())


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--binary", required=True, type=Path)
    parser.add_argument("--platform", required=True)
    parser.add_argument("--architecture", required=True)
    parser.add_argument("--output", required=True, type=Path)
    parser.add_argument("--version")
    arguments = parser.parse_args()
    package = package_desktop(
        arguments.binary,
        arguments.platform,
        arguments.architecture,
        arguments.output,
        version=arguments.version,
    )
    print(f"Created portable desktop bundle: {package}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
