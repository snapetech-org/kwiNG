<!--
SPDX-FileCopyrightText: 2026 SnapeTech contributors
SPDX-License-Identifier: CC0-1.0
-->

# What Kwi needs before kwiNG can disappear

**Last checked: December 28, 2026.**

kwiNG is a fork of [KDE Kwi](https://invent.kde.org/utilities/kwi), a clean, modern terminal. Kwi keeps a small feature
set and KDE's design direction. kwiNG adds a side tab list, a traditional menu,
and tools for people who work in many terminals at once.

The two are getting closer. KDE added two of the changes kwiNG carries on December
27, and we would like more of them to go the same way.

## How this was checked

We compared kwiNG [`633279a`](https://github.com/snapetech-org/kwiNG/commit/633279a35236) (0.3.81) with Kwi
[`31497af`](https://invent.kde.org/utilities/kwi/-/commit/31497affd680) (December 28, 2026). We searched both for each feature
and read the status of all 43 Kwi merge requests from KDE's server. This was a
code comparison; we did not build both and test them side by side.

## The gates

| What a replacement must provide                                                       | Does Kwi have it?                                                                                                                                                                                                                                                                                                                     |
| ------------------------------------------------------------------------------------- | ------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------- |
| **Tabs in a left sidebar** with horizontal labels.                                    | **No.** Tabs go at the top or bottom. Our [!42](https://invent.kde.org/utilities/kwi/-/merge_requests/42) was closed on December 26.                                                                                                                                                                                                  |
| **A traditional menu bar** inside the window.                                         | **No.** Kwi fills in a desktop-wide menu bar if you have one. Otherwise it uses its own menu button.                                                                                                                                                                                                                                  |
| **Selection colors you can choose.**                                                  | **Yes.** [!36](https://invent.kde.org/utilities/kwi/-/merge_requests/36) was merged on December 27.                                                                                                                                                                                                                                   |
| **Turning off the visual bell.**                                                      | **Yes.** [!41](https://invent.kde.org/utilities/kwi/-/merge_requests/41) was merged on December 27.                                                                                                                                                                                                                                   |
| **Program status badges** (OSC 7501).                                                 | **Yes.** Supported and covered by its tests.                                                                                                                                                                                                                                                                                          |
| **Terminal padding you can set.**                                                     | **No.** [!37](https://invent.kde.org/utilities/kwi/-/merge_requests/37) is open.                                                                                                                                                                                                                                                      |
| **Toolbox, Distrobox, and Kapsule** in presets.                                       | **No.** [!9](https://invent.kde.org/utilities/kwi/-/merge_requests/9) was closed on December 27.                                                                                                                                                                                                                                      |
| **A touch key bar, a resize hint, an auto-hiding scrollbar, and wallpaper.**          | **Partly.** The scrollbar can be hidden. The rest was closed: [!38](https://invent.kde.org/utilities/kwi/-/merge_requests/38), [!11](https://invent.kde.org/utilities/kwi/-/merge_requests/11), [!39](https://invent.kde.org/utilities/kwi/-/merge_requests/39), and [!26](https://invent.kde.org/utilities/kwi/-/merge_requests/26). |
| **Save and restore** tabs and pane layouts.                                           | **No.** Presets open single terminals. There are no saved layouts.                                                                                                                                                                                                                                                                    |
| **Workspace tools:** search across panes, send input to several, and record sessions. | **No.** Search covers one terminal at a time.                                                                                                                                                                                                                                                                                         |
| **Connections:** SSH bookmarks, SFTP, tunnels, and tmux.                              | **No.** It recognizes SSH sessions for titles, but has no connection tools.                                                                                                                                                                                                                                                           |
| **Sixel images.**                                                                     | **No.** Not supported.                                                                                                                                                                                                                                                                                                                |
| **Scripts can open, find, and focus panes.**                                          | **Partly.** The command line can open tabs and split a pane you already have the ID for. It cannot list or focus panes.                                                                                                                                                                                                               |
| **Settings move over.**                                                               | **Partly.** kwiNG keeps separate settings files and uses the same base settings. There is no import tool.                                                                                                                                                                                                                             |

## Languages

Kwi ships 29 languages, taken from KDE. kwiNG ships 47: those 29 plus 18 more,
and on 2026-12-28 its own new messages were filled in with machine drafts that no
native speaker has reviewed. Nearly all of the 2,671 messages in each catalog
now have a translation, Serbian Ijekavian variants excepted.

**On languages, kwiNG is ahead in coverage.** KDE's translators review their work; the new kwiNG text is not reviewed yet.

## Keeping this page current

Check each gate against the parent's current code or release before changing its
answer, and update the date, revision, and language counts at the same time.
