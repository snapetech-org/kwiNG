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
| GitHub Releases | A `v*` tag builds and tests native Arch, Debian, and Ubuntu packages and the AppImage before publishing the release and SHA-256 checksums. See [v0.3.80](https://github.com/snapetech-org/kwiNG/releases/tag/v0.3.80). |
| Arch / AUR | [kwing-git](https://aur.archlinux.org/packages/kwing-git) follows `main`, and [kwing-bin](https://aur.archlinux.org/packages/kwing-bin) follows the tagged binary releases. The versioned `kwing` package is distributed from [GitHub Releases](https://github.com/snapetech-org/kwiNG/releases). The [binary AUR recipe generator](../packaging/arch/render-bin-recipe) uses the release archive and its SHA-256 checksum. These package variants conflict so pacman can switch between them. |
| Fedora / COPR | The [Fedora workflow](../.github/workflows/rpm.yml) builds and smoke-tests Rawhide RPMs for x86_64 and aarch64. Download those RPMs and the source RPM from the [preview release](https://github.com/snapetech-org/kwiNG/releases/tag/v0.3.80). The source RPM is the COPR input. Project creation requires a renewed Fedora COPR credential. |
| Flatpak / Flathub | The [Flatpak workflow](../.github/workflows/flatpak.yml) builds x86_64 and aarch64 artifacts, with a nightly branch from `main` and a stable branch from tags. Both architectures are available as direct bundles in the [preview release](https://github.com/snapetech-org/kwiNG/releases/tag/v0.3.80). A Flathub listing requires a human-authored manifest and human submission under [Flathub’s policy](https://docs.flathub.org/docs/for-app-authors/requirements#generative-ai-policy). |
| Debian and Ubuntu / PPA | The [Debian workflow](../.github/workflows/deb.yml) creates amd64 bundles for Debian forky and Ubuntu 26.10 (stonking). Each includes the Ghostty and Kirigami packages required at runtime. The [Launchpad PPA](https://launchpad.net/~keefshape/+archive/ubuntu/kwing) targets Ubuntu 26.10. Ubuntu 26.04 has an older Qt and KDE Frameworks stack. |
| Snap Store | `kwing` is registered. The [Snap recipe](../packaging/snap/snap/snapcraft.yaml) needs a tested core24 AppDir, a Snap Store upload credential, and [classic confinement approval](https://documentation.ubuntu.com/security/security-features/privilege-restriction/snap-confinement/) to launch the host shell and its commands. |
| AppImage | The [AppImage recipe](../packaging/appimage/) bundles Qt, KDE Frameworks, and Ghostty for x86_64 desktop hosts running glibc 2.43 or newer. CI tests the image in Debian forky and Ubuntu 26.10. |
| Slint cross-platform test builds | The [Slint workflow](../.github/workflows/slint-clients.yml) builds Linux, Windows, macOS, Android, iOS, WebAssembly, LG webOS, and Amazon Vega outputs. Native desktop jobs also create portable Linux tarballs, Windows archives, and macOS app bundles. The [BSD workflow](../.github/workflows/slint-bsd.yml) builds FreeBSD, NetBSD, and OpenBSD and uploads generic user-install tarballs for each. CI artifacts are unsigned validation builds, not signed store releases. Samsung Tizen packaging still needs a configured TV certificate profile. |

Container registries and server catalogs in the Snapetech projects target
headless services. The Slint ports exist across desktop, mobile, browser, and
TV platforms. Android CI also attaches an unsigned App Bundle for a release
owner to sign with the Play upload key. Signed store packages,
platform-specific install and upgrade checks, assistive-technology
qualification, and physical-device evidence remain open as tracked in the
[Slint port status](../clients/slint/PORTING.md).

## Tagged releases

Move the changes from `Unreleased` in [CHANGELOG.md](../CHANGELOG.md) into a
dated section for the new version, update the CMake and package recipe versions
(including `packaging/deb/debian/changelog`), and push the matching
`vMAJOR.MINOR.PATCH` tag. The Linux workflow installs and checks the native
packages before publishing the GitHub release. It reads the matching
changelog section for the release notes and then announces the verified
release to `#kwing` and `#changelog`. Delivery receipts are release assets, so
rerunning a successful announcement skips both messages.

If the package jobs pass and publication fails, dispatch the Linux workflow on
`main` with `recovery_tag` and `recovery_run` set to the original tag and its
GitHub Actions run ID. It verifies the tag commit and the four package jobs,
then publishes their existing artifacts.

## Preparing a package

Run the native build on a compatible host. Test the package in a clean desktop session and verify that Chocula is the initial window scheme, that **kwiNG** appears in the desktop launcher, and that the shell and pane controls work. Check desktop entry IDs along with the bundle’s shared libraries and QML modules. The terminal library still uses some upstream installation names, so the Arch and distro package recipes declare a conflict with binary packages that install those same paths.

For a Debian or Ubuntu release bundle, extract the archive that matches your
distribution, verify it with `sha256sum -c SHA256SUMS`, and install all four
packages together with `sudo apt install ./*.deb`. The archive contains only
the kwiNG package and its two dependency backports. APT resolves the remaining
dependencies from your distribution.

For the Snap recipe, stage a validated, core24-compatible AppDir at `packaging/snap/appdir` with `AppRun` at its root. Copy the [canonical icon](../data/icons/sc-apps-io.github.snapetech_org.kwing.svg) to `packaging/snap/gui/kwing.svg` for the recipe. Build and test that bundle under the published confinement policy.
