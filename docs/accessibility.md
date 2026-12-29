<!-- SPDX-FileCopyrightText: 2026 SnapeTech contributors
     SPDX-License-Identifier: CC0-1.0 -->

# Accessibility and discoverability

## Goal

Every important kwiNG action should be easy to find, understand, and use with a
keyboard or assistive technology. The action palette, menus, in-app help, and
public guides should point to the same behavior and explain its prerequisites,
limits, and consequences.

## Contents

- [In-app routes](#in-app-routes)
- [Documentation map](#documentation-map)
- [Interaction expectations](#interaction-expectations)
- [Completion and qualification](#completion-and-qualification)

## In-app routes

- The first standard workspace launch offers a dismissible **Getting Started** hint
  without taking focus from the terminal. Open the guide when ready or reopen it
  any time from **Help → Getting Started** or search for it with
  **Ctrl+Shift+P**. Next and Back keep the guide open. Close, Escape and
  Finish hide the startup hint. Dismiss hides it without opening the guide.
- The shortcuts in this guide are defaults. **Settings → Keyboard** shows
  your current bindings. Press **Ctrl+Shift+P** to search actions by name,
  primary or alternate shortcut, group, or synonym.
  Unavailable actions include a reason when kwiNG can identify the missing
  context.
- In a focused terminal, **Ctrl+C** goes to the foreground program, even
  when an application shortcut conflicts. Start Codex, Claude or another CLI
  at a shell prompt to return to that shell when the program exits. A command
  launched directly with `kwing -e` owns the pane. Its exit can close the pane.
  `--hold` keeps output visible without starting a shell.
- **Ctrl+Shift+C** copies selected text by default. With no selection it
  sends no interrupt. In keyboard selection mode, **Ctrl+C** copies and
  exits selection. Use **Esc** to resume typing without copying.
- **Settings → Behavior → Keyboard input** controls shortcut priority
  in both normal and alternate screens. **Prefer terminal input** sends
  Alt combinations, Ctrl+Tab, Shift+arrows, page keys, pane navigation,
  zoom keys, and the default close, quit and reset keys to the program.
  Shortcuts for Copy, Paste, Find, New Tab, the action palette and keyboard
  access to controls remain available. Use the palette or the tab menu to
  close a pane. F3 and Shift+F3 search only while a populated Find bar has focus.
- **Pass through application shortcuts** also sends the remaining app
  shortcuts to the program. Copy and the keyboard context menu remain
  available. Use the menu button for app commands. **Prefer application
  shortcuts** restores the traditional bindings, including close and quit.
  Ctrl+C and Alt letters remain protected in every mode. Operating systems,
  embedded hosts and browsers may intercept keys before kwiNG receives them.
- When a program requests mouse reporting, the default sends modified
  clicks and Ctrl+wheel to the program. Hold Shift for local selection
  unless the program also requests Shift capture.
- Search for **Focus Pane Divider** to move keyboard focus from the terminal to
  the nearest divider around the active pane. Use the direction arrows shown
  by the divider to resize it. Hold **Shift** for larger steps. Press **Esc**
  to return to the terminal.
- **Ctrl+Shift+F6** focuses the visible tab bar. Use the arrows or Home and End.
  **Shift+F10** or **Menu** opens the focused tab’s options. **Ctrl+Shift+F7**
  focuses the toolbar. Tab through the available controls, including the count
  of ringing tabs. **Esc** returns to the terminal. A dot marks unread output.
  A bell remains until you visit the affected pane.
- Open **Help → Workspace Tools Help** to search short descriptions, review
  privacy and precondition notes, launch a tool, or open its guide.
  Type a query, move through results with Up and Down and press Enter to
  read the topic. Escape from the heading returns to the query. **F1** in
  supported workspace tools opens the relevant topic in a reference view.
  Close Help to return to the tool. A terminal with input focus keeps F1.
- Tab into a list and move with arrows, Home, End or page keys. In Local
  Files, Enter previews the file or opens the folder. In group input,
  Space toggles one recipient. Moving alone never authorizes a paste.
  In workspace text editors Tab moves to the next control, Shift+Tab
  moves back and Ctrl+Tab inserts a literal tab.
- A remote draft stays open until the server confirms the rename. On failure,
  copy the draft or choose another filename and review the destination again.
  The draft lives in memory. Copy it before closing the application.
- Before enabling tmux direct input, choose **Ctrl+Alt+Shift+Space** or
  **Ctrl+Alt+Shift+F12**. The displayed shortcut releases the selected pane and
  returns focus to review controls. Losing focus also releases direct input.
- Open **Settings → Keyboard** to inspect shortcut conflicts and likely
  terminal-key routes before saving. Settings locked by the current
  configuration and controls with unmet prerequisites explain why they are
  unavailable.
- In **Find Across Panes**, completed searches announce their result summary to
  assistive technology. When reading terminal output through an assistive
  technology, use the terminal's accessible actions to enter keyboard
  selection mode. Use Shift with movement keys to extend the selection,
  Enter or Ctrl+C to copy, or Esc to exit. If the selection expires, select
  the text again. The input that encountered an expired selection is consumed.
- A terminal's accessible description reports when inline graphics are visible
  and how many there are. It politely announces the arrival of graphics when
  the terminal has focus. kwiNG does not expose text alternatives for graphic
  content, so assistive technology can identify its presence but cannot infer
  or describe its visual contents.
- Use **Help → Report a kwiNG Issue** to report a missing label, unclear state,
  keyboard trap, or documentation mismatch.

## Documentation map

The [documentation index](index.md) links every current guide. Start with the
[workspace tools guide](workspace-tools.md) for app features and its contents
list for direct navigation. The [desktop automation guide](automation.md)
covers CLI and session-bus integration. The [distribution guide](distribution.md)
covers installation channels.

## Interaction expectations

- Interactive controls have a concise accessible name and state. Icon-only
  controls also explain themselves in a tooltip shown on hover or keyboard
  focus.
- Actions are reachable in a logical Tab order, with a visible focus indicator.
  Dialogs move focus into their content and return it to the invoking surface
  when closed.
- State, disabled reasons, privacy boundaries, destination, and irreversible
  consequences are conveyed with text, not color alone.
- Help text says what an action does, what it needs, and what it will not do.
  Full procedures and recovery steps live in the linked guide.
- Search status, validation, progress, and errors remain available to assistive
  technology as they change. Search completion, cancellation, and validation
  feedback also request a polite announcement.

## Embedded terminal and Slint client

In the KDE terminal part, press Shift+F10 in the terminal to reach **Terminal
Help** and **Keyboard Selection Mode**. The default shortcuts are Ctrl+Shift+F1
and Ctrl+Shift+D respectively. The guide lists the current host bindings.
A focused tab has its own Shift+F10 menu.

The [Slint client status](../clients/slint/PORTING.md) records the current
cross-platform implementation and its accessibility gaps. The current Slint
client has one styled terminal, local shells on desktop, and an SSH form for
native targets; browser transport remains unimplemented. The SSH password and
touch keyboard input fields are masked and do not expose their values to the
accessibility tree. A compact key strip supplies common control keys on touch
devices. Its native accessibility feature is enabled, but terminal range
semantics, platform screen-reader behavior and device workflows have not been
ported or qualified. The WebAssembly canvas does not currently provide the
accessible terminal surface required for browser screen readers.

| Environment | Manual check |
| --- | --- |
| Orca on Linux, NVDA on Windows, VoiceOver on macOS | Reach the terminal, inspect cell text and selection, open and dismiss actions, verify focus restoration, and confirm output and status announcements. |
| TalkBack on Android and VoiceOver on iOS | Complete connection setup and terminal input with a soft or hardware keyboard; verify screen rotation, large text, authentication prompts and session-close behavior. |
| Samsung, LG and Amazon TV remotes | Reach every applicable action with directional input, read status and terminal output, recover from disconnects, and return focus to the active session. |
| Browser with a screen reader | Use a semantic terminal surface for connection prompts, status, clipboard restrictions and search at 200% zoom. |

Platform simulation does not establish device or assistive technology results.

## Completion and qualification

Run `python3 scripts/action-route-audit.py --check` to validate the action
inventory and local guide destinations. With PySide6 6.11 installed, run
`QT_QPA_PLATFORM=offscreen QT_QUICK_CONTROLS_STYLE=Basic python3 autotests/workspaceaccessibility.py`.
Repeat with Fusion. These tests use Qt controls and test doubles for external
services. Native tests exercise window integration and terminal input.
The screen-reader and scaling matrix is in the
[release qualification matrix](native-qualification.md#manual-nvda-voiceover-orca).
That matrix distinguishes source coverage from observed results on Orca, NVDA,
and VoiceOver; this guide does not claim those manual runs have passed.
