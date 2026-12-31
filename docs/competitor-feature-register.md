# Competitor Feature Register

First sourced pass: 2026-12-28. This is a working inventory, not a claim that
every edition, platform, plugin, or historical behavior has been compared.
Product documentation can describe optional or version-limited capabilities;
each row below is a research lead until its exact workflow, defaults, limits,
failure behavior, and kwiNG counterpart are checked against an identified
release.

Research update: 2026-12-29 adds machine-readable CLI metadata and automation
authorization details for WezTerm, kitty, and iTerm2, plus kwiNG's named,
revocable action-scoped focus grants. It also checks live pane broadcast in
iTerm2, Terminator, and SecureCRT against kwiNG's revision-bound local mode,
and compares theme color formats across iTerm2, kitty, Ghostty, and Alacritty.
The keyboard comparison checks WezTerm timed key tables and leader assignments,
kitty multi-key and custom modes, Zellij's separately scoped named modes, and
Windows Terminal's action/keybinding separation. kwiNG now includes timed,
editable built-in Pane and Tab shortcut modes, a one-shot native key event
inspector, and user-created named Pane/Tab action modes with one-to-four-stroke
entry and binding sequences. Their per-window router supports timeouts,
exit-after-action, action-palette entry, ordered chains of up to 16 actions,
bounded literal text insertion, and one-to-four-stroke terminal-key sequences.
Nested modes can stack and resolve bindings from the active mode through earlier stack layers;
bindings can be shared with every mode, selected modes, or all except selected
modes. Overlapping key prefixes wait one second for a longer match; exact
prefixes run on timeout, and unmatched prefix keys are replayed to the
terminal. Unassigned keys continue to the terminal. Named modes can be scoped
to selected launch profiles, and the focused pane's profile can provide its own
terminal text/key/ignore mappings outside named modes. Physical profile maps
and one-to-four-stroke named-mode entries/bindings match captured native scan
codes and modifier masks. Dead-key presses replay pending prefixes; input-method
preedit events also flush buffered prefixes before passing through, and
GroupSwitch distinguishes AltGr from Ctrl+Alt. The settings inspector can
capture either a single press or a consumed press and its matching release.
Profile mappings now have an explicit portable export/import choice and travel
through encrypted profile sync. Custom named-mode app bindings can opt to run
on the matched key release; kwiNG consumes the initial press and repeats,
dispatches once on release, and cancels the action if focus changes or the
window deactivates. Terminal programs can also opt into kitty-protocol
press/repeat/release input reporting, already implemented in the terminal
input layer. The app-wide Qt shortcut editor offers press or matching-release
trigger phase for each primary and alternate binding; native platform
qualification remains open.
Windows Terminal profile migration now maps direct focused and unfocused color
overrides and stores unfocused light/dark schemes in presets and portable sync.
Profile font weight, OpenType features and variable axes, focused/unfocused
opacity, four-edge window padding, scrollbar visibility, and focused and
unfocused profile background image source, opacity, scaling, and alignment are
imported, stored in presets and portable sync, and applied per pane. Unfocused
image properties inherit focused values individually until overridden. Relative
image paths resolve beside the imported settings file; portable sync carries
local path references, so each device needs access to the image file. Windows
Terminal `intenseTextStyle` maps all four none/bold/bright/all behaviors to the
profile's independent bold-font and bright-color controls; imports without an
explicit value use Windows Terminal's documented bright default. The
cursor mapping supports bar, vintage, underscore, filled box, empty box and
double underscore, plus the 1–100% vintage cursor height. Focused and unfocused
cursor shape and height are stored in presets and portable sync, then applied
per pane. Imports without explicit values use Windows Terminal's bar shape and
25% vintage height defaults. `tabColor` is reviewed during profile import,
stored in local and portable presets and sync schema v12, editable in preset
settings, and displayed as a slim color marker on the tab. `tabTitle` and
`suppressApplicationTitle` are reviewed and preserved through local presets,
portable files, and ProfileSync schema v15; they set a profile's initial tab
title and optionally keep the profile title when the program changes its own
title. The `hidden` flag is preserved in schema v15 and removes that
preset from new-session menus while keeping it editable and explicitly
launchable. Profile `icon` values preserve local images and emoji through
schema v15 and appear on tabs and launch menus. Focused and unfocused
`useAcrylic` overrides preserve their inherited, acrylic, or plain states through
schema v16 and map pane rectangles to compositor blur regions. The `desktopWallpaper` source resolves through
KDE Plasma's per-screen wallpaper catalog for focused and unfocused profiles.
The built-in `experimental.retroTerminalEffect` maps to a focused/unfocused CRT
scanline and soft-focus overlay through schema v17.
The root `tabWidthMode` choice is imported as an explicitly reviewed,
app-wide setting and drives equal, title-length, or compact horizontal tabs.
The root `newTabPosition` choice controls insertion after the current tab or at
the end of the row and is available in reviewed import. When omitted, kwiNG's
review shows Windows Terminal's documented defaults: equal tab widths and new
tabs at the end of the row.
The root `showTabsFullscreen` boolean is preserved as an explicitly reviewed
app-wide visibility choice.
The root `confirmCloseAllTabs` boolean is preserved as an explicitly reviewed
app-wide close-confirmation choice.
The root `alwaysOnTop` boolean drives a persistent, shared topmost-window
preference with a live View action.
The root `showTerminalTitleInTitlebar` boolean selects between the active
terminal title and a static kwiNG window title.
The root `useAcrylicInTabRow` boolean selects a 50%-opaque tab-row material;
kwiNG updates the row and the compositor blur region live. The root
`alwaysShowTabs` boolean maps to kwiNG's inverse **Auto-hide the tab bar when
only one tab is open** preference only when the source uses a separate title
bar. Windows Terminal documents that this setting has no effect when
`showTabsInTitlebar` is true; the importer reports that mode without applying
a misleading single-tab visibility change.
`ms-appdata:///Local/` and `ms-appdata:///Roaming/` image sources resolve
when the referenced files accompany the imported settings package. Missing
app-data files and custom pixel shaders remain migration gaps; the root
`showTabsInTitlebar` and `disableAnimations` settings are not implemented. The
importer reports `showTabsInTitlebar` and leaves its merged native-titlebar
behavior unapplied. The reviewed Windows Terminal `newTabMenu` importer now
preserves ordered profile entries, nested folders, separators, profile/folder
icons, `allowEmpty`, and single-entry inlining. `matchProfiles` uses exact
name, command-line, and source criteria; `remainingProfiles` follows source
profile order. Both dynamic entry types are expanded from the reviewed file as
a snapshot. Each referenced source profile maps to a visible kwiNG preset in
the review UI; exact name matches are selected automatically. Simple action
aliases map automatically, and every referenced action can be explicitly
mapped in the review UI to one of 86 existing kwiNG actions. Exact pane split,
focus, resize, search-next/previous and scrollback-clear parameters also map
automatically when no unsupported options are present. Imported command text
remains inert; the `sendInput` payload is stored with an 8,192-character limit,
shown as escaped text, and sent to the reviewed current pane only after an
explicit click, with no Enter added. Custom pane launch parameters and
multi-command `wt` sequences are not reproduced by action mapping. The
no-index `closeOtherTabs` and `closeTabsAfter` actions use kwiNG's batch close
confirmation rules and preserve pinned tabs. Remaining menu gaps are live
refresh of dynamic profile groups, index-specific close actions, and direct
support for source launch parameters and command sequences. Desktop wallpaper
resolution is currently qualified to Plasma desktops.

The durable comparison method and evidence fields are in
[`full-scope-plan.md`](full-scope-plan.md#3-how-to-establish-parity-and-then-outperform).
Existing kwiNG coverage and its known qualifications are recorded in
[`capability-backlog.md`](capability-backlog.md) and
[`competitor-parity-progress.md`](competitor-parity-progress.md). K IDs below
are the parent areas, not proof of feature completion.

Research update: 2026-12-30 compares iTerm2's bounded per-session Instant Replay,
automatic session logging with asciinema output, and its replay/export controls
with asciicast v2/v3's timestamped output, resize and marker events. kwiNG's
portable recording export now adds a separate reviewed literal-redaction copy
flow; visual capture groups rotate across bounded local files and preserve one
replay/export timeline. Retention controls and cross-engine image round trips
remain open. Sources: [iTerm2 Instant Replay and logging documentation](https://iterm2.com/documentation-one-page.html),
[asciicast v2](https://docs.asciinema.org/manual/asciicast/v2/),
[asciicast v3](https://docs.asciinema.org/manual/asciicast/v3/).

## Verified feature leads

| Product | Behavior found in primary documentation | kwiNG area | Next comparison question |
| --- | --- | --- | --- |
| **WezTerm** | Quick Select combines built-in URL/path/hash/IP/number patterns with configured regexes. Typing a hint copies it; uppercase hints copy and paste. Workspaces group tabs/windows, and startup events can predefine each workspace's window/tab/pane layout. Local or SSH multiplexing domains support reconnecting to remote mux sessions. Shell integration consumes OSC 7 directories, OSC 133 semantic prompt zones and OSC 1337 user variables. `wezterm cli list --format json` exposes window, tab, pane, workspace, cell size, title, and working directory metadata. Keyboard assignments support user key tables, timed leader input and a stack of activated tables with one-shot, timeout and replacement controls; debug key events expose mapped, physical and raw input values. | K09, K12, K19, K23, K24, K29, K33, K40 | Compare candidate matching, wrapped text, label reachability, explicit paste policy, command context, stacked table fallback and reset, keyboard mode timeout and routing visibility, SSH reconnect/recovery, workspace restore, and stable metadata fields across releases. [Key assignments and leader](https://wezterm.org/config/keys.html), [key tables](https://wezterm.org/config/key-tables.html), [Quick Select](https://wezterm.org/quickselect.html), [CLI list](https://wezterm.org/cli/cli/list.html), [workspaces and startup layout](https://wezterm.org/recipes/workspaces.html), [shell integration](https://wezterm.org/shell-integration.html), [custom patterns](https://wezterm.org/config/lua/config/quick_select_patterns.html) |
| **kitty** | Hints select visible URLs, paths, file-and-line locations, words, and custom regex matches; multi-select can copy, insert, or send all selected values to an action, with configurable joining (including space, newline, empty, JSON and automatic modes). Keyboard maps support multi-key sequences, custom modes and per-mode timeouts, arbitrary text or key forwarding, mode exit after an action, and a command palette that groups bindings by mode. Unknown keys in custom modes can beep by default or be configured to pass through. The key-event kitten exposes input details. Kittens also provide a Unicode picker, diff, and a theme picker with searchable live previews, recent themes, user themes, and automatic light/dark selection from OS appearance. kitty.conf configures the shell, font family and size, background opacity, window padding, scrollbar display, cursor style, and a 256-color ANSI palette; include, globinclude, envinclude and geninclude load external config or generated output, and some values support environment expansion. Text session files define OS windows, tabs and layouts; optional geometry saving records OS window size, position and state. Saving foreground programs can re-run them when a session is restored, with an explicit warning about command safety. Remote-control passwords can grant action-scoped access and request user approval; a custom policy script can inspect each request. | K08, K09, K13, K23, K24, K29, K40, K44 | Compare theme source coverage, preview rollback, automatic appearance-change handling, built-in action safety, key-mode discoverability and timeout, forwarding and action chaining, hint accessibility, configurable batch separators, permission identity/revocation, and reviewed session reattachment. [Keyboard mappings](https://sw.kovidgoyal.net/kitty/conf/), [modal mappings](https://sw.kovidgoyal.net/kitty/mapping/), [mappable actions](https://sw.kovidgoyal.net/kitty/actions/), [Hints kitten](https://sw.kovidgoyal.net/kitty/kittens/hints/), [Themes kitten](https://sw.kovidgoyal.net/kitty/kittens/themes/), [Sessions](https://sw.kovidgoyal.net/kitty/sessions/), [remote-control permissions](https://sw.kovidgoyal.net/kitty/remote-control/) |
| **Alacritty** | Vi-style scrollback navigation, search, multiple windows, and regex hints for matching terminal text. | K11, K22, K23, K24 | Record the installed release and compare selection state, hint targets, and multi-window lifecycle. |
| **foot** | Client/server mode shares one process and glyph cache; URL jump mode assigns keyboard labels; working directory can propagate to newly opened terminals. | K11, K12, K24, K29 | Compare server lifetime, reconnect behavior, cross-window working-directory rules, and label input. |
| **Ghostty** | Shell integration exposes prompt and command navigation, output selection, working-directory propagation, and command-finished notices. Current docs list automatic integration for Bash, Elvish, Fish, Nushell and Zsh; PowerShell is not in that set. Command palette, quick terminal, rich copy, and undo/redo extend window workflows. Its `background-opacity` setting adjusts terminal transparency and can be toggled with an action. It ships hundreds of themes and accepts distinct light/dark theme names that follow system appearance. | K08, K13, K17, K20, K23, K29 | Compare theme breadth, source imports, preview rollback, automatic appearance-change handling, shell-integration failure, and command lifecycle. [Shell integration](https://ghostty.org/docs/features/shell-integration), [themes](https://ghostty.org/docs/features/theme), [background opacity](https://ghostty.org/docs/config/reference), [opacity toggle](https://ghostty.org/docs/config/keybind/reference) |
| **iTerm2** | Regex and event triggers, regex-triggered Capture Output with line navigation, Highlight Text/Line actions, smart selection, paste and command history, instant replay, command marks, output selection, automatic profile switching, and Python automation. Event trigger signals include prompt detection, command completion with exit filters, directory change with optional path regex, host/user changes, idle/activity after idle, session end, bells, long-running commands, custom escape sequences, notifications, progress changes, job start/end and variable changes. Its Set User Variable trigger action assigns a capture-expanded value to a named session variable. Explicit Copy with Styles places rich text and colors on the clipboard; Copy with Control Sequences generates terminal sequences that recreate the selection's formatting. Regular paste defaults to 1,024-byte batches every 10 ms; Paste Slowly uses 16-byte batches every 125 ms. Separate faster/slower actions adjust each rate, and the slow controls are available while holding Option. Advanced Paste offers source selection from pasteboard/history representations, text conversion, regex replacement, and manual editing; separate actions paste the current selection, escape spaces/backslashes, and paste a clipboard file as Base64. An opt-in setting prompts to convert tabs to spaces when pasting. Replace Selection can pretty-print JSON and Base64-encode or decode selected lines. kwiNG now provides reviewed text editing with bounded regex replacement and Base64 encode/decode, exact persistent paste rates, selectable plain-text, HTML-as-text, file/link-list, and bounded image-as-PNG-Base64 sources, searchable paste-history selection, bounded JSON pretty-print and regex transforms, selectable tab-to-space conversion, Base64 encode/decode, and kwiNG URL-component encode/decode, a direct escape action, Paste Selection, and bounded Base64 paste for one local file, plus a read-only native Markdown preview for selected terminal text, inline OSC 1337 Markdown and UTF-8 text rendered into selectable scrollback, and a reviewed in-memory queue for non-inline transfers (16 MiB per file, 32 MiB and eight unsaved items per pane), with explicit destination selection before saving; saved files remain in a bounded per-window history of up to 24 entries with Open and Locate actions, and saved bytes are released from the queue. Other binary or app-specific clipboard formats beyond bounded image-to-PNG-Base64 conversion, historical tmux graphics reconstruction, automatic proportional layout inside terminal scrollback (the on-demand reader supports horizontal scrolling in wide mode), grammar-complete syntax highlighting, automatic local-image placeholders in terminal scrollback, and files larger than 16 MiB remain gaps. Disk-backed copy/paste history is opt-in, keeps the last 20 values, and disabling the feature erases saved entries. Broadcast input supports all panes in a tab or window and per-session inclusion in a broadcast domain. Its Python API requires authentication and macOS Automation permission by default; clients can subscribe and unsubscribe from new-session and session-layout notifications. Its `File` and `MultipartFile` protocols display any macOS-supported image type, including PDF, PICT and bitmap formats; animated GIFs are supported. The `name` option carries an optional base64-encoded filename, and `inline=1` displays the image in the terminal. Inline Markdown supports nested lists, quote bars, task state, tables, footnotes, HTML entities, tilde fences, bare links and token coloring for common languages; `mode=wide` preserves wide table rows but does not yet provide horizontal scrolling or proportional typography. kwiNG event watches currently cover prompt detection, shell-reported command start and completion, bounded long-running-command duration, session end, bell, OSC 7 directory changes, idle duration and activity after idle, posted terminal notifications, progress-indicator appearance/disappearance, bounded custom OSC identifier matches, iTerm-style OSC 1337 custom escape events filtered by shared sender identity with identity/payload last captures in memory, local foreground-job start/end by process name, user-defined OSC variable changes, and shell-reported host/user changes. Literal, regex, and event watches can also be gated by the exact case-insensitive local foreground process name. Event watches support an optional, explicitly reviewed desktop-notification body template using bounded `{1}`–`{9}` substitutions for values exposed by that event, plus an optional labeled local scrollback mark on an event match that stores no event captures; regex watches can add the same mark on a text match. The dialog warns that selected captures can appear in system notification history. Regex and event watches can create reviewed Send Text proposals using regex `{0}`–`{9}` match substitutions or event `{1}`–`{9}` value substitutions; the exact payload requires review and an explicit send click, with no Enter appended. Regex and event watches can also set the pane title from bounded `{0}`–`{9}` regex-match or event-value templates; manual title edits replace the watch title and private mode clears it. Regex and event watches can set a bounded tab-status subtitle from the same captures, choose optional status-dot and text colors, clear watch-set status, and remove it in private mode. Active regex/event watches can be reordered, and a Stop Processing action skips lower-priority watches for the matching line or event. Regex and event watches also set a named session-local user variable from bounded capture templates; the values are in memory, visible in Session Details, and cleared on private mode or session end. Cross-feature variable interpolation and a scripting API for the broader user context remain open. Regex watches can also opt into Highlight Text or Highlight Line; after the first match, kwiNG applies the bounded regex to visible rendered cell rows, with text or complete logical-line regions that track scroll, reflow and screen edits and clear on disarm, removal or private mode. Each watch can keep theme text/accent colors or independently select and persist foreground and background colors. Broader event captures, Run Command/Coprocess actions and other trigger semantics remain open in K41. | K05, K08, K17, K20, K23, K26, K39, K40 | Compare retention bounds, style fidelity and fallback, generated sequence bytes, paste chunk order and cancellation, alternate source/representation selection, custom/persisted rate bounds and changes, preview/redaction, remote shell integration, trigger ordering, replay fidelity, permission identity/revocation, event recovery, recipient drift during typing, and full inline image/document and transfer behavior. [Triggers](https://iterm2.com/documentation-triggers.html), [Menu items and copy/paste formats](https://iterm2.com/documentation-menu-items.html), [paste pacing settings](https://iterm2.com/documentation-hidden-settings.html), [Inline images and file transfer](https://iterm2.com/documentation-images.html), [History behavior](https://iterm2.com/3.7/documentation-preferences-general.html), [API authentication](https://iterm2.com/python-api-auth.html), [notifications](https://iterm2.com/python-api/notifications.html), [broadcast domains](https://iterm2.com/python-api/broadcast.html) |
| **Windows Terminal** | Searchable action palette, extensive split/focus/resize/duplicate actions, read-only panes, focus and quake modes, dynamic shell profiles, and startup layout actions. Action IDs separate command definitions from key assignments. One keybinding can run several actions in order, and a binding can be explicitly unbound so the keystroke passes to the terminal program; most Windows-key combinations remain reserved by Windows. Profiles are a `profiles.defaults` object plus an ordered `profiles.list`; profile settings include command line, starting directory, environment, font and appearance. Font settings support nested `font.face`, `font.size`, weight, OpenType features and axes, as well as legacy `fontFace`/`fontSize` properties. Color schemes can pair light and dark names; profile foreground, background, selection and cursor colors directly override scheme values. `unfocusedAppearance` can independently override the scheme, those same colors, opacity and acrylic. Opacity and appearance settings extend to profile background images, rendering and scroll behavior. kwiNG imports and persists profile font weight, feature tags, variable axes, focused/unfocused opacity and acrylic/plain material, four-edge padding, scrollbar state, focused/unfocused image settings, intense text style, the built-in CRT scanline effect with a reversible per-pane action toggle, and all six cursor shapes with focused/unfocused vintage cursor height; its pane renderer applies these settings per pane and submits acrylic regions to the desktop compositor. Desktop wallpaper sources resolve through KDE Plasma's per-screen wallpaper catalog. The Windows Terminal `experimental.useBackgroundImageForWindow` behavior is available as an application appearance setting; reviewed import exposes this root-level setting as a separate app-wide choice. Missing app-data image files, custom pixel shader files, and other appearance settings remain migration gaps; material appearance still depends on compositor support. The `schemes` array defines each palette with foreground/background, optional cursor and selection colors, and the full normal/bright 16-color table. The current shipped `defaults.json` has 16 built-in schemes, and profile references to those names need not appear in a user's settings file. OSC 133 marks are stable since 1.21; the docs show PowerShell prompt integration and note CMD cannot report exact exit status. Focus Mode hides the title bar and tabs independently of Full Screen, and can be selected as a startup launch mode. Duplicate Tab copies the current tab's profile and directory; `splitMode: duplicate` launches a new pane with the focused pane's profile. `persistedWindowLayout` automatically saves all open windows for startup and crash recovery, including geometry and tab/pane/profile structure plus reported working directories, but not pane contents. Reviewed `newTabMenu` import preserves the ordered nested profile/folder/separator/action tree, with source-order dynamic expansion, simple action auto-mapping, and review-time mapping to existing kwiNG actions; source parameters and command sequences remain unimplemented. | K08, K09, K11, K12, K13, K14, K19, K29, K39 | Check the rest of the appearance surface by exact settings and runtime behavior, built-in catalog changes by release, default discoverability, global shortcut conflicts, profile detection, layout restore, and read-only guarantees. [Key bindings and unbinding](https://learn.microsoft.com/en-us/windows/terminal/customize-settings/actions), [general profile settings and defaults/list](https://learn.microsoft.com/en-us/windows/terminal/customize-settings/profile-general), [profile appearance](https://learn.microsoft.com/en-us/windows/terminal/customize-settings/profile-appearance), [color scheme format](https://learn.microsoft.com/en-us/windows/terminal/customize-settings/color-schemes), [advanced profile settings](https://learn.microsoft.com/en-us/windows/terminal/customize-settings/profile-advanced), [Shell integration](https://learn.microsoft.com/windows/terminal/tutorials/shell-integration), [Startup settings](https://learn.microsoft.com/en-us/windows/terminal/customize-settings/startup), [focus and full-screen modes](https://learn.microsoft.com/en-us/windows/terminal/tips-and-tricks) |
| **ConEmu** | Named tasks launch one or more configured tabs and commands; startup can save and restore open tabs and panes. | K11, K12, K29 | Compare which command, working directory, environment and pane details survive, and how restore handles unavailable paths or commands. [Startup settings](https://conemu.github.io/en/SettingsStartup.html), [tasks](https://conemu.github.io/en/Tasks) |
| **Contour** | Daemon-hosted terminal sessions can outlive a GUI window and accept another client; named layouts describe tabs, commands, working directories, profiles and splits. Its command blocks and CLI/control API expose session structure and command results to automation clients, including an MCP server. | K12, K17, K20, K29, K40, K44 | Compare daemon lifetime and reconnect guarantees, command block provenance, API permissions, and which remote/control workflows require extra grants. [Maintainer releases](https://github.com/contour-terminal/contour/releases) |
| **Konsole** | Profiles, tab and split workflows, output saving, bookmarks, search, and activity/silence monitoring. | K11, K12, K17, K20, K28 | Compare profile migration, monitoring semantics, saved output fidelity, and screen-reader operation. |
| **GNOME Terminal** | Per-profile custom commands/shells, SSH or GNU Screen launch profiles, profile cloning, search, and disable-input controls. | K14, K22, K33, K39 | Compare command exit policy, keyboard lock affordance, profile defaults, and remote-shell scope. |
| **Terminator** | Saved layouts and profiles, arbitrary splits, grouped simultaneous input, scrollback search, and configurable URL handlers. It separates potential group membership from broadcast-on state and changes titlebar coloring to indicate receivers; documentation warns that hidden or zoomed panes can still receive input and calls out IME/dead-key complications. | K12, K22, K24, K39 | Compare group membership visibility, destructive-input safeguards, layout fidelity, and handler trust. [Grouping and broadcast](https://gnome-terminator.readthedocs.io/en/latest/grouping.html) |
| **Tilix** | Reorder/detach tiled terminals, synchronize input, save/reload layouts, custom profiles, and a quake window. | K12, K18, K29, K39 | Confirm restored sessions create fresh terminals, then compare synchronized-input review and Wayland limitations. |
| **Yakuake** | KDE drop-down terminal with a top-of-screen reveal, tabs, configurable size and animation, a D-Bus interface, and a configurable global shortcut (commonly F12). | K11, K12, K13, K18, K40 | Compare shortcut registration/conflicts, monitor and workspace targeting, animation and geometry, D-Bus scope, and behavior when the app is not running. [KDE feature page](https://apps.kde.org/yakuake/), [shortcut configuration](https://wiki.archlinux.org/title/Yakuake) |
| **Guake** | GNOME drop-down terminal with a configurable global hotkey (F12 by default), tabs, customizable tab and appearance shortcuts, startup scripting, and documented multi-monitor support. | K11, K12, K13, K18, K29 | Compare compositor integration, whether selection follows pointer or a fixed display in the current release, monitor hotplug, focus return, hotkey conflicts, and settings available on each desktop. [Official manual](https://guake.readthedocs.io/en/stable/) |
| **Rio** | Vi mode, keyboard hints, hyperlinks, shell integration, split panels, and multiple windows; its standalone terminal core exposes scrollback, selection, search, PTY, and graphics facilities. | K12, K22, K23, K24, K33 | Verify release/platform availability and compare hints, shell metadata, and core/frontend boundaries. |
| **tmux** | Detachable sessions, windows and panes, copy mode, layouts, pane history capture, and a control protocol for external clients. The default keyboard prefix is Ctrl+B; users can change it and bind actions in named key tables. | K09, K12, K20, K23, K33, K40 | Compare nested operation, session/key-table discovery, server/session lifecycle, protocol recovery, and exact history/graphics fidelity. [Getting started and default prefix](https://github.com/tmux/tmux/wiki/Getting-Started) |
| **Zellij** | Layouts, persistent and resurrectable sessions, session manager with previews, floating panes, notifications, command status, plugins, and web client. Keyboard presets contain separate modes with configurable primary/secondary keys and per-mode overrides. Bindings can cover multiple keys and run ordered actions; shared, shared-except and shared-among groups apply one binding across selected modes. The Pane mode defaults to Ctrl+P. Resurrected command panes can require a deliberate Enter before commands run; plugin panes are not restored by the documented serialization path. | K09, K12, K17, K29, K33, K44, K46 | Compare mode discoverability, user overrides, shared-mode behavior, ordered actions, persistence guarantees, command rearming, crash/reboot recovery, plugin trust, web authorization, and session preview privacy. [Keybindings](https://zellij.dev/documentation/keybindings), [shared bindings](https://zellij.dev/documentation/keybindings-shared), [modes](https://zellij.dev/documentation/keybindings-modes), [presets](https://zellij.dev/documentation/keybinding-presets.html), [Session resurrection](https://zellij.dev/documentation/session-resurrection.html), [features](https://zellij.dev/features/) |
| **OpenSSH** | User and system client configuration use ordered `Host`/`Match` rules and `Include`; `ssh -G` prints the effective configuration after evaluating `Host` and `Match`, and `Match exec` runs a command under the user's shell. kwiNG's OpenSSH host review shows static route values and winning file/line provenance, including `UserKnownHostsFile`, `GlobalKnownHostsFile` and `HostKeyAlias`; the known-host path resolver safely expands supported `%d`, `%h`, `%n`, `%p`, `%r`, `%u` and `%%` tokens from reviewed route values. Saved host profiles can explicitly select an identity file or matching agent key, certificate file, and agent socket; launches pass these as separate arguments and apply `IdentitiesOnly=yes` with a selected identity. Saved profiles also feed terminal SFTP, Mosh's initial SSH hop, and SSH local/SOCKS tunnels through provider-compatible arguments; the graphical KIO SFTP browser still uses its own authentication path. Portable host exports omit local identity, certificate and agent paths, and reviewed updates retain the existing local bindings. The Connections dialog lists and reviews the installed OpenSSH client's compiled default user and global known-hosts files, plus manually selected files, accepts an explicit `HostKeyAlias`, shows key types, markers and SHA256 fingerprints, and offers revision-checked explicit removal through `ssh-keygen -R` with OpenSSH's `.old` backup; it does not add or accept keys. Route review can carry a selected literal or safely token-resolved file, alias and port into the host-key inventory, while unsupported token/environment paths, system-wide config, canonicalization and conditional trust remain unresolved and trust settings are not transferred into imported sessions. The route review does not execute `Match exec` or claim full effective-configuration parity. | K30, K32 | Compare effective values against `ssh -G` only in controlled fixtures, including `Host` order, Include order, `Match host/user/localnetwork/canonical/final`, token expansion, system config, jump-hop-specific identity and proxy settings. Add transfer and synchronization only with explicit path and trust review. Keep arbitrary config commands out of discovery. [ssh(1)](https://man.openbsd.org/ssh.1), [ssh_config(5)](https://man.openbsd.org/ssh_config.5) |
| **Wave** | Workspaces combine terminal, browser, file preview, and widgets; saved workspaces restore layout and terminal/AI histories; SSH/WSL connections can expose remote widgets. | K12, K29, K43, K47, K48 | Compare state completeness, unsaved-change recovery, remote widget boundaries, and local-first alternatives. |
| **Warp** | Block-oriented output, editable command input, command search across history/workflows/notebooks, reusable YAML workflows with named arguments, defaults and enumerated choices, and local/background/cloud agents with permission and review controls. | K17, K20, K22, K28, K40, K48 | Compare shell portability, block boundaries, history privacy, workflow interchange, agent permissions, and offline operation. [YAML workflows](https://docs.warp.dev/terminal/entry/yaml-workflows), [Warp Drive workflow arguments](https://docs.warp.dev/knowledge-and-collaboration/warp-drive/workflows/) |
| **VS Code integrated terminal** | Shell integration adds command boundaries/status, command text through OSC 633 E, navigation, output selection, sticky scroll and contextual fixes. Its current docs list Bash, Fish, PowerShell and Zsh on Linux/macOS, and Git Bash plus PowerShell on Windows; profiles, tasks, editor embedding, and persistent terminal sessions support project workflows. The editor CLI can open a file at a line and optional character position with `--goto`. | K17, K19, K20, K22, K24, K29, K43, K48 | Compare shell coverage, command-text fidelity, editor/path resolution, cross-window session restore, task lifecycle, and workspace trust. [Shell integration](https://code.visualstudio.com/docs/terminal/shell-integration), [CLI](https://code.visualstudio.com/docs/configure/command-line) |
| **Nushell** | Interactive shells emit OSC 133 command/prompt/status marks and OSC 633 marks in VS Code by default; OSC 7 working-directory reports are enabled by default on non-Windows. Integration can be disabled per sequence in shell configuration. | K15, K17, K19, K29 | Compare native command-line reporting, Windows cwd and status behavior, nested-shell handling and current protocol details. [Terminal integration](https://www.nushell.sh/book/line_editor.html#terminal-integration), [configuration reference](https://www.nushell.sh/book/config_reference.html) |
| **Elvish** | The editor provides appendable before-readline, after-readline and after-command hooks; after-command reports an exception value and duration. | K17, K19 | Compare empty input, multiline commands, failure status provenance, hook coexistence and prompt timing. [Editor hooks](https://elv.sh/ref/edit.html#hooks) |
| **Tabby** | SSH and serial sessions, SFTP and ZModem, remembered tab/split layouts, global summon, encrypted SSH secrets, and a JavaScript plugin ecosystem. | K11, K12, K29, K33, K44, K46 | Compare native YAML profile migration and SSH transport coverage alongside secret-store guarantees, serial parity, transfer interruption, plugin isolation, and restored connection state. |
| **Hyper** | User-installed Node.js plugins can compose terminal UI behavior and keymaps; settings control shells and windows. | K11, K40, K44 | Identify extension permissions, process boundaries, update behavior, and recovery from incompatible plugins. |
| **Termius** | SSH/local terminal, SFTP, local/remote/dynamic forwarding, chained jump hosts, HTTP/SOCKS5 proxies, nested host groups/tags, CSV and OpenSSH config imports, and end-to-end encrypted synchronization of hosts, keys, snippets, tunnels, and known hosts. Group-level settings can pass credentials, ports and jump hosts to hosts in that group. kwiNG reviews Termius CSV SSH/Telnet rows and bounded OpenSSH config aliases/includes, maps CSV groups to preset folders, and imports safe SSH transport settings, key/certificate paths, and jump chains into presets. A reviewed SSH CSV row can also be explicitly saved as a kwiNG SSH connection with its destination, supported tags, group and per-host port, while password and key material stay excluded. Saved SSH hosts support slash-nested groups, cross-group tags and search, nearest-ancestor username/port/jump defaults, per-host port overrides, and per-host identity, certificate and agent references. The SSH Agent panel lists identities and offers reviewed add/remove/lock/unlock, per-key lifetime and confirm-on-use actions; a headless Linux fixture validates those operations, including a synthetic confirmed signature and expiry. Saved profiles also feed terminal SFTP, Mosh's initial SSH hop, and SSH local/SOCKS tunnels through provider-compatible arguments; the graphical KIO file browser has a separate authentication path. These local references are never copied by portable host transfer; reviewed replacement keeps existing local authentication settings. OpenSSH review shows static route values and provenance, including user/global known-host paths, supported tokens and HostKeyAlias; selected trust paths can be reviewed by destination, port and alias. The Connections dialog lists the installed OpenSSH client's compiled default user/global stores and supports manually selected user/system files, fingerprints and stale-revision checked removal with OpenSSH `.old` backup; it does not import or sync Termius trust records. Vault-loaded command-draft secrets now clear after five minutes, on explicit clear, draft close, or app deactivation; deactivation also clears unsaved vault input and cancels pending retrieval. Native Credential Manager and Keychain outcomes distinguish missing items, denial, cancelled authentication, locked interaction and provider unavailability where the API reports them; Linux Secret Service failures retain a provider-generic reason. It also imports OpenSSH local, dynamic SOCKS, and reverse forwards into persistent named tunnel recipes; source includes are fingerprinted, unsafe listener binds are omitted, and the source config is disabled during imported route launch. Termius keychain generation/import, unsupported tokenized or conditional trust resolution, known-host import/sync, native tunnel formats, encrypted cross-device sync, native confirmation/denial UI qualification across platforms, and broader dynamic/system OpenSSH evaluation remain gaps. | K14, K28, K30, K31, K32, K33, K45, K46 | Compare key and known-host custody/import, native Termius tunnel formats and encrypted sync, dependency ordering, health probes, key recovery, team boundaries, and offline behavior by plan and platform. [Termius tunnel, groups and import features](https://www.termius.com/free-ssh-client-for-windows) |
| **Termux** | Android terminal and Linux package environment with Bash/Zsh, apt-installed developer tools, Git, file tools and SSH. | K16, K30, K33, K49, X06 | Compare mobile keyboard and touch workflows, scoped shared-storage access, app lifecycle/background limits, package lifecycle, external display and local/remote boundaries. [Project](https://github.com/termux), [Android listing](https://play.google.com/store/apps/details?id=com.termux) |
| **Blink Shell** | iOS/iPadOS terminal with SSH, Mosh and local command-line tools; integrates with VS Code for Web, GitHub Codespaces and Gitpod and supports device sync. | K16, K28, K34, K45, K47, X06 | Compare roaming recovery, external keyboard/display behavior, device-to-device state, web IDE handoff, offline CLI and credential scope. [Official site](https://blink.sh/), [Mosh guide](https://docs.blink.sh/advanced/advanced-mosh) |
| **Prompt 3** | Native Mac/iOS/iPadOS/Vision Pro terminal with local, SSH, Mosh and Eternal Terminal connections, jump hosts, forwarding, synced clips and server/key/password data, hardware-backed authentication and mouse support. | K16, K28, K31, K32, K34, K45, X06 | Compare per-server clip context, secure key custody, jump and forwarding setup, reconnect across sleep/network loss, mobile keyboard ergonomics and sync recovery. [Official product page](https://www.panic.com/prompt/), [release notes](https://help.panic.com/releasenotes/prompt3/) |
| **MobaXterm** | Saved SSH/Telnet/RDP/VNC/XDMCP/FTP/serial sessions, SFTP browser, X11 server, multi-execution, SSH gateway/jump support, and a graphical SSH tunnel manager. kwiNG provides saved local/SOCKS/reverse recipes and reviewed OpenSSH forward import with explicit endpoint and trust rules. | K32, K33, K39, K43, X01 | Compare provider-native tunnel import, dependency ordering, live service health, tunnel failures and native platform limits. [MobaXterm tunnel manager](https://mobaxterm.mobatek.net/features.html), [official documentation](https://mobaxterm.mobatek.net/documentation.html) |
| **SecureCRT** | Multi-protocol saved sessions in hierarchical folders, public-key and certificate authentication, host-key management, agent support, folder-wide open/manipulation, a command window that composes before sending to all sessions or selected tab groups, button bar, SFTP tabs, scripting, configurable session logs and daily log rotation. kwiNG supports per-host OpenSSH identity, certificate and agent references with explicit launch arguments, nested groups and inherited route defaults. Saved profiles also feed terminal SFTP, Mosh's initial SSH hop, and SSH local/SOCKS tunnels through provider-compatible arguments; graphical file browsing still has separate authentication. Portable host transfers omit local authentication paths. The Connections dialog lists the installed OpenSSH client's compiled default user/global stores and reviews fingerprints in those or manually selected custom/system files with an explicit `HostKeyAlias`; removal is revision-checked and keeps the `.old` backup; automatic configuration resolution and full SecureCRT host-key database behavior remain open. SecureCRT credential/key lifecycle, folder-wide batch actions, the shared command window, scripts and its logging features remain open. | K25, K28, K30, K31, K33, K39, K40 | Compare key formats, agent and host-key lifecycle, session import, folder-wide batch actions, recipient review and stale-target cancellation, script permissions, logging and rotation. [Session manager](https://www.vandyke.com/products/securecrt/session_management.html), [key and host management](https://www.vandyke.com/products/securecrt/features.html?print=yes), [command window](https://www.vandyke.com/support/tips/chatsendcom.html) |
| **Remmina** | RDP/VNC/SSH profiles with SFTP, SSH tunnels, shared folders, clipboard/sound redirection, and view-only controls where supported by the protocol/plugin. | K33, K43, X01 | Test each plugin separately; compare negotiated capabilities, reconnect, and per-session permission visibility. |
| **Royal TS / Royal TSX** | Windows/macOS remote-management workspaces combining RDP, VNC, SSH/Telnet/serial, file transfer, web sessions, credential objects, secure gateways, dynamic folders and command/key-sequence tasks; platform editions add protocol-specific administration. | K28, K31, K32, K33, K39, K40, K42, X01, X05 | Compare document portability, plugin/protocol parity by edition, secret inheritance, safe task execution, gateway routing, reconnect after sleep and team-hosted configuration. [Royal TSX features](https://www.royalapps.com/ts/mac/features), [Royal TSX detail](https://www.royalapps.com/ts/mac/features-all), [Royal TS overview](https://docs.royalapps.com/r2023/royalserver/introduction/what-is-royal-ts.html) |
| **PuTTY** | Version 0.84 documents saved SSH/Telnet/serial sessions, port forwarding, and session/packet logging. SSH packet logs omit known password fields by default; PuTTY warns that passwords entered into applications after login are not recognized and may appear in terminal session logs. | K20, K28, K33, X01 | Compare import/export, proxy-chain errors, serial setup, log filtering and destination control. [Privacy limits](https://www.puttyssh.org/0.84/htmldoc/AppendixI.html), [SSH packet-log options](https://www.puttyssh.org/0.84/htmldoc/Chapter4.html#4.2.5) |
| **Apple Terminal** | macOS profiles bundle style, shell startup/exit, keyboard, window and terminal behavior; users can restore built-in defaults. | K09, K14 | Compare profile migration, launch behavior, defaults recovery and macOS-only shortcuts. |
| **Atuin** | Searchable shell history with sync, host/directory/session context, and shared command workflows. | K22, K28, K45 | Compare shell hook coverage, redaction, conflict handling, import, and encrypted sync recovery. |

## Cross-product feature families

The concrete leads above should be decomposed into one record per independently
observable behavior before marking a category matched.

| Family | Behaviors to enumerate | kwiNG parent areas | Initial evidence |
| --- | --- | --- | --- |
| Keyboard assignment and routing | Single keys, multi-stroke chords, named modes/tables, leader activation and timeout; per-profile or per-mode overrides; explicit unbind/pass-through; physical vs mapped key identity; app vs desktop vs terminal routing; conflict and unknown-route diagnostics that separate confirmed binding collisions, registered desktop shortcuts, and possible shell/multiplexer/system routes, with severity, confidence, and recommended next steps. WezTerm has timed leader/key tables, kitty supports multi-key and modal mappings, Windows Terminal can unbind keys for the shell, Zellij uses separate preset modes, and tmux has a configurable prefix/key tables. kwiNG’s reviewed kitty adapter now maps bounded `send_key`, non-escaped `send_text`, and `discard_event` directives into profile keyboard routes; named mode declarations and supported mode maps can also be reviewed and imported into profile-scoped kwiNG modes with per-mode or inherited timeout, action-exit behavior, terminal key/text/ignore actions, pane focus/resize, tab operations, and explicit mode exit. All five kitty unknown-key outcomes are supported. Unsupported kitty actions and focus predicates remain omitted; timeout values beyond kwiNG's millisecond timer range are capped with a review note. | K09, K14, K40 | [WezTerm keys and leader](https://wezterm.org/config/keys.html), [kitty mappings](https://sw.kovidgoyal.net/kitty/conf/), [Windows Terminal actions](https://learn.microsoft.com/en-us/windows/terminal/customize-settings/actions), [Zellij modes](https://zellij.dev/documentation/keybindings-modes), [tmux prefix and keys](https://github.com/tmux/tmux/wiki/Getting-Started) |
| Global summon and transient drop-down | Hotkey registration and conflicts; app-not-running launch; toggle/minimize behavior; monitor/workspace choice; top/side geometry, animation and resize; keyboard focus return; compositor/portal availability and fallback. KDE Plasma kwiNG registers F12 only while its process is running; the CLI command can be bound separately to launch it when closed. New windows can target the active window, pointer or primary display, set width/height percentages and optionally hide on focus loss; Wayland controls placement. | K11, K12, K18, K40 | [Yakuake](https://apps.kde.org/yakuake/), [Guake](https://guake.readthedocs.io/en/stable/), [KGlobalAccel](https://api.kde.org/kglobalaccel.html), [XDG Global Shortcuts portal](https://flatpak.github.io/xdg-desktop-portal/docs/doc-org.freedesktop.portal.GlobalShortcuts.html) |
| Shell prompt and command lifecycle | Prompt/command/output zones; OSC 133 and OSC 633 command lifecycle, command text and status; command-output selection/navigation; OSC 7 working-directory propagation; shell coverage and version floors; prompt preservation; nested/remote shell behavior; injection vs explicit setup and rollback. | K17, K19, K20, K23, K29 | [Ghostty shell integration](https://ghostty.org/docs/features/shell-integration), [VS Code shell integration](https://code.visualstudio.com/docs/terminal/shell-integration), [Windows Terminal shell integration](https://learn.microsoft.com/windows/terminal/tutorials/shell-integration), [WezTerm shell integration](https://wezterm.org/shell-integration.html), [Nushell integration](https://www.nushell.sh/book/line_editor.html#terminal-integration), [Elvish hooks](https://elv.sh/ref/edit.html#hooks), [iTerm2 shell integration](https://iterm2.com/documentation-shell-integration.html) |
| Notifications and attention | Bell presentation; activity, silence, process-exit, command-completion and long-running alerts; user-generated terminal notifications; regex output triggers at line end or immediately once per line; prompt, command, job, directory, host and user lifecycle events; trigger job filters and capture substitutions; alert, notification, text-send, title, tab-status, user-variable, stop-processing, command, coprocess, highlight and host-report actions; per-profile filtering; focus-based suppression; event grouping, recency and return-to-source navigation. | K17, K19, K41 | [iTerm2 trigger types, Instant mode and actions](https://iterm2.com/documentation-triggers.html), [iTerm2 Session Status](https://iterm2.com/documentation-session-status.html), [WezTerm notification policy](https://wezterm.org/config/lua/config/notification_handling.html) and [bell events](https://wezterm.org/config/lua/window-events/bell.html), [Windows Terminal bell settings](https://learn.microsoft.com/en-us/windows/terminal/customize-settings/profile-advanced) |
| Quick selection and command context | Regex hints; URL/path/hash/IP and file:line targets; keyboard labels; single and multi-target copy/insert/open actions and batch joiners; prompt and command boundaries; command status navigation. | K17, K20, K22, K23, K24 | [WezTerm Quick Select](https://wezterm.org/quickselect.html), [kitty hints](https://sw.kovidgoyal.net/kitty/kittens/hints/), [Alacritty features](https://github.com/alacritty/alacritty/blob/master/docs/features.md), [VS Code shell integration](https://code.visualstudio.com/docs/terminal/shell-integration), [Ghostty shell integration](https://ghostty.org/docs/features/shell-integration) |
| Search, history, and replay | Current viewport vs full history; literal/regex; search scope; command/output grouping; persistent history; paste history; replay formats; redaction and retention. kwiNG uses up to 16 native terminal checkpoints within a 32 MiB cache for backward seeks, reviewed temporary literal redaction for a new portable copy, and one-to-eight-file visual capture groups with continuous replay and export. Retention controls and cross-engine visual round trips remain open. | K20, K22, K23, K45 | [iTerm2 history and instant replay](https://iterm2.com/3.7/documentation-preferences-general.html), [asciicast v3 format](https://docs.asciinema.org/manual/asciicast/v3/), [asciicast v2 format](https://docs.asciinema.org/manual/asciicast/v2/), [Warp command search](https://docs.warp.dev/terminal/entry/), [Atuin manual](https://man.atuin.sh/) |
| Portable terminal themes | iTerm2 plist color presets; kitty `foreground`/`background` and `color0`–`color255`; Ghostty `palette = index=color`, light/dark theme names and separate theme files; Alacritty structured primary/normal/bright/cursor/selection colors; source-specific extended palettes, effects, images and appearance switching. kwiNG imports RGB values at ANSI indices 0–255, edits and persists all 256 slots, and supplies standard xterm cube/grayscale defaults where a source only defines indices 0–15. Ghostty's paired `light:`/`dark:` theme references resolve to two native palettes and follow kwiNG's application appearance setting, with explicit config color overrides applied to both. kitty's `light-theme.auto.conf`, `dark-theme.auto.conf`, and optional `no-preference-theme.auto.conf` load into kwiNG's light, dark, and fallback slots as a validated set. Reviewed kitty profile import can attach a complete inline ANSI palette to a new preset without changing the application palette. Version-19 portable preset JSON embeds referenced custom user/imported palettes with all 256 ANSI slots and optional faint colors; restore remaps colliding IDs and profile sync carries the same palette data. Source-specific selection defaults, effects, images and additional appearance rules still need explicit review and round-trip comparisons. | K13, K14, X04 | [iTerm2 color presets](https://iterm2.com/documentation-preferences-profiles-colors.html), [kitty color table](https://sw.kovidgoyal.net/kitty/conf/), [Ghostty themes and palette](https://ghostty.org/docs/config/reference), [Alacritty colors](https://alacritty.org/config-alacritty.html) |
| Inline graphics and replay | Kitty graphics, iTerm images and Sixel; palette/register defaults; fixed and scrolling modes; cursor wrap and placement; multiplexed passthrough; historical capture limits. | K20, K26, K33 | [XTerm Sixel behavior](https://invisible-island.net/xterm/manpage/xterm.html), [XTerm control sequences](https://invisible-island.net/xterm/ctlseqs/ctlseqs.html), [DEC VT340 Programmer Reference](https://bitsavers.org/pdf/dec/terminal/vt340/EK-VT3XX-GP-001_VT330_VT340_Graphics_Programming_Mar87.pdf), [tmux control mode](https://github.com/tmux/tmux/wiki/Control-Mode), [tmux manual](https://github.com/tmux/tmux/blob/master/tmux.1) |
| Layout, broadcast, and profile safety | Arbitrary splits; saved layout semantics; broadcast recipient state, review and cancellation; profiles as launch recipes; toggleable read-only/input lock; platform summon limits. | K12, K14, K18, K29, K39 | [Terminator docs](https://gnome-terminator.readthedocs.io/en/latest/index.html), [Tilix README](https://github.com/gnunn1/tilix/blob/master/README.md), [Tilix quake mode](https://gnunn1.github.io/tilix-web/manual/quake/), [GNOME Terminal profiles](https://help.gnome.org/gnome-terminal/pref-profiles.html), [Apple Terminal profiles](https://support.apple.com/en-mide/guide/terminal/trml107/mac) |
| Workspaces and persistence | Templates; cross-window grouping; startup commands; saved layouts; session persistence; crash/reboot resurrection; live preview and metadata; quick switching and return-to-previous navigation; partial/failed restore. WezTerm swaps GUI windows to live mux windows, kitty switches between named session files, Zellij previews and resurrects sessions, and Windows Terminal restores window layout on startup. | K11, K12, K29, K33 | [WezTerm workspaces](https://wezterm.org/recipes/workspaces.html), [kitty sessions](https://sw.kovidgoyal.net/kitty/sessions/), [Zellij session manager](https://zellij.dev/documentation/session-manager-alias.html), [Zellij resurrection](https://zellij.dev/documentation/session-resurrection), [Windows Terminal startup](https://learn.microsoft.com/en-us/windows/terminal/customize-settings/startup) |
| Mobile terminal and cross-device continuity | Touch and hardware keyboards; modifier rows; text selection; external displays; app suspension and background limits; SSH/Mosh/Eternal Terminal reconnect; local vs remote files; secure device-bound keys; synchronized hosts, clips and layouts; offline and lost-device recovery. | K16, K28, K31, K34, K45, X06, K49 | [Termux](https://github.com/termux), [Blink Shell](https://blink.sh/), [Prompt 3](https://www.panic.com/prompt/), [Apple platform support](https://help.panic.com/releasenotes/prompt3/) |
| Remote connections and file work | SSH config and jump hosts; multiplexing; RDP/VNC/X11/serial; SFTP; forwarding; host key and identity review; reconnect; transfer queues and conflicts; session log privacy. | K20, K28, K33, K43, X01 | [MobaXterm](https://mobaxterm.mobatek.net/features.html), [Termius](https://termius.com/), [Tabby](https://tabby.sh/), [Remmina](https://remmina.org/remmina-features/), [SecureCRT](https://www.vandyke.com/products/securecrt/key_features.html), [PuTTY 0.84 manual](https://www.puttyssh.org/0.84/htmldoc/Chapter3.html) |
| Extensibility and automation | Action APIs; scripting; plugins; custom matchers; web clients; extension trust, permissions, compatibility, and revocation. | K40, K44, K46 | [kitty kittens](https://sw.kovidgoyal.net/kitty/kittens_intro/), [Zellij features](https://zellij.dev/features/), [iTerm2 Python API](https://iterm2.com/python-api/), [Hyper extension API](https://hyper.is/), [Warp agents](https://docs.warp.dev/agents/) |
| Multi-target and team operation | Broadcast input; session sharing; synchronized configuration; encrypted vaults; collaborator permissions; audit and recovery. | K39, K45, K46 | [kitty kittens](https://sw.kovidgoyal.net/kitty/kittens_intro/), [Termius](https://termius.com/), [Zellij FAQ](https://zellij.dev/faq/), [Warp agents](https://docs.warp.dev/agents/) |
| Graphical and IDE workflows | Inline graphics; file previews; web panes; project/file/line resolution; remote editor support; browser/cloud console context. | K24, K43, K47, X01 | [Wave getting started](https://docs.waveterm.dev/gettingstarted), [Warp SSH support](https://docs.warp.dev/code/ssh-feature-support/), [MobaXterm](https://mobaxterm.mobatek.net/features.html), [Rio features](https://rioterm.com/docs/features) |

## Primary source index

The feature rows above were initially checked against these official product
documents or maintainer repositories on 2026-12-28. OpenSSH identity and
SecureCRT authentication and host-key capabilities were rechecked on
2026-12-30. Unless a release is named, the source is the current documentation
snapshot and does not pin a tested product build.

- WezTerm: [Quick Select](https://wezterm.org/quickselect.html), [workspaces](https://wezterm.org/recipes/workspaces.html), [multiplexing](https://wezterm.org/multiplexing.html).
- WezTerm CLI: [JSON pane listing](https://wezterm.org/cli/cli/list.html).
- kitty: [hints](https://sw.kovidgoyal.net/kitty/kittens/hints/), [kittens](https://sw.kovidgoyal.net/kitty/kittens_intro/), [theme picker](https://sw.kovidgoyal.net/kitty/kittens/themes/), [remote control](https://sw.kovidgoyal.net/kitty/remote-control/).
- Alacritty: [features](https://github.com/alacritty/alacritty/blob/master/docs/features.md) and [official site](https://alacritty.org/) (site showed 0.17.0 on access date).
- foot: [maintainer repository](https://codeberg.org/dnkl/foot) (project server/client mode and keyboard URL hints are documented in its README).
- XTerm: [current manual](https://invisible-island.net/xterm/manpage/xterm.html) and [control-sequence reference](https://invisible-island.net/xterm/ctlseqs/ctlseqs.html). DEC's [VT330/VT340 graphics programmer reference](https://bitsavers.org/pdf/dec/terminal/vt340/EK-VT3XX-GP-001_VT330_VT340_Graphics_Programming_Mar87.pdf) is the source for the 16-entry VT340 color map.
- tmux: [control mode](https://github.com/tmux/tmux/wiki/Control-Mode) and [current manual](https://github.com/tmux/tmux/blob/master/tmux.1).
- Ghostty: [features](https://ghostty.org/docs/features), [shell integration](https://ghostty.org/docs/features/shell-integration), and [1.4.0 release notes](https://ghostty.org/docs/install/release-notes/1-4-0).
- iTerm2: [one-page documentation](https://iterm2.com/documentation-one-page.html), [shell integration](https://iterm2.com/documentation-shell-integration.html), [profile advanced settings](https://iterm2.com/documentation-preferences-profiles-advanced.html), [triggers](https://iterm2.com/documentation-triggers.html), [escape codes](https://iterm2.com/documentation-escape-codes.html), [copy/paste history preferences](https://iterm2.com/3.7/documentation-preferences-general.html), [Python API authentication](https://iterm2.com/python-api-auth.html), and [notifications](https://iterm2.com/python-api/notifications.html). Its documented alert events include silence, activity after idle, session end, bell, long-running commands, posted notifications and progress changes.
- Windows Terminal: [actions](https://learn.microsoft.com/en-us/windows/terminal/customize-settings/actions), [startup](https://learn.microsoft.com/en-us/windows/terminal/customize-settings/startup), [profile bell and scroll-mark settings](https://learn.microsoft.com/en-us/windows/terminal/customize-settings/profile-advanced), and [tips](https://learn.microsoft.com/en-us/windows/terminal/tips-and-tricks).
- WezTerm: [notification handling](https://wezterm.org/config/lua/config/notification_handling.html), [bell events](https://wezterm.org/config/lua/window-events/bell.html), and [toast notifications](https://wezterm.org/config/lua/window/toast_notification.html).
- Yakuake and Guake: [KDE Yakuake feature page](https://apps.kde.org/yakuake/), [Yakuake shortcut setup](https://wiki.archlinux.org/title/Yakuake), and [Guake user manual](https://guake.readthedocs.io/en/stable/).
- KDE and desktop shortcut APIs: [KGlobalAccel](https://api.kde.org/kglobalaccel.html) and [XDG Desktop Portal Global Shortcuts](https://flatpak.github.io/xdg-desktop-portal/docs/doc-org.freedesktop.portal.GlobalShortcuts.html).
- Mobile terminals: [Termux project](https://github.com/termux), [Blink Shell](https://blink.sh/) and [Prompt 3](https://www.panic.com/prompt/) with [Panic release notes](https://help.panic.com/releasenotes/prompt3/).
- Royal TS/X: [Royal TSX features](https://www.royalapps.com/ts/mac/features), [Royal TSX detailed capabilities](https://www.royalapps.com/ts/mac/features-all) and [Royal TS overview](https://docs.royalapps.com/r2023/royalserver/introduction/what-is-royal-ts.html).
- ConEmu: [startup settings](https://conemu.github.io/en/SettingsStartup.html) and [tasks](https://conemu.github.io/en/Tasks).
- Contour: [maintainer releases and feature notes](https://github.com/contour-terminal/contour/releases) and [control API internals](https://github.com/contour-terminal/contour/blob/master/docs/internals/vthost.md).
- Konsole: [KDE app page](https://apps.kde.org/konsole/) (listed 26.08.3 on access date) and [user manual](https://docs.kde.org/stable_kf6/en/konsole/konsole/konsole.pdf).
- GNOME Terminal: [profile management](https://help.gnome.org/gnome-terminal/pref-profiles.html) and [user guide](https://help.gnome.org/gnome-terminal/index.html).
- Terminator: [2.1.1 documentation](https://gnome-terminator.readthedocs.io/en/latest/index.html) and [maintainer docs](https://github.com/gnome-terminator/docs/blob/master/source/preferences.rst).
- Tilix: [maintainer README](https://github.com/gnunn1/tilix/blob/master/README.md) and [quake mode manual](https://gnunn1.github.io/tilix-web/manual/quake/).
- Rio: [feature guide](https://rioterm.com/ja/docs/features) and [changelog](https://rioterm.com/ja/changelog).
- tmux: [control mode](https://github.com/tmux/tmux/wiki/Control-Mode) and [manual](https://libtmux.org/tmux/latest/manual/full/).
- Zellij: [features](https://zellij.dev/features/), [session manager](https://zellij.dev/documentation/session-manager-alias.html), [session resurrection](https://zellij.dev/documentation/session-resurrection.html), and [FAQ](https://zellij.dev/faq/).
- Wave: [getting started](https://docs.waveterm.dev/gettingstarted), [workspaces](https://docs.waveterm.dev/workspaces), and [connections](https://docs.waveterm.dev/connections).
- Warp: [product overview](https://docs.warp.dev/), [command search](https://docs.warp.dev/terminal/entry/), and [agents](https://docs.warp.dev/agents/).
- VS Code: [shell integration](https://code.visualstudio.com/docs/terminal/shell-integration), [terminal basics](https://code.visualstudio.com/docs/terminal/basics), and [advanced terminal sessions](https://code.visualstudio.com/docs/terminal/advanced).
- Tabby: [official feature page](https://tabby.sh/), [documentation](https://tabby.sh/docs/), [SSH profile schema](https://github.com/Eugeny/tabby/blob/master/tabby-ssh/src/api/interfaces.ts), and [configuration defaults](https://github.com/Eugeny/tabby/blob/master/tabby-core/src/configDefaults.yaml).
- Hyper: [official documentation and extension API](https://hyper.is/) and [plugin store](https://hyper.is/plugins).
- Termius: [SSH client and import features](https://termius.com/free-ssh-client-for-windows), [official product page](https://termius.com/), and [API Bridge](https://termius.com/api-docs/).
- MobaXterm: [features](https://mobaxterm.mobatek.net/features.html) and [documentation](https://mobaxterm.mobatek.net/documentation.html).
- SecureCRT: [key features](https://www.vandyke.com/products/securecrt/key_features.html) and [features reference](https://www.vandyke.com/products/securecrt/features.html?print=yes).
- kitty: [remote-control commands and authorization](https://sw.kovidgoyal.net/kitty/remote-control/) and [versioned remote-control protocol](https://sw.kovidgoyal.net/kitty/rc_protocol/).
- WezTerm: [CLI control](https://wezterm.org/cli/cli/) and [Lua event callbacks](https://wezterm.org/config/lua/wezterm/on.html).
- iTerm2: [Python RPC example](https://iterm2.com/python-api/tutorial/example.html) and [subscribe/unsubscribe notifications](https://iterm2.com/python-api/notifications.html).
- Remmina: [features](https://remmina.org/remmina-features/).
- PuTTY: [0.84 usage manual](https://www.puttyssh.org/0.84/htmldoc/Chapter3.html), [0.84 configuration manual](https://www.puttyssh.org/0.84/htmldoc/Chapter4.html), and [privacy considerations](https://www.puttyssh.org/0.84/htmldoc/AppendixI.html).
- Apple Terminal: [macOS Terminal profile guide](https://support.apple.com/en-mide/guide/terminal/trml107/mac).
- Atuin: [official manual](https://man.atuin.sh/).

## Implementation slice: keyboard quick selection

kwiNG now discovers visible URLs, paths, file-and-line references, IPv4
addresses, hexadecimal IDs, up to 16 user-defined regex matches and individual
words. Keyboard labels and search filtering select a candidate. Copy, guarded
**Insert into Terminal**, and explicit **Open Link** remain separate actions;
matching is transient and limited to the current viewport. Remaining K23/K24
work is recorded in the backlog: exact wrapped-cell and copy-format fidelity,
screen-reader qualification, broader remote path resolution and destination
disclosure. This behavior is implemented but is not yet a cross-product parity
claim.

## Implementation slice: timed keyboard modes

WezTerm documents user-defined key tables and a timed leader; kitty documents
multi-key mappings and custom keyboard modes; Zellij divides bindings into
named modes. kwiNG now provides built-in Pane and Tab modes with action
shortcuts editable in the existing keyboard settings, a configurable 250 to
10,000 ms timeout (2,000 ms default), Escape exit, and a visible accessible
mode summary. Mapped actions leave the mode after dispatch; focus loss, tab
change, dialogs that disable terminal actions, and timeout also leave it.
User-created modes can disable their timeout with zero, matching kitty's
no-timeout setting. Reviewed kitty import can opt into named modes, entry
sequences, per-mode or inherited timeout, exit-after-action, and safe terminal,
pane, tab and mode-exit actions; imported modes are scoped to the new launch
profile. The global `map_timeout` also applies to imported multi-key profile
mappings, whose sequence timer restarts as each prefix stroke arrives. All five kitty unknown-key outcomes (beep, ignore, end, pass through, and pass
through then exit) are preserved in the editor and runtime. Unsupported kitty
actions and focus predicates, and timeout values beyond kwiNG's millisecond
timer range, remain visible import omissions.
Unmapped keys continue to the terminal. The defaults are H/J/K/L for pane
focus, Shift+H/J/K/L for resize, R/D for split, M for maximize and X for close;
Tab Mode uses [/] to switch, Shift+[/] to move, T to create, C to close, and E
to rename. Profile terminal maps and named-mode bindings now support explicit
captured physical matching; named-mode physical routes support one-to-four
strokes. Mode-entry sequences also support one-to-four captured physical
strokes. Dead-key presses bypass route matching and replay any pending prefix;
input-method preedit events flush buffered prefixes before passing through;
AltGr's GroupSwitch modifier stays distinct from ordinary Ctrl+Alt. The
settings inspector reports a one-shot press or an opt-in matched press/release
pair. Named-mode bindings can trigger on press or on the matching release;
release bindings consume their press and repeats and cancel on focus change.
The terminal input layer implements kitty-protocol press, repeat, and release
events. Profile-map export/import and encrypted sync are implemented with
field review. App-wide primary and alternate Qt action bindings can now
trigger on press or matching key release; release dispatch consumes repeats
and cancels when focus changes. Headless tests cover settings and dispatch.
Native shortcut qualification remains open.
[WezTerm key bindings](https://wezterm.org/config/keys.html),
[kitty mappings](https://sw.kovidgoyal.net/kitty/mapping/),
[Zellij modes](https://zellij.dev/documentation/keybindings-modes),
[Windows Terminal actions](https://learn.microsoft.com/en-us/windows/terminal/customize-settings/actions).

## Implementation slice: profile-specific terminal key maps

iTerm2 gives each profile its own key mappings that override its global key
table, and kitty supports multi-stroke mappings that send text or key events or
discard a key. kwiNG now lets a user save up to 32 terminal mappings per launch
profile, each with a one-to-four-stroke sequence and one of three actions:
insert up to 512 characters of text without Enter, forward one-to-four terminal
key strokes, or ignore the matched key. Routing follows the focused pane's
profile and refreshes when focus or profile changes. Matching custom-mode routes
take precedence; profile routes are checked before app shortcuts and the
keyboard editor reports matching app or registered desktop shortcuts. Unmapped
keys continue to the terminal. Mappings can be included in portable preset
export/import after explicit review and travel with encrypted profile sync.
One-stroke profile physical matching and
one-to-four-stroke named-mode physical matching use captured native scan codes
and Qt modifier masks. Dead keys do not start or continue shortcut sequences;
IME preedit events flush buffered prefixes before passing through, and
GroupSwitch participates in exact modifier matching so AltGr does not
accidentally activate a plain Ctrl+Alt route. Mode
entries can also use captured one-to-four-stroke physical sequences. The
settings inspector can capture matched press/release phases. Release-triggered
application actions are available in custom named modes and in app-wide Qt
shortcuts, with independent primary and alternate binding choices. These
bindings hold the matched shortcut until key release, consume repeats, and
cancel if focus changes. Profile-specific terminal maps remain press-triggered.
The terminal input layer already emits kitty-protocol press/repeat/release
events when requested by a terminal program. Native app shortcut qualification
and platform route discovery remain open.
[iTerm2 profile key mappings](https://iterm2.com/documentation-preferences-profiles-keys.html),
[WezTerm physical and mapped keys](https://wezterm.org/config/keys.html),
[kitty layout fallback and keyboard mappings](https://sw.kovidgoyal.net/kitty/mapping/),
and [Ghostty key tables and chained bindings](https://ghostty.org/docs/install/release-notes/1-3-0).

## Implementation slice: one-shot key diagnostics

WezTerm's `debug_key_events` logs key presses and explicitly reports
`key_is_down: true` because its debug path only handles presses. kitty's
keyboard protocol can opt in to press, repeat, and release events for terminal
applications. kwiNG's Keyboard settings can capture one non-modifier press, or
hold a one-shot capture until that key's matching release. Both phases are
consumed before an application shortcut or terminal receives them. The
temporary report shows the portable Qt key sequence, Qt key code, native scan
code, native virtual key, native modifier mask, repeat/count/timestamp fields
and Unicode code points; it never shows literal typed text and is not saved.
Auto-repeat phases are consumed without ending the paired capture. This
inspects events at kwiNG's Qt window boundary; it does not add release-triggered
shortcut rules or terminal keyboard-protocol bytes. Raw platform-specific route
ownership and compositor/global shortcut internals also remain outside this
diagnostic. [WezTerm key event diagnostics](https://wezterm.org/config/lua/config/debug_key_events.html),
[kitty keyboard protocol](https://sw.kovidgoyal.net/kitty/keyboard-protocol),
[kitty mapping diagnostics](https://sw.kovidgoyal.net/kitty/mapping/).

## Implementation slice: release-triggered application bindings

The custom named-mode editor lets each action binding run on key press or on
the matching key release. A release binding consumes its matched press and
auto-repeat events, then dispatches once on release. Multi-stroke bindings
wait for the last stroke's release; if focus changes before that release, the
pending action is cancelled instead of being sent to a different pane. The
custom-mode headless application test verifies no action on press or repeat and
one action on release; settings coverage checks that the phase persists. The
app-wide Qt shortcut editor now offers per-binding press or matching-release
triggers, consumes repeated shortcut events and cancels pending actions when
focus changes. Profile-specific terminal maps remain press-triggered; native
event-path qualification remains open.
The terminal input layer already supports the kitty keyboard protocol's
opt-in press/repeat/release reports. [kitty keyboard protocol](https://sw.kovidgoyal.net/kitty/keyboard-protocol).

## Implementation slice: live cross-pane scrollback search

WezTerm's search overlay updates while typing and offers case-sensitive,
case-insensitive, smart-case and regular-expression modes. kitty also supports
searching scrollback through a pager, preserving formatted history for deeper
inspection. [WezTerm searchable scrollback](https://wezterm.org/scrollback.html),
[kitty scrollback search](https://sw.kovidgoyal.net/kitty/conf/#scrollback).

kwiNG searches recent output or full retained history across the current window
or all windows. It supports literal, bounded regular-expression, whole-word,
explicit-case and smart-case matching; command-output ranges; cancellation;
per-pane work limits; exact-cell match previews and selection; and synchronous
removal of private and alternate-screen results. A short input debounce updates
results while typing. Lowercase smart-case queries ignore case, while uppercase
queries match case. Search results stay in memory only while the dialog is open.
Headless tests cover live typing, smart case, multi-window matches, command
ranges, regex filters, cancellation, privacy changes and exact match anchors.
Large-history stress and native accessibility qualification remain open.

## Implementation slice: clipboard history

iTerm2 documents an opt-in disk-backed list of recent copied and pasted text.
kwiNG offers two explicit scopes: per-window memory and shared local disk
history. Both retain at most 20 entries capped at 32,768 characters each. The
disk option is off by default, stores only explicit terminal copy and accepted
paste operations, never polls the system clipboard, and erases saved entries
when disabled. The Clear History action clears both scopes. Private panes never
record or display history; opening one clears that window's transient list and
turns its capture off without affecting another window's saved history. Using
an entry still follows kwiNG's read-only and multiline-paste policy.

## Implementation slice: terminal selection formats

iTerm2 exposes separate **Copy with Styles** and **Copy with Control
Sequences** actions. kwiNG provides both from the Edit menu, terminal context
menu, and action palette. Copy with Styles places styled HTML alongside the
same plain-text value; Copy with Control Sequences generates bounded VT output
for the selected cells while preserving their text and styles. It is generated
from the selection rather than copied from the program's original input bytes.
Headless coverage checks HTML escaping, style markup, VT sequence presence,
plain-text fallback, selection bounds, clipboard notifications, and no-op
behavior when there is no selection.

## Implementation slice: reviewed paced paste

iTerm2 documents separate quick and slow paste rates, with defaults of 1,024
bytes every 10 ms and 16 bytes every 125 ms, plus faster/slower controls for
each mode. kwiNG applies each rate to a session-owned timer and bounds both
values; faster/slower actions are searchable and appear in the Edit menu,
native menu, terminal context menu, and palette. The adjusted rate changes
chunk size and delay during an active transfer. Multiline clipboard data keeps
the existing review, sanitizes and bracket-encodes once, and slow paste stays
cancellable across pane switches. Cancellation closes an already-open
bracketed-paste frame when the PTY is still writable; read-only transition
closes it before input is blocked, and session exit stops further chunks. Slow
paste input is capped at 64 KiB of encoded bytes. **Settings → Behavior →
Paste pacing** stores exact quick and slow chunk sizes and delays, applies
changes to existing sessions and active transfers, and clamps saved values to
bounds (quick: 64–16,384 bytes and 1–250 ms; slow: 1–256 bytes and
1–1,000 ms). Faster/slower actions continue from custom rates by doubling or
halving both dimensions within those bounds. Headless tests cover defaults, exact persistence, session updates, malformed
config, active rate bounds, and ladder adjustment. [iTerm2 hidden settings](https://iterm2.com/documentation-hidden-settings.html)
documents the matching default values.

## Implementation slice: advanced paste conversions

iTerm2 Advanced Paste can choose among pasteboard or history representations,
apply conversions or regular-expression replacement, and edit the resulting
text before sending it. kwiNG's **Advanced Paste** opens a review editor for
clipboard text, with UTF-8 Base64 encode/decode, bounded regex replacement, pretty-printing for valid JSON objects or arrays, explicit tab-to-space conversion, and explicit URL-component encode/decode;
the user can edit the converted text before confirming. **Paste Escaping
Special Characters** prefixes spaces and backslashes, while **Paste File
Base64-Encoded** accepts exactly one local clipboard file up to 16 MiB. A
**Clipboard representation** selector can load current plain text, HTML
rendered as plain text, a file/link list, or a bounded clipboard image serialized
as editable PNG Base64; unsupported binary and app-specific formats are not
sent as raw bytes. **Convert Tabs to
Spaces** replaces each tab with 1–16 spaces (4 by default) in the review text.
An opt-in persistent **Prompt to Convert Tabs to Spaces when Pasting** asks
before normal or slow paste to convert each tab to four spaces, paste unchanged,
or cancel. A selected **Do not ask again** turns that preference off. Both
choices that continue paste return to the existing multiline review and paste
approval path, with the original target pane checked again. A searchable
**Choose from Paste History…** action loads a saved history value into the
editor without pasting it. The history picker uses the existing per-window or
opt-in disk history and refuses private panes. All
resulting text goes through kwiNG's standard paste policy, including multiline
review. Pattern, replacement, representation, input and file sizes are bounded;
invalid Base64, invalid UTF-8 and invalid patterns are rejected. Remaining
gaps include historical tmux graphics reconstruction, richer transforms,
other binary or app-specific clipboard representations, and files larger than
16 MiB. [iTerm2 menu items](https://iterm2.com/documentation-menu-items.html)
documents the source-selection and Paste Selection behaviors behind this
comparison.

## Implementation slice: duplicate pane

Windows Terminal exposes a pane split mode that uses the focused pane's profile
for the new pane. kwiNG now adds **Duplicate Pane** as a searchable and
menu-accessible action. It opens a fresh shell from the active launch preset and
working-directory context, focuses it, and does not clone the process or its
modified environment. The action is disabled for private panes because the new
shell would otherwise be non-private.

## Implementation slice: live pane arrangement presets

kitty documents live Grid, Horizontal, Vertical, Tall, Fat, Stack and arbitrary
Splits arrangements, while Windows Terminal documents directional split and
duplicate actions. kwiNG now provides **Arrange Panes** presets for Columns,
Rows, Grid, Main-left and Main-top. Applying one rebuilds only the split tree
around existing pane and session objects, keeps the focused session selected,
and preserves running processes and retained output. Main-left and Main-top
give the focused pane 60% of the available axis and distribute the remaining
panes evenly across the supporting region. Each arrangement can be assigned in
the global action editor or a user-created keyboard mode. Bounded undo/redo also
restores arrangements, equalization, keyboard or pointer divider edits, and
same-tab moves using the same session objects. Creating, closing or transferring
a pane clears history, so undo never kills or recreates a shell.

kitty supports arbitrary split trees and saved startup sessions; Zellij layouts
are text files, and applying one inside a running session opens new tabs.
kwiNG's **Save Pane Layout as Template** stores only the current split topology,
pane order, and divider ratios. **Saved Pane Layouts** applies that tree to the
current tab's existing panes only when the pane count matches. It never creates
shells or runs commands. The manager can replace a named template or delete it.
The **Stack Panes** action shows one live pane at a time with a horizontally
scrollable, accessible title strip; selecting a title or cycling pane focus
changes the visible session without restarting it. Stacked mode participates in
undo/redo and version-4 templates, portable workspaces and crash recovery.
**Float Pane** moves a live terminal view above its tiled slot, where it can be
moved by its title bar and resized from its corner handle. Floating panes can
be hidden and shown while their processes continue; a pinned pane remains
visible while others are hidden, and **Tile Pane** returns it to the same slot.
The selected floating pane receives a high-contrast outline, and its accessible
description reports its position relative to the workspace so users can tell
which overlapping pane is active.
Version-4 templates and workspace files retain floating geometry, pinned state,
and floating stack membership; version-1 through version-3 layouts still restore
as split or stacked views. Floating stacks merge selected live panes, share a
single position and size, keep separate stack identities, and expose a header
menu for bringing a member forward or removing it from its stack. Stack changes
participate in layout undo/redo and survive portable import and crash recovery.
Malformed trees, repeated pane indices, unsupported versions, out-of-bounds
float geometry, singleton stack identifiers, and mismatched counts are rejected.
Sources: [Zellij floating panes](https://zellij.dev/features/),
[kitty layouts](https://sw.kovidgoyal.net/kitty/layouts/),
[kitty sessions](https://sw.kovidgoyal.net/kitty/sessions/),
[Zellij layouts](https://zellij.dev/documentation/layouts.html). Current gaps
include native platform and assistive-technology qualification. Pane and tab drops now preview their source,
target, and chosen edge in the target half-pane, with an accessible description
announcing the same relation as the pointer changes sides. The headless UI test
checks the pane preview description; WindowManager tests cover pane moves across
tabs and windows.
[kitty layouts](https://sw.kovidgoyal.net/kitty/layouts/),
[Windows Terminal panes](https://learn.microsoft.com/en-us/windows/terminal/panes),
[Zellij pane layouts](https://zellij.dev/features/)

## Implementation slice: duplicate tab

Windows Terminal's Duplicate Tab copies the current profile and directory and
starts a new tab. kwiNG now exposes the same fresh-context workflow through its
existing tab launch path, which carries the current preset, working-directory
context and container. It does not copy the running process or its modified
environment, and it is disabled when the source pane is private.

## Implementation slice: searchable live theme browser

kitty documents a searchable theme picker with recent and user themes, and
Ghostty documents a broad theme catalog plus light/dark scheme pairing.
kwiNG's Appearance settings now browse every installed or imported scheme by
name and show both a compact palette preview and the actual terminal windows
under a temporary preview. **Apply Scheme** commits the choice for the current
system appearance (or the ordinary fallback when the platform appearance is
unknown); **Cancel** clears the temporary override without saving. The eight
most recently applied schemes are kept locally and sorted first. Search text
and preview content are transient; no terminal output or command text is
recorded. The catalog remains limited to schemes installed locally or imported
by the user, so remote catalog discovery and bulk theme-source import remain
open comparisons.

## Implementation slice: cross-terminal theme color import

The Appearance import action accepts native Konsole `.colorscheme` files,
iTerm2 `.itermcolors` property lists, kitty color configuration, Ghostty theme
files (including extensionless files), and Alacritty TOML. Competitor imports
read color data only and create a new kwiNG scheme; they never follow config
includes or execute source configuration. The mapped fields are opaque
foreground/background, selection colors, cursor colors, optional bold
foreground, and ANSI indices 0–255. Ghostty, kitty and iTerm2 indices are
preserved when supplied; missing ANSI 16–255 slots use the standard xterm
6×6×6 color cube and grayscale ramp. Alacritty and other 16-color inputs keep
their 16 source values and receive those standard defaults. The editor exposes
all extended slots behind an explicit checkbox, user schemes persist them in
`[ExtendedColors]`, and the terminal renderer applies indexed colors through
255. Ghostty `theme = light:...,dark:...` configs resolve adjacent, configured,
or installed theme files into two saved palettes; explicit color entries in
the selected config override the corresponding entries in both palettes, then
the saved IDs populate kwiNG's system-appearance pair. The importer reads
color definitions only and does not follow includes or apply source settings
such as opacity. Inputs with malformed or incomplete required colors,
transparent colors, malformed plists, or XML entities are rejected before
saving. These adapters do not yet preserve background images, opacity, effects, font settings or the
source theme's full selection/default semantics. [iTerm2 color presets](https://iterm2.com/documentation-preferences-profiles-colors.html),
[kitty's color table](https://sw.kovidgoyal.net/kitty/conf/),
[Ghostty theme files and palette](https://ghostty.org/docs/config/reference),
and [Alacritty color tables](https://alacritty.org/config-alacritty.html)
document the source formats; the headless application test covers each adapter,
extensionless Ghostty input, incomplete input and XML entity rejection.

## Implementation slice: Windows Terminal built-in schemes

Microsoft Terminal's pinned `defaults.json` defines 16 complete built-in
schemes, even when a user's `settings.json` does not contain those definitions.
kwiNG ships all 16 as stock palettes under `Windows Terminal:` names and
resolves profile-referenced built-in names to those existing palette IDs during
reviewed import. The mapped profile continues to follow its selected source
scheme without creating a second copy or changing the application palette.
Direct profile foreground, background, selection and cursor overrides now derive
a separate scheme from the selected palette; missing profile schemes use the
documented Campbell default. Unfocused profile schemes and color overrides use
independent preset references and follow the active light/dark appearance. The
import review exposes mapped override values and keeps unsupported nested
appearance options listed. Portable preset version 5, preset storage and
profile sync retain the unfocused references. The converted color data is from
Microsoft Terminal revision
[`105bb39c99541ebe0e3a52ba4e8815b6d2bac2b9`](https://github.com/microsoft/terminal/blob/105bb39c99541ebe0e3a52ba4e8815b6d2bac2b9/src/cascadia/TerminalSettingsModel/defaults.json)
under its [MIT license](https://github.com/microsoft/terminal/blob/105bb39c99541ebe0e3a52ba4e8815b6d2bac2b9/LICENSE). Remaining work includes
unresolved custom light/dark schemes; unfocused opacity, backgrounds and
effects; font weights, features and axes; other appearance settings;
advanced profile behaviors; and qualification against later Terminal defaults.

## Implementation slice: reviewed local multiplexer workspace reattachment

kwiNG's pane review can now explicitly attach a selected pane to a discovered
local tmux or Zellij session. The plan names each attachment, and restore
checks all selected sessions before creating any workspace panes. A session
missing during preflight rejects the restore without adding panes. Attaching to
tmux keeps its existing panes and processes. Zellij can restore an exited
session's layout and commands; kwiNG leaves Zellij's default Enter confirmation
in place and never passes `--force-run-commands`. A selected live tmux or Zellij
session also offers a navigable list of its terminal panes, a user-triggered
read-only viewport snapshot capped at 16 KiB, and an explicit **Follow Pane**
mode that polls the selected viewport after each 500 ms interval. Output stays
in memory, and pane or dialog changes stop follow and clear the preview. tmux
captures a pane's visible contents; Zellij lists panes across tabs and dumps
the selected pane's viewport. The live view does not send input. Exited Zellij
session screen previews remain unavailable. Portable workspace import remains
data-only and cannot request a multiplexer command. Remote WezTerm mux domains,
Screen reattachment, native provider streaming, interactive cross-session
preview and switching, mux server lifecycle management, and recovery from a
session exit after preflight remain open K29 gaps. [tmux `list-panes` and
`capture-pane`](https://github.com/tmux/tmux/blob/master/tmux.1), [Zellij
list-panes and dump-screen](https://zellij.dev/documentation/cli-actions),
[Zellij subscribe](https://zellij.dev/documentation/zellij-subscribe), [Zellij
session manager](https://zellij.dev/documentation/session-manager-alias) and
[WezTerm multiplexing](https://wezterm.org/multiplexing.html) document the
provider behaviors behind these comparisons.

## Implementation slice: Sixel protocol boundaries

The bounded Sixel adapter initializes registers 0–15 with the RGB values in
DEC's VT340 default color map, starts extended registers black, and implements
private/shared registers and DECSDM. Fixed-screen Sixel uses the terminal
formatter to replay the glyph at the saved last-column cursor and re-arm an
existing pending-wrap state because libghostty-vt exposes a getter but no
direct setter. The replay is restored relative to DEC origin, horizontal and
vertical margins. Local regression tests cover ordinary wrap and wrap-driven
scrolling at the active bottom margin. Scrolling-mode images retain their
natural raster height and advance with IND through libghostty-vt's active
scrolling region; DECSDM fixed-screen images leave the cursor unchanged. The
XTerm/RLogin `?8452` cursor-to-right mode is tracked, queryable and applied
after the image's last row. Its persisted `sixelScrollsRight` preference and
`?8452` override wrap at the active right margin, resume at the active left
margin, and scroll only the active horizontal and vertical region. Regression
coverage checks all 16 documented VT340 default RGB registers, black extended
registers and DEC's blue-zero HLS hue cycle. Missing HLS/RGB components default
to zero, and a palette-only DCS updates shared registers without placing a
zero-sized image. Images created with shared registers retain their pixel
indices and opacity mask; a later register-only DCS recolors their existing
placements while preserving native placement identity. Indexed rasters survive
terminal checkpoints and are retained under a 32 MiB per-terminal adapter
budget. A tall-image fixture verifies that scrolling advances only inside
configured vertical margins and preserves rows outside the region. Direct
cross-engine DEC/xterm comparisons for palette, margin, wrap, resize and
image-height interactions remain open. tmux copy-mode can reconstruct recent
images only from output observed since control attach:
documented `capture-pane` output contains cell text and optional text
attributes, not historical image payloads, so older graphics need provider
support or a durable stream captured before attachment. See [XTerm's
`sixelScrollsRight` behavior](https://invisible-island.net/xterm/manpage/xterm.html),
the [XTerm control-sequence reference](https://invisible-island.net/xterm/ctlseqs/ctlseqs.html),
and DEC's [VT340 default color map](https://bitsavers.org/pdf/dec/terminal/vt340/EK-VT3XX-GP-001_VT330_VT340_Graphics_Programming_Mar87.pdf#page=49). Sixel pixels retain their register numbers through the complete DCS and resolve against its final palette, so later shared-register changes recolor earlier images as xterm's `privateColorRegisters` behavior specifies. This matches the indexed-pixel behavior described in [Windows Terminal issue 20588](https://github.com/microsoft/Terminal/issues/20588). kwiNG keeps native image placements and cursor state, resolves the retained indexed raster when snapshots are built, and includes those maps in adapter checkpoints.

## Implementation slice: OSC 1337 inline images

iTerm2's [inline image protocol](https://iterm2.com/documentation-images.html)
uses `File` or the chunked `MultipartFile`/`FilePart`/`FileEnd` sequence. It
supports animated GIFs and any image type macOS can display, including PDF and
PICT. kwiNG accepts inline-only transfers and now dispatches known content
signatures to Qt readers for PNG, JPEG, GIF, WebP, BMP, PNM, TIFF, QOI, ICO/CUR,
ICNS, PSD, PCX, SGI, Sun Raster, OpenEXR, Radiance HDR, DDS, JPEG2000, JPEG XL,
AVIF and HEIF. Qt's [image reader](https://doc.qt.io/qt-6/qimagereader.html)
provides PDF and further codecs only when their plugins are installed; PDF uses
the plugin's first page. This avoids loading handlers based on the peer's
filename. Decoded rasters are limited to 1 MiB source bytes, 2048 pixels per
side and two million pixels; the existing animated GIF/WebP path retains its
frame and memory limits. Tests cover core BMP/PPM support, installed codec
plugins, ICNS sizing and oversized-icon rejection, PDF rendering when present,
and cursor preservation.
The terminal accessibility summary reports source pixel dimensions and screen
position for up to three visible graphics and counts the rest. When iTerm
supplies a base64 `name`, kwiNG decodes it within a fixed limit, strips path
components and unsafe control/bidi characters, and reports the resulting
filename as protocol provenance. The filename is not presented as a semantic
description of image contents. Name metadata survives terminal checkpoints
and is rebound to Ghostty's restored native image generation. PICT decoding remains a gap; PDF
availability also varies with the installed Qt plugin set. Non-inline OSC 1337
files enter a reviewed, bounded in-memory queue and are saved only to an explicit
user-selected destination. The optional advertised size remains advisory; receive
limits apply to decoded content. Inline Markdown and UTF-8 text render into
selectable terminal scrollback with headings, emphasis, nested lists, quote bars,
task state, inline and tilde-fenced code, fitted or stacked tables, numbered
footnotes, HTML entities and safe explicit or bare links. JSON, Python, C/C++,
JavaScript/TypeScript, Rust, Go, shell and YAML receive bounded token coloring.
Raw HTML is stripped, and image embeds become ordinary safe links without
fetching image data. The renderer is capped at 256 KiB and 16,384 lines. Non-inline
`File` and multipart transfers expose live received-byte progress, with a
determinate bar when the sender advertises a size and an indeterminate bar
otherwise; cancel, malformed input and session exit remove the in-progress row.
The most recent non-private inline text or Markdown document can also be opened
on demand in a native reader. Markdown reflows to the reader width, `mode=wide`
keeps long rows intact with horizontal scrolling, and a source view is available;
the terminal copy remains selectable. The reader holds at most one document per
window and clears it when its pane becomes private. Remaining document gaps are
automatic proportional layout inside terminal scrollback, grammar-complete
language highlighting and automatic local-image placeholders in terminal scrollback.

## Implementation slice: accessible inline graphics

The terminal's `Accessible.description` now adds a bounded summary of visible
graphic placements: source pixel dimensions and one-based screen position for
the first three, followed by a count of any remaining placements. The summary
updates when placements or their positions change and explicitly states that
the pixels have no semantic text alternative. This gives screen-reader users
spatial context without claiming to recognize image content. A supplied iTerm
filename is shown only as sanitized provenance and remains attached across a
terminal checkpoint. Native Kitty/Sixel graphics have no supplied description
in kwiNG.

## Implementation slice: on-demand inline document reader

The terminal retains the latest supported inline text or Markdown payload for
each window, bounded to 256 KiB. **View Last Inline Document** opens a native
read-only view only when invoked; regular mode wraps, wide mode scrolls
horizontally, and Markdown source can be inspected separately. The terminal
scrollback remains selectable. The owning `TerminalSession` crosses the QML
forwarding layers so private-pane content is rejected and cached content is
cleared when a pane becomes private. File-backed Markdown from an eligible local
session shows local-image placeholders in the reader; selecting one opens a
native preview. Relative paths resolve beside the Markdown source file. Web
image URLs stay links and are never fetched as images. SSH, container and
private sessions cannot resolve local images. Preview reads are bounded to
16 MiB, 2,048 pixels per side and two million decoded pixels, with at most 64
placeholders retained per document.

## Implementation slice: shell command timeline

The timeline accepts OSC 133 and OSC 633 lifecycle markers, including OSC 633 E
command text with the protocol's escaped delimiter/control representation.
Command text is a separate opt-in capped at 4 KiB per result; output is a
separate opt-in capped at 32 KiB. At most 32 in-memory results are kept. Search
matches command text and labels, selected commands can be copied or inserted as
unsubmitted drafts, and prompt navigation moves between shell-marked commands.
Reviewed temporary setup is available for Bash, Zsh, Fish, PowerShell, Nushell
and Elvish. Nushell's native OSC 133/633 integration is enabled by default, with
OSC 7 enabled by default on non-Windows. Elvish exception status remains unknown
because its hook does not provide a portable numeric exit code. These new shell
and OSC 633 paths remain unqualified; parity still requires shell matrix
coverage, command-range anchors, working-directory provenance and verified
status provenance. Active terminal recordings may separately preserve shell
integration data.

## Implementation slice: attention history

iTerm2 documents configurable alerts for bells, activity after silence, session
end, long-running commands and terminal notifications. WezTerm exposes focus-aware
OSC notification policy and pane-specific bell events; Windows Terminal has
separate audible, window and taskbar bell behavior. kwiNG's **Attention History**
collects bell, activity, silence, output-watch, watched process-exit and shell
failure/completion events in a 100-entry per-window memory list. The Command
Timeline can arm a one-shot completion alert for the currently running shell
command or the next command. It handles a command that starts and finishes in a
single PTY read, reports only the shell-reported exit status, and clears when
tracking stops or the pane becomes private. Each history entry stores only event
kind, time and a session UUID; users can return to an open pane, dismiss one entry
or clear the list. Arrow keys move through recent entries and Enter returns to
the selected open pane. Behavior settings filter desktop notifications independently
for bell, activity, silence, output watch, process exit, command failure and
command completion, and can permit delivery while the pane is focused. Filtered
events can still appear in history when the pane is not focused. Cross-platform
notification-delivery qualification remains open.

## Implementation slice: event-based terminal watches

iTerm2's trigger catalog includes prompt detection, command completion with an
exit-code filter, directory changes with an optional path regex, host and user
changes, idle and activity-after-idle, session end, bell, long-running commands,
custom escape sequences, posted notifications, progress changes, job start/end,
and variable changes. kwiNG's reviewed event watch recipes currently support
shell-reported prompt detection, command start and completion, terminal bells,
commands exceeding a configured 1–86,400 second duration, terminal session end,
no-output idle duration, the first terminal output after a qualifying idle
period, posted terminal notifications, and progress-indicator appearance or
disappearance, custom watches for bounded OSC identifiers, and iTerm-style
`OSC 1337;Custom=id=identity:payload` events filtered by the sender identity,
with identity and payload exposed as in-memory last captures, local
foreground-job start/end filtered by exact process name, OSC 1337
`SetUserVar` changes filtered by exact variable key, and shell-reported user
and host changes from OSC 1337 `RemoteHost` or OSC 7 file URLs. Job events use
kwiNG's observed local process ID and name; over SSH this reports the local SSH
client and does not inspect jobs inside the remote shell. Identity events only
reflect terminal-reported values, not verified remote identity. Variable events
discard the base64 value unless an explicitly reviewed notification template requests `{1}`;
then the bounded UTF-8 value and variable key are retained in memory for that action. OSC watches retain at
most 4 KiB of an incomplete body, match across PTY chunks, and accept BEL or
ESC-backslash terminators. The custom escape event identity is the shared
secret from the OSC `Custom` control; recipe filters store that identity, so
keep those recipes private. The last identity/payload capture is in memory and
is cleared with the watch or on private-mode revocation. Idle and
activity-after-idle thresholds use elapsed time since the last terminal output,
with a 1–86,400 second bound. Notification filters
optionally match a bounded regular expression over the parsed title and body;
progress filters choose appeared, disappeared or either transition. Command
completion is filtered by any/success/failure or exact exit status, and OSC 7
working-directory changes accept an optional bounded regex. Each watch is
explicitly added and armed, can optionally request a desktop notification and/or a
labeled local scrollback mark on a regex or event match, and can be one-shot or repeat with the existing cooldown. Every watch can also
use an optional exact, case-insensitive local foreground-process gate. Process
polling runs only while a gated watch or job-start/end watch is armed; on SSH,
the gate sees the local client. Command completion
requires active Command Timeline shell integration; stopping tracking disarms
prompt, command start/completion, long-running-command and session-end watches. Directory
changes depend on an OSC 7 report. Saved
event recipes remain inert, revision-checked and unavailable in private panes.
An optional saved desktop-notification body template supports bounded `{1}`–`{9}`
substitutions from values exposed by the matched event. Users review the
template before arming; captures remain in memory, and the dialog warns that
selected values can appear in system notification history. Regex watches can optionally retain up to 64 sanitized matching stream lines per
pane, each capped at 4 KiB, with a reviewed state and a jump to a local mark
while that scrollback position remains available. Regex and event Send Text
templates create exact in-memory proposals for review. Regex `{0}` is the full
match and `{1}`–`{9}` are capture groups; event `{1}`–`{9}` are the selected
event's available values. A separate click sends the reviewed proposal to its
originating pane, with no Enter appended. Captures and proposals stay in memory,
are excluded from saved recipes, and clear in private mode; ANSI control
sequences are removed. Unreported host/user signals, other session-variable
sources and broader event-capture coverage,
Run Command/Coprocess actions, scheduled actions and durable recovery remain
open K41 work. [iTerm2 trigger documentation](https://iterm2.com/documentation-triggers.html), [iTerm2 escape codes](https://iterm2.com/documentation-escape-codes.html), and [Windows Terminal OSC 9;4 progress sequences](https://learn.microsoft.com/en-us/windows/terminal/tutorials/progress-bar-sequences).

## Implementation slice: saved snippet search and choices

The Draft Command picker filters saved snippets by name, persisted group and up
to eight persisted tags, with a transient case-insensitive search. Command
templates support typed POSIX arguments, hosts, paths, integers, ports,
PowerShell strings, secrets and explicitly accepted raw text. The `choice`
type declares up to 16 `|`-separated values; the first is the default and all
choices are validated before POSIX quoting and exact-text review. Values remain
transient, and completing a template never sends Enter or runs a command.
Template versions and host associations remain open K28 comparisons. [Warp
documents argument defaults and enumerated choices](https://docs.warp.dev/knowledge-and-collaboration/warp-drive/workflows/).

## Implementation slice: operation-scoped automation grants

kitty documents remote-control passwords scoped to selected actions and can
request user approval; iTerm2's Python API is disabled until enabled in settings
and requires a cookie by default. kwiNG keeps same-user read-only session
discovery available, and adds a named `focusSession` grant under **Settings →
Automation**. Each grant creates a 256-bit token, shows it once, stores a salted
SHA-256 digest, and can be revoked. The CLI reads the token from
`KWING_AUTOMATION_TOKEN`; D-Bus and native activation accept the same token on
the focus operation. Legacy focus methods stay discoverable but no longer
change focus without a grant. Per-client identity prompts, scopes beyond focus,
request cancellation for future long operations, and Windows/macOS runtime
qualification remain open comparisons. [kitty remote-control permissions](https://sw.kovidgoyal.net/kitty/remote-control/)
and [iTerm2 API security](https://iterm2.com/python-api-auth.html) document the
competitor authorization models behind this slice.

## Implementation slice: reviewed live keyboard broadcast

iTerm2 provides broadcast domains for panes in a tab or window, while
Terminator separates receiver groups from the broadcast switch and warns that
hidden panes can still receive input. SecureCRT provides immediate character
delivery as well as a command window for composed input. kwiNG keeps one-shot
paste and reviewed submit, and adds a separate live mode for explicitly chosen
local idle shells. Starting shows the exact pane IDs and directories. Each key
is encoded using each recipient terminal's current keyboard mode; every event
rechecks the entire recipient set and stops on privacy, process, foreground,
or revision drift. Pause freezes delivery, checked panes can be excluded while
paused, and Escape or the visible stop control ends the mode. Local broadcast
is limited to idle shells; Enter and control/alt/meta shortcuts reach the
reviewed set, then end broadcast before another key can reach a command or
foreground program. SSH targets are a separate opt-in allowlist and second
review. The preview shows the SSH account, original and resolved host, and
port from local SSH configuration; it does not verify the connected server's
identity. The current terminal API does not expose a verified remote working
directory. Each key rechecks the current SSH process and configured destination
fields. Private and read-only panes stay excluded. Remote foreground commands
cannot be inspected, so the review warns that a key may control a remote program
or answer a password prompt. A headless localhost SSH test verifies delivery,
required confirmation and read-only drift; transport loss and platform-specific
keyboard input remain qualification work. [iTerm2 broadcast domains](https://iterm2.com/python-api/broadcast.html),
[Terminator's grouping behavior](https://gnome-terminator.readthedocs.io/en/latest/grouping.html),
and [SecureCRT's command window](https://www.vandyke.com/support/tips/chatsendcom.html)
document the comparison.

## Remaining research queue

This first pass is not the 141-profile inventory. Continue with exact releases,
platform editions, plugins and official docs for Terminal.app, xterm, Hyper,
Terminator, Tilix, GNOME Console, PowerShell/Windows shell workflows, OpenSSH
clients, serial consoles, additional IDE terminals, and mobile clients. Recover
the prior profile matrix if available; otherwise reconcile identities, add each
behavior with a unique requirement ID, and publish verified/missing/blocked
counts by platform as required by the full-scope plan.


## Implementation slice: Windows Terminal desktop wallpaper

Windows Terminal's `backgroundImage: "desktopWallpaper"` source is retained by
reviewed import and portable preset data. Focused and unfocused panes resolve
the source through the existing KDE Plasma wallpaper catalog for the window's
current screen; wallpaper and slideshow updates flow through the catalog's
change notification. Import review reports the source as supported instead of
listing it as omitted. This implementation is qualified to Plasma desktops;
source discovery on other desktop environments remains open. `ms-appdata`
Local and Roaming URIs resolve inside the adjacent Windows Terminal package
storage when those referenced files accompany `settings.json`; missing files
remain visible as import omissions.
[Windows Terminal appearance settings](https://learn.microsoft.com/en-us/windows/terminal/customize-settings/profile-appearance)

## Implementation slice: Windows Terminal tab color

The Windows Terminal profile `tabColor` value accepts `#rgb` and `#rrggbb`.
kwiNG preserves the value through reviewed profile import, local preset storage,
portable export/import and ProfileSync schema v12. Preset settings expose the
value directly; each tab renders it as a narrow color marker while keeping the
desktop's native tab surface. Profile sync validates the supported color forms
and migrates older appearance documents with an empty tab color.
[Windows Terminal appearance settings](https://learn.microsoft.com/en-us/windows/terminal/customize-settings/profile-appearance)

## Implementation slice: Windows Terminal profile title policy

`tabTitle` supplies a profile's initial title. `suppressApplicationTitle`
keeps that profile title when the terminal program sends title changes. kwiNG
reviews both settings during profile import and carries them through local
preset storage, portable export/import, and ProfileSync schema v15. Preset
settings expose both values; the tab and window title paths honor the profile
policy while still allowing an explicit user custom title. Profiles imported
from older preset versions receive an empty title and the default unsuppressed
behavior. Windows Terminal also allows a `newTab` or `splitPane` action to
override `suppressApplicationTitle`. kwiNG now supports a per-launch override
through `--title-policy inherit|allow|suppress`, including new-tab and split
launches; the default continues to inherit the preset policy.
[Windows Terminal general profile settings](https://learn.microsoft.com/en-us/windows/terminal/customize-settings/profile-settings)
[Windows Terminal advanced profile settings](https://learn.microsoft.com/en-us/windows/terminal/customize-settings/profile-advanced)

## Implementation slice: Windows Terminal hidden profiles

Windows Terminal's profile `hidden` flag removes a profile from the profile
list while keeping it in settings. kwiNG carries this value through reviewed
import, local preset storage, portable files, and ProfileSync schema v15. Hidden
presets remain available in preset management and explicit launches, while new
session menus and the action palette omit them. The preset editor lets users
change visibility after import.
[Windows Terminal profile settings](https://learn.microsoft.com/en-us/windows/terminal/customize-settings/profile-settings)

## Implementation slice: Windows Terminal acrylic material

Windows Terminal's focused `useAcrylic` and `unfocusedAppearance.useAcrylic`
settings import as inherited, acrylic, or plain states. Presets persist both values
through KConfig v16, portable schema v16, and ProfileSync v16; the editor exposes
focused and unfocused controls, and review no longer lists these fields as
omitted. The main window builds compositor blur regions from the visible terminal
area of each pane, using focused or unfocused opacity and material settings.
Compositors that support region blur get per-pane acrylic; compositor rendering
remains platform-dependent.
[Windows Terminal profile appearance](https://learn.microsoft.com/en-us/windows/terminal/customize-settings/profile-appearance)

## Implementation slice: Windows Terminal retro CRT effect

Windows Terminal's built-in `experimental.retroTerminalEffect` imports as a
focused and unfocused tri-state profile choice. Presets retain both choices
through KConfig v17, portable schema v17, and ProfileSync v17; the editor exposes
the two states. The terminal pane applies a restrained scanline overlay and soft
focus treatment without intercepting input. A searchable, checkable **Toggle CRT Effect** action temporarily overrides the active pane and returns to its preset state on the next toggle or when the effect settings change. Custom `experimental.pixelShaderPath`
and `experimental.pixelShaderImagePath` files remain unsupported and are listed
in the import review.
[Windows Terminal profile appearance](https://learn.microsoft.com/en-us/windows/terminal/customize-settings/profile-appearance)

## Implementation slice: Windows Terminal window-spanning profile background

Windows Terminal's root-level `experimental.useBackgroundImageForWindow` is
available as the Appearance setting **Expand the focused profile image across
all panes**. When enabled and the selected profile has a usable image, kwiNG
renders that image beneath the whole window using the profile's opacity,
alignment and stretch mode, and keeps terminal pane backgrounds transparent to
reveal it. Turning the setting off restores each pane's own profile image. The reviewed Windows Terminal import presents the root-level setting separately from per-profile appearance and applies it app-wide only when explicitly selected.
[Windows Terminal appearance settings](https://learn.microsoft.com/en-us/windows/terminal/customize-settings/appearance)

## Implementation slice: Windows Terminal tab width mode

Windows Terminal's root `tabWidthMode` supports `equal`, `titleLength`, and
`compact`. kwiNG exposes these in Appearance for top and bottom tab rows: equal
shares available width across tabs, title length sizes each tab to its label
and controls, and compact reduces inactive tabs to their profile or terminal
icon while leaving the active tab expanded. The left sidebar keeps its uniform
row width. Overflow continues to use the existing scroll controls. Reviewed
Windows Terminal profile import presents the root-level mode as a separate
app-wide choice and applies it only after a successful, revision-checked import.
[Windows Terminal appearance settings](https://learn.microsoft.com/en-us/windows/terminal/customize-settings/appearance)

## Implementation slice: Windows Terminal new tab position

Windows Terminal documents root `newTabPosition` values `afterCurrentTab` and
`afterLastTab`, with new tabs inserted beside the selected tab or at the end
of the row. kwiNG exposes the policy in Appearance and applies it to default
tab creation; explicit-position restores and reordering keep their requested
index. The current kwiNG default remains after the selected tab. Reviewed
Windows Terminal import shows the root policy as a separate app-wide choice
and only applies it after a successful source-revision check. Windows Terminal
defaults to `afterLastTab`; kwiNG keeps its existing after-current default for
new installations and presents the imported source default for review when the
field is omitted.
[Windows Terminal appearance settings](https://learn.microsoft.com/en-us/windows/terminal/customize-settings/appearance)

## Implementation slice: Windows Terminal full-screen tab visibility

Windows Terminal's root `showTabsFullscreen` setting defaults to hiding tabs
in full screen and can keep them visible. kwiNG follows that behavior with an
Appearance checkbox; when enabled it keeps the tab row available even when the
single-tab auto-hide preference is active. Reviewed import presents the root
boolean separately and applies it only after the selected profile has imported
successfully against the reviewed file revision.
[Windows Terminal appearance settings](https://learn.microsoft.com/en-us/windows/terminal/customize-settings/appearance)

## Implementation slice: Windows Terminal multi-tab close confirmation

Windows Terminal's root `confirmCloseAllTabs` setting asks before closing a
window with more than one tab and defaults to true. kwiNG has an independent
Behavior preference for this guard; closing a multi-tab window prompts once,
and choosing **Do not ask again** disables this specific guard. The existing
running-command confirmation remains independently configurable. Reviewed
Windows Terminal import validates the root boolean, offers the documented true
default when it is absent, and applies the selected value only after the
profile import succeeds against the reviewed file revision.
[Windows Terminal appearance settings](https://learn.microsoft.com/en-us/windows/terminal/customize-settings/appearance)

## Implementation slice: Windows Terminal always-on-top mode

Windows Terminal's root `alwaysOnTop` setting keeps terminal windows above
other desktop windows and can be toggled by an action. kwiNG stores the
preference and applies the native topmost hint to existing and newly created
terminal windows; **View → Always on Top** and the action palette toggle it for
all kwiNG windows. Reviewed import validates the root boolean, shows the
documented false default when absent, and applies an opt-in choice only after
the selected profile imports successfully against the reviewed file revision.
Platform window managers may apply their own stacking policy.
[Windows Terminal appearance settings](https://learn.microsoft.com/en-us/windows/terminal/customize-settings/appearance)

## Implementation slice: Windows Terminal title-bar terminal title

Windows Terminal's root `showTerminalTitleInTitlebar` defaults to true and
shows the selected tab's title; false shows the application name instead.
kwiNG adds a persistent Appearance preference that shows its active tab title
or a static **kwiNG** title. When active terminal titles are enabled, the
existing application-title preference still chooses whether a pane's
application title can replace its tab title. Reviewed import validates the
root boolean, shows the documented true default when absent, and applies it
only after the selected profile imports successfully against the reviewed
file revision.
[Windows Terminal appearance settings](https://learn.microsoft.com/en-us/windows/terminal/customize-settings/appearance)

## Implementation slice: Windows Terminal profile icons

Windows Terminal profile icons accept a local image path or an emoji and are
shown in tabs, the new-tab dropdown, jumplist, and tab switcher. kwiNG imports
local image paths (including adjacent `ms-appdata` assets) and emoji, retains
them in local presets, portable files, and ProfileSync schema v15, and exposes
the value in preset settings. Image icons render in tabs and launch menus;
emoji render as text. Built-in `ms-appx` stock icon resources remain unsupported
because Windows Terminal documents those paths as internal implementation
details. [Windows Terminal profile settings](https://learn.microsoft.com/en-us/windows/terminal/customize-settings/profile-settings),
[Windows Terminal profile appearance](https://learn.microsoft.com/en-us/windows/terminal/customize-settings/profile-appearance)
