# SPDX-FileCopyrightText: 2026 SnapeTech contributors
# SPDX-License-Identifier: GPL-3.0-only

from __future__ import annotations

import io
import os
import plistlib
import shutil
import stat
import subprocess
import sys
import tarfile
import tempfile
import unittest
import zipfile
from pathlib import Path


REPO_ROOT = Path(__file__).resolve().parents[3]
sys.path.insert(0, str(REPO_ROOT / "clients/slint/packaging"))

from package_deb import normalize_architecture, package_deb  # noqa: E402
from package_desktop import package_desktop, unix_archive_mode  # noqa: E402
from package_rpm import package_rpm  # noqa: E402


class DesktopBundleTests(unittest.TestCase):
    def setUp(self) -> None:
        self.temporary = tempfile.TemporaryDirectory(prefix="kwing-desktop-bundle-test-")
        self.root = Path(self.temporary.name)
        self.binary = self.root / "kwing-slint"
        self.binary.write_bytes(b"test executable")
        self.output = self.root / "output"

    def tearDown(self) -> None:
        self.temporary.cleanup()

    def test_unix_archive_mode_marks_launchers_executable(self) -> None:
        binary = tarfile.TarInfo("bundle/bin/kwing-slint")
        binary.mode = 0o644
        installer = tarfile.TarInfo("bundle/install.sh")
        installer.mode = 0o644
        readme = tarfile.TarInfo("bundle/README.md")
        readme.mode = 0o644

        self.assertEqual(unix_archive_mode(binary).mode, 0o755)
        self.assertEqual(unix_archive_mode(installer).mode, 0o755)
        self.assertEqual(unix_archive_mode(readme).mode, 0o644)

    def test_linux_tarball_contains_installable_files_and_permissions(self) -> None:
        package = package_desktop(self.binary, "Linux", "X64", self.output)
        self.assertEqual(package.name, "kwing-slint-0.1.0-linux-x86_64.tar.gz")
        extracted = self.root / "extracted"
        extracted.mkdir()
        with tarfile.open(package, "r:gz") as archive:
            names = set(archive.getnames())
            executable = archive.getmember("kwing-slint-0.1.0-linux-x86_64/bin/kwing-slint")
            installer = archive.getmember("kwing-slint-0.1.0-linux-x86_64/install.sh")
            archive.extractall(extracted)
        self.assertIn("kwing-slint-0.1.0-linux-x86_64/share/applications/io.github.snapetech_org.kwing.desktop", names)
        self.assertIn("kwing-slint-0.1.0-linux-x86_64/GPL-3.0-only.txt", names)
        self.assertTrue(executable.mode & stat.S_IXUSR)
        self.assertTrue(installer.mode & stat.S_IXUSR)

        prefix_name = (
            'install prefix & "quoted" % $cash `tick`'
            if os.name == "posix"
            else "install prefix with spaces"
        )
        prefix = self.root / prefix_name
        staged = extracted / "kwing-slint-0.1.0-linux-x86_64"
        installation = subprocess.run(
            ["sh", str(staged / "install.sh"), str(prefix)],
            check=True,
            capture_output=True,
            text=True,
        )
        desktop_entry = prefix / "share/applications/io.github.snapetech_org.kwing.desktop"
        installed_prefix = installation.stdout.strip().removeprefix(
            "Installed kwiNG Slint client under "
        )
        installed_exec = f"{installed_prefix}/bin/kwing-slint"
        escaped_exec = (
            installed_exec.replace("\\", "\\\\")
            .replace('"', '\\"')
            .replace("%", "%%")
            .replace("`", "\\`")
            .replace("$", "\\$")
        )
        self.assertIn(f'Exec="{escaped_exec}"', desktop_entry.read_text(encoding="utf-8"))

    def test_windows_archive_contains_native_executable(self) -> None:
        package = package_desktop(self.binary, "Windows", "ARM64", self.output)
        self.assertEqual(package.name, "kwing-slint-0.1.0-windows-aarch64.zip")
        with zipfile.ZipFile(package) as archive:
            names = set(archive.namelist())
            version = archive.read("kwing-slint-0.1.0-windows-aarch64/version.txt")
        prefix = "kwing-slint-0.1.0-windows-aarch64/"
        self.assertIn(prefix + "kwing-slint.exe", names)
        self.assertIn(prefix + "README.md", names)
        self.assertIn(prefix + "GPL-3.0-only.txt", names)
        self.assertIn(prefix + "install.ps1", names)
        self.assertIn(prefix + "uninstall.ps1", names)
        self.assertEqual(version, b"0.1.0\n")

    def test_windows_upgrade_bundles_keep_the_same_install_identity(self) -> None:
        old_package = package_desktop(
            self.binary, "Windows", "x64", self.output, version="0.0.0"
        )
        current_package = package_desktop(self.binary, "Windows", "x64", self.output)
        with zipfile.ZipFile(old_package) as old_archive, zipfile.ZipFile(current_package) as current_archive:
            old_prefix = "kwing-slint-0.0.0-windows-x86_64/"
            current_prefix = "kwing-slint-0.1.0-windows-x86_64/"
            self.assertIn(old_prefix + "install.ps1", old_archive.namelist())
            self.assertIn(current_prefix + "install.ps1", current_archive.namelist())
            self.assertEqual(old_archive.read(old_prefix + "version.txt"), b"0.0.0\n")
            self.assertEqual(current_archive.read(current_prefix + "version.txt"), b"0.1.0\n")
            old_installer = old_archive.read(old_prefix + "install.ps1")
            current_installer = current_archive.read(current_prefix + "install.ps1")
        self.assertEqual(old_installer, current_installer)

    def test_desktop_bundle_rejects_unsafe_version_values(self) -> None:
        with self.assertRaisesRegex(ValueError, "invalid desktop bundle version"):
            package_desktop(self.binary, "Windows", "x64", self.output, version="../escape")

    def test_bsd_archives_have_a_generic_unix_launcher_and_install_script(self) -> None:
        for platform in ("FreeBSD", "NetBSD", "OpenBSD"):
            with self.subTest(platform=platform):
                package = package_desktop(self.binary, platform, "x86_64", self.output)
                self.assertEqual(
                    package.name,
                    f"kwing-slint-0.1.0-{platform.lower()}-x86_64.tar.gz",
                )
                with tarfile.open(package, "r:gz") as archive:
                    prefix = f"kwing-slint-0.1.0-{platform.lower()}-x86_64/"
                    names = set(archive.getnames())
                    self.assertIn(prefix + "bin/kwing-slint", names)
                    self.assertIn(prefix + "install.sh", names)
                    self.assertIn(prefix + "GPL-3.0-only.txt", names)
                    self.assertIn(
                        prefix + "share/applications/io.github.snapetech_org.kwing.desktop",
                        names,
                    )

    def test_macos_archive_contains_app_bundle_metadata(self) -> None:
        package = package_desktop(self.binary, "macOS", "ARM64", self.output)
        self.assertEqual(package.name, "kwing-slint-0.1.0-macos-aarch64.zip")
        with zipfile.ZipFile(package) as archive:
            info_path = "kwing-slint-0.1.0-macos-aarch64/kwiNG.app/Contents/Info.plist"
            info = plistlib.load(io.BytesIO(archive.read(info_path)))
            executable = "kwing-slint-0.1.0-macos-aarch64/kwiNG.app/Contents/MacOS/kwing-slint"
            self.assertIn(executable, archive.namelist())
        self.assertEqual(info["CFBundleIdentifier"], "org.snapetech.kwing.slint")
        self.assertEqual(info["CFBundleExecutable"], "kwing-slint")
        self.assertEqual(info["CFBundlePackageType"], "APPL")

    @unittest.skipUnless(shutil.which("dpkg-deb"), "dpkg-deb is required")
    def test_debian_package_has_installable_desktop_files_and_metadata(self) -> None:
        package = package_deb(self.binary, "amd64", self.output, version="0.0.0")
        self.assertEqual(package.name, "kwing-slint_0.0.0_amd64.deb")

        fields = subprocess.run(
            ["dpkg-deb", "--field", str(package)],
            check=True,
            capture_output=True,
            text=True,
        ).stdout
        contents = subprocess.run(
            ["dpkg-deb", "--contents", str(package)],
            check=True,
            capture_output=True,
            text=True,
        ).stdout
        self.assertIn("Package: kwing-slint", fields)
        self.assertIn("Version: 0.0.0", fields)
        self.assertIn("Architecture: amd64", fields)
        self.assertIn("Depends: libc6, libfontconfig1", fields)
        for path in (
            "./usr/bin/kwing-slint",
            "./usr/share/applications/io.github.snapetech_org.kwing.desktop",
            "./usr/share/icons/hicolor/48x48/apps/io.github.snapetech_org.kwing.png",
            "./usr/share/doc/kwing-slint/copyright",
        ):
            self.assertIn(path, contents)
        extracted = self.root / "debian-extracted"
        subprocess.run(["dpkg-deb", "--extract", str(package), str(extracted)], check=True)
        desktop_entry = extracted / "usr/share/applications/io.github.snapetech_org.kwing.desktop"
        self.assertIn("Exec=/usr/bin/kwing-slint", desktop_entry.read_text(encoding="utf-8"))

    def test_debian_architecture_accepts_native_and_rust_names(self) -> None:
        for value in ("amd64", "x64", "x86_64"):
            with self.subTest(value=value):
                self.assertEqual(normalize_architecture(value), "amd64")
        for value in ("arm64", "aarch64"):
            with self.subTest(value=value):
                self.assertEqual(normalize_architecture(value), "arm64")

    @unittest.skipUnless(
        shutil.which("rpmbuild") and shutil.which("rpm"),
        "rpmbuild and rpm are required",
    )
    def test_fedora_package_has_native_desktop_files_and_metadata(self) -> None:
        for architecture, expected_arch in (("amd64", "x86_64"), ("arm64", "aarch64")):
            with self.subTest(architecture=architecture):
                package = package_rpm(self.binary, architecture, self.output, version="0.0.0")
                metadata = subprocess.run(
                    [
                        "rpm",
                        "-qp",
                        "--queryformat",
                        "%{NAME}\n%{VERSION}\n%{ARCH}\n",
                        str(package),
                    ],
                    check=True,
                    capture_output=True,
                    text=True,
                ).stdout.splitlines()
                contents = subprocess.run(
                    ["rpm", "-qpl", str(package)],
                    check=True,
                    capture_output=True,
                    text=True,
                ).stdout
                self.assertEqual(metadata[:2], ["kwing-slint", "0.0.0"])
                self.assertEqual(metadata[2], expected_arch)
                requirements = subprocess.run(
                    ["rpm", "-qp", "--requires", str(package)],
                    check=True,
                    capture_output=True,
                    text=True,
                ).stdout
                self.assertIn("fontconfig", requirements)
                for path in (
                    "/usr/bin/kwing-slint",
                    "/usr/share/applications/io.github.snapetech_org.kwing.desktop",
                    "/usr/share/icons/hicolor/48x48/apps/io.github.snapetech_org.kwing.png",
                    "/usr/share/licenses/kwing-slint/GPL-3.0-only.txt",
                ):
                    self.assertIn(path, contents)


if __name__ == "__main__":
    unittest.main()
