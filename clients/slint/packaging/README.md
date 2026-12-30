<!-- SPDX-FileCopyrightText: 2026 SnapeTech contributors -->
<!-- SPDX-License-Identifier: CC0-1.0 -->
# kwiNG Slint desktop packaging

The portable archive contains the Slint client for the platform and
architecture in its name.

- Debian and Ubuntu: install the `.deb` with
  `sudo apt install ./kwing-slint_VERSION_ARCH.deb`. Install a newer package
  over the current one to upgrade through the system package manager.
- Fedora: install the RPM with `sudo dnf install ./kwing-slint-*.rpm`.
  Installing a newer version upgrades the existing package.
- Other Linux and BSD systems: extract the tarball and run `./install.sh`.
  It installs to `~/.local` by default; pass a different prefix as the first
  argument.
- Windows: extract the zip and run `install.ps1` to install under
  `%LOCALAPPDATA%\Programs\kwiNG` and add a Start menu shortcut. Running it
  again upgrades the same install after closing kwiNG; run `uninstall.ps1`
  from that directory to remove the app. Both scripts accept alternate install
  and Start menu paths.
- macOS: extract the zip and open `kwiNG.app`.

The hosted CI artifacts are unsigned validation bundles. A signed public
release and failed-upgrade rollback qualification remain separate release work.
BSD bundles provide a generic user install rather than native FreeBSD, NetBSD,
or OpenBSD package-manager metadata.
