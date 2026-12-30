<!-- SPDX-FileCopyrightText: 2026 SnapeTech contributors -->
<!-- SPDX-License-Identifier: CC0-1.0 -->
# kwiNG Slint portable desktop bundle

The portable archive contains the Slint client for the platform and
architecture in its name.

- Debian and Ubuntu: install the `.deb` with
  `sudo apt install ./kwing-slint_VERSION_ARCH.deb`. Install a newer package
  over the current one to upgrade through the system package manager.
- Other Linux and BSD systems: extract the tarball and run `./install.sh`.
  It installs to `~/.local` by default; pass a different prefix as the first
  argument.
- Windows: extract the zip and run `kwing-slint.exe`.
- macOS: extract the zip and open `kwiNG.app`.

The hosted CI artifacts are unsigned validation bundles. A signed public
release and native install, upgrade, and rollback qualification remain separate
release work. BSD bundles provide a generic user install rather than native
FreeBSD, NetBSD, or OpenBSD package-manager metadata.
