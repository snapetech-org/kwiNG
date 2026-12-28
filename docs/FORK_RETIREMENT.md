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

Both include translations for 29 languages, and kwiNG takes all of its from KDE.
kwiNG has added about 2,200 new messages that nobody has translated, so its interface
is mostly English in every language.

| December 28, 2026                       | Kwi      | kwiNG    |
| --------------------------------------- | -------- | -------- |
| Messages in the source code             | 508      | 2,696    |
| Arabic, Brazilian Portuguese, Ukrainian | 96%      | 18%      |
| Spanish, Russian, Simplified Chinese    | 96%      | 18%      |
| German and French                       | under 1% | under 1% |

We extracted the messages from each app's current source and matched them against
its translations, for these eight languages. The counts are approximate because we
used our own extraction commands instead of KDE's.

**On languages, Kwi is well ahead.** kwiNG needs its new messages translated before it
could claim to match.

## Keeping this page current

Check each gate against the parent's current code or release before changing its
answer, and update the date, revision, and language counts at the same time.
