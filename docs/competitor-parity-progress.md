<!-- SPDX-FileCopyrightText: 2026 SnapeTech contributors
     SPDX-License-Identifier: CC0-1.0 -->

# Competitor parity implementation progress

See the [full-scope engineering plan](full-scope-plan.md) and [capability backlog](capability-backlog.md) for delivery order, remaining work and acceptance tests.

## Contents

- [Implemented in this series](#implemented-in-this-series)
- [December 30 reviewed clipboard image representation](#december-30-reviewed-clipboard-image-representation)
- [December 29 appearance parity continuation](#december-29-appearance-parity-continuation)
- [December 29 preset menu folders and ordering](#december-29-preset-menu-folders-and-ordering)
- [49-area checklist (original implementation snapshot; continued below)](#49-area-checklist-original-implementation-snapshot-continued-below)
- [Qualification boundaries](#qualification-boundaries)
- [December implementation batch: qualification boundary](#december-implementation-batch-qualification-boundary)
- [Late December follow-up: implemented vs external qualification](#late-december-follow-up-implemented-vs-external-qualification)
- [December 24 continuation](#december-24-continuation)
- [December 24 code-level continuation](#december-24-code-level-continuation)
  - [Signed extension host actions](#signed-extension-host-actions)
  - [Native cloud resource explorer](#native-cloud-resource-explorer)
  - [Cross-platform console and IDE transports](#cross-platform-console-and-ide-transports)
  - [Read-only graphical replay and sharing controls](#read-only-graphical-replay-and-sharing-controls)
  - [Optional embedded vendor web console](#optional-embedded-vendor-web-console)
  - [Shell command timeline integration](#shell-command-timeline-integration)
  - [Local-first troubleshooting](#local-first-troubleshooting)
  - [Local relay administration](#local-relay-administration)
  - [Workflow help refresh](#workflow-help-refresh)
- [December 24 qualification evidence](#december-24-qualification-evidence)
  - [Native full-history multi-window search](#native-full-history-multi-window-search)
  - [tmux native control workspace](#tmux-native-control-workspace)
  - [Persistent action palette favorites](#persistent-action-palette-favorites)
  - [Saved serial framing profiles](#saved-serial-framing-profiles)
  - [Persistent reviewed output-watch recipes](#persistent-reviewed-output-watch-recipes)
  - [Structured retained-output and selection export](#structured-retained-output-and-selection-export)
  - [December 24 incremental runtime qualification](#december-24-incremental-runtime-qualification)
- [Residual product scope before advanced workflow continuation (historical snapshot)](#residual-product-scope-before-advanced-workflow-continuation-historical-snapshot)
- [December 24 advanced workflow continuation](#december-24-advanced-workflow-continuation)
  - [Remaining acceptance boundaries](#remaining-acceptance-boundaries)
- [Reviewed execution, tmux copy mode and startup follow-up](#reviewed-execution-tmux-copy-mode-and-startup-follow-up)
  - [Measured Linux performance evidence](#measured-linux-performance-evidence)
  - [Qualified implementation revision](#qualified-implementation-revision)
  - [Dependency, compensation and segmented output continuation](#dependency-compensation-and-segmented-output-continuation)
  - [Accessibility and discoverability source pass](#accessibility-and-discoverability-source-pass)
  - [December 24 — typed runbooks, frame reuse and tmux protocol follow-up](#december-24-typed-runbooks-frame-reuse-and-tmux-protocol-follow-up)

## Implemented in this series

- **Find an action:** Ctrl+Shift+P searches the actual configurable actions, including their contextual availability, current toggle state, shortcut and preset actions. Dispatch reuses the existing action and confirmation paths.
- **Find a pane:** search individual panes by title, host and directory; select with a stable session UUID rather than a tab number. Session Details exposes local process and SSH-client metadata without claiming verified remote identity.
- **Draft Command:** editable 16 KiB local draft; explicit Copy Only or Paste Reviewed Text, no implicit Enter; stable destination UUID, read-only and full-screen guards; hidden control-character rejection; local named snippets with persistent groups and tags, search across name/group/tags, explicit replacement/removal and no implicit capture.
- **Workspaces:** named layout trees preserve profile IDs, tabs, pane ratios and pane titles; preview fresh local shell launches and explicitly accept missing-path/profile or former remote/container substitutions. The document revision is checked before reopening. Old single-layout files remain readable. Private panes block layout saves.
- **Workspace sets and crash recovery:** each open window maintains a versioned, size-bounded crash checkpoint, and two or more regular windows also maintain a bounded grouped checkpoint. The picker saves and reviews named sets and can restore a recovered group together, including each window's tab/split layout, active selections, geometry and normal/maximized/full-screen state. Portable multi-window templates export all window layouts while omitting screen position and window state; import validates and sanitizes every pane, reviews missing paths and presets, checks the destination revision, and saves the set without opening shells. Live groups offer an explicit, one-pane-at-a-time preview of up to 8,192 characters of recent retained text; private and alternate-screen panes are excluded, preview is cleared when the dialog closes, and the source sessions keep running. Restore opens fresh local shells; missing paths and presets require explicit fallback acceptance. Switching workspace groups hides the previous windows while preserving their exact terminal sessions and processes; the picker returns to hidden groups, and **Switch to Previous Workspace** toggles the last two groups. Quick terminals are excluded. Any private pane in a regular window disables grouped recovery, and no command, output, process or remote session is replayed by a saved-layout restore. Window placement is compositor-dependent. Reviewed reattachment to persistent multiplexers and stress tests remain open K29 gaps.
- **Find Across Panes:** explicit bounded recent snapshots, literal case and whole-word filters, preview grouped per pane, return to its regular Find bar. Screens in alternate mode and private panes are excluded. Up to 16 panes, 256 rows and 128 KiB per pane, with a time budget.
- **Watches:** existing continuous activity and silence monitoring plus one-shot variants which disarm after their first event.
- **Private workspace panes:** exclude from workspace output search, group input and layout saves. The independently added desktop automation interface also excludes private panes. This does not change shell history, the clipboard, program output, system logs or the visibility of the current terminal screen.
- **Selected pane input:** explicit one-time, single-line paste to at most 16 known local idle shells, no automatic recipients, no Enter or continuous keyboard mirroring. Reject stale context, unknown foreground process, remote/container, private, read-only or full-screen targets. PTY writes are not transactional; report accept/reject counts.
- **Connections:** local named SSH destinations and literal top-level Host names from the user's OpenSSH config. SSH, SFTP console, Mosh, loopback-only local SSH tunnels and SOCKS proxies delegate authentication and routing to installed programs. No passwords, key material or remote commands are stored in these bookmarks.
- **Console tools:** exact-name tmux attach / explicit create-if-missing; Linux serial-device listing and picocom launch with a recognized character device and current permissions. Missing client programs are surfaced rather than installed automatically.

- **Record and replay:** consent-based incoming-output capture with pane recording/paused cues, 8 MiB per recording, 128 MiB aggregate reservations, bounded events/duration and owner-only atomic local files. Pause skips output and starts a fresh replay screen on resume. Seek and play in a standalone emulator with no PTY or clipboard-write handler. Playback now includes styled graphical viewport and accessible text; see the later replay entry for details.
- **Pane bookmarks and process-exit watch:** named retained-grid positions with optional in-memory notes, jump/edit/remove, expiry on history clear/reset/reflow, and removal when private mode is enabled. One-shot any/success/failure process-exit watches keep a matching exited pane open for review. These are terminal-process exit statuses, not status for every interactive shell command.
- **Typed command templates:** prompt once per unique parameter; POSIX argument/path quoting; strict host and 1–65535 port validation; integer validation; masked ephemeral secret values and explicit raw-text acknowledgement. Separate template and exact expanded-text review; no automatic Enter or persistence of entered values.
- **Local files:** bounded directory browsing and filtering, local/remote context cues, hidden entries, path copy and fresh local shells. Preview regular UTF-8 files up to 128 KiB; explicit edit/replace with byte-revision checks, atomic save and preservation of BOM and uniform CRLF. Symlink files, special files, binary files and unsupported encodings are not previewed/edited.
- **Output watches:** up to eight in-memory literal or regex stream rules per pane, sample dry run, one-shot or five-second repeating alerts, bounded cross-chunk overlap and counts/last match. Regex defaults to line-end matching and can opt into one instant match per physical line before newline; line and batch checks stay bounded. Rules only request attention; no arbitrary command execution or transcript export. Private mode removes them.
- **Workflow transfer:** versioned portable snippet and SSH destination documents, explicit destination, reviewed incoming/existing values, no default selections, conflict consent and source/destination revision checking. No automatic launch or cloud sync. Portable named layouts are also importable/exportable with a review and explicit replacement, with unknown fields omitted from the imported layout.
- **Workspace customization:** choose a different existing directory or preset, or skip individual panes. Empty split branches collapse; the planned layout and current substitutions are previewed and revision-checked before any fresh shell is launched.
- **Local system overview:** explicit local memory, volume, load and architecture snapshot, bounded current-user Linux process list with parent PID, memory and pane relevance, and copyable summary omitting host name, paths, process names, command lines and environment. This is not a remote dashboard or live sampling.
- **Console refinements:** tmux discovery via an asynchronous, bounded local client query; serial device refresh with baud/data bits/stop bits/parity/flow selection; opt-in unencrypted Telnet client. Static literal SSH Include files are indexed with depth, file, byte, glob and cycle limits; dynamic tokens and Match execution are not evaluated.
- **Discovery and help:** action search ranking, transient palette recency, search synonyms, specific context-disabled reasons, searchable tool usage and consent notes, and direct links to the same real actions. The file browser, portable workflow review and help adapt their layouts for narrower windows.

- **Tab organization:** protected pinned tabs remain at the start of the strip; named groups, stable tab selection and explicit title/group sorting preserve session identity. Saved layouts retain pins and groups. A bounded per-window recent-close list reopens only fresh local system-shell layouts, never a previous command, remote/container connection, environment or private pane.
- **Managed SSH tunnels:** separate window-owned OpenSSH control masters for loopback local, SOCKS and reverse forwarding. The provider must accept the forwarding request before it is marked established; stop, failure details and removal are explicit. Noninteractive authentication and already trusted host keys are required. Reverse forwarding requires specific acknowledgement; server binding policy still applies. Establishment is not a service reachability guarantee.
- **Graphical remote files:** KIO SFTP directory browsing with explicit user/host/port, bounded listings, text preview, hidden-file control and filter, reviewed regular-file uploads/downloads, progress/cancel and refusal of destination conflicts. Regular transfers refuse existing destinations; reviewed folder manifests and an explicitly confirmed remote text replacement now exist. Symlink entries and nontext previews are excluded. KIO supplies host-key and authentication handling; SSH aliases/config behavior can differ from the OpenSSH client.
- **Command timeline:** opt-in shell-emitted OSC 133 result tracking with reported status, elapsed time, user labels, filters and a next-failure watch. Optional bounded output preview (32 KiB each, at most 32 in-memory results) uses isolated text replay. Stop, clear/reset and private-pane state enforce the recording boundaries; no command text is inferred or persisted. Includes a reviewed copy-only temporary Bash integration example. Programs can emit semantic markers, so these are not authenticated process exit codes.
- **Portable presets:** reviewed import of portable JSON and legacy presets, deliberate inclusion of executable command/directory/container fields, conflict refusal, revision checks, and atomic owner-only local saves. Environment entries are never transferred. Import does not launch a session. This is not a complete settings export.
- **Remote Linux System:** authenticated read-only OpenSSH query for bounded memory, root-volume, load, uptime, architecture/kernel data and, if opted in, current remote user's process names. Explicit 15-second refresh while the dialog is open; a failed query stops periodic refresh. No arbitrary process commands, logs or privileged actions.
- **Quick terminal:** reusable compact terminal accessible by an action or standalone `--summon` invocation. While kwiNG is running on KDE Plasma, a saved F12 global shortcut is configurable in System Settings; other desktops can bind the CLI action, which can also launch kwiNG when closed. New windows can target the active window's display, pointer display or primary display, with configurable width and height percentages plus optional hide-on-focus-loss. Repeated summon preserves the existing PTYs and toggles activation/minimization. X11 initial placement is screen-top; Wayland initial placement and activation remain compositor-controlled.
- **SSH key agent:** public fingerprint listing via installed `ssh-add` and explicitly reviewed add/remove, optional lifetime/per-use confirmation and shared-agent lock/unlock in a private terminal. No passphrase, private key or vault record is stored by kwiNG. Agent support varies; this is not an application lock or keychain.

## December 30 reviewed clipboard image representation

iTerm2 Advanced Paste supports choosing among clipboard representations and
applying text conversions. kwiNG exposes a clipboard image as an explicit
**Image as PNG Base64** representation. It serializes the raster to editable
text, with limits of 2,048 pixels per side, 2,097,152 pixels, 16 MiB decoded
image memory, 3 MiB PNG bytes and 4 MiB review text. The dialog also has URL
component encode/decode. The decoder rejects incomplete or invalid percent
escapes and invalid UTF-8. iTerm2 documents built-in modifiers such as Base64
but does not specify this exact URL-component pair; kwiNG treats it as an
additional conversion. Every result uses the existing paste review and target
checks. Headless tests verify PNG round-trip pixels, dimension/pixel limits,
decoded memory, PNG and review-size limits, unsupported binary refusal, URL
Unicode round trips, malformed escapes and invalid UTF-8. Arbitrary binary MIME
formats and historical tmux graphics reconstruction remain open.

## December 29 appearance parity continuation

- Added the Windows Terminal root `useAcrylicInTabRow` choice to persistent
  Appearance settings. It gives the toolbar/tab row a 50%-opaque background and
  adds the visible row rectangle to the existing desktop-compositor blur
  region. The effect updates in open windows. Reviewed profile import validates
  the boolean, shows Microsoft's false default when omitted, and applies only
  after the selected profile imports at the reviewed source revision.
- Added reviewed root `alwaysShowTabs` handling by mapping it to kwiNG's
  existing inverse auto-hide preference only when the source uses a separate
  title bar. Import shows the documented true default, reports malformed
  values, and leaves the choice unchecked until the user explicitly applies
  it. Microsoft documents that this setting has no effect while
  `showTabsInTitlebar` is true, so that unsupported merged-title-bar mode is
  reported without applying an unrelated kwiNG setting.
- Windows Terminal documents both defaults and the 50% tab-row opacity in its
  [appearance settings](https://learn.microsoft.com/en-us/windows/terminal/customize-settings/appearance).
- The full headless build passed. `terminalpresetstest`,
  `terminalsettingstest`, `application-windowsTerminalPresetImportReview`,
  and `windowmanager-tabRowAcrylicMaterial` passed with Qt offscreen.

## December 29 preset menu folders and ordering

- Presets can now be assigned to persistent nested menu folders from
  **Manage Presets**. Both the custom New Tab menu and the platform-native menu
  render those folders; ungrouped presets remain at the top level and hidden
  presets remain omitted. Folder metadata is app-wide and does not change the
  profile's launch recipe.
- **Move up** and **Move down** set persistent menu order. Existing entries
  without saved ordering keep their catalog order; newly created presets are
  appended until the user reorders them. Folder submenu order follows the first
  visible preset assigned to each folder.
- **Show a divider before this entry** stores a separator with its preset. In a
  folder, the first preset's separator appears before the folder; separators on
  later presets appear inside that folder. Both custom and native menus follow
  the preset's current position.
- **New tab menu icon override** changes only the icon shown in the menu and
  leaves the launch preset's profile icon intact. Text icon names and supported
  local image paths use the same menu item rendering as the preset icon.
- **Folder icon** sets one shared icon for a nested menu folder. Both custom
  and platform-native folder menus render icon names and supported local image
  paths; clearing it restores the platform's default folder icon.
- **Folder behavior** supports persistent folders with no presets, keeps them
  visible by default, and lets the user remove empty leaf folders. A folder can
  also be hidden when empty or inline its only visible entry in the parent
  menu. Folder settings are independent from preset assignment and apply to
  custom and platform-native menus.
- Windows Terminal documents a configurable new-tab menu with profile,
  folder, separator, match-profile, remaining-profile, and action entries in
  its [appearance settings](https://learn.microsoft.com/en-us/windows/terminal/customize-settings/appearance).
- Reviewed `newTabMenu` import now preserves the ordered tree, nested folders,
  separators, icons, and the `allowEmpty`/`inline` folder semantics. Exact
  `matchProfiles` and source-order `remainingProfiles` entries expand from the
  reviewed settings snapshot. Each source profile can map to any visible
  kwiNG preset, with exact-name matches selected automatically. Unresolved
  profile references and action definitions block the import.
- Simple no-argument action aliases map automatically. Other referenced
  actions can map to 86 existing kwiNG actions in the review dialog. Exact pane
  split, focus, resize, find-next/previous and scrollback-clear parameters also
  map automatically when the source uses supported values without extra
  options. A bounded `sendInput` payload is shown as escaped text and sent to
  the reviewed current pane only after an explicit click, with no Enter added.
  Other custom launch parameters and multi-command `wt` sequences remain open.
  The no-index `closeOtherTabs` and `closeTabsAfter` actions use batch close
  confirmation for running commands and multiple tabs, preserve pinned tabs,
  and leave the active tab open. Index-specific close commands remain open.
  Dynamic profile groups remain a reviewed snapshot and do not refresh live. [Windows Terminal action
  definitions](https://learn.microsoft.com/en-us/windows/terminal/customize-settings/actions)
  cover additional parameters and command-line sequences that need richer
  local target behavior.

See [Workspace tools](workspace-tools.md) for usage. The separate [desktop automation guide](automation.md) documents local discovery, focus and CLI launching.

## 49-area checklist (original implementation snapshot; continued below)

| ID | Area | Status in this series | Outstanding work |
|---|---|---|---|
| K01 | Rendering and process cost | Existing renderer | Reproducible cold-start, idle and throughput benchmarks; profiling and budgets; hardware matrix. |
| K02 | Text, fonts and input methods | Existing font controls | IME, grapheme, ligature, bidi, font fallback and keyboard-layout qualification. |
| K03 | Terminal compatibility and recovery | Existing libghostty-vt | Protocol fixtures, DECRQSS/OSC compatibility, malformed/large stream recovery and long-running PTY tests. |
| K04 | Accessibility | Accessible labels and standard controls in new dialogs | Full keyboard navigation and screen reader/AT-SPI qualification, contrast and focus audits. |
| K05 | Input, clipboard and privacy | Reviewed paste, private panes, explicit recording consent, ephemeral template values | Secret detection/redaction, clipboard policies, remote consent and platform qualification. |
| K06 | Session diagnostics | Session Details, local resource/process snapshot, redacted summary; authenticated remote Linux snapshot | Deeper process tree, more remote operating systems, live qualification and richer provider diagnostics. |
| K07 | Embedding/KPart | Existing project architecture | Embedded workflow tool APIs, host integration and KPart tests, no forced desktop UI. |
| K08 | Action discovery | Real action palette, ranking, transient recency, synonyms, contextual disabled reasons; persistent ordered pins (up to 32), Alt+P and per-result pin buttons, clear-all control in Behavior settings; shortcut routing results include severity, confidence, and recommended next steps across configured bindings and profile mappings | Complete keyboard/AT qualification and non-KDE global shortcut owner lookup. |
| K09 | Keys | App-wide sequence editor with primary/alternate bindings, exact and prefix conflict reports, stable pending edits across preset changes; typed and all-binding route inspection checks the KDE global shortcut registry when available and flags common OS/window-manager, terminal, shell, tmux, Screen and Zellij routes with separate confidence and severity; exact/prefix conflicts are confirmed locally, while possible routes carry specific follow-up guidance into the profile mapping editor; configurable built-in Pane and Tab modes with editable action shortcuts, accessible mode status, Escape and context exits, unknown-key terminal pass-through, and a persisted 250–10,000 ms timeout; user-created stacked modes with one-to-four-stroke logical or physical entry and action routes, action chains, selected-profile scope, and all/selected/except-selected binding sharing; profile-specific terminal maps with text/key forwarding, ignored keys, sequence timeout and one-stroke physical-key capture/matching; dead keys and IME preedit are preserved, while GroupSwitch remains distinct from Ctrl+Alt; severity/confidence-tagged route reports with recommended next steps for app collisions, desktop registrations, terminal, shell, multiplexer and operating-system routes; one-shot press capture plus opt-in matching release capture reports Qt/native key codes and Unicode code points without literal text or persistence; profile maps have reviewed portable export/import and encrypted sync with route-level merge; each app-wide primary or alternate Qt binding can trigger on press or matching release, with repeat suppression and focus-change cancellation | Native shortcut qualification remains open. Terminal kitty-protocol release reporting is implemented; actual OS/compositor or arbitrary remote route discovery remains unavailable. External route hints are not proof. |
| K10 | Help | Searchable in-app workflow topics with direct tool actions; workspace guide | Onboarding, expanded terminal/key/protocol tutorials and translation QA. |
| K11 | Tabs | Protected pins, named groups, title/group sorting, bounded fresh-local reopen; Duplicate Tab opens a fresh session with current preset, working-directory context and container; persistence in layouts | Keyboard/AT qualification, cross-window organization, richer drag/drop and runtime qualification. |
| K12 | Panes | Split/move/resize; exact-pane chooser; fresh Duplicate Pane; keyboard divider focus/resizing; equalize/maximize; live Columns, Rows, Grid, Main-left and Main-top arrangements; bounded undo/redo; named templates; stacked view with accessible pane title strip and focus cycling; floating panes with pointer and keyboard move/resize, hide/show, pin and return-to-tile controls, selected-pane outline and accessible workspace-position description; independent floating pane stacks with merge, shared geometry, bring-to-front, unstack, and undo/redo. Pane and tab drag previews identify the source, target and destination edge visually and through an accessibility announcement. Version-4 saved workspaces, templates and crash checkpoints preserve stacked and floating state; version-1 through version-3 layouts remain compatible. | Native platform and full assistive-technology qualification. Creating, closing or transferring panes clears layout history. Cross-window retained-history search is tracked under K22 and is implemented. |
| K13 | Appearance | Presets can override color scheme, font family/size, background opacity and separate light/dark palettes; empty settings inherit application defaults; application and preset palette pairs follow Qt-reported system appearance; profile-focused and unfocused acrylic/plain choices map to pane compositor blur regions; profile CRT scanline settings apply a restrained scanline and soft-focus overlay; a per-pane action temporarily hides/restores transparency; reviewed export, encrypted transfer and profile sync carry saved overrides; application palettes import/export Konsole `.colorscheme` files and convert iTerm2 `.itermcolors`, kitty, Ghostty (including extensionless theme files), and Alacritty TOML color definitions into kwiNG schemes; all 16 Windows Terminal default schemes ship as stock palettes; schemes preserve and edit ANSI indices 0–255, with standard xterm extended defaults where a source omits slots; Ghostty light/dark references and kitty light/dark/no-preference automatic theme files import into native appearance slots; searchable browser shows installed schemes, previews them in live terminal windows, commits the current appearance choice or rolls it back, and keeps eight recent choices | source-specific selection defaults, and field-by-field review of non-color settings; custom pixel shader files and other non-color effects; runtime/platform transparency and mixed-DPI qualification, focus/activity distinction, appearance-change qualification, remote theme catalog discovery and bulk theme-source import. |
| K14 | Profiles | Preset editor, stable ID-based restore, reviewed portable/legacy import/export without environment values; Windows Terminal JSONC profile picker with defaults inheritance, quoted command parsing, local absolute directory, font face/size, modern/legacy opacity, focused/unfocused acrylic/plain material, CRT effect mapping with reversible runtime toggle, whole-window image behavior, direct profile colors as derived palettes, named light/dark palettes and field omissions; kitty `.conf` profile import for shell command, font family/size, opacity, whole-point window padding, cursor style, scrollbar mode, complete inline ANSI palette attached to the preset, and bounded `send_key`/plain `send_text`/`discard_event` profile maps; kitty include/generated/env directives are not evaluated, map text is never executed, source mapping escapes are rejected, stale revisions are rejected, and global palette remains unchanged; Tabby native YAML profile review resolves inherited defaults and maps host/user/port, private-key paths, referenced jump-profile IDs and bounded jump chains, X11 and agent forwarding, local/remote/dynamic port forwards, keepalive, supported algorithms, and auth preference into explicit OpenSSH argv; passwords, proxy commands, login scripts, remote cwd, and Tabby-owned session reuse are omitted without exposing values; Termius CSV review selects SSH/Telnet hosts, maps address/user/port, preserves valid group paths as preset folders, excludes passwords from review/argv, and reports tags and unsupported provider state; an explicit opt-in also saves SSH rows into the host inventory with supported group, tags and per-host port, without credentials; OpenSSH config review selects concrete host aliases, honors first-value-wins across matching `Host` blocks, maps safe connection, key/certificate, and forwarding settings plus resolvable jump aliases to SSH argv, expands bounded static `Include` paths and globs inline, skips dynamic includes and includes inside `Match`, does not evaluate `Match` conditions, and disables source configuration at launch so omitted commands cannot run; custom host-trust and keychain records remain out; commit is opt-in and revision checked; version-19 portable exports embed custom palette data and profile sync transfers it with rollback on preset-write failure | Headless CTest verifies all 16 Windows Terminal stock palettes and 256 ANSI entries; kitty profile maps and Tabby profile selection/inheritance/transport/stale-revision cases pass; Termius CSV coverage verifies quoted fields, SSH/Telnet row selection, group preservation, password redaction and stale-revision rejection; application coverage also verifies the opt-in saved SSH route preserves destination, group, tags and port; OpenSSH coverage verifies concrete alias selection and negative patterns, inherited defaults, comment/equals parsing, SSH and certificate paths, forwarding, jump-chain flattening, safe non-execution of `ProxyCommand`/`Match exec`, static include glob ordering, dynamic include and `Match` omissions, and stale-revision rejection after an included file changes. Remaining gaps include kitty mode-specific maps and timeout parity, arbitrary kitty actions, session/workspace import, compositor-specific material qualification, custom shader files, Termius key and known-host import, and Tabby-owned proxy transports and shared-session reuse, which need provider connection-manager support. |
| K15 | Context | SSH/client and local process metadata | Container and privilege provenance, verified remote identity and context changes. |
| K16 | Touch/compact | Existing touch toolbar, adaptive file/transfer/help layouts | Full compact dialog sweep, swipe/gesture and mobile keyboard qualification. |
| K17 | Attention | One-shot activity/silence, terminal-process exit and output watches; literal and bounded single-line regular-expression triggers with per-line, match-engine and per-batch limits; shell-reported next-failure and next-command-completion watches; per-event desktop notification filters and configurable focused-pane delivery; 100-entry per-window in-memory attention history with event type/time, arrow-key recency navigation, Enter-to-return, individual dismissal and private-mode clearing | Platform notification-delivery qualification and large-line/provider stress verification. |
| K18 | Quick terminal | Reusable dedicated quick terminal, CLI summon, KDE Plasma global F12 shortcut with System Settings configuration, selectable active/pointer/primary display, configurable width/height and optional hide-on-focus-loss, screen-top X11 placement | Global shortcut integration on non-KDE desktops, Wayland compositor-specific dropdown/activation, workspace targeting, animation, focus edge cases and runtime qualification. |
| K19 | Commands/results | OSC 133/633 command result timeline; elapsed time and status filters; label and command-text search; independently opt-in 4 KiB command text and 32 KiB output; copy or insert a captured command as an unsubmitted draft; reviewed setup for Bash/Zsh/Fish/PowerShell/Nushell/Elvish | Local PTY qualification passes Bash and PowerShell, including OSC 633 E escaping and native/error status attribution. Zsh/Fish need a host with those shells; Nushell/Elvish and multi-shell/OS coexistence are not qualified. Command ranges, cwd provenance and verified status provenance remain open. |
| K20 | History/record/replay | Bounded recent extraction, consented local recording, quotas, pause/seek/play on isolated renderer, asciicast v2/v3 import and selectable v2/v3 export with output, resize, markers, v3 exit status and millisecond timing; imported input content is discarded; backward seeks use up to 16 in-memory terminal checkpoints within a 32 MiB aggregate budget; portable export has reviewed temporary literal redaction with cross-event matching and stale-review checks; visual recording and timestamped logging can each rotate through one to eight bounded files, with complete visual groups replayed/exported as a single timeline | Retention controls beyond the store quota, cross-engine visual round trips and long-run tests. |
| K21 | Marks/notes/highlights | Named tracked retained-grid bookmarks, in-memory notes, expiry and jump | Persistent logical-line marks across reflow, bounded pattern highlighting and renderer stress tests. |
| K22 | Find | Recent cross-pane and full retained-history search; debounced live query; regex, case-sensitive, smart-case and whole-word filters; current-window or all-window scope; marked command-output ranges; exact match preview and cell selection; cancellation, bounded per-pane work and private/alternate-screen exclusion | Large-history stress and native accessibility qualification. |
| K23 | Selection/copy | Existing keyboard/mouse selection; quick-select labels for visible URLs, paths, file:line references, IPv4 addresses and hexadecimal IDs; individual-word picker; explicit single-target actions and ordered copy/insert batches of up to 64 with line, space, comma or JSON joining; opt-in per-window memory-only clipboard history, no implicit Enter | Build/runtime validation, wrapped-cell fidelity, batch limits/order, stale-frame handling, accessibility review, history privacy and richer copy formats. |
| K24 | Links | Quick Select reviews local file:line references, including quoted/spaced paths and Python traceback lines, then opens them in VS Code, VSCodium, Kate or common JetBrains IDEs; launch rechecks the canonical file and rejects private, SSH and container sessions | Remote/container editor resolution, issue links, broader previews and trust cues; runtime qualification remains outstanding. |
| K25 | Output export | Reviewed selected/retained plain and JSONL exports, case-sensitive literal redaction preview and export, selected-text print, and opt-in timestamped live logs with bounded rotation | Richer incident formats and printer pagination qualification. |
| K26 | Media | Bounded Kitty placements, iTerm inline PNG/JPEG/GIF/WebP plus signature-selected BMP, PNM, TIFF, QOI, ICO/CUR, ICNS, PSD, PCX, SGI, Sun Raster, OpenEXR, Radiance HDR, DDS, JPEG2000, JPEG XL, AVIF and HEIF; installed Qt image plugins add PDF and other decoders. Animated GIF/WebP, cursor-preserving placement, and bounded input/output remain covered. Accessible summaries report source pixel dimensions and one-based positions for up to three visible graphics and count the rest. A supplied iTerm base64 filename is bounded, sanitized to a basename, surfaced as provenance, and rebound to restored native image generations in terminal checkpoints; it is not presented as semantic image text. Static Sixel includes all 16 documented VT340 default RGB registers plus opaque black extended registers, DEC blue-zero HLS hue cycle, private/shared palettes, omitted color parameters defaulting to zero, palette-only shared-register DCS updates, late register resolution within a DCS and retroactive recoloring of earlier shared-register images. Indexed pixel maps and opacity survive checkpoints under a 32 MiB per-terminal retention budget. DECSDM, pending-wrap replay with ordinary and DEC origin/horizontal/vertical margins, unchanged fixed-screen cursor, natural-height scrolling through active margins, and XTerm/RLogin `?8452` cursor-to-right mode with DECRQM; persisted XTerm-style `sixelScrollsRight` setting with live application, active horizontal/vertical margin wrap and scroll. Headless fixtures cover tall-image scrolling, earlier-image recoloring, private-palette isolation, checkpoint restoration, inline format decoding and spatial accessibility summaries. | Package-dependent PDF/plugin parity; iTerm PICT, Markdown and file-download workflows, and semantic image descriptions; direct cross-engine palette/margin/wrap/resize comparison; decode diagnostics. tmux cannot reconstruct pre-attach graphics from `capture-pane` text/attributes; a provider image-payload API or pre-attach retained stream is required. |
| K27 | Compose | Reviewed typed template parameters, POSIX argument/path quoting, PowerShell single-quoted literals, host validation, strict ports and integers, bounded enum choices with first-choice defaults, secret/raw controls, exact preview | Broader shell-specific parsing/transformations, richer syntax assistance and command-specific preflight. |
| K28 | Snippets/bookmarks | Named snippets searchable by name, group and tags; durable metadata in local, portable and team transfer with reviewed conflict/revision checks; typed prompts and bounded enum choices; OS-vault secret parameters loaded into masked fields for reviewed drafts on private panes; reviewed portable import/export | Template versions, host associations, interactive per-provider vault consent/denial and cross-platform qualification. |
| K29 | Workspaces | Named trees, portable reviewed import/export, per-pane directory/preset/skip and plan review, named multi-window sets with per-window geometry/state restore into fresh local shells, portable cross-window template import/export, opt-in recent-output previews for live groups, bounded grouped multi-window crash recovery, live switching between saved layouts and still-running workspace groups, previous-workspace toggle | Optional reviewed reattachment to persistent multiplexers and stress tests. |
| K30 | SSH hosts | Destination bookmarks; searchable nested groups and cross-group tags; nearest-ancestor username, port and jump-host defaults with per-field source labels; per-host port override plus identity file, certificate file and selected-agent reference; identity-scoped launches use separate SSH arguments and `IdentitiesOnly=yes`; portable export omits local auth paths and reviewed host replacement preserves them; one-host transfer includes the relevant group chain with revision-checked conflicts; bounded static Include alias index; route review shows winning file/line provenance and redacted command settings plus supported OpenSSH known-host path token resolution and `HostKeyAlias`; selected route trust paths flow into manual review; default or manually selected user/system `known_hosts` review lists matching fingerprints and supports revision-checked explicit removal with OpenSSH's `.old` backup | Unsupported trust-path tokens/environment references, runtime `KnownHostsCommand`, transfer/sync of Termius trust records, graphical KIO SFTP and providers that do not consume OpenSSH arguments, real SFTP/Mosh/forward interoperability qualification, broader profile fields; system config, dynamic tokens/includes, canonicalization, conditional Match resolution and full parity with `ssh -G`. |
| K31 | Vault/locks | System credential vault on Windows/macOS/Linux; reviewed private-pane retrieval; reviewed linking to masked secret parameters in command drafts; vault-loaded values expire after five minutes, clear on request, draft close or app deactivation, and pending delivery is discarded; unsaved vault input clears on deactivation; native missing/denied/cancelled/locked/unavailable outcomes surfaced where APIs expose them; OpenSSH agent management with headless Linux qualification for add, list, confirmed signing, lock, unlock, removal and key lifetime expiry | OS/provider qualification, device-specific user-presence policy, provider-specific Secret Service outcome detail, native confirmation/denial UI coverage and agent behavior on other Unix clients. |
| K32 | Tunnels | Persistent reviewed local/SOCKS/reverse recipes; portable import/export without machine-local config bindings; OpenSSH forward import with include-aware stale checks and disabled source config at launch; explicit reverse consent; owned masters and bounded reconnect | Dependency ordering, actual traffic and interrupted-server qualification, health probes, native Termius/MobaXterm formats and cross-device recipe sync. |
| K33 | Multiplexers | tmux session attach/create, stable-ID pane discovery, explicit focus and attach | Control-mode rendering, server lifecycle reconciliation, screen/zellij integration. |
| K34 | Roaming | Mosh via installed client | Reconnect lifecycle and status; transport-independent resumable sessions. |
| K35 | Files | KIO SFTP file queue plus bounded 128-item recursive directory plans; retry read-only listings | Provider-level recursion/rename tests, resumable transfers, large trees. |
| K36 | Preview/edit | Local revision-checked editing; remote UTF-8 editor with byte comparison, reviewed new copy or staged rename | Provider-specific atomicity/metadata and additional encodings. |
| K37 | Serial | Linux picocom console, explicit baud/data/stop/parity/flow and visible device refresh | Saved framing profiles, actual hardware qualification and Windows/macOS adapter implementations. |
| K38 | Legacy consoles | Explicitly confirmed unencrypted Telnet via installed client | Legacy character encodings, other protocols and client interoperability tests. |
| K39 | Group input | Reviewed local idle-shell one-line paste without Enter; second-confirmation command submission with fresh recipient revisions and per-target rechecks; local live keyboard broadcast with refreshed per-key foreground checks, pause, exclusion, Enter/shortcut auto-stop and emergency stop; explicit SSH opt-in with configured account/original/resolved host/port preview, second confirmation, per-key configured destination checks and remote command warning; headless local and localhost SSH echo, confirmation and read-only drift fixtures | Verified remote server identity and working-directory provenance, SSH transport-loss/host-key fixture coverage, IME/dead-key qualification, and platform-specific keyboard qualification. |
| K40 | Automation/API | Stable pane IDs and CLI launch; versioned D-Bus and JSON CLI capability discovery; revisioned pane snapshots with title, working directory, grid size, indices and selection; typed focus outcomes; read-only focus preview; subscribable snapshot-change events; private-pane omission; named, revocable `focusSession` grants with one-time tokens and salted-hash storage across CLI, D-Bus and native activation; legacy focus methods are non-mutating; headless grant and transport fixtures | Request cancellation for future long-running operations, embedding parity and Windows/macOS platform qualification. |
| K41 | Rules/macros | Bounded literal/regex watches over incoming bytes, composed conditions, dry run, repeat cooldown, saved revision-checked recipes, optional instant regex matching once per physical line, explicit arm, event watches for shell-reported prompts and command starts, long-running commands and terminal-session end, bells, command completion with exit filters, OSC 7 directory changes with bounded regex filters, idle duration and activity after idle, notification title/body filters, progress appearance/disappearance, custom OSC identifier regex, iTerm-style OSC 1337 custom escape events filtered by sender identity with identity/payload exposed as in-memory captures, optional exact case-insensitive local foreground-job gates across literal, regex and event watches, local foreground-job start/end by process name; OSC 1337 user-variable changes by key; shell-reported host/user changes via OSC 1337 RemoteHost and OSC 7 file URLs; privacy revocation, reviewed runbooks and per-step confirmation | Terminal-screen/cursor semantics; unreported host/user changes and other session-variable sources; screen-aware highlighting; Run Command/Coprocess actions; timed orchestration, persistent run history and cross-device recovery. |
| K42 | Server tools | Local overview and authenticated read-only remote Linux system snapshot with opt-in periodic refresh/process names | Remote OS/platform coverage, process/log/container provider views and reviewed actionable handoffs. |
| K43 | Dev/project tools | Git worktree discovery, exact worktree shell/file manager and installed IDE handoff; read-only GitHub issues/PR and GitLab issue discovery via authenticated CLI | IDE extension bridge, richer task/resource adapters and real account qualification. |
| K44 | Extensions | Version 1 declarative JSON actions; reviewed install/update/remove, revision-bound copy-only draft or HTTPS handoff | General extension SDK, signed distribution and sandboxed capability expansion. |
| K45 | Sync/teams | Authenticated encrypted item packages, shared-folder discovery, self-hosted TLS relay with scoped member grants and periodic package index, reviewed conflict handling | Public hosted service, SSO, device-key recovery, automatic multi-user merge and audit. |
| K46 | Sharing | Local-only one-peer expiring token; remote link via authenticated SSH tunnel; view-only text and host-approved drafts, visible revoke banner | Full screen replication, authenticated relay, multi-party, security/UX qualification. |
| K47 | Browser/cloud consoles | AWS SSM, Azure SSH, Google Compute SSH, Kubernetes exec, explicit official web console handoff | Embedded provider consoles, inventory/accounts and provider tests. |
| K48 | Assistance | Open | Optional local-first assistance, reviewed drafts, explicit per-provider consent and privacy. |
| K49 | Deploy/platforms | Native ConPTY and forkpty transport, Qt session adapter, native credentials, Windows/macOS memory stats; Linux packages | Full desktop builds, platform UI/accessibility qualification, native release installers/signing. |

A status is complete only after the feature's native workflow tests, failure handling, accessibility checks and applicable platform/provider verification pass. A successful build alone is not feature qualification.

## Qualification boundaries

The Linux build gate exercises the focused `workflowfeatures` integration suite, including the recording/privacy/replay, marks/exit, template, local-file conflict, rules, portable workflow, local system, provider argument/alias and workspace review cases. The dialog smoke test opens the new QML surfaces through their real actions without starting connections or recordings and checks template expansion in the UI.

This is an implementation ledger, not a claim of 100% competitor parity. A Linux compile/package test is not proof of serial hardware, real SSH/SFTP/Mosh/tmux interoperability, advanced terminal protocols, screen reader coverage or a macOS/Windows port. Keep those qualification tasks open. Real OpenSSH/KIO qualification has a separate disposable Linux CI fixture (generated throwaway identities, loopback SSH/HTTP, three forwarding types, SSH metrics, SFTP transfers/conflict refusal, and agent fingerprints). A fixture must pass before these workflows are marked qualified. Do not equate shell-reported status with verified process results or packaging with runtime interoperability.


## December implementation batch: qualification boundary

The independent `platform` CMake project exercises native transport lifecycle, actual child console size, quoted argv, environment, input/output, resize, exit and cancellation on Ubuntu, macOS, and Windows runners. It also exercises the authenticated encryption envelope whenever OpenSSL 3 is found. The Linux gate additionally runs the real libghostty-vt protocol/history tests, input/IME, clipboard, accessible interface, process tests, GUI smoke and a measured mixed-stream throughput/latency exercise. The live isolated SFTP fixture now exercises new text copies and nested directory round trips. Sharing policy tests cover a loopback connection, one-time invitation, output, draft refusal and immediate private-pane revocation.

See [native-platform qualification](platform-qualification.md) for reproducible test commands, release gates and remaining hardware/provider dependencies. These code paths are not equivalent to a qualified native application or all competitor features. Record CI run results against the exact commit; a queued or failed test is not a pass.

## Late December follow-up: implemented vs external qualification
This supersedes the affected earlier table rows without treating implementation
as automatic release qualification.

| Area | Added | Still requires |
| --- | --- | --- |
| K01/K04 | Comparative harness, real Linux software-display workflow and detailed manual reader matrix | NVDA/VoiceOver/Orca human runs, native/GPU/long-run measurements |
| K31 | Native shared Credential Manager/Keychain libraries and lifecycle tests, Linux Secret Service fixture, and a disposable OpenSSH agent fixture covering add/list/confirmed signing/lock/unlock/remove/expiry | Per-platform CI results; user-presence policy, native confirmation/denial UI and interactive lock/denial flows |
| K33 | Zellij session discovery/attach and detached GNU Screen integration | Live provider matrix, tmux control-mode |
| K35 | Verified upload/download staging resume, pause/retry UI, export/restore private checkpoint across restarts and actual interruption fixture | Automatic persistent queue and additional remote provider qualification |
| K43/K44 | VS Code/VSCodium bridge and bounded WASI action SDK, explicit context and draft-only result | IDE install/remote qualification and signed extension distribution; richer capabilities require distinct review |
| K45 | Continuously authenticated folder-backed launch profile DAG, automatic independent-group merge and explicit competing-edit review | Multi-profile/account synchronization, direct relay graph synchronization, device recovery |
| K46 | Graphical multiparty screen sharing, HMAC challenge, independent grants/revocation, accessible text | Native and SSH-network release lab, public conferencing/host permissions not introduced |
| K49 | Actual native packaging scripts, staged runtime dependency scan, Windows setup/portable and macOS DMG workflow, signing/notary gate | Approved SDK runners, real organization credentials, clean-machine native installer evidence |

The team relay has production configuration, verified online DB backup and
health endpoint for the user's existing local host, not a new paid service.


## December 24 continuation
- Endpoint-keyed atomic owner-only queue journal with a single local writer,
  automatic recovery of uncompleted transfers on reconnect, revision/path
  revalidation, explicit start (never auto-write), and safe refusal of a damaged
  journal or a competing window. Completed rows are not restored. A crash in
  the narrow interval before stage ownership is recorded may require manual
  inspection; final files are never overwritten.
- The dedicated relay account revision API stores only authenticated-envelope
  ciphertext under immutable opaque names. Account mode on the desktop pulls
  the complete bounded revision index, verifies hashes and prior receipts,
  invokes the existing independent-field merge engine across editable profiles,
  uploads new immutable revisions and offers reviewed recovery of missing
  profiles on a fresh installation. Requires per-device writer grants, the same
  relay origin/team, and a separate recovery passphrase. Local deletion does not
  propagate; environment and vault secrets remain local. History quota requires
  an administrator-reviewed migration to a new account when exhausted.
- Windows/macOS native credential lifecycle and actual Linux Secret Service
  qualification passed. See native-qualification.md for exact evidence.
- Real Git worktree and multiplexer discovery/attachment passed on Linux
  with tmux 3.8a, GNU Screen 5.0.3 and Zellij 0.46.2; actual VS Code command
  host and VSIX packaging passed against an isolated argv recorder. Remaining
  provider qualification includes installed native desktop launches,
  authenticated remote workspaces and actual cloud/project-service accounts.
- Organization-managed signing enrollment, physical screen-reader lab and
  hardware telemetry, and existing-host relay installation remain explicit
  external gates. No release trust or physical observations are fabricated;
  see the native packaging, qualification and relay deployment guides.


## December 24 code-level continuation

- Optional workflow tool dialogs are loaded on first use instead of being instantiated
  during initial window construction. The native window-manager test checks that all
  24 deferred tools are absent initially, load on demand and preserve modal action
  gating. Shared sync objects are also checked across windows. Comparative CI now
  retriggers for startup/renderer changes rather than only benchmark-source changes.
- Synchronization is application-owned with a profile-only model, rather than
  stopping when its initiating window closes. The account has optional OS-keychain
  backed reconnection and a separate credential scope; only preference markers are
  stored in settings. A failed deletion leaves reconnect disabled, with explicit
  stale-marker recovery after independent OS credential verification.
- The WASI SDK now builds and verifies bounded, versioned Ed25519-signed packages.
  Signatures cover the publisher and metadata and the SHA-256 of the actual module.
  An independently checked publisher fingerprint and explicit draft-only capability
  approval are required before invoking the reviewed signed package. Raw modules
  remain an opt-in development path, never background hooks or unrestricted host
  extensions.
- VS Code/VSCodium integration now offers an explicit project-root chooser and a
  separate Remote SSH project command. A literal reviewed SSH alias and absolute
  POSIX path are passed as separate CLI arguments; the client quotes the remote
  path, disables inherited remote commands and forwarding, and requires host trust.
  Opaque remote authorities, WSL/container paths, and unsupported transport
  providers are not mapped onto a local directory. Live SSH fixture includes a
  remote directory with spaces, ampersand and quotes.
- Multiplexer qualification now checks interactive input/output after actual
  attachment instead of relying on pre-attachment buffered output. A tab/pipe
  delimiter-compatible parser fixes tmux list-session discovery with real clients.
- Automated qualification exercises actual Secret Service plus relay authentication
  across three independent application processes, with no token/passphrase supplied
  to the latter two, and checks that persisted device files do not contain those
  secrets. The local SDK tests also run before Linux builds. Record actual CI
  outcomes separately; this is a list of gates, not a claim every gate passed.

- Cloud consoles now include bounded read-only resource discovery through the installed
  AWS, Azure, Google Cloud and Kubernetes CLI. Explicit account/location scope carries
  through separate reviewed interactive launch; malformed/overlong provider responses
  fail closed. Fixture executables test the real bounded subprocess argument and
  parsing path. Live cloud accounts and optional provider extensions still need
  authorized qualification; this is not an embedded identity broker or console.

Remaining product scope is not identical to external release gates. The original
checklist's advanced features are not silently represented as implemented. The
signed extension capability system, optional embedded provider console, remote
IDE transports and sharing controls are described in the subsequent entries;
additional provider acceptance and any further capability expansion are distinct. Physical accessibility/hardware evidence,
signed and notarized installers and production relay installation still require
the approved organization infrastructure and operators.

### Signed extension host actions

Signed WASI protocol v2 adds a bounded structured fact and proposal interface,
one-time exact-value review for clipboard, non-executing paste, HTTPS and local
folder handoff, and editable opt-in non-private pane context preview. Installed
signed packages are persisted with pinned publisher/revision and revalidated for
every load. Explicit same-publisher update/removal maintains the trust boundary.
No network, direct terminal, filesystem or credential access is granted to guests.
The live Wasmtime test now exercises both protocol versions and registry tampering.

### Native cloud resource explorer

Account/context discovery and explicit scope selection now feed native
resource inspection across AWS SSM, Azure VM, GCP Compute and Kubernetes.
Kubernetes adds container-specific interactive consoles and bounded read-only
log snapshots. Provider results are strictly projected/validated, stored only
for the active inspector, and displayed as plain text. Local subprocess
fixtures exercise query argv, scope and target validation, malformed data
and log sanitization. These are native CLI-backed tools rather than an
embedded vendor authentication webview; authenticated live accounts remain
a provider qualification requirement.

### Cross-platform console and IDE transports

Windows COM discovery and reviewed Plink serial launch, macOS character-device
discovery and reviewed picocom serial launch, explicit WSL project launch on
native Windows, and reviewed Docker/Podman Dev Container project launch are
implemented. Native and JS validation reject option injection, unknown runtime
types and remote path traversal; the extension requires exact runtime scope and
container identity instead of inferring them from opaque remote authorities.
Actual hardware/provider qualification remains independent.

### Read-only graphical replay and sharing controls

Recording playback renders a bounded colour/style/image viewport from the isolated
emulator alongside accessible text, with adjustable playback rate. Sharing now
defaults to viewport-only in the UI; retained history is a separate opt-in.
Each peer's draft-suggestion grant can be changed independently, and host pause
cancels outstanding invitations/drafts and stops transmission. Resume explicitly
reviews the current viewport and never resumes retained-history transmission.
Automated policy tests cover pause, revocation, independent grants, viewport-only
resume, graphical playback and rate validation.

Saved visual recordings import asciicast v2 and current v3 `.cast` files through
the same bounded, read-only replay path, with selectable v2/v3 export. Output,
resize events and timestamps use kwiNG's millisecond resolution; v2 absolute
times and v3 relative intervals are converted without cumulative interval
rounding. Marker labels remain navigable in replay (up to the first 256, with a
visible truncation cue), and v3 exit status survives v3 export. Input and unknown event payloads are dropped while their timeline
position is retained. Imports require supported versions, valid dimensions,
monotonic bounded timestamps and a 64 MiB aggregate source limit, then use the existing
local recording quota and atomic owner-only store. Exports omit host, shell and
command metadata, refuse existing destinations, and cap single-recording output
at 8 MiB and grouped captures at 64 MiB. V2
export refuses recordings containing v3 exit-status events because v2 cannot
represent them. Adjacent output fragments that complete a UTF-8 code point are
joined; invalid UTF-8 or a code point interrupted by a resize/marker is
rejected. The controls warn that terminal output may contain secrets. Focused
headless coverage checks v2/v3 import, both export formats, marker navigation,
exit status, replay, resize timing, discarded input, malformed timing,
confirmation and no-overwrite behavior. Long playback captures a native terminal
snapshot about every five seconds while the stream is at a safe adapter boundary.
Snapshots preserve terminal history, screen state, Kitty placements, geometry
and kwiNG's Sixel palette/mode adapter state. The in-memory cache holds at most
16 checkpoints and 32 MiB total; oversized or incomplete protocol states are
skipped. Backward seek restores the newest checkpoint at or before the target,
then replays forward in the existing time-sliced loop; targets before the oldest
retained checkpoint still replay from the beginning. A deterministic long-run
test compares the restored transcript and rendered frame with a clean replay.
Both visual recordings and timestamped logs can rotate through one to eight
files, each bounded by the 8 MiB per-file limit and existing 128 MiB/64-file
store quota. Visual groups preserve one monotonic timeline, mark their final
saved segment, replay the complete capture when any segment is selected, and
export the full group as one asciicast. If a later segment cannot be saved,
playback identifies the capture as incomplete and portable export refuses it.
Older timestamped-log groups remain individually readable. Retention controls
beyond the store quota and cross-engine visual round trips across all image
protocols remain open.

Portable `.cast` export also has a separate reviewed redaction path. It accepts
up to 16 temporary, exact case-sensitive terms, previews an 8 KiB output sample,
replaces matches across adjacent output events, and carries unchanged output
with its original event time. A SHA-256 review revision covers the source event
stream and current terms; export refuses a changed recording or changed review,
writes a new owner-only file, and never changes the stored recording. Terms are
not written to the file. This is literal matching, not automatic secret
detection; unmatched secrets can remain, and replacing bytes inside image or
terminal-control payloads can change their behavior. Headless tests verify
cross-event replacement, stale-review refusal, marker/resize preservation and
source immutability.

Visual capture rotation uses the same one-to-eight segment control as timestamped
logs. A group may use fewer files than its selected maximum; a footer on its last
saved segment records the actual group length. Playback loads all segments in
order and keeps their millisecond clock continuous. A segment selected from an
incomplete group replays only the saved prefix and exposes a visible warning;
portable export and redacted export refuse incomplete groups. Selecting **Delete
Capture** removes every saved visual segment in that group. Each segment keeps
its own owner-only atomic file and 8 MiB cap, with no automatic deletion of older
recordings. Headless coverage forces a real file-size rollover, then verifies
byte-exact group reconstruction, replay from the second segment, one-file
asciicast export/import, and the existing timestamped-log segment export.

### Optional embedded vendor web console

An explicitly enabled Qt WebEngine build adds the official AWS, Azure and
Google web-console viewer with isolated per-opening profiles, HTTPS origin
allowlists, restricted browser permissions, and a system-browser fallback.
No provider site is cloned and no authentication restrictions are bypassed.
The default desktop package avoids adding Chromium to the terminal's startup
and distribution requirements. An optional WebEngine build and origin-policy
CI job and an offline graphical test are included; actual provider account
acceptance and non-root graphical sandbox qualification remain required.

### Shell command timeline integration

Bash, Zsh and Fish have separate, reviewed session-local hooks, embedded from
the exact source files exercised through interactive PTYs. PowerShell
ConsoleHost with PSReadLine now has a reviewed session-local hook that wraps
the active prompt and line reader, reports native process exit codes, and
does not retain or send command text. It leaves PowerShell errors and
interrupted/empty input without inventing a numeric status. The picker does not
modify shell startup configuration. Existing PTY qualification covers Bash,
Zsh and Fish; PowerShell runtime qualification remains open.

### Local-first troubleshooting

Draft Command now includes explicit editable non-private pane preview and a
bounded offline error-signature matcher, with shell-appropriate fixed
diagnostic drafts and existing typed-template review. Unknown inputs remain
unknown, output is not interpolated into commands, and an existing draft is
never overwritten without consent. This closes the built-in deterministic
assistance path; optional model-backed advice is a distinct future provider.

### Local relay administration

The production relay now provides paginated local-only device inventory,
per-team quota status, confirmation-gated atomic bearer rotation and bounded
operational audit metadata. Schema migration preserves existing grants and
ciphertext; reader/writer access and team boundaries remain unchanged.
Service tests cover migration, retention, pagination, expiration, role and
scope preservation, revocation, idempotency, CLI confirmation and secret
exclusion. Actual infrastructure installation remains an operator task.

### Workflow help refresh

The searchable in-app guide reflects the actual controls for Bash/Zsh/Fish,
graphical recording and multiparty sharing, signed extension proposals,
provider discovery, native serial adapters, persistent SFTP queues and
account recovery. It describes the important review and privacy boundaries
next to the real action rather than directing the user to superseded workflows.

## December 24 qualification evidence

These are results for specific revisions, not a blanket release certification.

- The [Linux job at fc4c1a96](https://github.com/snapetech-org/kwiNG/actions/runs/51625025215)
  passed real interactive Bash, Zsh and Fish PTY integration, application/UI
  tests, actual Linux Secret Service, live Wasmtime, IDE/multiplexer providers,
  HTTPS account synchronization, protocol/input/accessibility/history checks,
  loopback SSH and SFTP, and package staging. Earlier Fish fixture failures are
  superseded by the corrected terminal-query fixture; the test emits real
  terminal capability responses, never fabricated shell marks.
- [Optional WebEngine desktop build and origin-policy qualification](https://github.com/snapetech-org/kwiNG/actions/runs/51624173093)
  passed. This qualifies compilation and navigation policy, not live vendor
  authentication or a non-root graphical Chromium runtime.
- The local relay administration batch at `a861fe65` passed five standalone
  Python tests, with three client/keychain-dependent tests reserved for Linux CI.

Trusted release signing/notarization, full native desktop builds and installer
acceptance on the approved SDKs, physical screen-reader/hardware measurement,
real provider accounts/hardware and installation on the authorized existing
relay host remain release-lab/operator work. This qualification snapshot was
recorded before the full-history and tmux control-workspace batches below.
The earlier bounded-search and ordinary attach implementations are now
supplemented by dedicated native full-retained-history search and live tmux
control-mode rendering; their remaining boundaries are documented explicitly.

### Native full-history multi-window search

Find Across Panes now defaults to complete retained history across all open
windows, using the native incremental Ghostty search and tracked match
selections. This window is an alternative scope; filtered recent snapshots
retain case and whole-word controls. Full-history literal matching has the
same case semantics as the terminal Find bar (ASCII-folded, other characters
exact). Counts refresh on output, cancellation destroys all search handles,
privacy/alternate-screen changes remove hits immediately, and the newest or
oldest native match scrolls/selects its exact cell range. No scrollback is
copied into a persistent index. New windows/panes enter on the next Search.
The native window-manager fixture exercises history beyond 800 rows, multiple
windows, exact selection, scope, privacy, live updates and cancellation.

### tmux native control workspace

Projects, Consoles & Extensions → Multiplexers → Control workspace… now opens a real reviewed `tmux -C` client instead of another
terminal running tmux. Stable session/window/pane IDs and validated server
geometry drive the local split-pane workspace. The client reads authoritative
styled screen captures, not incomplete escape-stream guesses; it refreshes
layout and captures asynchronously, renders each native grid and cursor through
the isolated emulator, and provides selected-pane accessible text. The
default is a non-resizing, read-only client that does not update the session environment; a separately authorized writable
connection permits explicit single-line literal UTF-8 input and a fixed set
of reviewed keys to the selected pane (no implicit Enter, clipboard or
background execution). A layout change clears input authorization while preserving an unsent same-pane draft, and a session change disconnects;
closing only disconnects the control client. No text or screen is persisted.
This follows the upstream [tmux control-mode protocol](https://github.com/tmux/tmux/wiki/Control-Mode).
It is a bounded authoritative screen renderer, not unrestricted native
keyboard/mouse emulation, graphics passthrough or the whole tmux copy-mode
UI; the existing ordinary Attach path provides full interactive terminal
behavior. The live isolated provider fixture exercises two real styled panes,
read-only denial, literal UTF-8 input, independent key approval, topology
reconciliation and persistence of the tmux session after disconnect.

### Persistent action palette favorites

Users can pin or unpin the existing runnable action with a bookmark affordance
or Alt+P; pins rank above recent actions on an empty query without overriding
an exact typed match. The local settings store only stable internal action IDs
and stable preset IDs (up to 32); never search text, command data or translated
labels. A pin does not run the action, bypass its enabled state or change its
shortcut. Behavior settings can clear the list, including stale removed preset
IDs. Tests exercise persisted IDs, idempotence, corrupt input and the UI pin
path without action dispatch.

### Saved serial framing profiles

Console Tools now supports explicitly named reusable serial framing presets
(baud, data bits, stop bits, parity and flow). Select a profile to populate the
editable controls; select the actual connected device separately and explicitly
open the console. Device identifiers, commands and credentials are never saved.
Store writes are local, bounded, atomic and owner-only; updates/removal check
against the reviewed revision and damaged stores are preserved. The picker and
framing controls are scrollable on small screens. Tests check persisted fields,
stale updates/removal, corruption refusal and UI load without opening a port.
Actual serial hardware qualification remains separate.

### Persistent reviewed output-watch recipes

The output-watch editor can save named user-authored literal rules and reload
or revise them in another normal pane later, without automatically arming a
watch. The recipe contains only its name, literal phrase and repeat setting;
no sample stream, alert count, last match, session identity or command is stored.
Users explicitly add and arm the reviewed rule against new stream bytes. Private
panes cannot read, save or remove recipes through their session API. The same
bounded atomic revision checks prevent stale updates and corrupt-store replacement.
The existing attention-only behavior and cooldown are unchanged. Tests verify
privacy, persistence, stale edits and actual UI load without activation.

### Structured retained-output and selection export

Save Output As supports the existing atomic streaming text file or ordered
JSON Lines records with a versioned header and UTC export timestamp. The latter
preserves the same retained text and explicitly labels the timestamp as export
time, not when each command ran; chunking preserves UTF-8 boundaries. Save Selected
Text As exports just the acknowledged selection (up to 8 MiB), with a content
revision check before file creation. Save Redacted Output accepts up to 16
transient, unique, case-sensitive literal terms, previews up to 8 KiB of the
selected text or retained history, marks a truncated sample, and streams every
replacement across history chunk boundaries. JSONL redacted exports use schema
version 2 and record only `redacted` plus the literal matching method; rule
values are not stored. Redacted export refuses private panes and rechecks the
selected-text revision. It does not infer passwords or promise to hide unmatched
secrets. Existing destinations survive failed or cancelled saves; symlinks and
special files are refused and file permissions are restricted to the owner.
Tests compare multi-chunk Unicode exports and verify redaction previews,
overlapping terms, metadata, selection scope, stale review and private-pane
refusal. Printing and historical per-line times are not introduced by this
feature.

### December 24 incremental runtime qualification

- The [search-only revision `cd346ac9`](https://github.com/snapetech-org/kwiNG/commit/cd346ac9b54f65f37156804d795d5fba9994513b) passed Linux, Fedora, Flatpak, comparative and optional WebEngine workflows.
- [Linux `45e63cdd`](https://github.com/snapetech-org/kwiNG/actions/runs/51633403778) passed the dedicated full-workspace history test and palette-settings tests, alongside the core workflow suite. Fedora, Flatpak and comparative workflows passed; the original action-picker smoke exposed unsupported QML `flatMap`. Subsequent main replaced it with an explicit loop.
- [Linux `92b49533`](https://github.com/snapetech-org/kwiNG/actions/runs/51634270676) passed core desktop/workflow tests (including serial framing, palette and recipe UI and policy), live keychain/relay, sandboxed WASI, real multiplexer/provider tests, terminal protocol, history and automated input/accessibility tests, and loopback SSH/SFTP. These results are for that revision, not a claim about every later change or physical accessibility testing.

## Residual product scope before advanced workflow continuation (historical snapshot)

| Area | Current implemented and qualified boundary | Remaining product work |
|---|---|---|
| K08 | Persistent palette pins and real action search; Linux settings and dialog regression passed | Cross-layer shortcut conflict analysis, chord editing and manual AT |
| K12/K22 | Native full-retained-history literal matches across windows; exact selections, cancellation, live invalidation and privacy tested | Full-history case-sensitive/whole-word/regex modes, arbitrary indexed hit navigation, command-range filters and preview snippets |
| K25 | Selected text and retained history export, redacted literal preview/export, versioned structured records and export-time UTC timestamp | Printing and separately consented timestamped live logging; historical emission times cannot be reconstructed from a retained grid |
| K33 | Live tmux control-mode authoritative styled snapshots and reviewed literal input/keys, qualified on tmux 3.8a | Continuous raw VT delivery, complete direct keyboard/mouse and graphics/copy-mode integration, other server versions |
| K37 | Named validated serial framing profiles and explicit device selection; Linux workflow and UI tests passed | Physical serial devices, adapters and native provider interoperability |
| K41 | Attention-only literal and bounded regex recipes over incoming bytes, composed conditions, dry run, explicit arm, privacy and revision checks, optional instant per-line regex matching; reviewed prompt, command-start, command-finished, long-running command, session-end, idle-duration, activity-after-idle, bell, OSC 7 directory-change, terminal-notification, progress-transition, bounded custom OSC identifier, iTerm-style OSC 1337 custom escape identity/payload captures, exact case-insensitive foreground-job gates across literal, regex and event watches, local foreground-job start/end, OSC 1337 user-variable-change, and shell-reported host/user-change event recipes and runtime watches; Linux headless model and UI regression tests | Terminal-screen/cursor semantics; unreported host/user and other session-variable sources; screen-aware highlighting; Run Command/Coprocess actions; timed orchestration and durable recovery |

The remaining rows from the earlier checklist still apply wherever a later
entry does not supersede them. In particular, headless comparison is not a
performance win: in the completed [comparative run at `45e63cdd`](https://github.com/snapetech-org/kwiNG/actions/runs/51633403656),
across 20 workload iterations per app, median startup-to-child and sampled
peak launcher-tree RSS were approximately 670 ms/325 MiB for kwiNG, 137 ms/145
MiB for Alacritty, 177 ms/84 MiB for Konsole and 286 ms/220 MiB for Kitty.
These are software/headless measurements including toolkit/launcher costs,
not native GPU frame metrics. Continued startup, memory and rendering-cost
optimization, native physical accessibility, trusted installers and deployment
qualification remain open; the ledger does not assert 100% competitor parity.

- [Linux `85460621`](https://github.com/snapetech-org/kwiNG/actions/runs/51635502563) passed the structured Unicode output-save test, full-history/selected-export regression, workflow dialogs and live tmux control test. Independent qualification continued despite the grouped-menu transition exposing an obsolete flat-menu size assertion. The test now constrains the grouped menu according to its actual content while retaining the screen, scrolling, nested-action and keyboard requirements.

## December 24 advanced workflow continuation

This section supersedes the affected residual rows above without changing the
broader [capability backlog](capability-backlog.md). Code changes do not imply
hardware, deployment or external-provider qualification.

- **Full history (K12/K22):** a separate incremental mapped-grid search now
  provides Unicode case sensitivity, whole-word and bounded regular expressions
  within soft-wrapped logical lines, exact indexed occurrence selection and
  plain-text contextual preview. The native literal search facade remains
  available. Incoming output or terminal geometry changes invalidate mapped
  anchors; private/alternate-screen panes are excluded immediately. The selected
  native shell-marked command-output range is an explicit optional scope (up
  to 100 retained ranges counted newest-first independently per pane);
  unmarked/unavailable panes are reported, not guessed. Unmarked pre-first
  prompt fallback is specifically excluded. A 65,536 UTF-16-unit
  logical-line and 50,000 indexed-hit per-pane limit or regex resource limit
  yields an explicit partial-results indication; zero-length matches are
  excluded. The backwards command-range walk also bounds inspected gap cells
  and refuses overlapping, missing or unavailable marks.
- **tmux (K33):** per-selected-window isolated replay buffers decode live
  octal-escaped control notifications, with coalesced rendering and bounded
  authoritative capture reconciliation, without touching process metadata,
  clipboard or PTY response handlers. An explicitly armed single-pane direct
  input mode supports ordinary named/modified keys, text, committed IME input
  and keypad keys. Focus loss, topology changes, pane selection and disconnect
  release the grant and discard unsent queued input. SGR mouse reporting
  is conditional on foreground tmux protocol flags and is checked again by
  the server at dispatch; native copy-mode navigation has separately reviewed
  controls. Older mode-screen capture is allowed to be unavailable; ordinary
  Attach remains the compatibility path for other mouse protocols, enhanced
  key/release protocols, provider-specific graphics and full interactive copy
  mode selection/search. Live fixture includes actual SGR bytes and copy mode;
  check the revision's CI outcome before treating this as qualified.
- **Shortcuts (K08/K09):** the keyboard editor inspects its real action model,
  including unsaved primary/alternate shortcuts, normalized Qt sequences,
  duplicate and prefix collisions and potential terminal/shell intercepts. The
  typed route inspector does not mutate bindings. On builds with KDE Global
  Accelerator it queries registered desktop-wide sequences and shows the
  owning component/action. It also flags common OS/window-manager keys,
  default prefixes for tmux, GNU Screen and Zellij, and common shell routes;
  those are clues because they are configurable and the current remote
  process may differ. Pending edits survive preset insertion/removal by stable
  collection/action identity, not row position. Built-in Pane and Tab modes
  plus up to 16 user-created named modes now route one-to-four-stroke entry
  sequences and active bindings per pane, with per-mode timeout and
  exit-after-action choice. Each binding can run an ordered chain of up to 16
  Pane/Tab, text, or terminal-key actions. Text is capped at 512 characters
  and does not append Enter; terminal text/key actions refuse read-only and
  inactive sessions. Modes can push onto a per-window stack and fall through
  to bindings in lower custom-mode layers. Binding sharing supports all modes,
  selected modes, and all modes except selected ones. Named modes can be scoped
  to selected launch profiles; entry and binding routes use the focused pane's
  current profile and clear active mode state when the focused pane/profile
  changes. Unknown keys pass to the
  terminal; overlapping route prefixes wait one second, preferring the longer
  route and dispatching a shorter exact match on timeout. A nonmatching or
  timed-out unbound prefix is replayed to the focused terminal. OS/compositor
  shortcuts outside the KDE registry and arbitrary
  remote bindings remain unobservable. Profile input maps and native
  AltGr/IME/key-release qualification remain open.
- **Output (K25):** native selected-text printing reviews a bounded plain-text
  selection and refuses a changed/closed/private target after the system print
  dialog. Timestamped output capture is separately initiated, records real UTC
  receipt time for incoming byte events plus monotonic elapsed time, respects
  normal pause/privacy/size limits, and exports a versioned base64 JSONL log to
  a new local filename (never overwrites). It does not invent historical
  per-line emission time. Native printer/device acceptance is separate.
- **Automation (K41):** attention-only watch recipes compose up to four
  case-sensitive literal conditions (any/all/ordered within 4 KiB of incoming
  bytes) or use a bounded regular expression on lines up to 4 KiB. Regex watches
  can optionally match an unfinished line immediately, at most once per line;
  the default waits for newline. Matching is streamed across packet boundaries
  with dry run, cooldown and private-mode revocation. Event watches also cover
  shell-reported prompt and command lifecycle, command duration, session end,
  bell, OSC 7 directory changes, no-output idle duration, the first output
  after a qualifying idle period, posted notifications, progress indicator
  appearance/disappearance, and OSC sequence identifiers. OSC identifier
  watches handle 7-bit ESC ] sequences terminated by BEL or ESC backslash,
  retain at most 4 KiB while a sequence is incomplete, and match across input
  chunks. Idle thresholds are 1–86,400 seconds and use
  incoming terminal output as the activity clock; notification filters inspect
  the bounded title and body, and progress watches report visibility changes.
  Local foreground-job watches compare process-name transitions in the host
  process tree and filter names case-insensitively; remote inner jobs remain
  outside that local observation boundary.
  Reviewed macro/runbook recipes hold up to sixteen ordered user-authored draft,
  clipboard or note steps. The editor can load, add, revise, reorder and remove
  steps; each action requires separate review, and command drafts use the
  existing typed-parameter/paste review. No automatic run-all, implicit
  keystrokes, output-triggered executions or saved filled secrets are introduced.
  Serial, watch and macro recipes also use the versioned portable workflow
  import/export dialog, with exact conflict review and private-pane refusal.
- **Performance (K01):** optional SFTP, session-sharing, tunnel and native file
  dialog objects are created only on first use, then retained for active
  workflows. Per-pane terminal search and native keyboard-lock monitoring are
  deferred/shared, and unchanged tmux capture grids are not re-rendered.
  Sustained bulk output schedules bounded native history compression instead
  of postponing all compression until the producer stops. A history preservation
  regression checks early and late Unicode content after incremental
  compression.

Qualification evidence:

- [Linux at 7d21d918](https://github.com/snapetech-org/kwiNG/actions/runs/51637971365)
  passed core desktop/workflow tests including full-history regex, indexed
  selection and privacy tests. [Linux at e55d16c4](https://github.com/snapetech-org/kwiNG/actions/runs/51639390339)
  completed successfully, including shortcut diagnostics, lazy-service UI,
  real direct tmux input, Secret Service, relay, WASI, protocol/input/accessibility
  and loopback SSH/SFTP qualification.
- [Linux at da93ff6d](https://github.com/snapetech-org/kwiNG/actions/runs/51640352835)
  completed successfully, covering selected-print stale-review refusal,
  timestamped capture/export, compound watches and the native command-output
  search range. This does not test physical printers or screen readers.
- [Comparative at e55d16c4](https://github.com/snapetech-org/kwiNG/actions/runs/51639390312)
  completed 20 trials per terminal under Xvfb. Pooled startup-to-child median
  ms / peak sampled launcher-tree RSS MiB: kwiNG 455.0 / 324.6, Alacritty
  98.3 / 145.1, Konsole 130.6 / 83.6, Kitty 201.6 / 219.7, xterm
  53.7 / 11.1. Earlier runner speeds also differed between apps; do not
  attribute the entire 670→455 ms change to code or claim any memory win.
  Re-run the same methodology on native hardware and compare the new
  sustained-output compression revision before claiming an improvement.

Physical NVDA, VoiceOver and Orca qualification, native trusted installers,
serial hardware, authenticated providers, comparative native GPU/hardware
measurements and approved existing-host relay deployment remain external
gates. The full expanded capability backlog is not a claim of complete parity.

- [Linux at 538010d9](https://github.com/snapetech-org/kwiNG/actions/runs/51640858300)
  completed successfully, including a real foreground SGR mouse fixture,
  direct keystrokes and native copy-mode navigation.

- [Linux at b0b3c4ce](https://github.com/snapetech-org/kwiNG/actions/runs/51641587544)
  passed all enabled qualification steps, including reviewed macro storage/UI,
  interim compression and retained Unicode history. Both Flatpak architectures
  also passed at that revision.
- [Comparative at b0b3c4ce](https://github.com/snapetech-org/kwiNG/actions/runs/51641587541)
  completed 20 successful trials per app. Pooled startup-to-child median ms /
  peak sampled launcher-tree RSS MiB: kwiNG 551.75 / 303.41, Alacritty
  116.28 / 145.74, Konsole 153.76 / 83.46, Kitty 238.77 / 219.85, xterm
  65.55 / 11.16. The previous e55d16c4 run measured kwiNG 455.04 / 324.63.
  Peak resident memory was 6.5% lower in this comparison, with roughly
  20–25 MiB reductions on the plain, Unicode and styled scrolling workloads.
  The rewrite workload's median RSS increased. All reference terminals ran
  slower in the later run; kwiNG writer throughput and sampled CPU were also
  worse. This is encouraging retention evidence, not a controlled causal
  performance win or parity. The optional phase-resolved profiling mode
  added at 7da90a06 separates pre-output, writing and settled sampled RSS;
  its six local Python tests passed.
- [Linux at 11bc6691](https://github.com/snapetech-org/kwiNG/actions/runs/51642087493)
  completed successfully, including historical marked-command range selection
  (up to 100 newest-first ranges), exact combining/wide-cell match selection,
  native Secret Service, actual multiplexer providers and loopback SSH/SFTP.
  The subsequent pre-first-prompt fallback refusal and portable
  serial/watch/macro review have their own CI runs; check those revisions
  before claiming qualification of those later changes.

### Remaining acceptance boundaries

| Area | Implemented code boundary | Still open |
| --- | --- | --- |
| K01 | Lazy services, incremental compression, attributable comparative and phase benchmark | Native hardware traces, idle/ten-pane and latency matrix, performance parity; headless CPU and startup remain slower |
| K08/K09 | Exact/prefix action conflicts, stable edits, KDE desktop registry lookup, possible OS/window-manager and terminal/shell/multiplexer routes; timed editable Pane/Tab modes; user-created named action modes with logical or captured-physical multi-stroke entry/binding routes, timeout, exit policy, pass-through and ordered chains; profile-scoped text/key maps with one-stroke physical matching, reviewed portable inclusion and route-level encrypted sync merge; dead-key and IME preedit pass-through plus AltGr GroupSwitch matching; one-shot native key diagnostics with press/release capture and headless interaction coverage | App-wide Qt shortcut release phase, non-KDE global shortcuts, arbitrary remote routes, native platform/AT lab |
| K12/K22 | Exact indexed full-history literal/regex/word/case search and bounded marked-command ranges | Million-line multi-window responsiveness, native mixed-script/reflow qualification and latest revision CI |
| K25 | Reviewed print, selected/retained structured and literal-redacted exports, and opt-in live UTC JSONL | Physical printer qualification, larger log rotation and richer formats |
| K33 | Real tmux keyboard, SGR/UTF-8/classic mouse and copy-mode search/selection with reviewed paste-buffer copy | Older/newer tmux releases, graphics and other key protocols; native Attach compatibility path |
| K41 | Reviewed compound literal/regex watches over incoming bytes, portable recipes, optional instant per-line regex matching, explicit local command/delay sequences, dependency order and recoverable compensation checkpoints; prompt, command start/completion, long-running command, session-end, idle-duration, activity-after-idle, bell, OSC 7 directory-change, terminal-notification, progress-transition, bounded custom OSC identifier, iTerm-style OSC 1337 custom escape identity/payload captures, exact case-insensitive foreground-job gates across literal, regex and event watches, local foreground-job start/end, OSC 1337 user-variable-change, and shell-reported host/user-change event watches; optional saved desktop-notification templates with bounded `{1}`–`{9}` substitutions for available event captures, including opt-in user-variable values; optional labeled scrollback marks on event and regex matches; optional bounded regex capture of sanitized stream lines with review and scrollback navigation; reviewed regex and event Send Text proposals with bounded match/event value expansion, explicit review and no automatic Enter; optional labeled marks on regex matches; optional regex Highlight Text/Line overlays computed from visible cell rows, including soft-wrapped logical lines, viewport scrolling and reflow | Terminal-screen/cursor semantics; broader event sources and capture coverage; Run Command/Coprocess actions; scheduled/conditional orchestration, cross-device recovery and native accessibility qualification |
| K37/K49 | Native platform/provider code and automated tests | Physical serial, NVDA/VoiceOver/Orca, actual trusted installers and authorized relay deployment |

Other capability backlog rows are not declared closed by this continuation.


## Reviewed execution, tmux copy mode and startup follow-up

- **K01:** Container discovery and its provider objects are now demand-driven.
  The New Tab menu remains discoverable with an in-progress cue. Palette
  file watches start on catalog access; the preset editor is created once per
  window only when requested. Hidden terminal views avoid per-output viewport
  snapshots and release their view-side row/image references, while the PTY,
  terminal history and session-level functions continue. Visibility restores
  the current frame and accessible text. Added provider-idle, lazy-editor and
  visibility regression coverage. The comparative workflow is the evidence
  gate; no measured memory or startup delta is claimed without its results.
  Added an isolated Linux ten-tab benchmark with nine concurrent hidden PTY
  writers, one idle visible tab, distinct session/worker-tree attribution,
  idle and settled RSS sampling, and a phase-resolved single-tab CI run.
- **K33:** Native interactive tmux copy mode now has earlier/later literal and
  regex search, repeat/reverse, cursor navigation, selection and reviewed
  server-buffer copy. SGR/classic/UTF-8 mouse transport respects provider
  modes, and native control-stream pause/continue recovery invalidates stale
  pane readiness and recaptures the screen. Control parsing is time/chunk
  bounded. Unsupported capture-mode metadata falls back to an explicitly
  labeled history slice. Actual provider coverage includes SGR and classic
  and UTF-8 byte checks, native search and selection, plus a forced control
  stream pause and recapture; graphics passthrough and broad
  tmux version coverage are separate qualification work.
- **K41:** Executable saved macros and runbooks have reviewed local command,
  delay, draft, note and clipboard capabilities, actual held terminal exit
  results, dependency-ordered execution, explicit forward/compensation
  timeouts, and private progress journals keyed by recipe revision and
  canonical shell/directory. A crash or uncertain result never triggers
  automatic replay or compensation; review and explicitly retry, complete or
  skip. Compensation is limited to authored commands for successful steps.
  UI and process-level recovery tests accompany the code. Remote execution,
  scheduled or output-triggered runs, cross-device recovery and general
  rollback are not implied. Imported and saved recipes remain inert until
  explicitly opened and reviewed.

The combined `f6a6187` code passed hosted Linux, Flatpak and Fedora RPM
qualification. External hardware, native OS signing, physical accessibility
and real-provider qualification beyond the recorded fixtures remain separate.

The first Linux build with the reviewed executor and lazy services
([88b95aab CI](https://github.com/snapetech-org/kwiNG/actions/runs/51646502538))
passed compilation, the core desktop/workflow suite (including runbook
execution), native Linux Secret Service, extension, relay and SSH/SFTP
fixtures. It exposed two qualification failures: an Emacs copy-mode
selection begins at an anchor before it has non-empty content, and a
PTY drain lost one byte at exit. The follow-up separates active selection
from selectable content, waits for movement in the live fixture, and adds
a short EOF/quiet drain check with several exact-byte-count cases. Rerun
the full qualification against the corrected revision; the earlier run
was not green.

### Measured Linux performance evidence

[Headless comparative run at 5c1005ad](https://github.com/snapetech-org/kwiNG/actions/runs/51646889365)
completed 100 comparable real-GUI trials (20 per app), 12 phase-profiled
kwiNG trials, and the isolated ten-tab test. It passed all benchmark steps.
Pooled medians across the regular four workloads:

| Terminal | Startup to worker (ms) | Peak sampled tree RSS (MiB) |
| --- | ---: | ---: |
| kwiNG | 515.03 | 307.18 |
| Alacritty | 114.01 | 145.34 |
| Kitty | 235.42 | 218.37 |
| Konsole | 148.16 | 83.58 |
| xterm | 63.46 | 11.15 |

Previous b0b3c4ce evidence was 551.75 ms / 303.41 MiB for kwiNG. The
latest pooled startup median is 6.7% lower, while peak RSS is 1.2%
higher. This is an across-run observation, not causal proof or an overall
memory improvement. Other terminals still start faster and use less RSS.

The phase-profiled kwiNG workload medians were approximately 225–227 MiB
before output, 227–308 MiB peak while writing, and 227–235 MiB settled.
In the single ten-tab trial, one idle tab used 243.59 MiB; ten idle tabs
used 256.25 MiB (12.66 MiB incremental); nine hidden tabs produced 900,000
lines / 45,000,000 bytes with a peak sampled tree RSS of 493.61 MiB and
settled at 263.94 MiB. This qualifies the actual multi-tab scenario and
provides a baseline, not a pre/post multi-tab improvement claim. The
benchmark excludes controlled worker processes from CPU/RSS sampling,
uses a software Xvfb display, and is not a hardware frame-latency test.

### Qualified implementation revision

[Linux qualification at 79ebca66](https://github.com/snapetech-org/kwiNG/actions/runs/51648096282)
completed successfully: the 16 core application/workflow CTest entries,
including reviewed command execution and interrupted/corrupt checkpoint
recovery, passed. The live tmux provider fixture passed native copy-mode
search, Emacs selection movement and explicit paste-buffer copying, SGR,
classic and non-ASCII UTF-8 mouse reports, and a forced stream pause,
recovery and subsequent command. All 16 terminal protocol, process, input,
history and accessibility CTest entries passed, including the expanded
exact-byte PTY drain tests and hidden-view restoration. Linux Secret Service,
authenticated relay, WASI, SSH/SFTP and Linux package staging passed as
well. [Flatpak bundles](https://github.com/snapetech-org/kwiNG/actions/runs/51648096331)
passed for that same code revision. Automated accessibility evidence is not
a physical NVDA, VoiceOver or Orca qualification.


### Dependency, compensation and segmented output continuation

- **K41 / X02:** reviewed macro recipes now accept stable-ID prerequisite
  graphs with bounded, deterministic serial topological execution and full
  cycle/missing/duplicate/self-dependency validation. Existing linear recipes
  retain their order. A skipped prerequisite blocks its dependent; explicitly
  skip blocked work to continue independent branches. The editor exposes graph
  prerequisites, command timeouts and optional exact compensating commands.
  Timeout is an uncertain outcome, not evidence of a failed/no-effect command.
  Named recipes are discoverable and pinnable in the action palette by hashed
  name; the selected revision and actual pane are checked again before review.
  No palette action runs a command.
- **Recovery:** an explicit reverse-order compensation plan includes only
  real successful command exits with authored compensation. It requires
  separate review and progress confirmation, preserves forward states in a
  version-2 checkpoint and excludes manually resolved, failed or skipped steps.
  Failed, ambiguous or interrupted compensations require inspection. This is
  a bounded serial dependency/compensation executor, not a general parallel
  orchestration engine or guaranteed transactional undo.
- **K20/K25:** optional UTC-log rotation across 1–8 individually bounded
  segments, preserving exact packet chunks and receipt timestamps at rotation;
  never delete older data to make room. Existing store quotas remain. The
  viewer identifies capture/segment and exports one segment or contiguous
  reviewed saved segments with explicit timeline boundaries. Each segment has
  independent replay state. The version-1 single-segment format stays
  supported. No reconstructed emission time or secret detection is claimed.
- **K33:** ordinary reviewed/direct key and literal text requests recheck
  normal pane mode at the tmux server immediately before dispatch; an observed
  mode change clears unsent input. Both axes of terminal mouse wheel input
  are forwarded with bounded high-resolution accumulation. The provider
  fixture exercises actual SGR horizontal wheel bytes and mode-change refusal.
  Generated modified punctuation is octal-quoted and covered by a real raw-input
  fixture. Full enhanced keyboard release protocols and graphics remain open.
- **K01:** account-profile and team relay HTTP managers are allocated on first
  request, not when their objects are constructed. This is a demand-driven
  initialization change. The isolated tmux/share/replay renderer caches its
  32 font combinations, skips undecorated blanks, avoids redundant painter
  state changes, and coalesces live pane-change signals per repaint. This is
  not the native PTY renderer. No measured memory/startup gain is asserted without
  a comparable run.

The Linux [44bb9027 run](https://github.com/snapetech-org/kwiNG/actions/runs/51650602330)
passed build and core desktop/workflow qualification for the initial graph
and compensation implementation. The subsequent rotation build exposed a
Qt byte-string-builder assignment error; corrected at 6afff7fb. Qualification
of the combined code must be recorded against its own revision, rather than
inferred from the earlier graph run. Physical screen readers, native hardware,
trusted installers and authorized relay installation remain external gates.

The corrected combined [Linux revision 6afff7fb](https://github.com/snapetech-org/kwiNG/actions/runs/51651585998)
completed successfully, including all 16 core workflow/application CTest
entries, actual Qt relay, Linux Secret Service, WASI, real project and
multiplexer providers (tmux 3.8a, horizontal SGR wheel and server mode
refusal), all 16 terminal protocol/input/accessibility/history CTest entries,
loopback SSH/SFTP and Linux package staging. [Flatpak](https://github.com/snapetech-org/kwiNG/actions/runs/51651586046)
and [Fedora RPM](https://github.com/snapetech-org/kwiNG/actions/runs/51651586005)
also passed for that exact revision. This qualifies the graph, rotating
recording and named-runbook work at that revision. Later timeout, punctuation
and isolated-renderer changes need their own results.

The [comparative run at 6afff7fb](https://github.com/snapetech-org/kwiNG/actions/runs/51651586112)
completed successfully: 100 standard trials (20 per application), 12
phase-profiled trials, and ten actual tabs with nine hidden writers totaling
900,000 lines / 45,000,000 bytes. Pooled regular-trial medians:

| Terminal | Startup to worker (ms) | Peak sampled tree RSS (MiB) |
| --- | ---: | ---: |
| kwiNG | 655.81 | 295.26 |
| Alacritty | 140.85 | 145.36 |
| Kitty | 292.64 | 220.22 |
| Konsole | 182.44 | 83.71 |
| xterm | 81.74 | 11.12 |

Compared with the preceding 515.03 ms / 307.18 MiB kwiNG run, sampled
RSS fell 3.9%, while startup increased 27.3%; competing applications also
had slower startup in this run. These headless runs are not controlled
causal evidence of an optimization. In the one ten-tab trial, one idle tab
used 242.10 MiB, ten idle tabs 255.25 MiB, writing peak sampled RSS was
335.81 MiB, and settled RSS was 263.00 MiB. The prior writing peak was
493.61 MiB; only seven writing samples were obtained in the new trial,
so do not treat this peak comparison as a verified 32% native memory win.
Native GPU and hardware performance parity remain open.

[Linux at c557b895](https://github.com/snapetech-org/kwiNG/actions/runs/51651925024)
subsequently passed, including the reviewed timeout and manually resolved
non-compensatable command regression. [Flatpak](https://github.com/snapetech-org/kwiNG/actions/runs/51651924978)
and [Fedora RPM](https://github.com/snapetech-org/kwiNG/actions/runs/51651925052)
also passed for that revision. [Linux at cae5664c](https://github.com/snapetech-org/kwiNG/actions/runs/51652190671)
passed the expanded live tmux raw-key fixture and the inherited application,
terminal and provider qualification suite.

The final code revision, [f6a61879 Linux qualification](https://github.com/snapetech-org/kwiNG/actions/runs/51652630186),
passed compilation, all core application/workflow entries, account/relay,
Secret Service, WASI, live project and multiplexer provider fixtures (including
the raw-key and mode-checked mouse fixture), terminal protocol/history/input
and accessibility, isolated renderer style/color/blank-cell regression,
live SSH/SFTP and package staging. Both [Flatpak bundles](https://github.com/snapetech-org/kwiNG/actions/runs/51652630209)
and [Fedora RPM](https://github.com/snapetech-org/kwiNG/actions/runs/51652630231)
passed for that revision. The comparative measurement above is for an earlier
revision in this batch, not a measurement of the final isolated renderer.
No physical screen reader, native hardware comparative or release credential
qualification is implied.

The local Release build on `kspld0` for the `f6a6187` code plus a corrected
search-count sentinel and a range-loop warning cleanup passed all 47 CTest
targets under Xvfb. Eight fixture-dependent cases inside `sessionmodeltest`
were skipped because isolated remote, credential-store, tmux, Wasmtime and
relay fixtures were unavailable. The application-menu, runbook recovery,
tmux renderer and exact PTY-drain tests passed. The appearance-settings test
passed while logging three null-property QML warnings from the installed
Kirigami ScrollablePage and desktop ScrollBar during settings-window close.
The application testcase reproduces them; no minimal dependency-only
reproducer or app-level fix is established yet. This warning remains open.

### Accessibility and discoverability source pass

The searchable in-app tool guide now links each action topic to its matching
workspace-guide section and includes a direct documentation-index route.
Long-form project guides have contents lists, and README and guide pages link
to the documentation index and accessibility guide. Pane-header actions and
tab-close controls participate in keyboard focus; icon hints appear on hover
and focus, and terminal search exposes its Enter, Shift+Enter and Escape
controls to assistive technology. A local Release build compiled the updated
QML with tests disabled. This is source/build evidence only: the manual Orca,
NVDA, VoiceOver, scaling, and high-contrast rows remain unrun in the
[qualification matrix](native-qualification.md#manual-nvda-voiceover-orca).

### December 24 — typed runbooks, frame reuse and tmux protocol follow-up

- `c817ea46`: recipe-wide typed inputs (text/integer/boolean/absolute path),
  passed only as per-step `KWI_INPUT_*` environment values to authored local
  commands and their compensations. Exact input values must be reviewed again
  to resume; a run-salted input digest and sparse progress journal are
  persisted, not the values. Explicit parallel dependency waves of 2–4
  ready noninteractive steps stop scheduling on failure, retain already
  completed steps, and leave interrupted active steps uncertain for review.
  Compensation follows reverse dependency order.
- `653ab376`: frame snapshot caching, incremental visible blink tracking,
  consolidated isolated-renderer background painting and frame reuse for
  matching tmux captures. Negotiated tmux extended keyboard format, pane
  input-off state, bounded image storage, and text-capture/stream parity.
- `ea5ee3c8`: reviewed per-step accepted exit codes and exact result status,
  normal/manual compensation distinction, lazy palette watcher, cached
  font metrics, and no QML allocation for an invalid new-window preset.
- `4cecde27`: accept bounded inline Kitty graphics in tmux passthrough
  streams when the provider permits it; do not accept wrapped non-graphics
  controls or file/shared-memory transports.
- `fcd3fbac`: explicit printable extended-key encoding for the foreground
  application's reported mode and format, validated at server dispatch;
  additional typed-input, failed-wave and stop/recovery regression coverage.
- `58b2bd41`: explicit pane-bound reviewed multiline paste, maximum
  2,048 UTF-8 bytes, with no shared paste buffer, no implicit Enter, and
  server-side refusal when the foreground bracketed mode changes.
- `be06e7d7`: materialize the graphics regression's Qt byte-array
  concatenations before passing views to the decoder.

[Linux at c817ea46](https://github.com/snapetech-org/kwiNG/actions/runs/51655210585)
passed the full suite including the new typed-input and parallel-wave
regressions. [Linux at 653ab376](https://github.com/snapetech-org/kwiNG/actions/runs/51656242229)
and [ea5ee3c8](https://github.com/snapetech-org/kwiNG/actions/runs/51656860727)
passed core and terminal CTest groups but failed the added live extended-key
fixture. The explicit encoder and diagnostic were added subsequently; do
not treat the fixture as passing based on the earlier unit-test results.
[Flatpak](https://github.com/snapetech-org/kwiNG/actions/runs/51656860292)
and [Fedora RPM](https://github.com/snapetech-org/kwiNG/actions/runs/51656860510)
passed for ea5ee3c8. Linux and comparative build at 4cecde27 failed on the
graphics test's Qt byte-array builder conversion, corrected at be06e7d7.
[Combined Linux qualification](https://github.com/snapetech-org/kwiNG/actions/runs/51658757876)
must be completed against that corrected revision before asserting the
new live keyboard/graphics/paste fixtures pass.

Comparative Linux headless results (20 standard trials per application per
run, medians, startup to worker / peak sampled tree RSS):

| Terminal | 653ab376 ms | 653ab376 MiB | ea5ee3c8 ms | ea5ee3c8 MiB |
| --- | ---: | ---: | ---: | ---: |
| kwiNG | 701.34 | 296.70 | 629.92 | 301.28 |
| Alacritty | 140.51 | 145.31 | 133.25 | 145.04 |
| Kitty | 306.22 | 219.25 | 285.45 | 219.48 |
| Konsole | 190.90 | 83.71 | 172.26 | 83.69 |
| xterm | 84.66 | 11.18 | 75.37 | 11.20 |

[653ab376 run](https://github.com/snapetech-org/kwiNG/actions/runs/51656242289);
[ea5ee3c8 run](https://github.com/snapetech-org/kwiNG/actions/runs/51656860558).
The second measurement is faster than the first, but memory is slightly
higher; all comparators also started faster in the second run. Neither a
causal optimization gain nor native-hardware performance parity is proved.
The product remains slower and uses more sampled tree RSS than the
comparators in this harness. Physical screen-reader, native performance,
trusted signing/installer and authorized relay-host installation gates
remain separate. The provider and capability backlog still applies; the
control workspace does not fabricate graphics absent from the stream, or
claim all tmux/Kitty/Sixel modes are available.

Follow-up: the first combined paste build also exposed a Qt byte-array
builder conversion in the scoped-target replacement (Linux
[58b2bd41](https://github.com/snapetech-org/kwiNG/actions/runs/51658670823)).
The concrete byte-array target fix is at `fc09ea8c`; its
[Linux run](https://github.com/snapetech-org/kwiNG/actions/runs/51659270887)
is the current combined code qualification. Locally, all four embedded
Python fixtures parse, the shell script passes `bash -n`, and isolated
raw-PTY round trips for classic, xterm extended, CSI-u, and Unicode
bracketed paste record exactly the expected bytes. These fixture checks
do not substitute for the live provider round trip.

At `cc517d28`, runbook commands additionally remove stale reserved
`KWI_INPUT_*` variables inherited by the desktop process before
inserting the reviewed values. The regression plants an undeclared
parent input and checks both a parameterized command and a later
unparameterized recipe. [Combined Linux qualification](https://github.com/snapetech-org/kwiNG/actions/runs/51659625227)
was started for that revision. This is input-namespace hygiene, not an
assertion that local runbooks are sandboxed from the rest of the host
environment.

### Advanced graphics, extension lifecycle and workflows (2026-12-24)

- `325abb0a`: deterministic live raw-PTY bracketed-paste refusal check.
  [Full Linux workflow](https://github.com/snapetech-org/kwiNG/actions/runs/51661337144)
  passed, including live tmux extended-key xterm/CSI-u, wrapped Kitty,
  bracketed paste, mouse and copy-mode fixtures. Flatpak
  [51661337177](https://github.com/snapetech-org/kwiNG/actions/runs/51661337177)
  and Fedora [51661337249](https://github.com/snapetech-org/kwiNG/actions/runs/51661337249)
  passed both architectures.
- `b69ae326`: atomic signed registry with one previous verified release,
  explicit enable/disable and rollback, cross-window authorization-generation
  checks, per-invocation grants, exact-result approval, legacy registry migration
  and damaged record recovery. The [Linux live Wasmtime fixture](https://github.com/snapetech-org/kwiNG/actions/runs/51661794410)
  passed the extension tests; that overall run failed the subsequent live tmux
  image fixture. [Both Flatpak builds](https://github.com/snapetech-org/kwiNG/actions/runs/51661794349)
  and [both Fedora builds](https://github.com/snapetech-org/kwiNG/actions/runs/51661794367)
  passed.
- `2c66a6f1`: bounded seven-bit OSC 1337 File and multipart inline bitmaps,
  and static DCS Sixel. All use native Kitty placements, strict input and
  decode budgets, and preserve other VT sequences. Tests cover exact pixels,
  transparent rasters, palette registers, packet fragmentation, malformed
  input, non-inline refusal and reset/recovery. [Flatpak](https://github.com/snapetech-org/kwiNG/actions/runs/51662690938)
  and [Fedora](https://github.com/snapetech-org/kwiNG/actions/runs/51662691003)
  passed both architectures. [Linux](https://github.com/snapetech-org/kwiNG/actions/runs/51662691014)
  passed all 16 CTest groups (including terminal protocol qualification) and the
  real WASI fixture, but failed the separate live tmux image-appearance assertion
  before the capture-reconciliation change. [Comparative performance](https://github.com/snapetech-org/kwiNG/actions/runs/51662691049)
  completed. Standard 20-trial medians in that headless run:
  kwiNG 490.27 ms startup-to-child, 299.38 MiB sampled tree peak RSS,
  1.045 sampled tree CPU-s; Alacritty 113.58 ms, 145.27 MiB, 0.24 CPU-s;
  Kitty 237.36 ms, 218.64 MiB, 0.435 CPU-s; Konsole 151.87 ms, 83.48 MiB,
  0.425 CPU-s; xterm 62.20 ms, 11.15 MiB, 0.23 CPU-s. The harness and
  workload are not a native-hardware or GPU/frame measurement. Comparators
  also started faster than in prior runs; no causal speedup is claimed.
- `b153657a`: signed protocol v3 adds grant-aware requests and separately
  reviewed create-only snippet, runbook and literal watch proposals. Existing
  validated stores reject duplicates under lock; private or stale panes are
  refused. No guest can execute a saved recipe, arm a watch, overwrite an
  existing definition or issue arbitrary host actions. Local package signing
  and tamper tests passed; [Linux qualification](https://github.com/snapetech-org/kwiNG/actions/runs/51663355489)
  exercises the real v3 WASI fixture.
- `62dae7c1`: preserve a matching live graphic despite independently sampled
  cursor metadata, retry a racing capture once and recover persistent mismatch.
  The real provider fixture uses explicit raw-PTY draw/delete handshakes
  rather than a fixed image lifetime. [Full Linux qualification](https://github.com/snapetech-org/kwiNG/actions/runs/51663590506)
  passed: both 16-group CTest selections, real Wasmtime v3 extension runtime,
  Linux Secret Service, real project providers, real tmux control-mode
  (including draw/delete, extended keys, paste, mouse and copy mode), live
  SSH/SFTP and packaging. This confirms the corrected revision, not every
  provider version or subsequent change. Both [Flatpak](https://github.com/snapetech-org/kwiNG/actions/runs/51663590395)
  and [Fedora](https://github.com/snapetech-org/kwiNG/actions/runs/51663590513)
  passed x86_64 and aarch64 at the same revision.
- `7263a97d`: bounded asynchronous local extension catalog, exact-byte review,
  signature-checking CLI inspection and matching-fingerprint distinction.
  Catalog discovery never trusts publishers, installs or runs code.
  Local Python signing, tampering and inspection tests passed, along with
  direct CLI pack/inspect and wrong-fingerprint refusal.
  [Full Linux qualification](https://github.com/snapetech-org/kwiNG/actions/runs/51663882635)
  passed including the new catalog's real WASI fixture and a second successful
  live tmux regression. Both [Flatpak](https://github.com/snapetech-org/kwiNG/actions/runs/51663882638)
  and [Fedora RPM](https://github.com/snapetech-org/kwiNG/actions/runs/51663882477)
  passed x86_64 and aarch64.

Scope: legacy bitmaps are not complete DEC Sixel emulation. Animated GIF and
WebP inline payloads now use validated full-canvas Kitty animation frames,
delays, and source loop counts, with a 32-frame, 8 MiB decoded, 11 MiB encoded
budget and first-frame fallback on malformed or over-budget input. DECSDM
mode 80 set draws from home without scrolling; reset is the default and scrolls
from the active cursor through terminal margins. Fixed-position Sixel restores
a pre-existing pending-wrap state using the libghostty-vt formatter. The
VT340 16-color default map is used, with extended registers black until
defined. tmux copy-mode reconstructs graphics from matching replayed output
within 4,096 physical lines received since control attach. Pre-attach output,
paused-stream gaps, evicted graphics and mismatching text remain text-only
because tmux captures contain no image payload. No full-Sixel DA capability
claim is made. The signed SDK remains a bounded, reviewed request/response
system, not unrestricted background plug-ins or a remote marketplace. Physical
reader tests, native hardware qualification and signed distribution remain
separate gates. Track the linked runs rather than treating newly authored
fixtures or successful packaging as equivalent to runtime qualification.

At `5cd8ac73`, the native session integration fixture also emits both an inline PNG and a
Sixel raster through an actual shell PTY, verifies their distinct image
pixels through the session frame, then acknowledges and
checks clean exit. It complements the direct libghostty decoder fixtures.
[Full Linux qualification](https://github.com/snapetech-org/kwiNG/actions/runs/51664232183)
passed; both 16-group CTest selections, including the real PTY sessiontest,
real Wasmtime, live tmux control and Secret Service, SSH/SFTP and package
staging passed. Both [Flatpak architectures](https://github.com/snapetech-org/kwiNG/actions/runs/51664232156)
passed. This is actual Linux CI evidence, not physical Windows/macOS or
screen-reader qualification.

### Accessibility and user-local install qualification (2026-12-24)

- `c4aa03e` adds accessible labels, role-aware names, keyboard guidance, and
  help links across the main window, terminal controls, settings, session
  sharing, and workflow dialogs. These changes improve automated and
  keyboard-accessible discovery; they do not replace physical screen-reader
  testing.
- The merged `ce73081` head passed [Linux](https://github.com/snapetech-org/kwiNG/actions/runs/51665581928),
  [Fedora RPM](https://github.com/snapetech-org/kwiNG/actions/runs/51665581830),
  [Flatpak](https://github.com/snapetech-org/kwiNG/actions/runs/51665581820),
  and the [comparative terminal benchmark](https://github.com/snapetech-org/kwiNG/actions/runs/51665581900).
- A local x86_64 Release build of `ce73081` plus `9dc6f8d` and `6610914`
  passed all 47 Xvfb CTest entries, the standalone KPart test, and all eight
  Python qualification tests. The installed `/home/keith/.local/bin/kwing`
  reports version `0.3.81`; its installed terminal QML module is present and
  the offscreen startup log has no QML import or JavaScript errors. The
  isolated D-Bus startup did report that `/run/user/1000/doc` was already in
  use by another document-portal instance, so this check is not a claim of
  physical-display qualification.
- `kspls0` could not be reached over SSH (`No route to host`), so the user-local
  install was completed only on `kspld0`. Recheck the secondary host when its
  network route is available.

### Terminal graphics and signed pane-scoped extension expansion

- DPI-aware iTerm cell-size reporting and ordered native/adapter replies;
  shared/private Sixel color registers, legacy raster aspect and blank
  raster extent handling. Decoder regressions cover fragmented queries,
  palette state and malformed input.
- Reviewed tmux passthrough recognizes static iTerm and Sixel graphics in
  addition to Kitty, does not forward unrelated control strings, and obeys
  cursor preservation. Live tmux fixtures verify image pixels and clearing.
- Signed SDK v4 adds invocation-pane binding, explicitly reviewed minimal
  metadata, create-only host/compound-watch/serial recipes and independently
  approved local-shell/SSH proposals. Package-signing compatibility and
  live runtime tests cover stale/private targets and grant restrictions.
- These are code-level improvements, not evidence of full graphics protocol
  coverage, graphical competitor parity, unrestricted extension support,
  or native Windows/macOS qualification.

Sixel capability discovery now advertises static raster support through DA1
and permits XTSMGRAPHICS negotiation of color-register count (1–256), current
geometry and a safe maximum raster rectangle. Invalid values, geometry
mutation and unimplemented ReGIS report errors; RIS restores defaults.
Fragmented and interleaved query, invalid palette and post-reset fixtures
exercise the behavior. See the [XTerm control reference](https://invisible-island.net/xterm/ctlseqs/ctlseqs.html)
and [workspace guide](workspace-tools.md#legacy-inline-graphics-in-native-terminal-panes).

Extension authors also have a signed offline exercise CLI. It simulates
reviewed v4 metadata, verifies the trusted publisher and runs the exact
module with Wasmtime restrictions, validates bounded responses and reports
granted versus withheld proposals without any host-side dispatch. Structural
and live sandbox fixtures cover request/privacy boundaries and runtime
fuel, memory and output limits. The desktop remains authoritative for
actual workflow and target validation.

The native extension parser now rejects duplicate or escape-equivalent JSON
object names in signed packages, registry records, responses and nested
workflow values, aligning review with the SDK's strict parsing. It also
reserializes only canonical host-generated pane metadata after the reviewed
snapshot matches, rather than trusting caller-supplied variant types.

Application-emitted iTerm SetMark now integrates with tracked bookmarks:
exact stream positions, opt-in per pane, a bounded separate application
queue, source labels, user promotion and private/alternate-screen
exclusions. The renderer and session-model fixtures cover fragmented marks,
cursor anchoring across scrollback, capacity and privacy.

### Qualification corrections

The earlier program-mark change needed to cross the exported Session API
rather than directly linking a private renderer method; `56a7497d` corrected
that linkage and the Linux build succeeded. The subsequent Linux run exposed
two independent regressions: a modal first-run tour blocked standard actions,
and the stream-isolation regression still expected a now-supported SetMark
sequence to remain ordinary VT bytes. The first-run guide is now a nonblocking,
dismissible hint and its explicit launch remains available from Help. The
qualification fixture verifies both the hint and the original action availability.
The stream fixture checks the new mark event separately from unchanged VT bytes.

### Final December 24 build and user-local installs (`573caf2`)

- `573caf2` isolates the KPart GUI test on an offscreen Qt platform and a
  private D-Bus session. This prevents an unrelated desktop portal service
  from keeping the test process pipe open after its assertions finish.
- A clean local Release build passed all 49 CTest entries under Xvfb with
  `QT_QPA_PLATFORM=xcb`; the standalone KPart case is included. The Python
  extension SDK suite passed 12 tests and 23 subtests on the same source tree
  at its preceding code revision. The `kwing` CLI reports `0.3.81`.
- The user-local install is now present on both `kspld0` and `kspls0`. The
  latter needed its already-declared Arch runtime dependencies
  `kirigami-app-components` and `libghostty-vt`; its installed executable has
  no unresolved shared libraries, reports `kwing 0.3.81`, and includes the
  terminal QML module and application desktop entry. An isolated offscreen
  startup remained alive for eight seconds. The only captured warnings were
  from the GTK portal backend trying to open a display over SSH; this does not
  count as physical display qualification.
- Hosted Linux, Fedora RPM, Flatpak, and optional embedded-cloud-console runs
  for `573caf2` all completed successfully: [Linux](https://github.com/snapetech-org/kwiNG/actions/runs/51677940484),
  [Fedora RPM](https://github.com/snapetech-org/kwiNG/actions/runs/51677940503),
  [Flatpak](https://github.com/snapetech-org/kwiNG/actions/runs/51677940454),
  and [optional embedded cloud console](https://github.com/snapetech-org/kwiNG/actions/runs/51677940474).
  Physical screen-reader, compositor, GPU, and native Windows/macOS
  qualification remain open, as do the broader parity rows in the
  [full-scope plan](full-scope-plan.md).

### K01 local performance baseline and startup trace

- On `kspld0` (Arch Linux x86-64), the comparable Xvfb/software-rendered
  harness completed 80/80 trials: five repetitions of plain, Unicode, styled,
  and rewrite output for kwiNG, Kitty, Konsole, and xterm. Median
  startup-to-child / writer throughput / sampled peak process-tree RSS were:

  | Terminal | Startup (ms) | Writer (MiB/s) | Peak RSS (MiB) |
  | --- | ---: | ---: | ---: |
  | kwiNG | 428 | 55.9 | 200 |
  | Kitty | 271 | 87.2 | 220 |
  | Konsole | 230 | 23.7 | 94 |
  | xterm | 55 | 34.5 | 11 |

- The latest instrumented build completed another 20 kwiNG trials with median
  startup of 374 ms, throughput of 58.9 MiB/s, and peak RSS of 200 MiB. These
  sequential runs do not establish a performance improvement; cache and run
  order differ. The harness measures child start, writer completion, CPU, and
  process-tree RSS, not presented-frame latency.
- `KWI_STARTUP_TRACE=1` now reports process setup, action construction, Main
  QML load/create, session/tab creation, event-loop entry, and first frame to
  stderr. Unset or `0` stays silent. A single isolated software-X11 launch
  measured 57 ms to load Main QML, 148 ms to create it, and 409 ms from process
  entry to first frame. This remains the end-to-end launch baseline; no
  comparable Release after-measurement is available yet.
- Qt 6.12.1 QML-profiler traces showed a 26.33 ms top-level creation range for
  the hidden layout-save error prompt. The prompt now uses `DialogLoader` and
  is created only when the save error path runs. The post-change trace has no
  prompt creation range (the type still takes 1.26 ms to compile). The trace
  is instrumented, so this verifies the specific object cost without claiming
  a comparable end-to-end startup reduction. The focused workflow-dialog case
  and all 49 CTest targets pass with the lazy path.
- Commit `5b65353` is installed on both `kspld0` and `kspls0`. Each reports
  version `0.3.81`, has no unresolved shared libraries, and contains the
  terminal QML module and application entry. Installed GUI smoke runs reached
  first frame under Xvfb on both hosts without QML load errors; their 600 ms
  and 543 ms startup samples are separate smoke runs, not a cross-machine
  performance comparison.
- `perf record` could not open sampling events under this host's
  `perf_event_paranoid=2` policy. The policy was left unchanged. Native
  compositor frame latency, a same-hardware comparator run, and a measured
  startup or memory reduction remain open K01 acceptance work.

### December 24 first-run hint follow-up

- `Main.qml` now creates the welcome `InlineMessage` only for eligible normal
  windows after a current session exists. Command-driven windows avoid that
  object entirely. Once created, it stays owned by its Loader after the tour
  is marked seen, preventing the tour close path from invalidating a live
  QML reference.
- `windowmanagertest` checks the command-window no-load case, normal first-run
  visibility, and workflow-dialog behavior. The getting-started tour regression
  test confirms the hint remains valid and hides after the tour is completed.
  The Release build passed all 49 CTest cases, including these cases.
- The focused workflow-dialog test also passed with `QT_QPA_PLATFORM=wayland`
  under private headless Weston. The menu test cannot open its grabbing popup
  from QTest's synthetic in-process click: Weston reports that the parent
  window has not received Wayland input. A test-side `requestActivate()` also
  cannot manufacture a compositor activation token. This records a test-input
  limitation, not successful native Wayland menu qualification; real pointer
  and keyboard interaction on supported compositors is still required.
- At this point in the implementation log, no comparable Release first-frame
  measurement was available. The 30-pair follow-up below found no supported
  application-wide launch gain. The 26.33 ms profiler range above belongs to
  the separate hidden layout-error prompt; do not add the measurements.

### K01 paired first-frame recheck and install (`b5f4494`)

- Compared `0039f64` with `b5f4494` in 30 randomized same-host pairs on
  `kspld0`. Each run launched a fresh process with an isolated configuration
  and data directory, `--execute /bin/cat`, Qt's software renderer, Xvfb/XCB,
  and a private D-Bus session. All 60 launches produced the instrumented
  first-frame event. OS page caches were not cleared; this measures fresh
  application processes, not cold-boot performance or a native compositor.
- Median first-frame times were 336.106 ms at `0039f64` and 342.982 ms at
  `b5f4494`. The paired median delta was +7.305 ms, mean +1.359 ms, with a
  95% bootstrap interval for the mean of -15.128 to +17.677 ms. The interval
  includes zero, so this change has no demonstrated end-to-end performance
  gain or loss. Keep the QML change only for avoiding a hidden message object
  in command-driven windows; continue K01 profiling before claiming speedup.
- The new install archive
  `kwing-b5f4494-install.tar.gz` (SHA-256
  `032c78fc2c29164cc316826a175efffdb8bc48e4f215c5ae74eeda838550f107`)
  was installed on `kspld0` and copied to `kspls0`; executable hashes match,
  both report `kwing 0.3.81`, and neither has unresolved shared libraries.
  Isolated Xvfb launches reached first frame in 393.560 ms on `kspld0` and
  741.781 ms on `kspls0`; these separate smoke runs are not a comparison
  between machines. An existing desktop kwiNG process was left running.
- Hosted Linux, Fedora RPM, Flatpak, and comparative benchmark jobs for
  `b5f4494` all passed: [Linux](https://github.com/snapetech-org/kwiNG/actions/runs/51691772976),
  [Fedora RPM](https://github.com/snapetech-org/kwiNG/actions/runs/51691772902),
  [Flatpak](https://github.com/snapetech-org/kwiNG/actions/runs/51691772924),
  and [comparative benchmark](https://github.com/snapetech-org/kwiNG/actions/runs/51691772866).
- CMake's local install hook emitted `gtk-update-icon-cache: The generated
  cache was invalid` while updating the existing user icon tree. The seven
  installed kwiNG icons pass an isolated cache-generation check using the
  repository's `index.theme`; the desktop entry and icon files are present.
  CMake updated the user's `.icon-theme.cache` as part of its normal hook; no
  other user icon files were changed by this task.

### December 28 competitor continuation: Focus Mode and new source leads

- Added a reversible Focus Mode action with Ctrl+F12, action-palette and View
  menu access. It hides the kwiNG tab/tool bar, message strip and application
  menus, keeps OS window controls and pane headers, and remains separate from
  Full Screen. Appearance settings can start newly opened windows in Focus
  Mode.
- Extended the competitor register with ConEmu's named multi-tab tasks and
  startup tab/pane restore, and Contour's daemon-hosted sessions, named layouts,
  command blocks, control API and MCP surface. These are sourced leads whose
  lifecycle and permission behavior still needs release-specific comparison.
- Focus Mode is implemented in the source tree; this continuation was not
  built or runtime-qualified here.
- Added an opt-in initial-window setting that restores the most recently saved
  quick workspace as fresh shells. Explicit command, preset and directory
  launches take precedence; unavailable saved profiles or folders fall back to
  a default shell rather than silently substituting a workspace pane.
- This startup-restore change is in the source tree and was not built or
  runtime-qualified here.
- Quick Select now accepts up to 16 user-defined regular expressions for
  visible terminal text. Pattern validation and per-pattern matching limits
  keep this extensibility bounded; copying, inserting and opening remain
  separate explicit actions. This change is in the source tree and was not
  built or runtime-qualified here.
- Launch presets can now carry optional terminal color scheme, font family and
  font size overrides while preserving application-level defaults when left
  empty. Portable preset format v2 includes independently reviewed appearance
  fields and continues to read v1 files. Encrypted team transfer and profile
  synchronization carry those fields, with color scheme and font settings
  treated as separate merge groups. This change is in the source tree and was
  not built or runtime-qualified here.
- Presets can also override background opacity independently, with an explicit
  application-default choice. Portable preset format v3 carries the value;
  local v1/v2 and portable v1/v2 inputs remain readable. Encrypted transfer and
  profile sync preserve opacity, and profile sync merges it as its own field
  group. This change is in the source tree and was not built or
  runtime-qualified here.
- **Toggle Background Transparency** temporarily makes the current pane opaque
  when its configured profile or application opacity is below 100%, then
  restores that configured value. The toggle is pane-local, searchable and does
  not write to the preset. This change is in the source tree and was not built
  or runtime-qualified here.
- Appearance can export the selected terminal palette to a new local Konsole
  `.colorscheme` file. Existing destinations are refused; the system palette
  is serialized with the same scheme fields. This change is in the source tree
  and was not built or runtime-qualified here.
- Separate light and dark terminal schemes can follow the appearance reported
  by Qt. Each unset choice falls back to the ordinary Terminal scheme; explicit
  preset schemes continue to take precedence. This change is in the source tree
  and was not built or runtime-qualified here.
- Launch presets can now choose their own light and dark terminal schemes,
  falling back through the preset's ordinary scheme to the application pair.
  Local preset format and reviewed portable JSON are v4 and continue to read
  earlier formats; encrypted transfer and profile sync carry each pair member
  as an independently mergeable field. This change is in the source tree and
  was not built or runtime-qualified here.
- Appearance now has a searchable color-scheme browser. Selecting a scheme
  previews it across live terminal windows through a transient override;
  Apply Scheme stores it for the active system appearance, while Cancel clears
  the preview without changing settings. Eight recently applied local schemes
  are promoted in the list. This change is in the source tree and was not built
  or runtime-qualified here.

## December 29 continuation: Windows Terminal tab width modes

- Added the documented `equal`, `titleLength`, and `compact` root setting to
  kwiNG's Appearance page and persistent KConfig. Equal widths share the
  horizontal row, title-length widths follow each tab's content, and compact
  mode reduces inactive tabs to an icon while preserving the active title.
  The left sidebar keeps its uniform-width rows and existing overflow controls.
- Windows Terminal `settings.json` review now displays the root tab-width mode
  as a separate opt-in app-wide choice, validates the three documented strings,
  and applies it only after the selected profile imports successfully against
  the reviewed source revision.
- Headless build passed. `terminalpresetstest`, `terminalsettingstest`,
  `application-windowsTerminalPresetImportReview`, and
  `windowmanager-tabWidthModesAndCompactGeometry` passed. This qualifies the
  settings, import flow, and layout behavior in the Linux test environment;
  it does not establish parity for other outstanding competitor capabilities.

## December 29 continuation: Windows Terminal new tab position

- Added an Appearance policy for inserting tabs after the active tab or at the
  end of the row. `TabModel` uses it for normal tab creation; restore and move
  operations with explicit indices keep their requested positions. The
  existing after-current default remains for new kwiNG installations.
- Reviewed Windows Terminal import recognizes `afterCurrentTab` and
  `afterLastTab`, shows the documented `afterLastTab` default when the key is
  absent, reports unsupported values, and applies the source choice only after
  the selected profile imports successfully at the reviewed revision.
- The full headless build passed. `terminalpresetstest`,
  `terminalsettingstest`, `application-windowsTerminalPresetImportReview`,
  `windowmanager-tabWidthModesAndCompactGeometry`, and
  `windowmanager-newTabPositionBehavior` passed.

## December 29 continuation: Windows Terminal full-screen tab visibility

- Added a persistent Appearance setting to keep the tab strip visible in
  full-screen mode. It defaults off, and the explicit full-screen choice takes
  precedence over single-tab auto-hide while full-screen; Focus Mode still
  hides application chrome.
- Reviewed Windows Terminal import validates and displays the root
  `showTabsFullscreen` boolean, then applies it only after the selected profile
  imports successfully against the reviewed source revision. When the key is
  absent, review shows the documented false default; malformed values are
  identified as unsupported.
- The full headless build passed. `terminalpresetstest`,
  `terminalsettingstest`, `application-windowsTerminalPresetImportReview`,
  `windowmanager-tabWidthModesAndCompactGeometry`,
  `windowmanager-newTabPositionBehavior`, and
  `windowmanager-tabVisibilityInFullscreen` passed with Qt offscreen.
- Windows Terminal documents the option as hidden by default and configurable
  through `showTabsFullscreen`; this qualifies the setting and import behavior
  in the Linux test environment, not global feature parity.

## December 29 continuation: Windows Terminal multi-tab close confirmation

- Added an independent Behavior preference that prompts before closing a
  window with multiple tabs. The running-command confirmation stays separate;
  **Do not ask again** disables the guard that opened the dialog.
- Windows Terminal reviewed import validates `confirmCloseAllTabs`, shows its
  documented true default when absent, and applies it only after the selected
  profile imports successfully against the reviewed source revision.
- The full headless build passed. `terminalpresetstest`, `terminalsettingstest`,
  `application-windowsTerminalPresetImportReview`,
  `sessionmodel-confirmMultipleTabsBeforeClose`, and
  `windowmanager-multiTabCloseConfirmationDialog` passed with Qt offscreen.

## December 29 continuation: Windows Terminal always-on-top mode

- Added a shared, persistent topmost preference, a View/action-palette toggle,
  and native window-hint updates for existing and newly created terminal
  windows.
- Reviewed Windows Terminal import validates `alwaysOnTop`, shows the false
  default when absent, and applies an explicitly selected value only after the
  chosen profile imports successfully against the reviewed source revision.
- The full headless build passed. `terminalpresetstest`,
  `terminalsettingstest`, `application-windowsTerminalPresetImportReview`, and
  `windowmanager-alwaysOnTopPreferenceAppliesToWindows` passed with Qt offscreen.

## December 29 continuation: Windows Terminal title-bar terminal title

- Added a persisted Appearance preference to show the active tab's title or a
  static kwiNG title in the window title bar. The existing application-title
  preference still applies when terminal titles are enabled.
- Reviewed Windows Terminal import validates `showTerminalTitleInTitlebar`,
  shows the documented true default when absent, and applies an explicitly
  selected value only after profile import succeeds at the reviewed revision.
- The full headless build passed. `terminalpresetstest`,
  `terminalsettingstest`, `application-windowsTerminalPresetImportReview`, and
  `windowmanager-activeTerminalWindowTitlePreference` passed with Qt offscreen.

## December 29 continuation: User-defined keyboard action modes

- Keyboard settings now create, edit, and delete up to 16 named shortcut
  modes. Each mode has a unique one-to-four-stroke entry sequence, a 250 to
  10,000 ms timeout, an exit-after-action choice, and up to 32 unique
  one-to-four-stroke bindings to the supported Pane and Tab actions.
- `WindowManager` now matches these sequences per pane. A partial sequence
  waits up to one second for its next stroke. When a short route is also a
  prefix of a longer one, the longer route wins if completed; otherwise the
  short action runs after the timeout. Unmatched buffered prefixes replay to
  the focused terminal, and unmatched current keys continue through normally.
  Entering a mode activates its binding table, and a mapped action can exit
  the mode before dispatch. The action palette lists each mode and its entry
  sequence.
- Named modes can also insert 1 to 512 characters without line breaks or
  forward one-to-four-stroke terminal key sequences. Both payloads are validated
  before persistence; runtime dispatch refuses read-only or inactive panes.
  Text is stored in local Behavior settings, and the action never appends
  Enter, so the binding cannot submit the typed line on its own.
- Each binding can now hold an ordered chain of up to 16 supported Pane/Tab,
  text, and terminal-key actions. Mode activation can push on the current
  mode; key lookup checks the active mode and then lower custom layers, with
  the first layer claiming a sequence. Binding sharing can target every mode,
  selected modes, or every mode except selected modes. Duplicate shared
  sequences resolve to the active or highest layer first, then saved mode
  order.
- Modes can run in every launch profile or only in selected profiles. Entry
  and active binding routes are registered against the focused pane's current
  profile; switching panes or changing the profile clears the active mode
  stack before routing resumes.
- The mode definition is JSON persisted in Behavior settings. C++ validates
  IDs, case-insensitive names, shortcut uniqueness and bounds, timeouts,
  binding counts and action IDs before saving. Settings reject unsupported
  actions and restore the previous value if persistence fails.
- WezTerm documents a stack that searches from the top down and can pop or
  replace the current table; kitty documents keyboard-mode push/pop and
  ordered action mappings; Zellij distinguishes `shared`, `shared_except`,
  and `shared_among`. kwiNG now implements custom-mode stack fallthrough,
  bounded ordered action chains, and those three sharing scopes. iTerm2
  documents key mappings in each profile's Keys pane; kwiNG now scopes named
  mode routes to selected profiles. Profile-specific base input overrides
  outside named modes and physical/IME-qualified routing remain open.
  Windows Terminal also supports ordered action chains and explicit unbinding
  to pass keys through.
- Build passed for `kwing`, `terminalsettingstest`, and `applicationtest`.
  Seven headless tests passed: settings validation/persistence, custom mode UI
  creation, a two-stroke entry sequence, an active action binding, unknown-key
  terminal pass-through, built-in modes, pane/tab shortcuts, action palette,
  and route diagnostics. The custom mode integration also verifies a text-plus-
  Return action chain, shared route resolution from a mode outside the active
  stack, top-to-bottom parent-layer lookup, and multi-stroke terminal-key
  forwarding. The same integration checks the timeout choice for overlapping
  chords, replay of an unmatched prefix, and selected-profile versus
  nonmatching-profile activation. Settings validation checks action counts,
  sharing targets, profile names, text, and forwarded-key sequence bounds.
- The inspected upstream references are [WezTerm key tables](https://wezterm.org/config/key-tables.html),
  [kitty keyboard mappings](https://sw.kovidgoyal.net/kitty/mapping/),
  [Zellij shared bindings](https://zellij.dev/documentation/keybindings-shared),
  [Windows Terminal actions](https://learn.microsoft.com/en-us/windows/terminal/customize-settings/actions),
  and [iTerm2 profile key mappings](https://iterm2.com/documentation-preferences-profiles-keys.html).

## December 29 continuation: Physical keyboard routes and composition safety

- Custom named-mode bindings can now use logical sequences or capture one to
  four physical strokes. Each physical stroke stores the native scan code and
  exact Qt modifier mask; route matching ignores the layout-produced Qt key
  identity. The editor captures and consumes each stroke, displays the captured
  sequence, and validates duplicate identities, missing scan codes, modifiers,
  and stroke counts before saving. Existing logical bindings keep their
  previous JSON shape and continue to load.
- Profile maps retain their existing one-stroke physical route. Named-mode
  entry and active binding routes both support one-to-four physical strokes,
  using the same captured scan-code and exact modifier representation.
- Key presses identified by Qt as dead keys pass through without becoming a
  shortcut stroke. If a mode prefix was pending, kwiNG replays it to the
  original focused item before passing the dead key. Input-method preedit
  events also flush a pending prefix and pass through. GroupSwitch remains part of exact modifier
  matching, so an AltGr event does not match an ordinary Ctrl+Alt route unless
  the route explicitly captured that modifier state.
- The headless application test captures physical mode-entry and binding
  sequences. It verifies the same visible entry chord at different scan codes
  does not activate the mode, and that changed Qt key identities at the
  captured scan codes do activate the physical entry and binding. It also
  checks dead-key and IME prefix replay, input-method-event pass-through, and
  that AltGr does not activate a Ctrl+Alt profile mapping. `terminalsettingstest`
  checks persisted physical entry and binding strokes and rejects missing scan
  codes. The focused build succeeded; seven headless tests passed, including
  settings validation, the keyboard routing integration, built-in keyboard
  modes, pane and tab shortcuts, action palette, and shortcut diagnostics.
- WezTerm distinguishes `phys:` and `mapped:` key assignments and exposes raw
  codes for diagnosis; kitty documents shifted/ASCII fallback policies for
  non-Latin layouts. Ghostty 1.3 documents key tables, chained actions and
  catch-all routing. kwiNG now offers explicit captured-physical bindings and
  preserves composition input at the route boundary. [WezTerm keys](https://wezterm.org/config/keys.html),
  [kitty layout fallback](https://sw.kovidgoyal.net/kitty/mapping/),
  [Ghostty 1.3 key tables](https://ghostty.org/docs/install/release-notes/1-3-0).
- Keyboard settings now offers a single-press capture and an opt-in paired
  press/release capture. Both events are consumed before app shortcuts or the
  terminal; auto-repeat press/release events do not end the pair. The report
  shows Qt/native identifiers and Unicode code points without retaining typed
  text. The integration test verifies both phases, repeat-release handling,
  cancellation after the matching release, and no terminal side effect. The
  build succeeded and the seven focused headless keyboard tests passed.
  WezTerm documents its debug path as press-only, while kitty's terminal
  keyboard protocol can opt in to repeat and release reporting. [WezTerm key
  diagnostics](https://wezterm.org/config/lua/config/debug_key_events.html),
  [kitty keyboard protocol](https://sw.kovidgoyal.net/kitty/keyboard-protocol).
- Remaining K09 gaps include release-triggered app binding rules, terminal
  key-release protocol support (tracked with K03), and native keyboard-layout/
  compositor qualification across supported platforms.

## December 29 continuation: Portable profile keyboard mappings

- Portable preset schema v18 carries up to 32 profile-specific keyboard
  mappings, including logical sequences, captured physical scan codes and
  modifiers, bounded text insertion, forwarded terminal key sequences, or
  ignored keys. The existing schema v1–v17 readers remain supported.
- File export and import expose a separate opt-in checkbox. The review shows
  each shortcut, physical identity, and mapped text/key payload before the
  user includes it. Import validates through the same rules as local settings
  and assigns routes to the selected new preset name. Choosing not to include
  mappings leaves the local mapping list untouched.
- Continuous folder and encrypted account sync include profile mappings.
  Concurrent edits to different mapping identities merge independently;
  edits to the same mapping require the existing conflict review. Sync keeps
  mappings untouched when older documents do not contain the v18 field.
- Headless coverage passed for portable logical/physical round trips, renamed
  import, opt-out, mapping validation, legacy profile documents, and a synced
  remote mapping update alongside local launch and appearance edits. The
  `terminalpresetstest`, `terminalsettingstest`, `sessionmodeltest`, and
  `application-windowsTerminalPresetImportReview` CTest entries passed.

## December 29 continuation: Release-phase application bindings

- Custom named-mode bindings now have a persisted press/release choice in the
  Keyboard settings editor. Release-triggered bindings consume the matched
  press and repeat events, then dispatch once on the matching key release.
  Multi-stroke bindings wait for the last stroke; window deactivation or a
  changed focus target cancels the pending action.
- The focused offscreen tests passed: `terminalsettingstest` verifies the
  trigger phase persists, and `application-keyboardRouteInspectorLayers`
  verifies the action does not fire on press or repeat and does fire once on
  release. The `kwing`, `terminalsettingstest`, and `applicationtest` targets
  built successfully.
- Competitor research also found that kwiNG already implements kitty's
  opt-in terminal press/repeat/release keyboard protocol. The terminal input
  tests cover protocol encoding. App-wide Qt primary and alternate bindings now
  support press or matching-release triggers with repeat suppression and focus
  cancellation. Native platform qualification remains open in this area.
  [kitty keyboard protocol](https://sw.kovidgoyal.net/kitty/keyboard-protocol).

## December 29 continuation: Live retained-history search

- Search now starts after a short input debounce and refreshes as the query or
  filters change. Smart case matches lowercase queries without case and makes
  queries containing uppercase letters case-sensitive; explicit Match case
  always wins.
- The complete K22 route includes bounded regex and whole-word matching,
  current-window and all-window retained history, marked command-output ranges,
  per-pane cancellation, exact match previews and cell anchors, and immediate
  removal of private or alternate-screen results.
- Headless validation passed for typing-driven live search and smart case via
  `application-livePaneHistorySearch`, and for multi-window search, regex,
  command-range filtering, exact selection and privacy changes via
  `windowmanager-fullWorkspaceHistorySearch`. Large-history stress and native
  accessibility qualification remain open.
  [WezTerm searchable scrollback](https://wezterm.org/scrollback.html).

## December 30 continuation: capture-aware event notifications

- Event watch recipes can store an optional desktop-notification body template
  with `{1}`–`{9}` placeholders. The UI warns that configured values can appear
  in system notification history; recipe loading stays inert and arming remains
  explicit. Rendered bodies are capped at 512 characters.
- Event values currently include command exit status, working directory, host
  and user, idle duration, posted notification title/body, progress transition,
  local job name, OSC identifier, and custom escape identity/payload. Long
  command text is only included when the separate Command Timeline capture
  option already retained it. A user-variable value is decoded and kept in
  memory only when a matching notification template requests it; otherwise
  the encoded value is discarded. Private mode clears watches and captures.
- The focused event watch test, full `sessionmodeltest` suite and headless
  `windowmanagertest workflowDialogs` passed. Broader event sources and capture
  coverage, Run Command/Coprocess actions, scheduled actions and durable
  recovery remain open K41 work.
  [iTerm2 trigger actions and captures](https://iterm2.com/documentation-triggers.html).


## December 30 continuation: reviewed captured output

- Regex watch recipes can opt into a captured-output list. Each match retains a
  sanitized stream-line snapshot up to the existing 4 KiB line bound. The
  per-pane list holds at most 64 lines, with an in-memory reviewed state and a
  link to a generated local scrollback mark when the terminal can create one.
- Selecting a capture returns to its mark while the scrollback position remains
  available. If the mark is evicted or expires, the captured text stays visible
  but navigation is disabled. Removing its watch also leaves the captured lines
  available for review; explicit clear removes the pane's entire capture list.
  Captured lines never enter saved recipes, may contain commands or secrets,
  and clear with private mode or explicit clear.
- ANSI control sequences are removed from stored display text. This action
  captures the matched input stream line. A later screen-aware Highlight
  Text/Line slice computes overlays from the live visible grid.
- The focused event watch and dialog tests passed. The full sessionmodeltest
  suite also passed after the saved recipe fixture was cleaned up; coverage
  includes captured-output navigation, retention after watch removal, shared
  capture/mark behavior, and a stand-alone regex mark action.
  [iTerm2 triggers and captured output](https://iterm2.com/documentation-triggers.html),
  [Captured Output behavior](https://iterm2.com/documentation-one-page.html).

## December 30 continuation: screen-aware Highlight Text and Highlight Line

- Regex recipes can opt into a screen highlight action. The action activates on
  the watch's first match and compiles at most eight bounded regex rules into
  the terminal view. It scans only the visible rendered cell grid, rather than
  treating incoming bytes as cell positions. A pass scans at most 262,144 UTF-16
  units across all rules and draws at most 512 match ranges per rule.
- Highlight Text overlays exact matched cell spans. Highlight Line overlays the
  whole visible logical line, joining soft-wrapped rows. Both follow scrolling,
  live screen edits and resize/reflow; they add no captured text or persistence.
  Disarming or removing a watch clears its overlay, and private mode revokes it.
- Each watch can keep theme text/accent colors or independently choose custom
  six-digit foreground and background colors. Both optional colors round-trip
  through revision-checked recipes and travel with each match region so
  simultaneous watches keep their own styles.
- Headless `terminalsearchtest` covers exact text spans, whole-line bounds,
  wrapped logical lines, scroll tracking and clear behavior. The full
  `sessionmodeltest` and focused `windowmanagertest workflowDialogs` suites
  passed with recipe persistence and dialog control coverage.
  [iTerm2 trigger action semantics](https://iterm2.com/documentation-triggers.html),
  [iTerm2 trigger color parameter format](https://iterm2.com/documentation-dynamic-profiles.html),
  [Ghostty rendered terminal grid](https://lib.ghostty.org/vt/group__api__screen.html).

## December 30 continuation: reviewed regex and event Send Text proposals

- Regex and event recipes may include a bounded text template. Regex `{0}`
  expands to the full match; regex groups and event values use `{1}`–`{9}`.
  Matches store the exact proposal beside their sanitized source line or event
  values; they do not send anything by themselves.
- The user checks the Review control and clicks **Send reviewed text to this
  pane (no Enter)**. The action is delivered only to the originating running,
  writable pane, does not append a newline, is consumed after success, and is
  revoked when private mode begins or the capture list is cleared. Template
  loading stays inert and the proposal is omitted from saved recipes.
- Focused model and dialog tests passed, including regex and event capture
  expansion, inert recipe loading, the review gate and send completion. The
  full `sessionmodeltest` suite passed.
  [iTerm2 trigger substitutions and Send Text](https://iterm2.com/documentation-triggers.html).

## December 31 continuation: output-watch Set Title action

- Regex and event watch recipes can now save a bounded title template. Regex
  matches expand `{0}` to the full match and `{1}`–`{9}` to capture groups;
  event actions expand `{1}`–`{9}` to available event values. The rendered title
  is sanitized and capped at 128 characters.
- A watch title takes precedence over application and preset titles. A manual
  title edit replaces the watch override, and private mode clears it before
  captured values are discarded. Recipe loading stays inert; matching remains
  explicitly armed and scoped to the originating pane.
- Model and dialog tests cover regex/event recipe persistence, substitutions,
  manual title replacement, private-mode clearing and editor round trips.
  iTerm2 documents Set Title as a trigger action and applies capture-value
  substitutions to free-form action parameters.
  [iTerm2 triggers and substitutions](https://iterm2.com/documentation-triggers.html).

## December 31 continuation: output-watch Set Tab Status action

- Regex and event watch recipes can save a bounded tab-status template. Regex
  matches expand `{0}` to the full match and `{1}`–`{9}` to capture groups;
  event actions expand `{1}`–`{9}` to available event values. The rendered
  subtitle is sanitized and capped at 128 characters.
- The active tab displays the status below its title with a theme link-color
  dot by default. Optional dot and text colors persist with the recipe. A clear action
  removes the watch-set status; private mode clears it as well.
- Recipe load stays inert. Model and dialog coverage checks regex/event
  expansion, custom colors, persistence, and private-mode clearing.
  [iTerm2 trigger actions](https://iterm2.com/documentation-triggers.html) and
  [iTerm2 Session Status](https://iterm2.com/documentation-session-status.html).

## December 31 continuation: ordered output-watch processing

- Active watches now have an explicit priority order. Move Earlier and Move
  Later reorder the current pane's active list; recipes preserve each rule's
  Stop Processing setting but loading a recipe remains inert.
- A regex watch can stop lower-priority regex watches for its matching line. An
  event watch can stop lower-priority event watches for that event. The stop
  action runs only after a successful match, so unmatched rules do not suppress
  anything.
- Model and dialog checks cover order changes, regex/event suppression, and
  recipe round trips. iTerm2 documents Stop Processing Triggers as an action
  that prevents later triggers from running for the current text.
  [iTerm2 trigger actions](https://iterm2.com/documentation-triggers.html).


## December 31 continuation: output-watch Set User Variable action

- Regex and event watch recipes can set a named session-local user variable
  using the existing bounded capture substitutions. Regex {0} is the full
  match and {1}–{9} are groups; event {1}–{9} are the selected event values.
  The output-watch editor validates, saves, and reloads the action without
  arming it.
- Values are limited to 128 names and 2,048 characters per value and appear in
  Session Details. Incoming OSC 1337 user-variable values are decoded only when
  a matching watch has a configured action that needs captures; source values
  are never copied into the map automatically. Private mode and session end
  clear the map.
- Headless model and workflow-dialog coverage checks regex expansion, OSC event
  expansion, inert recipe round trips, rejected malformed names, explicit
  clearing, privacy revocation and session lifetime. This closes the Set User
  Variable action slice while cross-feature variable interpolation, scripting/session-context access, broader K41 event sources, Run Command/Coprocess,
  scheduling and durable recovery remain open.
  [iTerm2 trigger actions](https://iterm2.com/documentation-triggers.html).
