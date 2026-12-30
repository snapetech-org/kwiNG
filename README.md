<!--
SPDX-FileCopyrightText: 2026 Kwi contributors
SPDX-FileCopyrightText: 2026 SnapeTech contributors
SPDX-License-Identifier: CC0-1.0
-->
# <img src="logo.png" width="42" alt="" /> kwiNG

kwiNG is SnapeTech’s public fork of [KDE Kwi](https://invent.kde.org/utilities/kwi), a Linux terminal based on libghostty-vt, Qt Quick and KDE Frameworks.

<a href="docs/readme/split.webp"><img src="docs/readme/split.webp" width="100%" alt="kwiNG with sidebar tabs and two terminal panes for Git and a sample CMake build" /></a>

[Single shell with the Chocula colour scheme](docs/kwing.png)

[Downloads](https://github.com/snapetech-org/kwiNG/releases) · [Install or build](#install-or-build) · [Workspace tools](docs/workspace-tools.md) · [Keyboard and accessibility](docs/accessibility.md) · [Automation](docs/automation.md) · [Manual](docs/index.md) · [Contribute](#contributing)

## First session

Launch `kwing` and press **Ctrl+Shift+P** to find an action. Split the view, choose **View → Default Font Size…** and open another window to check the result. Save the layout and reopen it to start fresh shells in the same arrangement. Running processes are separate from the layout.

For other platforms, check [native qualification](docs/native-qualification.md) and the [Slint client](clients/slint/README.md) before choosing a build.

## What kwiNG adds

- A [default terminal font size](docs/workspace-tools.md#font-and-window-size) independent of the system font family. Use **View → Default Font Size…** or save the active pane’s zoom.
- A left sidebar with horizontal tab labels and Screen-aware title formatting.
- A traditional menu bar, with Kwi’s application menu available as an alternative.
- Chocula for the window and a terminal palette that follows the window colors by default.
- Save and restore tabs and pane layouts as fresh shells.
- OSC 7501 program status badges for compatible applications.
- Preset-based Toolbox, Distrobox and Kapsule contexts.
- Configurable selection colors and padding, visual bell preferences, a touch key bar, automatic scrollbar hiding, a resize hint, wallpaper support and lazy menu creation.

See the [change and provenance notes](docs/changes.md) for upstream patches and version history, and [what Kwi would need before kwiNG could retire](docs/FORK_RETIREMENT.md).

## Install or build

Arch users can install the [development build](https://aur.archlinux.org/packages/kwing-git) or the [versioned binary package](https://aur.archlinux.org/packages/kwing-bin) from the AUR. [kwiNG Releases](https://github.com/snapetech-org/kwiNG/releases) carries Arch packages, Fedora Rawhide RPMs, amd64 bundles for Debian forky and Ubuntu 26.10, and an x86_64 AppImage. See the [distribution guide](docs/distribution.md) for installation and store status.

To build from source, install CMake 3.28+, Qt 6.11+, KDE Frameworks 6.29+, Kirigami Addons 1.11+, Kirigami App Components 1.1+, and libghostty-vt 1.1.0+. Install ncurses `tic` to include the optional terminfo entry.

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release -DBUILD_KPART=OFF
cmake --build build
cmake --install build
```

The launcher is `kwing`. Set **kwiNG** as your terminal in Plasma’s Default Applications settings. The fork uses its own app ID and configuration files.

Scripts and agent harnesses can open or split panes with `kwing`, and discover or select them on the desktop session bus. [Desktop automation guide](docs/automation.md)

The Slint client is under active development in [`clients/slint`](clients/slint/README.md).
It starts a native local shell on desktop systems and uses a shared Slint UI
that can also build for mobile and WebAssembly. The browser client can connect
through an operator-managed secure SSH gateway; mobile clients still connect
directly to SSH. Vendor TV packaging and terminal feature parity remain active
work. See the client’s platform matrix before relying on a target.

Use **Find an Action** (Ctrl+Shift+P) to access command drafts, snippets, workspaces, connection and console tools, cross-pane search and group input. See the [workspace tools guide](docs/workspace-tools.md) and [competitor parity tracker](docs/competitor-parity-progress.md).

## Documentation

Start at the [documentation index](docs/index.md) for guides by task. The
[accessibility and discoverability guide](docs/accessibility.md) covers
keyboard access, in-app help, and reporting unclear controls.

## Contributing

- [Report a kwiNG issue](https://github.com/snapetech-org/kwiNG/issues)
- [Open or review a kwiNG pull request](https://github.com/snapetech-org/kwiNG/pulls)
- [KDE Kwi upstream](https://invent.kde.org/utilities/kwi)

kwiNG preserves the upstream licenses and contributor attribution. The application uses the GPL licensing choices in [LICENSES](LICENSES), and the terminal library uses the upstream LGPL licensing choices.
