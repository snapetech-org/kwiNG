<!--
SPDX-FileCopyrightText: 2026 SnapeTech contributors
SPDX-License-Identifier: CC0-1.0
-->
# Changes from KDE Kwi

The GitHub project preserves the history of [KDE’s GitHub mirror](https://github.com/KDE/kwi). The development upstream is [KDE Invent](https://invent.kde.org/utilities/kwi). kwiNG’s initial integration includes the following reviewed patches and implementation branches.

| Change | Source |
| --- | --- |
| Left-side horizontal tabs and Screen-aware titles | [Kwi !42](https://invent.kde.org/utilities/kwi/-/merge_requests/42) |
| Traditional menu and manual layout restore | [Desktop integration branch](https://invent.kde.org/snapetech/kwi/-/tree/work/snapetech/desktop-integration) |
| OSC 7501 program status with compatible libghostty-vt builds | [KDE bug 530810](https://bugs.kde.org/show_bug.cgi?id=530810) |
| Toolbox, Distrobox and Kapsule preset contexts | [Kwi !9](https://invent.kde.org/utilities/kwi/-/merge_requests/9) and the [current-model port](https://invent.kde.org/snapetech/kwi/-/tree/work/snapetech/kwi-container-context) |
| Terminal padding, selection colors and resize overlay | [!37](https://invent.kde.org/utilities/kwi/-/merge_requests/37), [!36](https://invent.kde.org/utilities/kwi/-/merge_requests/36), [!11](https://invent.kde.org/utilities/kwi/-/merge_requests/11) |
| Touch key bar, empty-history scrollbar and visual bell preference | [!38](https://invent.kde.org/utilities/kwi/-/merge_requests/38), [!39](https://invent.kde.org/utilities/kwi/-/merge_requests/39), [!41](https://invent.kde.org/utilities/kwi/-/merge_requests/41) |
| Texture atlas, wallpaper and lazy menus | [!40](https://invent.kde.org/utilities/kwi/-/merge_requests/40), [!26](https://invent.kde.org/utilities/kwi/-/merge_requests/26), [!34](https://invent.kde.org/utilities/kwi/-/merge_requests/34) |
| Optional xterm-kwi terminfo | [!17](https://invent.kde.org/utilities/kwi/-/merge_requests/17) |

KDE merged !36 (selection colors) and !41 (visual bell) on December 27, 2026, and Kwi now supports OSC 7501 itself. !37 is open and the other merge requests above were closed. [What Kwi needs before kwiNG can disappear](FORK_RETIREMENT.md) tracks what is left.

Layout restore opens fresh shells using the saved directory, preset and split layout. Screen can pass OSC 7501 through with explicit DCS wrapping. Programs and multiplexers determine what status sequences reach the terminal.

The app ID is `io.github.snapetech_org.kwing`. Use `kwingrc` for the window scheme and `kwingterminalrc` for terminal preferences. Independent settings let you use Chocula or choose your own colors without changing Plasma’s global palette.
