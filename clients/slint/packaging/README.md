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
- Flatpak: build the Linux binary with `AWS_LC_SYS_USE_SYSTEM=0` so AWS-LC
  does not depend on a host library. Add Flathub if it is not configured, then
  install the `.flatpak` bundle:
  `flatpak remote-add --user --if-not-exists flathub https://flathub.org/repo/flathub.flatpakrepo`
  `flatpak install --user --bundle ./kwing-slint-VERSION-linux-ARCH.flatpak`
  The bundle uses Flathub’s Freedesktop 26.08 runtime and requests Wayland or
  fallback X11, network, SSH-agent, GPU, and Secret Service access. CI
  installs the bundle and launches it under both X11 and a headless Wayland
  compositor.
- Other Linux and BSD systems: extract the tarball and run `./install.sh`.
  It installs to `~/.local` by default; pass a different prefix as the first
  argument.
- Windows: extract the zip and run `install.ps1` to install under
  `%LOCALAPPDATA%\Programs\kwiNG` and add a Start menu shortcut. Running it
  again upgrades the same install after closing kwiNG; run `uninstall.ps1`
  from that directory to remove the app. Both scripts accept alternate install
  and Start menu paths.
- macOS: extract the zip and open `kwiNG.app`, or mount the DMG and drag
  `kwiNG.app` into Applications.

The hosted CI artifacts are unsigned validation bundles. macOS DMGs are unsigned
and still need signing and notarization for public distribution. Failed-upgrade
rollback qualification also remains release work. BSD bundles provide a
generic user install rather than native FreeBSD, NetBSD, or OpenBSD
package-manager metadata.
