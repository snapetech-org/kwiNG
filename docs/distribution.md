<!--
SPDX-FileCopyrightText: 2026 SnapeTech contributors
SPDX-License-Identifier: CC0-1.0
-->
# Distribution

KDE Kwi publishes [source downloads](https://download.kde.org/stable/kwi/),
[Arch packages](https://archlinux.org/packages/?q=kwi),
[Fedora packages](https://packages.fedoraproject.org/pkgs/kwi/kwi/), and a
[Flathub listing](https://flathub.org/apps/org.kde.kwi). The Snapetech release
channels below follow [slskdN](https://github.com/snapetech-org/slskdN),
[slskR](https://github.com/snapetech-org/slskR), and
[SeerrNG](https://github.com/snapetech-org/seerrng) where they fit a Linux desktop terminal.

| Channel | kwiNG status |
| --- | --- |
| GitHub Releases | A `v*` tag builds a versioned Arch x86_64 package, checks its contents, installs it in the CI container, and publishes a preview with the package, native archive, and SHA-256 checksums. |
| Arch / AUR | [kwing-git](https://aur.archlinux.org/packages/kwing-git) follows `main`. The versioned `kwing` package is distributed from [GitHub Releases](https://github.com/snapetech-org/kwiNG/releases). The [binary AUR recipe generator](../packaging/arch/render-bin-recipe) uses the release archive and its SHA-256 checksum. These package variants conflict so pacman can switch between them. |
| Fedora / COPR | The [Fedora workflow](../.github/workflows/rpm.yml) targets Rawhide on x86_64 and aarch64. The source RPM artifact is the COPR input. Project creation requires a renewed Fedora COPR credential. |
| Flatpak / Flathub | The [Flatpak workflow](../.github/workflows/flatpak.yml) builds x86_64 and aarch64 artifacts, with a nightly branch from `main` and a stable branch from tags. [render-manifest](../packaging/flatpak/render-manifest) pins the app source for a Flathub submission. The store listing is pending. |
| Debian and Ubuntu / PPA | [Debian source packaging](../packaging/deb) is staged and the [Launchpad PPA](https://launchpad.net/~keefshape/+archive/ubuntu/kwing) is registered. Ubuntu 26.04 has older Qt and KDE Frameworks. Ubuntu 26.10 has the required Qt and Frameworks versions, but its archive still needs Kirigami App Components and libghostty-vt development packages. A source package can be staged while those dependencies are absent. |
| Snap Store | `kwing` is registered. The [Snap recipe](../packaging/snap/snap/snapcraft.yaml) needs a tested core24 AppDir and a Snap Store upload credential. |
| AppImage | [AppRun](../packaging/appimage/AppRun) is staged. A portable build needs Qt, KDE, and Ghostty dependencies bundled against a verified glibc baseline. |

Container registries and server catalogs in the Snapetech projects target
headless services. Windows, macOS, and mobile stores require separate ports
and tested artifacts.

## Preparing a package

Run the native build on a compatible host. Test the package in a clean desktop session and verify that Chocula is the initial window scheme, that **kwiNG** appears in the desktop launcher, and that the shell and pane controls work. Check desktop entry IDs along with the bundle’s shared libraries and QML modules. The terminal library still uses some upstream installation names, so the Arch and distro package recipes declare a conflict with binary packages that install those same paths.

For the Snap recipe, stage a validated, core24-compatible AppDir at `packaging/snap/appdir` with `AppRun` at its root. Copy the [canonical icon](../data/icons/sc-apps-io.github.snapetech_org.kwing.svg) to `packaging/snap/gui/kwing.svg` for the recipe. Build and test that bundle under the published confinement policy.
