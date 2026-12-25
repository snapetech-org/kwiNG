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
  **Ctrl+Shift+P**.
- Press **Ctrl+Shift+P** to search actions by name, shortcut, group, or synonym.
  Unavailable actions include a reason when kwiNG can identify the missing
  context.
- Search for **Focus Pane Divider** to move keyboard focus from the terminal to
  the nearest divider around the active pane. Use the direction arrows shown
  by the divider to resize it; hold **Shift** for larger steps.
- Open **Help → Workspace Tools Help** to search short descriptions, review
  privacy and precondition notes, launch a tool, or open its guide.
- Open **Settings → Keyboard** to inspect shortcut conflicts and likely
  terminal-key routes before saving. Settings locked by the current
  configuration and controls with unmet prerequisites explain why they are
  unavailable.
- In **Find Across Panes**, completed searches announce their result summary to
  assistive technology. When reading terminal output through an assistive
  technology, use the terminal's accessible actions to enter keyboard
  selection mode.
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

## Completion and qualification

The app-level help catalog, documentation map, contextual guide links, and
shared keyboard-focus cues are implemented in source. A local Release build
compiled the updated QML with tests disabled. The native screen-reader and
scaling matrix remains tracked in the
[release qualification matrix](native-qualification.md#manual-nvda-voiceover-orca).
That matrix distinguishes source coverage from observed results on Orca, NVDA,
and VoiceOver; this guide does not claim those manual runs have passed.
