<!--
SPDX-FileCopyrightText: 2026 SnapeTech contributors
SPDX-License-Identifier: CC0-1.0
-->
# Distribution

The package channel audit follows [slskdN](https://github.com/snapetech-org/slskdN) and [SeerrNG](https://github.com/snapetech-org/seerrng). kwiNG is an interactive Linux desktop terminal. Some channels used by those server and companion applications require a different product or a native port.

| Channel | kwiNG status |
| --- | --- |
| GitHub Releases | The Linux workflow builds and tests on a GitHub-hosted Arch container. A `v*` tag stages a draft release with the native archive and checksum for review. |
| AUR | [kwing-git](https://aur.archlinux.org/packages/kwing-git) is published from the tested [source recipe](../packaging/arch). |
| Debian and Ubuntu / PPA | [Debian source packaging](../packaging/deb) is staged and the [Launchpad PPA](https://launchpad.net/~keefshape/+archive/ubuntu/kwing) is registered. The build suite needs Qt 6.11+, KF 6.29+, Kirigami App Components 1.1+ and libghostty-vt 1.1+. Validate the exact suite before PPA upload. |
| Fedora COPR | [RPM spec](../packaging/rpm/kwing.spec) is staged. Project creation is pending after an expired API credential and a Fedora sign-in gateway timeout. Check the chroot’s dependencies before a source RPM submission. |
| Snap Store | `kwing` is registered; [Snap recipe](../packaging/snap/snap/snapcraft.yaml) is staged. Bundle and run a core24-compatible Qt/KDE AppDir before any revision is uploaded. |
| AppImage | [AppRun](../packaging/appimage/AppRun) is staged. Build against the oldest supported glibc baseline and bundle Qt, KDE and Ghostty; validate relocatability on a clean host. |
| Flathub | The [KDE SDK manifest](../.flatpak-manifest.json) uses kwiNG’s app ID and launcher. Use [render-manifest](../packaging/flatpak/render-manifest) to pin a validated release commit before Flathub review. |
| Homebrew / macOS, WinGet and Chocolatey / Windows | Require independently tested ports and native artifacts. The Linux build includes Linux-specific terminal and desktop integration. |
| GHCR, Docker Hub, Helm, Cloudron, Unraid, StartOS, Co-op Cloud, Synology, TrueNAS, YunoHost, Proxmox and server catalogs | These lanes in the reference repositories distribute headless services. kwiNG currently ships a desktop executable. |
| Browser extension, Android and iOS stores | These lanes cover SeerrNG’s companion apps. They require a separate product or port. |

## Preparing a package

Run the native build on a compatible host. Test the package in a clean desktop session and verify that Chocula is the initial window scheme, that **kwiNG** appears in the desktop launcher, and that the shell and pane controls work. Check desktop entry IDs along with the bundle’s shared libraries and QML modules. The terminal library still uses some upstream installation names, so the Arch and distro package recipes declare a conflict with binary packages that install those same paths.

For the Snap recipe, stage a validated, core24-compatible AppDir at `packaging/snap/appdir` with `AppRun` at its root. Copy the [canonical icon](../data/icons/sc-apps-io.github.snapetech_org.kwing.svg) to `packaging/snap/gui/kwing.svg` for the recipe. Build and test that bundle under the published confinement policy.
