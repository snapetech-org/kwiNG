<!-- SPDX-FileCopyrightText: 2026 SnapeTech contributors
     SPDX-License-Identifier: CC0-1.0 -->

# Competitor parity implementation progress

See the [full-scope engineering plan](full-scope-plan.md) and [capability backlog](capability-backlog.md) for delivery order, remaining work and acceptance tests.

## Contents

- [Implemented in this series](#implemented-in-this-series)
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
- **Workspace sets and crash recovery:** each open window maintains a versioned, size-bounded crash checkpoint, and two or more regular windows also maintain a bounded grouped checkpoint. The picker saves and reviews named sets and can restore a recovered group together, including each window's tab/split layout, active selections, geometry and normal/maximized/full-screen state. Portable multi-window templates export all window layouts while omitting screen position and window state; import validates and sanitizes every pane, reviews missing paths and presets, checks the destination revision, and saves the set without opening shells. Live groups offer an explicit, one-pane-at-a-time preview of up to 8,192 characters of recent retained text; private and alternate-screen panes are excluded, preview is cleared when the dialog closes, and the source sessions keep running. Restore opens fresh local shells; missing paths and presets require explicit fallback acceptance. Saved pane layouts can explicitly attach to existing local tmux or Zellij sessions after preflight and can show bounded read-only live previews. Switching workspace groups hides the previous windows while preserving their exact terminal sessions and processes; the picker returns to hidden groups, and **Switch to Previous Workspace** toggles the last two groups. Quick terminals are excluded. Any private pane in a regular window disables grouped recovery, and no command, output, process or remote session is replayed by a saved-layout restore. Window placement is compositor-dependent. Set-level stale mux-target review and provider stress tests remain open K29 gaps.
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
- **Output watches:** up to eight bounded literal, composed-term or regex rules per pane, plus session-event watches for shell commands, OSC and bounded DCS/APC/PM/SOS strings, directory and SSH identity, foreground jobs, long-running commands, idle/activity, bells, notifications, progress, variables and session end. Watches support sample dry runs, one-shot or five-second repeat cooldown, ordered priority and batch-scoped Stop Processing. Actions include notification, bell, pane title, tab status/color, named mark, session variable, screen-aware match/line highlighting for regex watches, captured output, and prepared text for explicit no-Enter insertion. Users can copy or review captured text, review a bounded capture list and export its revision-checked snapshot locally, and clear runtime state. Recipe definitions are revision-checked and store definitions only; private mode and session end clear runtime effects. Remaining work includes other shell-variable protocols, the rest of the iTerm action catalog, and platform qualification.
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

See [Workspace tools](workspace-tools.md) for usage. The separate [desktop automation guide](automation.md) documents local discovery, focus and CLI launching.

## 49-area checklist (original implementation snapshot; continued below)

| ID | Area | Status in this series | Outstanding work |
|---|---|---|---|
| K01 | Rendering and process cost | Existing renderer | Reproducible cold-start, idle and throughput benchmarks; profiling and budgets; hardware matrix. |
| K02 | Text, fonts and input methods | Existing font controls; automated preedit/commit coverage | Real IME composition, grapheme, ligature, bidi, font fallback and keyboard-layout qualification. |
| K03 | Terminal compatibility and recovery | Existing libghostty-vt | Protocol fixtures, DECRQSS/OSC compatibility, malformed/large stream recovery and long-running PTY tests. |
| K04 | Accessibility | Accessible labels and standard controls in new dialogs; isolated KWin Wayland menu and submenu AT-SPI roles, names and actions; action-picker and Escape focus-return checks | Human NVDA/VoiceOver/Orca runs and announcement quality, scaling/high-contrast, and broader focus audits. |
| K05 | Input, clipboard and privacy | Reviewed multiline paste, dangerous-control-code filtering and confirmation, optional confirmation above 16 KiB, private panes, explicit recording consent, ephemeral template values; OSC 52 and Kitty 5522 reads with requested MIME formats, list-only format discovery, separate clipboard/primary-selection ask/allow/deny, temporary pane overrides, context-bound text/raster-image/format prompts, Kitty session grants and a 64 MiB cap; user-triggered Kitty paste events send MIME listings with one-time grants only when reads are permitted, while Deny/private panes use manual plain-text paste and text needing sanitation stays on the reviewed path | Secret detection/redaction, wider disclosure and retention controls, remote consent and platform qualification. Preset allow/deny for OSC 52 and Kitty clipboard writes remains implemented. |
| K06 | Session diagnostics | Session Details, local resource/process snapshot, redacted summary; authenticated remote Linux snapshot | Deeper process tree, more remote operating systems, live qualification and richer provider diagnostics. |
| K07 | Embedding/KPart | Existing project architecture | Embedded workflow tool APIs, host integration and KPart tests, no forced desktop UI. |
| K08 | Action discovery | Real action palette, ranking, transient recency, persistent pins, synonyms and contextual disabled reasons | Full action-to-surface route inventory, richer shortcut conflict feedback, complete keyboard/AT qualification. |
| K09 | Keys | Existing configurable key routing | Conflict reports across layers, key chord editor, terminal/application routing help. |
| K10 | Help | Searchable in-app workflow topics with direct tool actions; workspace guide | Onboarding, expanded terminal/key/protocol tutorials and translation QA. |
| K11 | Tabs | Protected pins, named groups, title/group sorting, bounded fresh-local reopen; Duplicate Tab opens a fresh session with current preset, working-directory context and container; persistence in layouts | Keyboard/AT qualification, cross-window organization, richer drag/drop and runtime qualification. |
| K12 | Panes | Existing split/move/resize; exact-pane chooser; Duplicate Pane opens a fresh pane with the current preset and working-directory context, disabled for private panes | Template layouts, spatial hints, richer drag/drop affordances, multi-window search and build/runtime qualification. |
| K13 | Appearance | Presets can override color scheme, font family/size, background opacity and separate light/dark palettes; empty settings inherit application defaults; application and preset palette pairs follow Qt-reported system appearance; a per-pane action temporarily hides/restores transparency; inactive panes dim toward the selected terminal background with a saved 0–50% intensity; reviewed export, encrypted transfer and profile sync carry saved overrides; application palettes import/export Konsole `.colorscheme` files; reviewed batch import converts Konsole, Ghostty, kitty, Windows Terminal and iTerm2 color files by reading only allowlisted colors and checking source revisions at commit; iTerm2 light/dark variants become separate schemes and are paired automatically when the reviewed theme is applied; Ghostty/kitty extended palette entries above ANSI 15 are disclosed as omitted; searchable browser previews imported and installed schemes in live terminal windows, commits the current appearance choice or rolls it back, and keeps eight recent choices; the online browser searches the shared public iTerm2 Color Schemes catalog on demand and sends each selected file through the same reviewed import flow; launch presets also independently inherit, allow or suppress mouse tracking, wheel, click/drag and alternate-screen-only reporting | Runtime/platform transparency and mixed-DPI qualification, activity distinction, appearance-change qualification and platform verification. |
| K14 | Profiles | Preset editor, stable ID-based restore, reviewed portable/legacy import/export without environment values | Broader per-profile keyboard/transport options, profile review UX and external format interoperability. |
| K15 | Context | SSH/client and local process metadata, reported OSC 3008 context stacks, privilege indicators and reviewed local administrator sessions | Verified remote identity, independent privilege and container provenance, context expiry across transports. |
| K16 | Touch/compact | Existing touch toolbar, adaptive file/transfer/help layouts | Full compact dialog sweep, swipe/gesture and mobile keyboard qualification. |
| K17 | Attention | One-shot activity/silence, terminal-process exit and bounded literal/regex output watches; event watches for prompt marks, tracked command completion/failure, custom OSC and bounded DCS/APC/PM/SOS strings, directory and SSH identity changes, foreground jobs, long-running commands filtered by command name, idle/activity, bell, terminal notifications, progress-bar appearance/disappearance, app and OSC 1337 user-variable changes, session end; ordered notification/title/tab-status/tab-color/bell/named-mark/session-variable/capture/reviewed-text actions, revision-bound captured-output export, event-scoped Stop Processing; per-event desktop notification filters and focused-pane delivery; 100-entry per-window in-memory attention history with event type/time, navigation, return-to-pane, dismissal and private-mode clearing | Other shell-variable protocols and event-filter refinements, complete trigger action catalog, platform notification qualification and provider stress verification. |
| K18 | Quick terminal | Reusable dedicated quick terminal, CLI summon, KDE Plasma KGlobalAccel shortcut configuration, XDG GlobalShortcuts portal registration/configuration on supporting Linux desktops, selectable active/pointer/primary display, configurable width/height and optional hide-on-focus-loss, screen-top X11 placement | Real portal qualification across desktop backends, Wayland compositor-specific dropdown/activation, workspace targeting, animation, focus edge cases and runtime qualification. |
| K19 | Commands/results | OSC 133/633 command result timeline; semantic OSC 133 initial/secondary/continuation/right prompt kinds and bounded shell association IDs; elapsed time and status filters; label and command-text search; independently opt-in 4 KiB command text and 32 KiB output; shell-marked command navigation and indexed output selection; command-boundary directory and SSH context; copy or insert captured command text as an unsubmitted draft; reviewed setup for Bash/Zsh/Fish/PowerShell/Nushell/Elvish/tcsh/Xonsh | Existing PTY qualification covers Bash and PowerShell; the Linux private runner is configured to add Zsh, Fish, tcsh, Xonsh, Nushell and Elvish. Confirm those lanes after the private run. Parser regression coverage exercises semantic N/P markers, non-initial prompt kinds and nested-shell ID mismatch. Continue multiline, cancellation, platform/version and prompt-coexistence qualification. Status remains shell-reported, not process-verified. Host-qualified OSC 9;9 remote directories and regex-reported nested SSH identity context now have direct regression coverage; remaining work is other provider protocols and platform/version qualification. |
| K20 | History/record/replay | Bounded recent extraction, consented local recording, quotas, pause/seek/play on isolated renderer, asciicast v2/v3 import and selectable v2/v3 export with output, resize, markers, v3 exit status and millisecond timing; imported input content is discarded, durable local bookmarks, bounded per-recording notes with stale-revision rejection, resolved SSH host labels without usernames, and searchable host/date/note/segment/type catalog | Long-recording indexed seek, consented redaction, recording rotation policy, cross-engine visual round trips and long-run tests. |
| K21 | Marks/notes/highlights | Named tracked retained-grid bookmarks, in-memory notes, expiry and jump | Persistent logical-line marks across reflow, bounded pattern highlighting and renderer stress tests. |
| K22 | Find | Full cancellable retained-history search, exact indexed occurrences, Unicode smart case with explicit overrides, word/regex filters, command ranges, all windows, live debounced query/filter updates and elapsed-time scanner slicing with a 100,000-row heartbeat regression | Million-line multi-window responsiveness, native mixed-script/reflow qualification and latest revision CI. |
| K23 | Selection/copy | Existing mouse selection; dedicated Keyboard Selection Mode moves a cursor with arrows, Home/End and Page Up/Down, extends with Shift, jumps to retained-buffer bounds with Ctrl+Home/End, copies with Enter or Ctrl+C, and exits without copying on Escape; opt-in mouse copy-on-select; Quick Select labels with target-type filters for visible URLs, OSC 8 terminal hyperlinks, paths, file:line references, IPv4 addresses, signed/decimal/exponent numbers and hexadecimal IDs; custom regexes with named target captures and bounded `{{group:name}}` actions; configured asynchronous matcher executables that receive visible-screen JSON and return Unicode-scalar ranges, captures and bounded metadata; reviewed `handler:PROGRAM` actions with versioned JSON for each selected match, captures and matcher metadata on stdin; individual-word picker; explicit single-target actions and reviewed single-target or joined-batch multi-action execution; ordered copy/insert batches of up to 64 with line, space, comma, empty, JSON, automatic-by-kind and indexed single-target joining; automatic/always/never trailing-space behavior; a validated configurable hint alphabet, optional zero-based hint offset and unambiguous fixed-width labels; full uppercase hints copy and insert through normal paste policy; reviewed system and platform-supported primary selection destinations plus bounded volatile named buffers with explicit guarded paste, joined-batch save review and private-pane clearing; bounded clipboard history shared by windows in one process, opt-in per-window collection and opt-in local disk persistence with erase-on-disable, no implicit Enter | Build/runtime validation, offset and prefix-free label behavior, custom regex capture ranges, wrapped-cell fidelity, matcher protocol execution and timeout, Unicode-scalar mapping, stale-frame/private-pane rejection, batch limits/order, handler JSON preview and execution, stale-frame handling, ordered multi-action review and partial-failure behavior, exact joined-text preview and named-buffer limits, primary-selection platform behavior, named-buffer overwrite/privacy, accessibility review, history privacy and richer copy formats. iTerm2 additionally persists shell-integrated command, directory and host history. |
| K24 | Links | Quick Select reviews local file locations from quoted/spaced paths, MSVC `path(line[,column])` diagnostics, Python tracebacks and .NET `path:line N` frames, then opens them in VS Code, VSCodium, Kate or common JetBrains IDEs; launch rechecks the canonical file and rejects private, SSH and container sessions | Remote/container editor resolution, issue links, broader previews and trust cues; runtime qualification remains outstanding. |
| K25 | Output export | Reviewed selected/retained plain and JSONL exports, case-sensitive literal redaction preview and export, selected-text print, and opt-in timestamped live logs with bounded rotation | Richer incident formats and printer pagination qualification. |
| K26 | Media | Bounded Kitty placements, iTerm inline images and static Sixel; all 16 documented VT340 default RGB registers plus opaque black extended registers, private/shared palettes, DEC RGB/HLS conversion with XTerm's whole-percent HLS quantization, DECSDM, pending-wrap replay with ordinary and DEC origin/horizontal/vertical margins, unchanged fixed-screen cursor, natural-height scrolling through active margins, and XTerm/RLogin `?8452` cursor-to-right mode with DECRQM; persisted XTerm-style `sixelScrollsRight` setting with live application, active horizontal/vertical margin wrap and scroll | Cross-engine scroll-region/wrap/resize fixtures and reference-image runs; broader iTerm image compatibility and accessible alternatives. tmux cannot reconstruct pre-attach graphics from `capture-pane` text/attributes; kwiNG now rejects out-of-range historical replay and explains when no matching output stream is available. |
| K27 | Compose | Reviewed typed template parameters, POSIX argument/path quoting, PowerShell single-quoted literals, host validation, strict ports and integers, bounded enum choices with first-choice defaults, secret/raw controls, exact preview | Broader shell-specific parsing/transformations, richer syntax assistance and command-specific preflight. |
| K28 | Snippets/bookmarks | Named snippets searchable by name, group and tags; durable metadata in local, portable and team transfer with reviewed conflict/revision checks; typed prompts and bounded enum choices; OS-vault secret parameters loaded into masked fields for reviewed drafts on private panes; reviewed portable import/export | Template versions, host associations, interactive per-provider vault consent/denial and cross-platform qualification. |
| K29 | Workspaces | Named trees, portable reviewed import/export, per-pane directory/preset/skip and plan review, local tmux/Zellij reattachment with preflight and bounded read-only live previews, named multi-window sets with per-window geometry/state restore into fresh local shells, portable cross-window template import/export, opt-in recent-output previews for live groups, bounded grouped multi-window crash recovery, live switching between saved layouts and still-running workspace groups, previous-workspace toggle, set-wide stale mux-target review bound to restore with accepted local-shell fallback | Provider stress tests, geometry qualification and recovery acceptance coverage. |
| K30 | SSH hosts | Nested bookmark group paths and descendant-inclusive filtering; tag search; portable review/import/export of group and host metadata; inherited user, port, multi-hop jump chain, environment rules, local identity-file references and HTTP CONNECT/SOCKS5 proxy endpoints across group ancestry, with host overrides, direct-route/OpenSSH-default resets, and destination-user precedence; OpenSSH-backed SSH, SFTP console, Mosh, forwarding, managed tunnels and remote Linux snapshots consume resolved identity and proxy selections; nested `ssh -W` routes carry proxy transport through jump chains; proxy helper performs HTTP CONNECT or no-auth SOCKS5 with byte-preserving stdio relay; `-i` plus `IdentitiesOnly=yes` suppress unrelated agent keys while OpenSSH config can still append other `IdentityFile` entries; managed forwarding identifies that it has no remote session channel for environment delivery; KDE SFTP warns when libssh cannot apply identity, jump chain, proxy or `SetEnv`; bounded static Include alias index | Proxy authentication, Windows proxy helper, full effective-route inspection, host trust lifecycle, system/dynamic config coverage and broader provider qualification. |
| K31 | Vault/locks | System credential vault on Windows/macOS/Linux; reviewed private-pane retrieval; reviewed linking to masked secret parameters in command drafts; OpenSSH agent management | OS/provider qualification, app unlock, and interaction with provider-specific consent/denial. |
| K32 | Tunnels | Owned local/SOCKS/reverse forwards; optional three-attempt reconnect after established connection loss | Interrupted-server live qualification, persistent reviewed recipes. |
| K33 | Multiplexers | tmux session attach/create, stable-ID pane discovery, explicit focus and attach | Control-mode rendering, server lifecycle reconciliation, screen/zellij integration. |
| K34 | Roaming | Mosh via installed client | Reconnect lifecycle and status; transport-independent resumable sessions. |
| K35 | Files | KIO SFTP file queue plus bounded 128-item recursive directory plans; retry read-only listings | Provider-level recursion/rename tests, resumable transfers, large trees. |
| K36 | Preview/edit | Local revision-checked editing; remote UTF-8 editor with byte comparison, reviewed new copy or staged rename | Provider-specific atomicity/metadata and additional encodings. |
| K37 | Serial | Linux picocom console, explicit baud/data/stop/parity/flow and visible device refresh | Saved framing profiles, actual hardware qualification and Windows/macOS adapter implementations. |
| K38 | Legacy consoles | Explicitly confirmed unencrypted Telnet via installed client | Legacy character encodings, other protocols and client interoperability tests. |
| K39 | Group input | Reviewed local and acknowledged SSH one-shot paste/submit to up to 16 shells; opt-in 20-entry in-memory command history per window plus a separate per-command opt-in 20-entry local history across restarts; named 20-entry recipient sets with per-window memory and explicit durable storage of tab/pane position, preset and SSH route signatures, exact unique match resolution, fresh review and SSH acknowledgement; versioned JSON recipient-set import/export with identity preview and no-send acceptance; reviewed live keyboard broadcast to 2–256 local shells or connected interactive SSH sessions; focused source; window-wide/current-tab/visible-pane/named-tab-group targeting; per-recipient editing; pause/resume; route and eligibility rechecks; stop status counts panes kwiNG accepted the latest input for; Stop button and emergency shortcut; headless persistence/UI regressions added | Richer remote foreground and host-key visibility; confirmation that recipients consumed PTY bytes beyond kwiNG's local acceptance count. |
| K40 | Automation/API | Stable pane IDs and CLI launch; versioned D-Bus capability discovery and revisioned session snapshots; typed focus outcomes; versioned JSON CLI list/focus/watch over D-Bus and per-user native activation; subscribable revisioned snapshot-change events over both transports with disconnect-to-unsubscribe; session-scoped Workgroup clipping add/delete/archive actions over D-Bus and native activation; private-pane omission; headless transport fixtures | Per-operation grants, request cancellation, embedding parity and Windows/macOS platform qualification. |
| K41 | Rules/macros | Bounded literal/regex output rules, dry run, repeat cooldown, reviewed persistent recipes, priority ordering; Instant regex matching before newline and optional case-insensitive exact foreground-job gate; prompt, command, directory, SSH identity, foreground-job, command-name-filtered long-running, success/failure/unknown/exact exit-code command filters, idle/activity, bell, notification, progress, app-variable, OSC and bounded DCS/APC/PM/SOS string event watches plus structured Variable Changed name/value filters; templated notification/title/tab-status/tab-color/bell/window-attention/buffer-input/named-mark/mark-stop-scroll/session-variable/capture/show-alert actions plus direct Send Text through the matching pane's normal paste policy without implicit Enter; automatic Enter/Exit actions for named per-window tab groups and saved Workgroups with per-companion presets, Regular, Diff and Code Review modes, Code Review prompt collection, exact command preview, reusable named prompts, remembered model choice, owner-only local system guidance and a Claude Code settings JSON file with session-bound clipping add/delete rules; local Auto-Request Review When Idle with latest-saved or built-in prompt and in-flight duplicate suppression, shared bounded Workgroup Clippings with type/title/body, copy/send/remove, Back/Forward archive history, session-scoped add/delete/archive CLI/API over D-Bus and native activation, and local Auto-Send of new review findings on idle, peer/split/tab definitions, in-place peer switching with previous/next, numbered and optional per-peer shortcuts, per-session Git Navigator Previous File/Next File/Refresh shortcuts, Copy Branch, and shell-quoted per-file commands on the main session and companions; companion exit; a searchable pane-setting picker with per-session On/Off controls for program marks, command failure/completion alerts, activity/silence monitors, read-only input, alternate-screen text-watch inspection, metadata-only command-timeline tracking, separate command-text/output capture, and live per-pane terminal checkboxes for scrollbar visibility/auto-hide, visual bell, cursor blink, bold font and bright bold colors, Sixel rightward scrolling, multiline-paste confirmation, copy-on-select, link-click modifiers, alternate-scroll, application-title, mouse-reporting, mouse-wheel, click/drag and alternate-screen-only permissions, application-controlled bracketed-paste framing for approved clipboard pastes; launch-preset framing policy; OSC 52/Kitty terminal clipboard and primary-selection read/write allow/deny with temporary pane overrides; and freedesktop idle-sleep inhibition while a foreground job is busy; these overrides leave application preferences untouched; bracketed-paste framing follows the terminal mode unless disabled per pane; capture changes apply at command boundaries and disabling a capture erases unfinished active data; bounded in-window alert queue with pane privacy cleanup; reviewable notes attached to exact regex matches; screen-aware text and visible-line highlights for regex watches; screen-aware regex hyperlinks with bounded HTTP(S) destinations and explicit link activation; regex-triggered credential-vault opening with an optional exact saved label and existing private-pane/review gates; screen-aware regex text style changes with bounded foreground/background colors and bold/italic/underline/strike attributes; regex Report Directory with existing-local-path validation or validated absolute remote paths stored as inert file URLs, directory-change event propagation, and native OSC 7/host/privacy precedence; regex Report User & Host with bounded session context and user/host change events; Instant regex Report Prompt to emit app-level events and establish a local terminal prompt boundary when no native OSC 133 marker is present; cursor-ending matches repeat without cooldown, while exact earlier-match offsets in coalesced PTY chunks remain open; bounded reviewed-text queue with explicit no-Enter insertion; revision-bound captured-output file export; event-scoped Stop Processing | Other shell-variable protocols and event-filter refinements beyond command status, remaining profile checkbox settings and trigger actions, other provider-specific Code Review settings formats and SSH Code Review prompt/settings-file delivery, SSH/container idle detection for Auto-Request Review When Idle, provider-specific Workgroup AI Usage gauge, SSH/container Git navigation, and SSH/tmux clipping delivery, archive persistence across Workgroup restart, tmux integration, container sessions, restart recovery, exact SSH route/auth reuse, and platform qualification. |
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
| K31 | Native shared Credential Manager/Keychain libraries and lifecycle tests, Linux Secret Service fixture | Per-platform CI results and interactive consent/lock/denial |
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
monotonic bounded timestamps and an 8 MiB source limit, then use the existing
local recording quota and atomic owner-only store. Exports omit host, shell and
command metadata, refuse existing destinations, and cap output at 8 MiB. V2
export refuses recordings containing v3 exit-status events because v2 cannot
represent them. Adjacent output fragments that complete a UTF-8 code point are
joined; invalid UTF-8 or a code point interrupted by a resize/marker is
rejected. The controls warn that terminal output may contain secrets. Focused
headless coverage checks v2/v3 import, both export formats, marker navigation,
exit status, replay, resize timing, discarded input, malformed timing,
confirmation and no-overwrite behavior. Indexed seek, export-time redaction and
visual round trips across all image protocols remain open.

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

The output-watch editor saves revision-checked definitions for literal,
composed-term, bounded regex and session-event watches. One-shot or repeating
watches can run notification, pane-title, tab-status/color, bell, named-mark,
session-variable, capture-output, reviewed-text, open-credential-vault or
change-style actions. Style changes are regex-only, follow visible cells and
accept a 256-character grammar of `fg=#rrggbb`, `bg=#rrggbb` and bold/italic/
underline/strike `on` or `off` attributes. The vault action is regex-only and accepts an optional static exact
saved label. It activates the matching pane and opens the existing credential
review flow; the target remains fixed, the pane must be private, and paste
requires the existing authentication and explicit review steps. Recipe values include
only the match and action definitions; sample streams, alert counts, last
matches, session identity and runtime values are not stored. Loading a recipe
does not arm it. Active watches can be reordered; Stop Processing suppresses
lower-priority actions for the same event or incoming output batch. Regex
substitutions are bounded and flattened. Captures can be copied, reviewed for
no-Enter insertion or exported as a revision-checked local snapshot. Private
mode and session end clear runtime variables, captures, prepared text, text
styles, highlights, links and watch-set title/status/color. Named-mark folding now uses row-preserving scrollback projection with click expansion and exact output-line checkpoints. Other shell-variable protocols, the rest of iTerm2's action catalog, system/settings prompt files, SSH/container idle detection for Auto-Request Review When Idle, provider-specific Workgroup AI Usage gauge, Auto-Review/Auto-Send toolbar toggles and per-item navigation shortcuts, main-session file commands, SSH/container Git navigation, and SSH/tmux clipping delivery, tmux/container support, restart recovery and exact SSH route/auth reuse, plus capability-reviewed scripting remain open.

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
| K41 | Persistent reviewed literal/regex recipes, explicit arm, privacy and revision checks; ordered notification/title/tab-status/session-variable/captured-line actions, batch-scoped Stop Processing and regex Fold to Named Mark | Broader profile checkbox coverage, other shell-variable protocols, semantic prompt reporting, system/settings prompt files, SSH/container idle detection for Auto-Request Review When Idle, provider-specific Workgroup AI Usage gauge, Auto-Review/Auto-Send toolbar toggles and per-item navigation shortcuts, main-session file commands, SSH/container Git navigation, and SSH/tmux clipping delivery, tmux/container support, restart recovery, exact SSH route/auth reuse and capability-reviewed scripting |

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
  typed route inspector does not mutate bindings. Pending edits survive preset
  insertion/removal by stable collection/action identity, not row position.
  OS global keys and arbitrary remote editor/multiplexer bindings remain
  unobservable without provider context; warnings do not claim those routes
  are definitive.
- **Output (K25):** native selected-text printing reviews a bounded plain-text
  selection and refuses a changed/closed/private target after the system print
  dialog. Timestamped output capture is separately initiated, records real UTC
  receipt time for incoming byte events plus monotonic elapsed time, respects
  normal pause/privacy/size limits, and exports a versioned base64 JSONL log to
  a new local filename (never overwrites). It does not invent historical
  per-line emission time. Native printer/device acceptance is separate.
- **Automation (K41):** watch recipes compose up to four
  case-sensitive literal conditions (any/all/ordered within 4 KiB of incoming
  bytes) or bounded regular expressions. Event watches cover prompt, command,
  custom OSC identifier/payload, bounded DCS/APC/PM/SOS strings, directory, SSH identity, foreground job, long-running command, idle/activity,
  bell, terminal notification, progress-bar appearance/disappearance, app session-variable and session-end
  changes. Prompt and command events use explicitly tracked shell marks. Rules
  support dry run for text, repeat cooldown, priority order, bounded
  templated notification/title/tab-status/tab-color/bell/window-attention/named-mark/session-variable/capture
  actions, screen-aware regex match and visible-line highlights, reviewed no-Enter text insertion, revision-bound capture export and
  event-scoped Stop Processing. Private mode and session end clear runtime
  effects. Command capture controls take effect at command boundaries, and
  turning capture off clears unfinished active command data. The settings
  picker is searchable and groups its choices by session, terminal, watch,
  and notification category; broader terminal profile checkbox coverage, other
  shell-variable protocols, finer event filters, remaining native actions,
  and platform qualification remain open.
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
| K08/K09 | Exact/prefix action conflicts, stable edits, route inspection | Global desktop and arbitrary shell/editor routes, native key/AT lab |
| K12/K22 | Exact indexed full-history literal/regex/word search, Unicode smart case with explicit overrides and bounded marked-command ranges; query/filter edits auto-refresh after 250 ms while Enter starts immediately; scanner now yields by elapsed-time slices and has a 100,000-row headless heartbeat regression | Million-line multi-window responsiveness, native mixed-script/reflow qualification and latest revision CI |
| K25 | Reviewed print, selected/retained structured and literal-redacted exports, and opt-in live UTC JSONL | Physical printer qualification, larger log rotation and richer formats |
| K33 | Real tmux keyboard, SGR/UTF-8/classic mouse and copy-mode search/selection with reviewed paste-buffer copy | Older/newer tmux releases, graphics and other key protocols; native Attach compatibility path |
| K41 | Reviewed compound watches, portable recipes, explicit local command/delay sequences, dependency order and recoverable compensation checkpoints | Scheduled/conditional orchestration, cross-device recovery and native accessibility qualification |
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

### December 24 action-palette coverage follow-up

- A route audit found that reverse last-used-tab and the four existing line/page
  scrollback actions were missing from the action palette. They now use their
  existing action objects, shortcut bindings, and execution paths. The palette
  explains why reverse last-used-tab is unavailable with one tab, and reports
  the alternate-screen, keyboard-selection, or terminal-focus condition for
  scrollback actions when those conditions disable them.
- `application-actionPicker` checks the one-tab denial, restoration after a
  second tab opens, and search plus availability for **Scroll Down One Page**.
  `windowmanager-applicationMenu` also passed, and the full Release CTest suite
  passed **49/49** under Xvfb/XCB. `clang-format --dry-run --Werror` and
  `git diff --check` pass.
- The staged install archive is
  `kwing-action-routes-install.tar.gz` (SHA-256
  `fe8c9d6fd9a2538eec85d8ed53c376eafefe8841a523a209dcb2dc205d25d8ca`). Its
  installed executable hash is
  `fdce547ac7578b699601ebfdcbc64aef745f335d0115c4dbd74ddc18b5859586` on both
  `kspld0` and `kspls0`. Both report `kwing 0.3.81`, resolve shared libraries,
  contain the desktop entry and terminal QML module, and reach the first frame
  in isolated Xvfb runs (329.763 ms and 577.701 ms respectively). These are
  separate smoke runs, not a comparison. Both private D-Bus sessions also
  reported `/run/user/1000/doc` was already in use by another document-portal
  instance; the app still reached first frame without QML load errors.
- The full generated action-ID-to-menu/palette/help/shortcut report remains
  open. So do native Wayland pointer/keyboard menu interaction, screen-reader
  runs, platform-specific menu qualification, and end-to-end availability
  reasons on every menu surface. This closes five palette omissions only.

### December 25 action-route inventory and numbered-tab discovery

- Added a generated 111-row [`action-route-inventory.csv`](action-route-inventory.csv)
  covering named QML actions, dynamic preset actions and all nine dynamically
  created numbered-tab actions. It records source, collection and definition,
  default and alternate shortcut, menu routes, palette/help exposure and
  platform-owned route notes. The inventory currently finds 88 menu routes,
  107 palette routes, 27 help routes and 48 default shortcuts. These are source
  route counts, not claims that each route has passed runtime qualification.
- Added `action-route-inventory` to CTest. CI now fails if the checked-in CSV
  drifts from the QML action surface or if a named action has no menu or
  palette route and no explicit platform/global explanation.
- The numbered-tab actions now appear in Find an Action. Tab 1 remains usable
  in a one-tab window; tab numbers beyond the current tab count are disabled
  with an actionable “Open tab N first” explanation. The GUI regression checks
  all nine entries, availability changes after creating tab 2, palette search
  and activation to switch tabs.
- Runtime route qualification, native menu behavior, actual shortcut
  invocation, screen-reader access and platform qualification remain open. The
  kitchen-sink scope and the larger acceptance matrix remain active.
- A headless install check found that Qt initialized the GUI before processing
  `--help` and `--version`. These informational options plus `--author` and
  `--license` now use `QCoreApplication` first, and `clitest` removes display
  variables to guard the no-display path. The rebuilt application prints these
  successfully without X11 or Wayland; the full Release CTest suite passed
  **49/49** again.

### December 25 hosted K01 baseline

- The [comparative workflow](https://github.com/snapetech-org/kwiNG/actions/runs/51851056518)
  passed all steps on the public Ubuntu-hosted runner in its Arch Linux
  container at `51b43787fdb7bb7052b451bd10b3b8e76cbd9e09`. It completed 100
  GUI terminal trials: five each for plain, Unicode, styled and rewrite
  workloads on kwiNG, Alacritty, Kitty, Konsole and xterm. All 100 produced
  valid worker results. Versions and evidence are retained in the workflow
  artifact `linux-headless-comparative-evidence`.
- Median launch-to-child times across those four workloads were 397.49 ms for
  kwiNG, 95.53 ms for Alacritty, 198.10 ms for Kitty, 121.66 ms for Konsole
  and 55.73 ms for xterm. Median peak sampled process-tree RSS was 307.86 MiB
  for kwiNG, 145.29 MiB for Alacritty, 219.79 MiB for Kitty, 83.51 MiB for
  Konsole and 11.18 MiB for xterm. This is a hosted software-X11 baseline,
  not a GPU or presented-frame measurement.
- Three phase-profiled kwiNG runs sampled about 220–224 MiB before output,
  about 268–270 MiB median while writing and 227–232 MiB once settled; sampled
  write peaks were 303–313 MiB. A separate ten-tab run opened nine hidden
  writers, each emitting 100,000 lines / 5 MB. The first tab was ready in
  612 ms; later tabs took 121–147 ms each. The process tree peaked at
  693.06 MiB during writes and settled at 260.52 MiB. The benchmark has no
  rendered-frame fence, and this is not a before/after optimization claim.
- An isolated Xvfb trace of the same candidate on `kspls0` reached first frame
  at 432.14 ms. It attributed 94.66 ms to action-definition setup, 48.94 ms
  to Main QML loading and 157.58 ms to Main QML object creation. This was one
  software-display trace, not a comparative timing. Startup tracing remains
  opt-in through `KWI_STARTUP_TRACE=1`.
- K01 remains open. Next work is to profile Main QML and action construction
  at component level, make one measured change that lowers launch cost without
  moving the stall to first interaction, and rerun this same hosted workflow.

### December 25 parity integration and local regression pass

- Integrated `main` through `633279a` into the action-discovery branch. The
  merge brings in DEC Sixel reset and viewport behavior, animated inline
  graphics, updated graphics capability reporting and accessibility, bounded
  extension protocol v6 local key/value storage, and Emacs and Neovim
  integrations. The action-route inventory, numbered-tab palette coverage,
  and headless informational CLI changes remain present.
- Fixed the missing empty-storage initializer in legacy extension registry
  decoding; the Release rebuild then completed without that compiler warning.
- The merged build passed the full local CTest suite: **49/49** under Xvfb
  with `QT_QPA_PLATFORM=xcb`. This includes the Sixel viewport regression,
  `application-actionPicker`, `windowmanager-applicationMenu`, and `clitest`.
  The first Xvfb attempt inherited the desktop's Wayland selection and failed
  popup-grab tests; the explicit XCB run passed. Native Wayland interaction
  and the hosted workflow for the merged revision remain separate checks.

### December 25 deferred terminal UI and paired K01 qualification

- `538ff13` keeps the hidden terminal key toolbar unloaded unless the user
  enables it or a compact device layout needs it. The Qt QML trace has 45
  toolbar creation ranges before this change and none after it. The focused
  lazy-initialization test and all **50/50** local CTest cases pass. Hosted
  Linux qualification passed in run [51857874904](https://github.com/snapetech-org/kwiNG/actions/runs/51857874904).
- The exact-revision hosted GUI workload runs [51857222755](https://github.com/snapetech-org/kwiNG/actions/runs/51857222755)
  (`8ca8c15`) and [51858858334](https://github.com/snapetech-org/kwiNG/actions/runs/51858858334)
  (`538ff13`) both completed 100/100 trials. Their aggregate kwiNG launch-to-child
  medians were 607.1 ms and 523.7 ms, while median writer rates were 13.25 and
  18.71 MiB/s. The workflows ran on different hosted VM identities, so this
  cross-run difference is not an attributable performance result.
- `6398af3` also defers the hidden Find bar until the first Find action. Its
  GUI test verifies that the bar is absent at startup, created on first use,
  and retained after closing so subsequent searches work. The full local CTest
  suite passed **50/50** and hosted Linux qualification passed in run
  [51860857488](https://github.com/snapetech-org/kwiNG/actions/runs/51860857488).
- The paired benchmark workflow now builds both immutable refs on the same
  public Ubuntu-hosted job, primes each workload once, balances before/after
  order, and measures 30 adjacent pairs for each of four workloads. It reports
  paired median changes and a bootstrap 95% interval. It records launcher
  start to terminal child creation and, in its current revision, the app's
  trace-enabled process-entry-to-`QQuickWindow::frameSwapped` time. The latter
  is not compositor presentation or first-prompt time. The
  first 30-pair comparison, `8ca8c15` to `538ff13`, initially stopped before
  either build because Git rejected checkout ownership inside the Arch
  container ([run 51862350036](https://github.com/snapetech-org/kwiNG/actions/runs/51862350036));
  the revision request and failure log are retained in task evidence. Commit
  `5edddc1` now trusts only that job's checkout path. The corrected comparison
  [51863325559](https://github.com/snapetech-org/kwiNG/actions/runs/51863325559)
  completed 30 pairs per workload (120 total). The aggregate launch-to-child
  median fell from 377.19 ms to 372.25 ms: a paired change of **-2.07%** with a
  bootstrap 95% interval of **[-2.73%, -1.21%]**. This is below the plan's 10%
  improvement bar. Writer throughput changed **+0.11%** (95% interval
  **[-2.04%, +1.99%]**) and sampled peak RSS changed **-0.05%** (95% interval
  **[-0.51%, +0.29%]**); neither is a qualified improvement. The next comparison,
  `538ff13` to `6398af3`, completed in
  [51865497933](https://github.com/snapetech-org/kwiNG/actions/runs/51865497933),
  with 30 pairs per workload (120 total). Launch-to-child median changed from
  487.27 ms to 476.58 ms (**-1.46%**, 95% interval **[-2.11%, -0.87%]**).
  Sampled peak RSS changed **-0.55%** (95% interval **[-0.87%, -0.05%]**);
  writer throughput changed **+0.74%** (95% interval **[-2.48%, +2.53%]**).
  The small startup and RSS shifts are below the plan's 10% improvement bar.
  Commit `6852e2a` adds first-frame capture and rejects missing or duplicate
  phase traces. Hosted run
  [51869578921](https://github.com/snapetech-org/kwiNG/actions/runs/51869578921)
  completed 30 pairs per workload (120 total; all 240 trial records contained
  a first-frame sample). In this separate run, launch-to-child changed **-1.84%**
  (95% interval **[-2.52%, -0.92%]**) and trace-enabled first-frame changed
  **-1.89%** (95% interval **[-2.55%, -0.91%]**). Both are below the 10% bar.
  Writer throughput changed **+0.46%** (95% interval **[-1.31%, +2.47%]**) and
  sampled peak RSS **+0.09%** (95% interval **[-0.21%, +0.48%]**); neither is a
  qualified improvement. K01 remains open; compositor presentation,
  first-prompt, cold/warm and multi-pane measures are still needed.
- Commit `a2439fa` adds a GUI-level IME composition check: preedit is not sent
  to the PTY before commit, cursor offsets inside a combining cluster snap to
  its boundary, the cursor advances at a wide grapheme, and committed UTF-8
  reaches the shell. Its focused test and the full local suite pass **51/51**
  under Xvfb/XCB. Hosted Linux qualification for this test commit passed in
  [51865530816](https://github.com/snapetech-org/kwiNG/actions/runs/51865530816);
  a real desktop IME and native compositor matrix remain open.
- The `6398af3` version is installed on `kspld0` and `kspls0` as
  `~/.local/opt/kwing/codex-6398af3`; both installed executables have SHA-256
  `bb5c4f0b2a97e379c7a82b2dccf6ade8d23d28a317fd70f501992d0235ff8363` and report
  `kwing 0.3.81`. New launches resolve through the updated user-local launcher;
  the already-running older process on `kspld0` was left open.

### December 28 lazy desktop error message and paired K01 follow-up (`7047596`)

- `Main.qml` now creates the desktop integration error message only while an
  error string is present. The window-manager test checks that the Loader's
  item is absent at startup, appears when an export error is set, and is
  destroyed when the error clears. The full local CTest suite passed **51/51**.
- An isolated Qt QML-profiler trace has no initial desktop error-message
  object. That trace is structural evidence; its instrumented startup timings
  are not comparable to the Release paired benchmark.
- Hosted Linux qualification passed in
  [run 52331827873](https://github.com/snapetech-org/kwiNG/actions/runs/52331827873).
  The hosted paired comparison
  [run 52333961601](https://github.com/snapetech-org/kwiNG/actions/runs/52333961601)
  compared `6398af3` with `7047596` in 30 randomized adjacent pairs for each
  of four workloads (120 pairs total). All 240 trial records contained a
  trace-enabled first-frame sample. Launch-to-child median changed **-0.54%**
  (95% interval **[-1.28%, +0.08%]**); trace-enabled first-frame changed
  **-0.82%** (95% interval **[-1.59%, -0.24%]**). The launch interval includes
  zero, and both shifts are below the 10% improvement bar. Writer throughput
  changed **-0.09%** (95% interval **[-2.41%, +1.76%]**) and sampled peak RSS
  **-0.21%** (95% interval **[-0.60%, +0.18%]**); neither is a qualified
  improvement. The first-frame measure follows the app's
  `QQuickWindow::frameSwapped` signal, not compositor presentation or first
  prompt time.
- K01 remains open. Continue component-level profiling and test changes against
  first interaction as well as process startup; compositor presentation,
  first-prompt, cold/warm, and multi-pane measures remain outstanding.

### December 28 deferred pane actions and paired K01 measurement (`613f1ac`)

- `WindowManager` now signals when shared action definitions are ready. Each
  window then creates its `PaneActions` wrapper; a later window receives the
  ready signal as soon as it is created. The `actionPickerFirstInput` test checks
  that pane actions start unloaded, first input makes them available, and a
  second window receives its wrapper. The Getting Started tour now persists its
  seen state when dismissed with Reject. The action-route audit recognizes
  optional-chained QML references, and the generated inventory covers 115 named
  actions.
- The complete local Release CTest suite passed **53/53** under Xvfb/XCB with
  Qt Quick software rendering. Hosted Linux
  [run 52410464465](https://github.com/snapetech-org/kwiNG/actions/runs/52410464465),
  Flatpak [run 52410464489](https://github.com/snapetech-org/kwiNG/actions/runs/52410464489),
  Fedora RPM [run 52410464703](https://github.com/snapetech-org/kwiNG/actions/runs/52410464703),
  and the comparative push workflow
  [run 52410464531](https://github.com/snapetech-org/kwiNG/actions/runs/52410464531)
  all passed.
- Hosted paired run
  [52410529374](https://github.com/snapetech-org/kwiNG/actions/runs/52410529374)
  compared immutable revisions `8148bc5` and `613f1ac`, with 30 randomized
  adjacent pairs per workload (120 pairs total). All 240 trial records included
  a first-frame sample. Launch-to-child changed **-0.02%** (95% interval
  **[-0.90%, +0.67%]**) and trace-enabled first-frame changed **-0.46%**
  (**[-1.52%, +0.59%]**). Writer throughput changed **-0.13%**
  (**[-2.19%, +1.49%]**) and sampled peak RSS **+0.10%**
  (**[-0.12%, +0.57%]**). These do not meet the 10% improvement bar.
- A local Qt 6.12.1 Debug/QML-profiler trace orders first frame before
  `action-definitions-ready`; it places the first `PaneActions.qml` creation
  after initial scenegraph activity. This is structural evidence only; its
  instrumented timings are not comparable to the Release benchmark. A further
  headless profile of `application-actionPickerFirstInput` passed under Xvfb.
  With the queued frame callback held, the first Ctrl+Shift+P synchronously
  initialized action definitions (30.6 ms in the startup trace) and created
  the pane actions before opening the picker; the first `showActionPicker`
  range was 50.7 ms in the QML trace. These are Debug profiler measurements,
  not Release input-latency results. K01 remains open; measure and reduce
  synchronous first-use work without removing the pane-action deferral.

### December 28 first terminal text and IME path

- When the first input is plain text or an IME event and the terminal has focus,
  the window event filter now lets it reach the PTY without synchronously
  loading shared action definitions or cloning and replaying the input. The
  first shortcut still initializes those definitions before it is replayed.
- `application-actionPickerFirstInput` verifies that terminal text is echoed
  and composed non-ASCII text is echoed while pane actions remain unloaded,
  then checks that `Ctrl+Shift+P` opens the picker and loads its actions. The
  full Release CTest suite passed **53/53** with Qt's offscreen platform and
  software renderer.
- This removes the traced action setup from ordinary first-text and IME input,
  but no paired Release input-latency measurement was collected for this
  change. It does not establish a K01 performance win; the measurable
  input-latency, idle, ten-pane and native hardware matrix remains open.

### December 28 hosted package and native PTY qualification (`6bded42`)

- Hosted [Flatpak run 52341110389](https://github.com/snapetech-org/kwiNG/actions/runs/52341110389)
  passed on `ubuntu-24.04` x86_64 and `ubuntu-24.04-arm` aarch64. It produced
  nightly bundle artifacts for both architectures.
- Hosted [Fedora Rawhide RPM run 52341115659](https://github.com/snapetech-org/kwiNG/actions/runs/52341115659)
  passed on the same x86_64 and aarch64 runner classes. Each job built and
  installed the RPM and passed the `kwing --version` smoke check; the x86_64
  job also produced a source RPM.
- The hosted native PTY requalification on `902f205` passed Ubuntu and Windows
  in [run 52377102282](https://github.com/snapetech-org/kwiNG/actions/runs/52377102282).
  The `macos-latest` job remained queued and was canceled after 15m57 without
  starting any step. No macOS result was collected; no further retry was
  started after this second queued cancellation.
- The hosted [native PTY run 52339558399](https://github.com/snapetech-org/kwiNG/actions/runs/52339558399)
  passed its Ubuntu and Windows jobs, including native PTY, credential
  lifecycle, and OS PTY benchmark steps. GitHub canceled its macOS job after
  24m55s without acquiring a hosted arm64 runner, citing capacity constraints.
  This is an environment failure, and no macOS result was collected. These
  native OS transport results do not qualify full desktop UI, native Wayland,
  IME, or screen-reader behavior. The app's provider/platform matrix remains
  open.

### December 28 fragmented DECRQSS fixture

- `libs/ghostty-qt/autotests/terminaltest.cpp` now feeds the DECRQSS SGR status
  request one byte at a time and checks the exact `DCS 1$r0m ST` reply. A second
  fixture cancels a partial DCS before sending the same fragmented request to
  check parser recovery. Both focused cases pass, and the complete Release
  `terminaltest` binary reports **53/53** cases. Hosted Linux qualification on
  `ab8ed69` passed in
  [run 52349449964](https://github.com/snapetech-org/kwiNG/actions/runs/52349449964),
  including the terminal protocol, input, accessibility and history checks.
- The initial fixture covered one protocol query and packet-splitting path. K03 still needs
  its broader DECRQSS and OSC behavior inventory, malformed and oversized
  stream recovery, resize and long-running PTY coverage, and platform matrix.

### December 28 expanded K03 recovery fixtures

- The DECRQSS test now checks default and modified SGR, cursor style, and
  scrolling-region status replies, with request bytes split individually. A
  cancellation case confirms a valid DECRQSS request still succeeds after
  either CAN or SUB cancels a partial DCS.
- A bounded 256-resize stress case varies grid and cell dimensions, then checks
  that a fragmented DSR request still returns the cursor position. The full
  Release `terminaltest` binary passes **54/54** cases locally. Hosted Linux
  passed for this fixture set on `a17d059` in
  [run 52353987512](https://github.com/snapetech-org/kwiNG/actions/runs/52353987512).
- A new regression streams a 256 KiB unknown OSC in 4 KiB chunks, splits ST
  across feeds, then verifies a fragmented DSR still returns the cursor
  position. A real shell PTY also remains interactive after 3,000 output lines
  and completes a request/reply handshake. Hosted Linux passed these additions
  on `55fd80e` in
  [run 52355514881](https://github.com/snapetech-org/kwiNG/actions/runs/52355514881).
- An overlong private CSI exercises the adapter's probe bound before a
  fragmented DSR. Both CAN and SUB cancellation are checked for partial DCS
  recovery. Hosted Linux passed this recovery set on `59b1483` in
  [run 52357338502](https://github.com/snapetech-org/kwiNG/actions/runs/52357338502).
- Unknown OSC recovery with CAN, SUB, and BEL now passes locally too. The
  Release `terminaltest` suite passes **57/57** locally, and hosted Linux
  passed the OSC termination cases in `7f7a8f6` at
  [run 52358974258](https://github.com/snapetech-org/kwiNG/actions/runs/52358974258).
- The overlong unknown DCS probe is split across feeds and followed by ST and
  DSR. The Release `terminaltest` and `sessiontest` binaries pass **58/58** and
  **18/18** cases locally. Hosted Linux passed the full expanded K03 fixture
  set on `5b1b0a8` in
  [run 52360506032](https://github.com/snapetech-org/kwiNG/actions/runs/52360506032).
- The shell PTY burst fixture now sends 30,000 output lines, checks the first
  and last markers, and completes an input/response handshake afterward. The
  local `sessiontest` suite passes **18/18**. Hosted Linux passed this longer
  burst on `58a3c40` in
  [run 52368516758](https://github.com/snapetech-org/kwiNG/actions/runs/52368516758).
- Native PTY qualification on `59b1483` passed Ubuntu and Windows in
  [run 52357373846](https://github.com/snapetech-org/kwiNG/actions/runs/52357373846);
  its macOS job was canceled while queued after 15 minutes, before any step
  ran. The earlier [run 52339558399](https://github.com/snapetech-org/kwiNG/actions/runs/52339558399)
  also completed Ubuntu and Windows but did not acquire a macOS runner.
- K03 remains open for the broader VT/DEC/OSC/DCS inventory, malformed and
  oversized-stream recovery beyond the existing graphics cases, prolonged
  PTY behavior, and native platform coverage.

### December 28 isolated KWin Wayland menu and accessibility probe

- The installed `6398af3` build (`kwing 0.3.81`, executable SHA-256
  `bb5c4f0b2a97e379c7a82b2dccf6ade8d23d28a317fd70f501992d0235ff8363`) ran
  in an isolated KWin Wayland session on `kspld0` with
  `QT_QPA_PLATFORM=wayland`, software rendering, and KWin EIS input.
- KWin EIS pointer input opened the hamburger application menu and its Tabs
  submenu. `Shift+F10` exposed the traditional menu bar; AT-SPI returned named
  `New Tab` and `Quit` menu items with actions. Clicking `Find an Action`
  opened the action picker, whose Search control and `New Window` result were
  present in the AT-SPI tree. Escape restored terminal focus after the menu,
  picker, and traditional-menu paths.
- While the hamburger popup was visibly open, the KWin MCP AT-SPI probe did
  not enumerate its `Find an Action` or `Quit` rows. This does not establish
  whether a screen reader announces them; an Orca observation remains needed.
  Orca and speech-dispatcher are not installed on `kspld0`, and `ibus` is not
  installed there. This session did not qualify human screen-reader use or
  real IME composition. The K02/K04 physical and human qualification gates
  remain open.
- The Qt accessibility tree now has regression coverage for named `MenuItem`
  descendants in both the popup window and the nested File submenu. The
  focused `windowPopups` and `applicationMenuStaysVisible` tests pass locally.
  That confirmed Qt's direct tree; the live KWin AT-SPI gap was fixed below.
- A follow-up with `Controls.Popup.Item` in the isolated KWin Wayland session
  kept the hamburger menu visibly open but still returned no accessible menu
  rows, even after keyboard navigation. The popup-type change was reverted;
  `Controls.Popup.Window` remains in use. The regression now checks all 11
  top-level menu item names and roles through Qt's accessibility tree, but this
  does not resolve the KWin AT-SPI discrepancy or replace an Orca observation.
- The later fix restored `Controls.Popup.Item` and assigned the popup's
  `ListView` an explicit `Accessible.PopupMenu` role and the name
  `Application Menu` on open. In a fresh KWin Wayland session, AT-SPI exposed
  the popup root, all 11 top-level menu items, and the File submenu entries.
  Pressing the focused `New Tab` item created a second tab. The retained
  screenshot is in task scratch as `popup-atspi-fixed-20261228.png`; this
  verifies the AT-SPI tree and action path. The full local `windowmanagertest`
  suite passed **33/33** on Qt 6.12.1; human Orca announcements remain open.
- `windowmanagertest::windowPopups` sends Escape through the embedded menu and
  verifies that focus returns to the original terminal.
- Screenshots and exact command/session observations were retained in task
  scratch, not committed with the repository ledger.

### December 28 local ten-tab process and RSS baseline (`4efd04f`)

- Five independent Release runs on `kspld0` used one visible idle tab and nine
  background PTY writers, each writing 100,000 lines (5 MB). The application
  reached the first tab in a median **920.8 ms** (range **760.3–2159.9 ms**);
  the 45 added tabs reached readiness in a median **382.5 ms** each (range
  **239.0–1329.4 ms**).
- Median-of-run ten-tab idle RSS was **142.09 MiB** (range **141.37–142.27**).
  The median per-run sampled peak during output was **185.63 MiB** (range
  **174.21–249.51**), settling at **154.14 MiB** (range **153.50–154.37**).
- Individual writer times ranged **0.98–5.56 s**. This Xvfb/software-display
  workload has no compositor frame fence or matched competitor, and the writer
  spread is too large for a throughput conclusion. Retain it as a local
  process/RSS baseline only; K01 remains open.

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

### December 28–29 headless first-input measurement

- The first hosted probe compared `613f1ac` with `0a9fae2` in 30 randomized
  adjacent pairs and reported first-input change **-4.22%** (95% interval
  **[-11.12%, +3.22%]**). It waited for `frameSwapped` before sending input;
  the trace records show that the first frame preceded the PTY child marker in
  all 240 startup records. The probe therefore measured input after the action
  setup callback had run and did not test the deferred-action path. No K01
  improvement claim follows from that result. The retained artifact is
  `/home/keith/.codex/task-scratch/kwing-fullscope-20261224-f709952/hosted-first-input-paired-613f-to-0a9fae2-20261228/paired-startup.json`.
- The corrected probe runs the same `applicationtest::firstInputLatency` test
  source with both Release builds. That test blocks the first-frame callback,
  sends one key to an interactive PTY and measures until its echo arrives.
  This exercises deferred action setup under a controlled headless Qt event
  path; it does not measure a physical keyboard, IME or compositor presentation.
- The Release `applicationtest` target built successfully. The full headless
  CTest suite passed **54/54** under Xvfb with software rendering, including
  the new latency test; benchmark analysis tests passed **17/17**. The full
  same-build Xvfb smoke then completed one pair at **5.734
  ms** and **4.563 ms**; this is a harness check, not a performance result. An
  initial smoke exposed whitespace in QtTest's timing output, which the parser
  now accepts. The successful smoke evidence is
  `/home/keith/.codex/task-scratch/kwing-fullscope-20261224-f709952/first-input-frame-held-smoke-retry-20261228.json`.
- The first corrected hosted dispatch stopped before measurements because the
  workflow requested the nonexistent CMake target `kwing`; CMake defines target
  `kwi` with executable output `kwing`. The target is corrected in both source
  builds. The next dispatch built both binaries but install failed because its
  target list omitted `kwi-terminalplugin`, a required install artifact. Both
  builds now include that plugin target. The corrected workflow passed hosted
  run `52444983309` on commit `3267b6f`; both builds installed successfully,
  all 17 analysis checks passed, and all 60 first-input records were valid.
  Across 30 first-input pairs, median QTest-event-to-PTY-echo time changed from
  **47.455 ms** to **45.753 ms**, with paired median percent change
  **-7.04%** (95% bootstrap interval **[-20.76%, -1.71%]**). This is a
  statistically supported improvement for this controlled first-input probe,
  but its point estimate does not reach the plan's 10% bar. Across 120 pairs,
  launch-to-child changed **+0.84%** (95% interval **[+0.25%, +1.84%]**) and
  trace-enabled first-frame changed **+0.15%** (**[-0.45%, +1.01%]**); neither
  is a qualifying improvement. The retained evidence is
  `/home/keith/.codex/task-scratch/kwing-fullscope-20261224-f709952/hosted-paired-first-input-613f-to-0a9fae2-20261229/paired-startup-evidence/paired-startup.json`.
  K01 remains open along with first-prompt, multi-pane, idle and native
  hardware qualification.
- After rebasing on the integrated `464bada0` head, rebuilding all targets
  exposed test-order state leakage: the font-size test saved unrelated tour
  state before the workflow-dialog test. The workflow-dialog fixture now persists its explicit
  initial state. The full headless CTest suite passed **54/54**, and benchmark
  analysis passed **17/17**.

### December 29 lightweight terminal shell and Wayland qualification (`6805d65`)

- `Main.qml` now uses `Kirigami.AbstractApplicationWindow` and places its single
  permanent terminal page directly in the window. The settings modules remain
  shared, while the desktop settings dialog is created directly because
  Kirigami Addons `ConfigurationView.window` requires the `ApplicationWindow`
  `pageStack` type. Initial terminal focus is explicit. The application test
  covers the settings dialog lifecycle and terminal focus. Release CTest passed
  **58/58**, benchmark unit tests passed **24/24**, and `git diff --check` passed.
- Hosted Linux, Fedora RPM, Flatpak and normal comparative benchmark passed in
  runs `52494534755`, `52494534924`, `52494534747` and `52494534839`. The normal
  comparative artifact retained all 100 records and first-frame samples for
  all 20 KwiNG workload trials.
- Hosted paired run `52494707040` compared immutable revisions `cb7a77e` and
  `6805d65`: **120 startup pairs** and **240 complete startup records**. Median
  launch-to-child changed from **442.632 ms** to **429.237 ms**, a paired
  estimate of **-2.85%** (95% bootstrap interval **[-3.74%, -2.04%]**). The
  app-internal `QQuickWindow::frameSwapped` measure changed from **381.165 ms**
  to **367.529 ms**, **-3.51%** (**[-3.97%, -2.50%]**). Both improvements are
  statistically supported but below the 10% K01 bar. Peak sampled RSS was
  effectively unchanged (**+0.18%**, **[-0.04%, +0.43%]**).
- The same run measured 30 first-input pairs: **-0.55%**
  (**[-1.07%, +0.52%]**), and 30 first-shortcut pairs: **+0.79%**
  (**[-3.48%, +3.67%]**). A separate 30-pair terminal snapshot comparison was
  **+0.30%** (**[-0.06%, +0.70%]**). These probes are neutral and show no
  measured shift to first input or shortcut. `frameSwapped` is not compositor
  presentation; first-input is QTest event to PTY echo, and first-shortcut is
  QTest shortcut to action-picker open. The full records are retained at
  `/home/keith/.codex/task-scratch/kwing-fullscope-20261224-f709952/hosted-paired-cb7-to-6805-20261229/`.
- Headless Weston 16 with `--fake-seat` passed **24/24** selected tests across
  the full application set and Wayland-compatible window-manager targets. This
  included settings open/close, terminal focus, IME composition, action picker,
  first input, workspace sets and dialogs. The monolithic `windowmanagertest`
  still has five cases that fail only while waiting for compositor activation
  of newly created top-level windows; the same tests pass in the full offscreen
  suite. This is a headless compositor limitation, not a physical Wayland or
  screen-reader sign-off.
- A separate single-run ten-tab Wayland smoke used the candidate build with
  nine 100,000-line writers: first shell **350 ms**, additional tab launches
  **137–197 ms**, all-idle RSS **148 MiB**, writing peak **501 MiB**, settled
  RSS **161 MiB**. It is a process/RSS baseline without a frame fence, not a
  paired performance claim. The artifact is
  `/home/keith/.codex/task-scratch/kwing-fullscope-20261224-f709952/wayland-headless-20261229/background-tabs-candidate-6805.json`.
- K01 remains open. Continue profiling QML and action construction; paired
  ten-pane startup, sustained idle cost, native compositor presentation,
  physical IME and human screen-reader qualification remain outstanding.

### December 29 moved-row snapshots and visible ten-pane baseline

- The retained GhosttyQt row-reuse change in `de0a177` avoids full style,
  foreground and background lookups when Ghostty reports no explicit style,
  while preserving background-only cells and fallback decoding for an unknown
  cell manifest. Its hosted 30-pair moved-row microbenchmark compared
  `b351304` with `de0a177`: snapshot time changed from **454.114 us** to
  **393.616 us** per snapshot, **-13.64%** (95% bootstrap interval
  **[-13.82%, -12.87%]**). The paired startup comparison changed launch-to-child
  **+0.96%** (**[+0.11%, +1.69%]**) and app `frameSwapped` **+1.47%**
  (**[+0.70%, +2.18%]**), so the component result is not an end-to-end K01
  win. The later lightweight shell comparison against `cb7a77e` improved
  launch-to-child **2.85%** and `frameSwapped` **3.51%**, still below the
  plan's 10% bar. Pair artifacts are retained under
  `/home/keith/.codex/task-scratch/kwing-fullscope-20261224-f709952/hosted-paired-de0a177-20261229/`, from
  [hosted run 52468860303](https://github.com/snapetech-org/kwiNG/actions/runs/52468860303).
- `benchmarks/background-tabs.py` now also accepts `--panes N`. It chooses the
  largest estimated pane leaf for each balanced split, then verifies via
  `--list-sessions` that all sessions occupy one window and tab with distinct
  pane indices. The normal hosted comparative job now records both the existing
  ten-tab scenario and a ten-visible-pane scenario.
- One local Release/Xvfb run at the `6805d65` app source, with nine concurrent
  100,000-line writers, sent **45 MB** across ten visible panes. The first pane
  was ready in **326 ms**; the nine additional panes took **138–170 ms** each.
  Individual writer durations ranged from **425–444 ms**. RSS was **123.5 MiB** with one
  pane, **140.4 MiB** with ten idle panes, **201.0 MiB** sampled peak during
  writes and **159.9 MiB** settled. The phases had 29, 7, 3 and 7 samples;
  median sampling time was 45, 278, 280 and 260 ms respectively. This is a
  single process/RSS baseline without a display completion fence or paired
  performance claim. The artifact and revision/hash metadata are under
  `/home/keith/.codex/task-scratch/kwing-fullscope-20261224-f709952/wayland-headless-20261229/`.
  The application binary was built from `6805d65`; docs-only commit `2dfb815`
  was current when measured.
- Benchmark analysis passed **28/28** headlessly. Two-tab and two-pane Xvfb
  smoke runs both passed, with session listing confirming the requested layout.
  K01 remains open for repeated pane comparisons, sustained idle/latency and
  native hardware/compositor measurements.

### December 29 K01 image and multi-pane parser coverage

- The Linux comparative workload now interleaves each writing terminal's
  100,000 Unicode lines with eight deterministic **128×96 Kitty PNG** frames.
  It sends the image data in bounded 4,096-byte protocol chunks, then issues a
  cursor-position query and waits for the terminal's response. That response
  confirms the parser consumed the preceding output and remains responsive; it
  does not confirm compositor presentation or a completed image frame. Each
  JSON record reports image frame count, Kitty protocol bytes, writer time,
  cursor responses and process/RSS samples.
- `TerminalTest::kittyGraphicsPngDisplay()` exercises the same multipart direct
  PNG protocol and verifies the decoded image dimensions and pixel colors. The
  headless GhosttyQt terminal suite passed **67/67**; benchmark analysis passed
  **32/32**.
- A headless current-source Debug/Xvfb ten-pane smoke used nine writers with
  100,000 lines and eight images apiece. All ten sessions were listed in one
  window and tab; all **72 images** were followed by successful cursor reports
  from the nine writers. The run transferred **45,000,000 text bytes** and
  **3,954,528 Kitty protocol bytes**. This Debug run validates workload parsing
  and layout only; it is not comparable Release performance evidence. Its
  artifact is
  `/home/keith/.codex/task-scratch/kwing-fullscope-20261224-f709952/k01-image-qualification-20261229/visible-ten-pane-image-smoke-debug.json`.
- Hosted image qualification passed in [comparative run
  52509397892](https://github.com/snapetech-org/kwiNG/actions/runs/52509397892)
  on `8a89ea0`. The ten-tab and ten-visible-pane runs each used nine writers,
  each sending 100,000 Unicode lines and eight PNG frames. Each run parsed all
  72 frames and returned all nine cursor reports. The visible-pane run reached
  its first pane in 768.7 ms and added panes in 152–182 ms; sampled RSS was
  253.2 MiB at ten-pane idle, 287.5 MiB peak while writing and 285.9 MiB after
  settling. Its writers each took 2.16–2.22 s. The tab run's writers each took
  1.10–1.15 s; sampled ten-tab idle, write-peak and settled RSS were 253.2,
  446.0 and 266.9 MiB. These are single-run software-display baselines, not a
  paired performance comparison. The cursor reply confirms parser progress,
  not compositor presentation or image-frame completion. K01 remains open for
  paired ten-pane comparisons, first usable prompt and compositor presentation,
  sustained idle/latency, image placement/fidelity checks, and native hardware
  measurement.

### December 29 K01 startup phase baseline

- The comparative harness now retains each KwiNG startup phase, including
  elapsed checkpoints and measured durations, alongside the app `frameSwapped`
  time. A 10-launch Release/Xvfb sample on the `8a89ea0` app source measured
  **266.9 ms** median process-to-child and **199.0 ms** median app first frame.
  The phase medians were **58.8 ms** loading `Main.qml`, **66.8 ms** creating
  the main QML object tree, and **16.9 ms** adopting the initial terminal tab.
  Those QML phases account for most of the measured pre-frame interval and are
  the next profiling target; this small local sample is not a paired
  improvement claim. The complete records are in
  `/home/keith/.codex/task-scratch/kwing-fullscope-20261224-f709952/k01-phase-baseline-make-dfc13b3/startup-phases.json`.

### December 29 deferred action and pane UI startup comparison (`2087689`)

- `Main.qml` now loads the 98 window-level actions from `WindowActions.qml`
  after shared action definitions are ready. `PaneContent.qml` loads its pane
  header only for visible multi-pane headers, and its `Kirigami.InlineMessage`
  status tree only after a session reports an error or exits. The action route
  inventory includes the extracted actions. New lifecycle checks verify the
  first single pane starts without these objects and that splitting and a
  completed shell load them when needed.
- The full Release CTest suite passed **58/58** on Qt's offscreen platform with
  a private runtime directory. It also passed **58/58** under Xvfb and Openbox.
  Benchmark analysis passed **33/33**. Bare Xvfb without a window manager
  caused three `qWaitForWindowActive` failures in `terminalinputtest`; that
  same test passed under both offscreen Qt and Xvfb/Openbox. The reproducible
  entry point above now uses the fully offscreen setup.
- A local Release comparison on `kspld0` paired `5b92abb` with the `2087689`
  candidate for 30 trials per workload (120 pairs total). All 240 records
  contain an app first-frame sample. Launch-to-child changed **-5.41%** (95%
  bootstrap interval **[-7.52%, -3.70%]**); `QQuickWindow::frameSwapped`
  changed **-7.48%** (**[-9.13%, -5.21%]**). Both changes are statistically
  supported but remain below the 10% K01 bar. First-input latency changed
  **+0.24 ms** (**+4.41%**, interval for percent change **[+1.54%, +11.84%]**);
  first-shortcut changed **+0.80%** (**[-1.56%, +1.67%]**). Writer throughput
  was neutral and sampled peak RSS changed **-1.14%** (**[-1.28%, -0.91%]**).
  The frame measure is app-internal; it does not measure compositor
  presentation or first usable prompt.
- The exact paired data is retained at
  `/home/keith/.codex/task-scratch/kwing-fullscope-20261224-f709952/k01-pane-chrome-lazy-paired-startup.json`.
  The candidate binary SHA-256 is
  `c163735ade1a80a1f437ed59a6a9d9d771146d4fe2fb529f8c006f06c0ab1a9e`.
  K01 remains open for the 10% comparative bar, compositor and first-prompt
  measurements, warm launches, multi-pane and idle behavior, and native
  hardware qualification.
- Hosted paired run
  [52529561217](https://github.com/snapetech-org/kwiNG/actions/runs/52529561217)
  compared `5b92abb` with `e85d8e6` over 120 pairs. Launch-to-child changed
  **-4.86%** (95% CI **[-5.85%, -4.36%]**) and app first-frame changed
  **-5.35%** (**[-6.32%, -4.67%]**), both below the 10% bar. First input was
  neutral (**+0.30%**, **[-0.71%, +0.98%]**). First shortcut changed **+4.20%**
  (**[+0.56%, +8.14%]**), while the local paired result was **+0.80%**
  (**[-1.56%, +1.67%]**). The then-current shortcut marker was emitted after
  both the picker opened and the pane-actions loader finished, so it did not
  isolate those intervals. The benchmark now records picker-open and
  available action-loader-ready times separately; the next hosted paired run
  will check both intervals on the same runner. The `5b92abb` baseline has a
  pane-actions loader but predates the window-actions loader. An initial
  comparison attempt (`52537294485`) was canceled before measurement after its
  copied current test harness failed that baseline-only assumption. The probe
  now accepts the loader set each revision actually has; the corrected
  comparison is still required.

### December 29 second-window startup probe

- The paired-startup harness now includes a randomized before/after probe for
  opening a second window after the first window and shared manager are ready.
  It records the time from the `WindowManager::launch` call to that new
  window's first `QQuickWindow::frameSwapped` signal, then verifies its
  session model and available deferred action loaders finish setup. The
  baseline predates the window-actions loader, so the shared test checks that
  loader only when the tested revision provides it. The measurement is
  app-internal and does not represent compositor presentation or a usable
  shell prompt.
- The focused Release/offscreen probe passed at **118.074 ms**; a later
  combined first-shortcut/second-window smoke passed and measured **235.861 ms**
  to picker open, **235.933 ms** to action-loader readiness, and **63.451 ms**
  for the second window's first frame. These are individual local probes, not
  paired performance results. The full Release CTest suite passed **59/59**
  under Qt's offscreen platform with a private runtime directory, and all
  benchmark tests passed **37/37**. Exact logs:
  `/home/keith/.codex/task-scratch/kwing-fullscope-20261224-f709952/k01-second-window-benchmark-probe.log`,
  `/home/keith/.codex/task-scratch/kwing-fullscope-20261224-f709952/ctest-second-window-registered-offscreen.log`,
  `/home/keith/.codex/task-scratch/kwing-fullscope-20261224-f709952/build-second-window-registered-offscreen.log`,
  and `/home/keith/.codex/task-scratch/kwing-fullscope-20261224-f709952/first-shortcut-split-and-second-window-smoke.log`.
- Hosted run `52529561217` predates both the second-window probe and the
  separated picker-open/action-loader-ready measurements. A fresh immutable
  hosted comparison is required to establish paired second-window results and
  isolate the first-shortcut delay. K01 remains open.

### December 29 lazy default-hidden session status messages

- `Main.qml` now defers the recording, session-sharing, workspace-recovery,
  and SSH-reconnect status messages until their state first needs them. The
  Loader itself follows status visibility so a retained item does not reserve
  space after the message clears. The window-manager lifecycle test checks
  startup absence and show/clear behavior for all four states; the action
  route inventory was regenerated after the QML move.
- On `912eefc` plus this candidate, the headless Release suite passed
  **62/62** and benchmark analysis passed **45/45** with Qt's offscreen
  platform and software renderer. Logs:
  `/home/keith/.codex/task-scratch/kwing-fullscope-20261224-f709952/LastTest-lazy-status-final-main-20261229.log`
  and
  `/home/keith/.codex/task-scratch/kwing-fullscope-20261224-f709952/python-bench-tests-final-main-20261229.log`.
- Separate 30-trial headless Weston samples on `kspld0` measured first-prompt
  p50/p95 of **215.62/269.24 ms** before this change and **183.09/248.76 ms**
  after it. Prompt-to-`frameSwapped` p50/p95 changed from **14.41/22.59 ms**
  to **10.51/23.83 ms**; the Wayland callback changed from **22.13/32.31 ms**
  to **20.62/30.62 ms**. These are separate local samples, not randomized
  adjacent pairs or a demonstrated 10% K01 win. The prompt timestamp ends at
  app receipt of prompt bytes; `frameSwapped` is app-internal; and the Weston
  frame callback is compositor pacing acknowledgment, not physical scanout.
  Candidate records are retained at
  `/home/keith/.codex/task-scratch/kwing-fullscope-20261224-f709952/prompt-startup-wayland-30-after-lazy-status-20261229/prompt-startup-wayland.json`;
  the earlier sample is at
  `/home/keith/.codex/task-scratch/kwing-fullscope-20261224-f709952/prompt-startup-wayland-30-local-20261229/prompt-startup-wayland.json`.
- Hosted [run 52622095916](https://github.com/snapetech-org/kwiNG/actions/runs/52622095916)
  compared `9880c34` with `8bb2880`, with 30 randomized pairs per workload
  across four workloads. All 240 startup records included first-frame traces.
  Launch-to-child improved **12.23%** (95% CI **[-13.05%, -11.16%]**) and
  app `frameSwapped` improved **14.41%** (**[-15.25%, -14.02%]**), both
  clearing the 10% K01 comparative bar.
- The same run completed 30 randomized adjacent headless Weston prompt pairs.
  First prompt improved **19.74%** (95% CI **[-21.48%, -18.01%]**), while
  prompt-to-`frameSwapped` was neutral (**+0.11%**, **[-3.97%, +7.18%]**) and
  the Weston frame callback did not improve (**+5.54%**, **[-1.17%, +12.22%]**).
  The callback is compositor pacing acknowledgment, not physical presentation.
  A 30-pair moved-row snapshot check was also neutral (**+0.06%**, **[-0.49%,
  +0.43%]**). Full records are retained at
  `/home/keith/.codex/task-scratch/kwing-fullscope-20261224-f709952/hosted-paired-status-9880-to-8bb-20261229/`.
- K01 remains open for named-reference cold/warm launch, first usable prompt
  and physical presentation, multi-pane/idle behavior, and native hardware
  qualification.

### December 29 randomized prompt-level paired benchmark

- `prompt-startup-pair-qualification.py` runs each build sequentially in
  randomized adjacent pairs, balances first-run order, keeps one excluded
  warmup per build, and bootstraps the same 10% improvement threshold used by
  the startup comparator. It checks app receipt of prompt bytes, the next
  `frameSwapped`, and an optional matched Weston `wl_surface.frame` callback.
  The comparative workflow now installs Qt Wayland and Weston and runs this
  check in its paired job.
- The benchmark suite passes **49/49**. The new runner also passed a
  two-pair same-binary Weston smoke; that verifies process and callback
  collection only and is not performance evidence. Hosted run
  [52622095916](https://github.com/snapetech-org/kwiNG/actions/runs/52622095916)
  completed the 30-pair `9880c34` to `8bb2880` prompt comparison and all other
  paired workloads; results are recorded in the section above.

### December 29 deferred desktop settings view

- `Main.qml` now creates the settings `ConfigurationView` only when settings
  first opens. Startup tests check the Loader is inactive and has no item,
  then open a requested settings module through the action picker and verify
  its initial focus target. The route inventory contains 127 named actions.
- The headless Release CTest suite passed **62/62** and benchmark analysis
  passed **49/49**. The hosted comparison in
  [run 52632278509](https://github.com/snapetech-org/kwiNG/actions/runs/52632278509)
  completed 120 randomized adjacent startup pairs across four workloads, with
  an app first-frame trace in all 240 records. Launch-to-child changed
  **+0.33%** (95% CI **[+0.10%, +0.74%]**) and app `frameSwapped` changed
  **+0.28%** (**[-0.68%, +1.03%]**); neither reaches the 10% K01 bar.
- The same run completed 30 randomized prompt pairs and 30 moved-row snapshot
  pairs. First prompt changed **-0.09%** (**[-0.74%, +1.51%]**); the Wayland
  frame callback and snapshot timing were neutral. `frameSwapped` measures an
  app signal and the Wayland callback is compositor pacing acknowledgment,
  not physical scanout. Exact evidence is retained under
  `/home/keith/.codex/task-scratch/kwing-fullscope-20261224-f709952/hosted-paired-lazy-settings-5aa03178-20261229/paired-startup-evidence/`.
- K01 remains open for its 10% comparative target, named-reference cold and
  warm launches, first usable prompt, physical presentation, multi-pane and
  idle behavior, and native hardware qualification.

### December 29 opt-in qmltc build

- `KWI_ENABLE_QMLTC` is an off-by-default build option. On the tested Qt
  6.12.1 toolchain it compiles `WallpaperBackground.qml` and the desktop
  `TabCloseButton.qml` to C++; QML with unsupported Controls/Kirigami imports
  and types inheriting across QML modules stay on qmlcachegen. The generated
  code uses Qt private headers, so the opt-in target links the matching QML,
  Quick, Quick Effects and Quick Templates private targets. Qt's private
  `qqmlcomponent_p.h` uses the `emit` token while this project sets
  `QT_NO_KEYWORDS`; the opt-in target maps `emit` to `Q_EMIT` for compilation.
- The full Release build passed. With Qt offscreen and the software renderer,
  CTest passed **62/62** and benchmark analysis passed **49/49**. The
  `WallpaperBackground` fallback/reuse and window-manager coverage passed
  with qmltc enabled.
- A same-source Release/Xvfb comparison used an isolated D-Bus session and
  task-local XDG directories. It completed **120 pairs** across four
  workloads, with all **240** first-frame records present and no failed
  trials. qmltc changed launch-to-child **+0.81%** (95% CI
  **[-1.14%, +2.75%]**) and app `frameSwapped` **+0.32%**
  (**[-1.10%, +1.76%]**). First-input, first-shortcut and second-window
  results were also below the 10% bar. This does not qualify as a startup
  performance win; the option remains an opt-in build path while K01 remains
  open. Full records:
  `/home/keith/.codex/task-scratch/kwing-fullscope-20261224-f709952/paired-qmltc-30-local-20261229.json`.

### December 29 Behavior settings warning fix and hosted K01 baseline

- The remaining settings warnings occurred when the Behavior page created its
  hidden optional shortcut-unavailable `FormEntry` without a `contentItem`.
  Kirigami's card style reads the item’s `Layout` and `KirigamiLayouts` attached
  properties during construction even when the row is invisible. The row now
  provides a zero-size `Item` as its layout content and keeps the same subtitle
  and visibility behavior.
- `WindowManagerTest::defaultFontSize` captures the owning QML engine's warning
  signal and requires zero warnings when it opens and closes Appearance,
  opens Behavior, then shows and hides the optional message. The focused test
  passed, and the full headless Release CTest run passed **63/63** under Qt's
  offscreen platform and software renderer. The first full-suite attempt
  correctly caught stale `Main.qml` line references in the generated action
  inventory; `scripts/action-route-audit.py --write` refreshed the 127-action
  CSV, and its check passed before the successful rerun. Logs are retained at
  `/home/keith/.codex/task-scratch/kwing-fullscope-20261224-f709952/behavior-formentry-fix/`.
- Hosted [run 52662700317](https://github.com/snapetech-org/kwiNG/actions/runs/52662700317)
  passed its comparative workload qualification. Across 30 fresh and 30 warm
  profile launches, child-start p50/p95 was **336.04/354.27 ms** fresh and
  **306.13/317.23 ms** warm. App `frameSwapped` was **240.69/254.70 ms** and
  **214.26/225.92 ms**; prompt receipt was **302.79/320.23 ms** and
  **272.02/283.02 ms**. Appearance first-tool visibility was **321.00/348.05
  ms**. The separate 30-trial headless Weston probe measured prompt receipt
  **267.88/302.46 ms**, next app frame **11.01/15.10 ms**, and Wayland callback
  **25.62/30.23 ms**. These do not meet the fresh/warm launch targets, and the
  run did not include a paired-startup job, so it establishes a baseline rather
  than a comparative win.
- The hosted ten-tab workload reached its first ready shell in **615 ms**, had
  **148 ms** median additional-tab readiness and settled at **252 MiB** sampled
  process-tree RSS. Ten panes reached first ready in **638 ms**, had **148 ms**
  median additional-pane readiness and settled at **267 MiB**. Each workload
  sent 72 Kitty image frames through nine writers and received nine cursor
  reports. The cursor response confirms parser progress; it is not a frame
  completion fence. Full run evidence is retained at
  `/home/keith/.codex/task-scratch/kwing-fullscope-20261224-f709952/hosted-2d753479-comparative-evidence/linux-headless-comparative-evidence/`.

### December 30 Slint row accessibility and iOS simulator smoke

- Commit `1be4f8ca` exposes each visible Slint terminal row as accessible text,
  with viewport row IDs and explicit shell-prompt labels. Hyperlink controls
  remain individually actionable. The headless native Slint library suite
  passed **36/36** on Rust 1.100.1 with the staged Zig 0.17.1 binary. Coverage
  asserts both prompt and ordinary output rows. The exact log is retained at
  `/home/keith/.codex/task-scratch/kwing-fullscope-20261224-f709952/slint-main-access-row-test.log`.
- Hosted run `52678738988` on `5b6b4dfa` failed its iOS simulator smoke step
  after the app launched. The liveness probe spawned the simulator's `/bin/kill`,
  which aborted because that runtime could not load `/usr/lib/libSystem.B.dylib`.
  This was a smoke-script failure, not an app crash. The run was canceled after
  preserving its failure log at
  `/home/keith/.codex/task-scratch/kwing-fullscope-20261224-f709952/main-5b6b4dfa-slint-failure-ios-job-163027387069.log`.
- `clients/slint/ios/smoke-simulator.sh` now launches the same bundle again
  without terminating an existing process and requires the returned PID to
  match the first launch. `bash -n` and task-local mocks passed for both a
  stable process and a changed PID. Hosted validation of this correction is
  still pending. Physical screen-reader qualification also remains open.

### December 30 main integration and cumulative prompt accounting

- The direct-main integration at `30aeda65` keeps K01's deferred action work
  and fixes BSD Rust target storage: NetBSD and OpenBSD now put Cargo output in
  the checked-out workspace backed by NFS, rather than filling the guest's
  temporary filesystem. Local headless Release CTest passed **67/67**; the
  pre-follow-up benchmark suite passed **63/63**. Linux, Fedora RPM, Flatpak,
  embedded-console and comparative workflows passed at that head in runs
  `52705001911`, `52705001878`, `52705001826`, `52705001870` and
  `52705001914`. FreeBSD passed in BSD run `52705001942`; its NetBSD job failed
  after building the Ghostty static library because the expected public header
  was absent from the NFS-backed output directory. The failure log is retained
  at `/home/keith/.codex/task-scratch/kwing-fullscope-20261224-f709952/ci/slint-bsd-main-52705001942-netbsd-failure.log`.
- The hosted paired comparison of `d53c6d0` to `30aeda65` in run
  `52705542977` completed 120 startup pairs, 30 moved-row snapshot pairs and
  30 headless Weston prompt pairs. Startup-to-child changed **+0.28%** (95%
  CI **[-0.43%, +0.90%]**), app first frame **-0.05%** (**[-0.48%, +0.59%]**),
  and second-window ready **-7.15%** (**[-8.71%, -6.63%]**). None reaches the
  10% K01 bar.
- Prompt receipt improved **2.95%** (95% CI **[-4.93%, -0.99%]**), while the
  interval after prompt receipt to app `frameSwapped` increased **101.84%**
  (**[+43.46%, +151.85%]**) and the prompt-to-Wayland-callback interval
  increased **24.29%** (**[+9.88%, +33.48%]**). The paired qualifier now
  reports per-trial cumulative sums as well: process start to the next app
  frame changed **-1.35%** (95% CI **[-3.33%, +1.53%]**) and the composite
  process-to-Wayland-callback estimate **-0.83%** (**[-3.06%, +1.51%]**).
  Both cumulative intervals span zero. The raw post-prompt waits stay in the
  report and the comparison does not qualify as a performance win.
- The cumulative-reporting change and regression coverage passed all
  **65/65** benchmark unit tests headlessly. Logs and original hosted records
  are retained at
  `/home/keith/.codex/task-scratch/kwing-fullscope-20261224-f709952/kwing1-prompt-cumulative-benchmark-tests.log`
  and
  `/home/keith/.codex/task-scratch/kwing-fullscope-20261224-f709952/hosted-paired-main-d53c6d0-to-30aeda65/`.
- The NetBSD failure did not reproduce the original temporary-filesystem
  exhaustion: the library archive existed, but Zig had not installed
  `include/ghostty/vt.h`. The vendored build now copies the complete public
  header tree from the same pinned Ghostty source when the install directory
  lacks `vt.h`, then continues to publish the include path. The fallback's
  isolated filesystem tests passed **2/2**, and the headless Slint library
  suite passed **55/55** with `SLINT_EMIT_DEBUG_INFO=1`. Logs are retained at
  `/home/keith/.codex/task-scratch/kwing-fullscope-20261224-f709952/kwing1-netbsd-ghostty-header-fallback-cargo-test-debug-info.log`
  and
  `/home/keith/.codex/task-scratch/kwing-fullscope-20261224-f709952/ghostty-header-fallback-tests.log`.
- Both Slint workflow concurrency groups now keep active public hosted runner
  jobs intact and queue the next main matrix. The selected OS and architecture
  classes are unchanged; exact-head CI validation will cover the workflow
  revision.
- The first local Slint test attempt omitted `SLINT_EMIT_DEBUG_INFO=1` and
  failed five accessibility-tree assertions. The corrected environment passed
  all 55 tests; the initial failure log remains at
  `/home/keith/.codex/task-scratch/kwing-fullscope-20261224-f709952/kwing1-netbsd-ghostty-header-fallback-cargo-test.log`.
- K01 remains open for a 10% paired win, named-reference cold and warm launch,
  first usable prompt and physical presentation, multi-pane/idle budgets and
  native hardware qualification. The remaining cross-platform CI, accessibility
  runs and broader provider/platform evidence also remain release work.

### December 30 deferred Kirigami settings import

- The desktop settings host was already created on demand, but `Main.qml` still
  statically imported Kirigami Addons' `ConfigurationView`; the profiler showed
  its QML compiling during startup. The follow-up removes that import from the
  main window and places the existing settings host and module definitions in
  `SettingsViewHost.qml`. `Main.qml` sets that source on the first settings
  request, then activates the loader. CMake includes the new QML file.
- The existing `application-firstToolLatency` case still opens the Appearance
  module and checks that it becomes visible. The headless Release CTest suite
  passed **66/66** after regenerating the 127-action inventory, and the focused
  `action-route-inventory` test passed. A Debug QML Profiler trace confirms
  `ConfigurationView.qml` has no startup compile event; profiler timings are
  not used as Release performance evidence.
- The randomized local screening used 10 pairs for each of four startup
  workloads. Launch-to-child changed **-2.62%** (95% CI
  **[-3.97%, +1.71%]**) and app first frame changed **-0.70%**
  (**[-5.86%, +3.71%]**). A separate 30-pair Appearance first-tool probe
  changed **+2.23%** (95% bootstrap CI **[-1.57%, +9.66%]**). These results
  show no 10% K01 performance win; the change remains an on-demand object and
  dependency-lifetime improvement. K01 remains open.
- Release build and full CTest logs, randomized screening, first-tool pairs,
  and the QML trace are retained at:
  `/home/keith/.codex/task-scratch/kwing-fullscope-20261224-f709952/k01-dynamic-settings-candidate-build-final.log`,
  `/home/keith/.codex/task-scratch/kwing-fullscope-20261224-f709952/k01-dynamic-settings-candidate-ctest-final.log`,
  `/home/keith/.codex/task-scratch/kwing-fullscope-20261224-f709952/k01-dynamic-settings-screen-10/paired-startup.json`,
  `/home/keith/.codex/task-scratch/kwing-fullscope-20261224-f709952/k01-dynamic-settings-first-tool-paired-30.json`,
  and `/home/keith/.codex/task-scratch/kwing-fullscope-20261224-f709952/kwing1-candidate-main-qml-profile.qzt`.

### December 30 deferred terminal search bars

- `Main.qml` and `EmbeddedTerminal.qml` no longer statically instantiate the
  `TerminalSearchBar` type. Each view sets its loader source on the first Find
  request and retains the loaded bar for later searches. Existing keyboard,
  filter, next/previous, and workspace-history search paths remain covered;
  the generated action-route inventory was refreshed for the QML line shifts.
- `windowActionsLoadOnFirstUse` now activates its window before sending the
  first shortcut. A plain Xvfb run without a window manager left that window
  inactive and failed activation checks in three `terminalinputtest` cases;
  those checks passed with task-owned Openbox. The full Release build completed
  and CTest passed **67/67** with Xvfb, Openbox and the project's private D-Bus
  config. No host desktop was used.
- A randomized local Release comparison against `ec76fe8` completed **40/40**
  pairs, 10 per workload. Launch-to-child changed **-0.77%** (95% CI
  **[-3.54%, +2.78%]**), app `frameSwapped` changed **+0.38%**
  (**[-5.54%, +4.49%]**), and first input changed **+6.65%**
  (**[-5.75%, +33.28%]**). First shortcut was **-0.76%**
  (**[-9.42%, +0.86%]**). These local results do not establish a 10% K01
  improvement; the change remains an on-demand search object-lifetime change.
  K01 remains open. Full records are at
  `/home/keith/.codex/task-scratch/kwing-fullscope-20261224-f709952/k01-lazy-search-local-screen-10-20261230.json`.
- The focused first-use shortcut log, initial no-window-manager failure,
  corrected full CTest run, complete build, and benchmark output are retained
  under `/home/keith/.codex/task-scratch/kwing-fullscope-20261224-f709952/`.
- The new `firstSearchLatency` probe measures from Ctrl+Shift+F dispatch until
  the Find field owns active focus. It verifies the lazy loader and field are
  absent before the request on the candidate, while remaining compatible with
  the baseline's eager bar. The reusable paired runner uses isolated profiles,
  randomized warmups, alternating adjacent order, and the same paired bootstrap
  analysis used by other K01 probes. Thirty local pairs against `ec76fe8`
  completed: the paired median changed **+2.94%** (95% bootstrap interval
  **[+0.54%, +7.05%]**) with a **+1.47 ms** paired median delta. This small
  first-use cost does not meet the plan's 10% performance bar. The full Release
  CTest suite passed **68/68**, and benchmark tests passed **68/68**, headlessly
  with Xvfb, task-owned Openbox, and the project's private D-Bus config. Full
  hosted paired comparisons now include this probe. Full
  paired records are at
  `/home/keith/.codex/task-scratch/kwing-fullscope-20261224-f709952/k01-first-search-paired-ec76-to-f03-20261230.json`;
  the CTest log is at
  `/home/keith/.codex/task-scratch/kwing-fullscope-20261224-f709952/k01-first-search-ctest-20261230.log`.

### December 30 100-tab scale and multi-pane submission correction

- The background-tab benchmark now accepts up to 100 tabs (panes remain capped
  at 20), allows a bounded 600-second workload timeout, and caches the owned
  process objects between samples. Sampling no longer walks the full process
  tree on every 25 ms tick; each controlled PTY worker and its descendants are
  excluded from application RSS and CPU attribution. The headless benchmark
  tests passed **13/13**.
- Two single-trial Linux Xvfb/software-rendering text workloads completed with
  Kitty image frames disabled. At 10 tabs, nine background writers processed
  450 kB: all-idle median RSS was **127.7 MiB**, settled RSS **129.3 MiB**, and
  sampled write peak **135.6 MiB**; writer p50/p95 was **1.29/1.94 ms**, with
  all **9/9** cursor replies. At 100 tabs, 99 writers processed **49.5 MB**:
  all-idle median RSS was **232.6 MiB**, settled RSS **247.1 MiB**, and sampled
  write peak **634.7 MiB**; writer p50/p95 was **464/470 ms**, with all
  **99/99** cursor replies. These are scale checks, not paired performance
  comparisons. The idle windows were under one second and cannot establish the
  plan's below-one-percent-of-one-core idle target. Cursor replies acknowledge
  parsing of preceding bytes; the headless software display provides no
  compositor or physical-presentation fence. No 10% K01 win is claimed.
- The full headless Release CTest run first exposed a `groupInputSubmit`
  regression: after a reviewed paste was accepted, its PTY metadata marked the
  shell busy and the post-paste safety check refused to send Enter. The
  post-paste check now permits that expected pending-input busy state while
  retaining the process identity, input revision, privacy, read-only,
  privilege, helper and alternate-screen checks. The focused test passed
  **1/1**, then the full suite passed **68/68** under Xvfb, Openbox and a private
  D-Bus session. The disposable `remote-workflows-live` fixture remains
  excluded from personal-host testing.
- K01 still needs completion of the long idle and soak budgets, native GPU and
  compositor measurements, and the broader supported hardware matrix. The
  separate 1,000-cycle relaunch check is recorded below.
  Final benchmark JSON and logs, the corrected CTest log, and the first-failure
  record are retained under
  `/home/keith/.codex/task-scratch/kwing-k01-scale-20261230/`.

### December 31 Report Directory output-watch action and SSH context

- Added iTerm2's regex-only **Report Directory** behavior to output watches.
  A capture expands into a bounded local directory report. kwiNG accepts only
  existing absolute directories, preserves path spaces, refuses detected SSH
  sessions, and emits its normal directory-change event so other watches,
  workspace snapshots and working-directory-aware actions can respond.
- A later observed process or OSC 7 directory change replaces the trigger
  report. Reports stay in session memory and reset with a new launch.
- Added coverage for valid and invalid paths, regex-only recipe persistence,
  directory-change event propagation, and later OSC 7 precedence. Tests are
  queued for private-runner CI; no local test or build was run.

The follow-up removes the SSH refusal. In a verified SSH pane, a regex capture
can now report a bounded absolute POSIX path. kwiNG stores it as an inert remote
`file://host/path` URL, exposes it through remote directory context and command
history, and emits the same directory-change event. Native working-directory
reports, SSH host changes and private mode clear or replace the report. Local
path validation still requires an existing directory.

Added a direct command-timeline regression for remote URL context and a live
isolated SSH fixture check for path spaces, directory-change delivery and the
local-history boundary. These tests are queued for the private JIT workflow;
no local test or build was run.

### December 31 Report User & Host output-watch action

- Added the regex-only iTerm2 **Report User & Host** equivalent. The action
  accepts `user@host`, `user@`, or `@host`, validates bounded usernames and
  hostnames, and stores reports in the existing session-variable surface.
- User and host changes feed the existing event watches independently. The
  reported identity remains session context and does not rewrite the SSH
  process, target, or authentication identity. Private-pane cleanup clears it
  with other output-watch variables.
- Added coverage for recipe persistence, invalid match types and identities,
  partial user-only/host-only reports, and user/host event propagation. Tests
  will run on the private JIT workflow; no local test or build was run.

### December 31 nested SSH history context and remote OSC 9;9

- Command Timeline now accepts OSC 9;9 paths inside SSH contexts, including
  POSIX paths and Windows drive paths, and stores them as inert remote file
  URLs only when a valid SSH host is available. Relative paths, traversal
  components, malformed UTF-8, and hostless reports are ignored.
- Regex Report User & Host context now supplies command-boundary user/host
  history for nested SSH sessions. Report Directory uses that reported host,
  including when the outer PTY is local. A reported host change clears the
  previous remote directory so commands cannot inherit a path from another
  nested host. Session restart, end, and private-pane transitions clear the
  transient identity overrides.
- Added parser tests for remote POSIX/Windows OSC 9;9 paths and identity changes,
  plus an end-to-end output-watch test that captures nested remote directories
  and command identities. Validation remains on the private JIT runner.

### December 31 regex Report Prompt action

- Added an iTerm2-inspired regex-only **Report Prompt Detected** action. A
  matching line emits kwiNG's existing app-level `prompt-detected` event so
  other watches can react to a user-defined prompt pattern. Instant matching is
  required so the boundary lands at the prompt cursor, and the action repeats
  on matches whose full regex ends at the current terminal cursor without the normal watch cooldown. Later bytes in a coalesced PTY chunk suppress the boundary; exact earlier-match offsets remain open.
- When no native OSC 133/633 prompt marker has appeared in the session, kwiNG
  feeds a local semantic prompt marker to the terminal parser. It never writes
  that marker to the PTY. Native shell markers keep precedence, including when
  command-timeline capture is stopped. Regression coverage checks prompt
  navigation, event dispatch, repeated matches, no PTY write, and native-marker
  detection with OSC fields.
- Validation is queued for the private JIT workflow. No local test or build was
  run.

### December 31 additional pane-local watch settings

- Extended **Set Profile Setting** with On/Off controls for the matched pane's
  activity and silence monitors, then added read-only input mode. The action now
  covers six pane-local controls: program marks, command failure/completion
  alerts, activity/silence monitoring, and read-only input; changing one does not
  edit the saved preset.
- Added recipe validation and runtime coverage for monitor On/Off and read-only
  On/Off transitions. The private-pane and session-ended restrictions still
  apply. Other profile checkbox settings remain open.
- Validation will use the private JIT workflow; no local test or build was run.

### December 31 output-watch Send Text

- Added an iTerm2-inspired **Send Text** action for regex and supported event
  watches. It expands the user's template and routes it to the exact matching
  live pane through TerminalView's normal paste policy; the action does not
  append Enter, and multiline event captures follow the configured paste confirmation policy.
- Read-only, private, stale, finished and missing targets are rejected, and
  session-ended recipes cannot send input. The previous **Prepare text for
  reviewed insertion** action remains available for users who want a separate
  review step.
- Added recipe validation and runtime dispatch coverage. No local test or build
  was run; private JIT validation is queued.

### December 31 output-watch tab-group actions

- Added **Enter tab group** and **Exit tab group** actions to regex and supported
  event watches. Enter expands captures into a validated group name on the
  exact matching tab; Exit clears that tab's group.
- Dispatch rechecks that the matching pane is live and nonprivate, and group
  names stay within kwiNG's existing 48-character limit. Session-ended recipes
  cannot apply either action.
- This gives automatic grouping for existing tabs. iTerm Workgroups also define
  and spawn peer sessions, split panes and tabs; that layout and lifecycle was
  tracked as the next implementation gap. Validation will run through private
  JIT CI; no local test or build was run.

### December 31 terminal Workgroups

- Added persistent versioned Workgroup definitions with ordered peer, split and
  tab companions, per-companion presets, Regular, Diff and Code Review modes, user-authored launch commands, split parent/side/ratio, previous/next, numbered and optional per-peer shortcuts, and reviewable portable import/export.
- Enter launches companions from the main session's working directory. A
  remote SSH main carries its reported host route and directory to companions,
  disables agent/X11 forwarding and inherited forwards, and preserves host-key
  checking. Peer sessions share one pane and switch in place using previous/next and numbered keyboard actions.
- Exit closes only spawned companions and restores focus to the original main.
  Closing or detaching a main exits its Workgroup; closing a companion removes
  that member. Output-watch actions can enter or exit a saved Workgroup; Code Review entry requests the prompt through the shared review dialog.
- Bulk close review, session enumeration and privilege reporting include hidden
  peers. Coverage includes previous/next, numbered and optional per-peer shortcuts, Diff mode's visible Git wait, and Code Review prompt gating, reusable prompts, remembered model selection and shell-quoted expansion. iTerm system/settings prompt files, SSH/container idle detection for Auto-Request Review When Idle, toolbars, clipping, tmux server integration, container main sessions, crash recovery,
  or exact SSH transport/auth reuse. The added headless lifecycle and peer tests
  have not run locally; private JIT validation is required before this change is
  considered verified.

- Auto-Request Review When Idle is a saved Workgroup option that requires exactly
  one Code Review companion. A local main-session busy-to-idle transition sends
  the latest saved review prompt or a safe built-in request; an active review
  suppresses another launch. SSH sessions keep manual review prompting. The
  headless regression covers recipe validation, prompt reuse, repeated idle
  transitions and duplicate suppression; private JIT validation is pending.
- Workgroup Clippings are shared in memory across the active group, support
  titled notes/findings, multi-select copy and send-to-main without Enter, and
  remove entries when a source becomes private or leaves the group. A saved
  Code Review option sends newly added review clippings once on local reviewer
  idle, guarded against private, read-only, ended and busy main sessions.
  Archived history and local command/API add/delete/archive are now implemented; SSH/tmux clipping delivery and auto-send remain open. The
  headless test covers shared visibility, clipboard copy, read-only refusal,
  auto-send and no-Enter behavior.
- Saved Workgroup toolbar composition now selects and orders the peer switcher,
  Git Navigator, Clippings, Review Prompt/model action and flexible spacer
  separately for the main session and each companion. Existing recipes retain
  defaults. The headless regression verifies ordered persistence, active-session
  lookup, duplicate-item rejection and a second explicit review request to
  the active Code Review peer; private JIT validation is pending. The
  provider usage gauge, toolbar-local idle toggles and per-item navigation
  shortcuts remain open.
- The per-session Git Navigator now refreshes local branch/status data, offers
  selectable local and remote-tracking comparison bases, and lists changed
  tracked and untracked files with previous/next navigation. Companion sessions
  can define a per-file command using shell-quoted `\(file)` and `\(gitBase)`
  placeholders; the exact command is shown before it is sent. Private, read-only,
  SSH and container sessions cannot run the command. The provider-specific AI
  Usage gauge, toolbar-local Auto-Review/Auto-Send controls, per-item navigation
  shortcuts, main-session file commands, SSH/container Git reads, system/settings review prompts,
  SSH/container idle detection for review and clipping delivery, tmux membership,
  and crash recovery remain open. `workflowfeatures` includes an
  asynchronous headless repository and command-preview test for the navigator.

### December 31 Variable Changed filters

- Added an explicit variable:name-regex;value:value-regex filter for variable-change events.
  The value regex is optional; matching actions receive {0} as the new value
  and {1} as the variable name, matching iTerm's event captures.
- Existing combined regular-expression filters remain compatible with saved
  recipes. Tests cover name and value matches, nonmatches, malformed patterns,
  and capture expansion. Private-runner validation remains pending; no local
  test or build was run.

### December 31 Native window attention output-watch action

- Added **Request window attention** for regex watches and supported session
  events. It calls the matching Qt Quick window's alert method indefinitely;
  the platform may flash or bounce its taskbar entry until the user activates
  that window, without kwiNG raising or focusing it.
- Validation rejects action parameters. Regression cases cover regex and bell
  event dispatch. Platform presentation still needs qualification on each
  supported desktop; no local test or build was run.

### December 31 Output-watch marks and stop scrolling

- Output-watch marks now anchor at the active terminal position. Added **Set named mark and stop scrolling**, which jumps the pane viewport to the new mark so subsequent output does not pull the view away.
- Added action validation and regression coverage for both mark actions, including stored names and live terminal anchors. Folding output between named marks remains open; no local test or build was run.

### December 31 Per-session input buffering

- Added **Buffer Input** actions to start or stop holding user-originated
  keyboard, IME, paste and application input per session. Stopping sends the
  exact bytes in order; a 64 KiB cap blocks excess input and marks the visible
  pane status, while private, read-only and session-end transitions discard
  held bytes.
- Added a per-pane badge, byte-count status with Send and Discard controls, and
  a **Buffer Typed Input** window action. Regression coverage exercises regex
  and event actions, exact send, overflow and cleanup. Private-runner validation
  remains pending; no local test or build was run.

### December 31 Quick Select batch and hint parity

- Extended the existing 64-target Quick Select batches with no-separator and
  automatic-by-target-type joining. Added **Use one target** with a one-based
  screen-order position, alongside the existing line-break, space, comma-space
  and JSON modes.
- Automatic joins words, URLs, IP addresses and hashes with spaces; it uses
  line breaks when paths, file-and-line references or custom matches appear.
  Copy remains bounded at 1 MiB; insertion remains bounded at 256 KiB and uses
  the normal paste review without Enter.
- Added an automatic/always/never trailing-space policy for copied and
  inserted results. Automatic appends a space only when multiple targets are
  selected, matching kitty's multi-select behavior.
- Added Appearance settings for a validated, unique 2–64 character visible
  ASCII hint alphabet. When more targets than alphabet characters are visible,
  labels use a fixed width so none is a prefix of another.
- Added headless regression coverage for join modes, screen-order indexing,
  trailing-space behavior, hint generation, alphabet validation and persistence.
  No local test or build was run; private JIT CI is queued.


### December 31 alternate-screen trigger control

- Added the iTerm2 **Enabled in interactive apps** profile behavior as a
  pane-local On/Off setting. When off, literal and regex output watches skip
  bytes while the terminal is in alternate-screen mode and clear partial match
  state at that boundary; normal-screen matching resumes after leaving it.
- Session-event watches keep running, so a Job Ended or other event rule can
  turn the setting back on. The output-watch editor names the setting and
  explains the event distinction. Regression coverage exercises disabling from
  a text watch, alternate-screen suppression, an event watch during that
  period, normal-screen recovery, and re-enabling output matching.
- Validation is queued for the private JIT workflow after commit; no local test
  or build was run.

### December 31 K01 repeated process open/close qualification

- The headless Linux Xvfb/software-rendering run completed **1,000** new-process
  open/close cycles against the application binary built from source
  `7c63c387` (SHA-256
  `d2ec090b90f9016e4ebae640a12fe2e227dcdd871b301b7bfd51e3b01a269880`). All
  **1,000/1,000** windows appeared and all app processes exited with status 0.
  Start-to-visible p50/p95 was **217.1/223.3 ms**, close-to-exit was
  **65.9/67.1 ms**, app RSS was **118.3/118.8 MiB**, and process-tree RSS was
  **125.3/125.6 MiB**. App file descriptors ranged from **24 to 28**; the
  sampled process tree consistently had two processes and no timerfd.
- The first and last 100 cycle medians differed by **+0.05%** for both app RSS
  and process-tree RSS. Each cycle starts a new process, so this checks launch,
  graceful window close and process cleanup rather than repeated in-process
  window churn. Software rendering does not expose GPU memory, and this single
  batch is not a paired K01 performance comparison. Records are retained in
  `/home/keith/.codex/task-scratch/kwing-k01-scale-20261230/k01-open-close-cycles-1000-main-e6a0d4a/`.
- The separate **24-hour** headless idle soak began at `2026-12-31T14:18:28Z`
  and remains in progress. K01 still requires its completed 24-hour result, a
  72-hour candidate soak, native GPU/compositor measurements, and the broader
  supported-hardware matrix.

### December 31 Persistent local shell command history

- Added a separate off-by-default Command Timeline setting that keeps up to
  200 captured shell command lines of at most 4 KiB each in local settings.
  Tracking and command-text capture remain independent explicit choices. Each
  command stores its local directory or remote OSC 7 file URL at the OSC 133
  command-output boundary, plus available SSH user/host context. History
  filters can scope by local directory, remote directory, SSH user, SSH host or
  user/host pair. Remote URLs stay inert; they are not treated as local paths.
- New completed command results are saved only when command-text capture is
  enabled. Private-pane results and results marked at a privilege boundary are
  excluded. Saved commands appear in the timeline after restart and can be
  copied or inserted as an unsubmitted draft; clearing or disabling persistence
  erases the saved list. Legacy string-only records migrate when next saved,
  and each new write reloads disk state so another settings instance's recent
  commands are retained.
- Added settings coverage for opt-in persistence, bounds, restoration,
  erase-on-disable, legacy migration and two settings writers, plus session
  coverage for command context and privilege-boundary exclusion. Parser
  regression coverage exercises two OSC 133 commands around an OSC 7 directory
  change in one stream and rejects a non-file directory URL. Private-runner
  validation remains pending; no local build or test was run.
- Nested SSH identity fidelity, automatic
  shell integration setup, cross-platform behavior and runtime qualification
  remain open parity work.


### December 31 Workgroup Clipping archives and automation

- Added archive-and-clear snapshots to the shared Clippings view. Back and
  Forward browse snapshots and return to the live list; archived entries are
  read-only but can still be copied or sent to main. Archives are limited to 20
  snapshots and 256 KiB of type/title/body text per active Workgroup, and exist
  only while the Workgroup remains active. Entering privacy purges entries from that source;
  making the main pane private clears the entire shared history.
- Added `kwing --add-workgroup-clipping` with a type, title and body,
  `--delete-workgroup-clipping` and
  `--archive-workgroup-clippings`. Calls default to the current pane's
  `KWI_SESSION_ID` or accept `--target`. The same typed session-scoped action is
  available as `Automation1.WorkgroupClippingAction` through D-Bus and the
  per-user native activation channel. Deletion applies to live clippings only.
- Added headless regression coverage for type/title/body retention, archive
  navigation, immutable history, copy from an archive, privacy cleanup, API
  capability discovery, CLI routing and native activation payload forwarding.
  Local builds and tests were not run; private JIT validation is pending for
  this revision.


### December 31 Workgroup toolbar automation controls

- Added ordered toolbar entries for Auto-Request Review on the main session and
  Auto-Send Clippings on its Code Review session. The controls are available
  only for an active Workgroup with exactly one Code Review companion and
  supported live sessions.
- Live changes update the saved recipe through its current content revision;
  a recipe edited elsewhere while the group is running cannot be overwritten by
  a stale toolbar toggle. The existing automatic review and clipping behavior
  now has live controls in both toolbars.
- Added regression coverage for toolbar composition, enabling and disabling
  each option, persisted recipe values, and stale-revision refusal. No local
  build or test was run; private JIT validation is pending.


### December 31 Workgroup Git Navigator shortcuts

- Added optional per-session shortcuts for Previous File, Next File and Refresh
  to the Git Navigator toolbar configuration. Chords must be valid single-stroke
  sequences with two or more modifiers and cannot collide with another shortcut
  in the same Workgroup recipe.
- The active session's shortcut opens the Git Navigator and applies the action
  to that exact session; Previous and Next wait for the first status snapshot if
  the dialog was closed. Existing peer shortcuts and other tabs retain their
  own routes.
- Added headless regression coverage for persistence, active routing, invalid
  assignments and Workgroup-local collision rejection. No local build or test
  was run; private JIT validation is pending.


### December 31 main-session Git file commands

- Added a saved main-session per-file command alongside existing companion
  commands. The command is offered only when that session's toolbar includes
  Git Navigator, and the selected file and Git base are shell-quoted into a
  visible preview before it is sent to the exact live session.
- Recipe validation rejects commands without a file placeholder and definitions
  that hide the Git Navigator. Removing the navigator in the editor clears the
  related command so the saved definition remains usable.
- Added headless regression coverage for persistence, preview, execution in the
  main session, unsafe file values, and commands without a visible navigator.
  No local build or test was run; private JIT validation is pending.


### December 31 Code Review system prompt file

- Added a local saved system-guidance file for Code Review commands, separate
  from the prompt entered for each review. Command templates can use
  `\(codeReviewSystemPromptFile)`; kwiNG shell-quotes the path in the preview
  and when it starts the companion.
- Writes are atomic and owner-only. The prompt is bounded to 16 KiB, and a
  command that requests the file path is refused if it cannot be prepared.
- The editor binds saves to its exact live target session and disables saving
  for private or stale sessions. SSH sessions cannot receive this local path.
- Added headless regression coverage for prompt persistence, file contents,
  bounds, target-session privacy, Workgroup preview expansion and shell quoting. Provider-specific Code Review
  settings formats for other providers and SSH prompt/settings-file delivery
  remain open. No local build or test was run; private JIT validation is pending.

### December 31 Code Review settings file and clipping permissions

- Added the shell-quoted `\(codeReviewSettingsFile)` placeholder. It resolves
  to an atomically written owner-only Claude Code settings JSON file with only
  review-session Workgroup clipping add/delete permission rules.
- Added dedicated `kwing --workgroup-review-add-clipping` and
  `kwing --workgroup-review-delete-clipping` commands. They use the caller's
  `KWI_SESSION_ID` and reject `--target`, so the generated allow rules cannot
  direct the review agent to another pane.
- The first saved system prompt now includes actionable review guidance and
  these session-bound clipping commands. Headless coverage checks JSON rules,
  shell quoting, preview expansion and rejection of cross-pane targets. No
  local build or test was run; private JIT validation is pending.


### December 31 Git branch clipboard action

- Added a Copy Branch control to the Git Navigator status row, matching iTerm2's
  documented branch-copy action while keeping it explicit and visible.
- Copy is restricted to a live, non-private local Workgroup session with the
  Git Navigator enabled, and the branch text is bounded before reaching the
  clipboard.
- Extended the headless Git Navigator regression to verify the copied branch.
  No local build or test was run; private JIT validation is pending.


### December 31 Workgroup exit scope and clipping archive persistence

- Added an output-watch action that exits a Workgroup only when the matching
  event came from its main session. Companion events leave the Workgroup open;
  the existing any-member exit action remains available.
- Workgroup clipping archives now persist in a separate owner-only local file,
  are bound to the saved recipe revision, and return after exiting and
  re-entering that Workgroup. The 20-snapshot and 256 KiB bounds remain in
  force. Private-source entries are removed from both live and archived state;
  removing a recipe removes its archive file.
- Added headless regression coverage for leader-only exit, archive persistence,
  recipe revision checks, owner-only file permissions and privacy cleanup. No
  local build or test was run; private JIT validation is pending.


### December 31 shared Sixel palette parity

- Shared `?1070` mode now keeps each Sixel image's register index and drawn
  pixel mask. Successful register changes recolor every retained shared image,
  including when a valid Sixel DCS only defines a color and draws no pixels.
- Private-register images remain independent. Retained metadata is bounded to
  64 MiB and tied to the native Kitty image generation, so replacement or
  eviction cannot apply an old Sixel palette to another image.
- Added headless coverage for shared recoloring across images, palette-only
  updates and private-palette isolation. No local build or test was run; private
  JIT validation is pending.


### December 31 DECSDM viewport clipping

- Fixed-screen Sixel placements now preserve the raster's natural cell scale
  and clip at the viewport edge. Oversized images no longer shrink to fit the
  screen, matching XTerm's documented DECSDM behavior while keeping the cursor
  unchanged.
- Added a headless regression for an oversized fixed-screen image and its
  unchanged cursor. No local build or test was run; private JIT validation is
  pending.

### January 1 DEC HLS palette quantization

- Sixel HLS colors now use the DEC hue wheel and XTerm's whole-percent
  intermediate rounding before conversion to 8-bit RGB. Direct floating HSL
  conversion could differ by one channel value for colors such as a 50%
  magenta-blue blend.
- Added a headless fixture for two fractional-channel hues and an achromatic
  midtone. No local build or test was run; private JIT validation is pending.

### December 31 foreground-job idle inhibition

- Added a searchable **Keep desktop awake while a job runs** per-pane setting. The session bus request uses the freedesktop ScreenSaver idle-inhibit interface only while the pane reports busy foreground work; it is released on job end, setting-off, privacy and session end.
- Added a fake D-Bus service regression for idle gating, acquisition, job-end and explicit-off/private cleanup. The request is asynchronous and desktops without the service leave the override inactive. Local builds and tests were not run; private JIT validation is required.

### December 31 foreground-job idle inhibition and terminal input permissions

- Added a pane-local **Keep desktop awake while a job runs** setting. It asks
  the freedesktop ScreenSaver service for idle inhibition only while that pane
  has a busy foreground job, and releases the request on completion, Off,
  private mode or session end. The dialog reports whether a request is active.
- Added per-pane **Allow applications to bracket paste** permission. Approved
  clipboard pastes follow the terminal mode by default; Off suppresses the
  bracketing bytes while preserving sanitization and other paste gates.
- Added per-pane **Allow alternate mouse scrolling** permission. The pane
  follows the application-requested mode by default; Off suppresses alternate-
  screen wheel-to-arrow conversion while preserving other wheel/mouse policy.
- Added per-pane **Allow applications to set the pane title** permission. Off
  suppresses incoming terminal title messages; On accepts subsequent messages.
  Manual kwiNG title overrides remain independent.
- Added per-pane **Allow application mouse reporting** permission. App-requested
  mouse modes remain the default; Off suppresses mouse event delivery while
  leaving keyboard and wheel policy independent.
- Added separate per-pane mouse-wheel reporting. Off routes wheel gestures
  through the existing local scroll and alternate-scroll behavior without
  disabling click or drag reporting.
- Added alternate-screen-only mouse reporting as another per-pane option. It
  limits click, drag and wheel reports to an active alternate-screen app.
- Split mouse click/drag reporting from wheel reporting so each checkbox can
  control its own app input stream without changing the other.
- Added service lifecycle coverage, including cookie zero, acquisition and
  release, and encoder/session-mode coverage for the paste setting. Local tests
  and builds were not run; validation belongs on the private JIT runner.


### December 31 Quick Select uppercase hints

- Added WezTerm-style full uppercase hint acceptance: it selects and copies the
  matching visible target, then requests insertion through kwiNG's normal paste
  policy. A read-only pane still receives the copy but no input request.
- Exact configured hint labels remain copy-only, and partial or mixed-case
  filters cannot trigger insertion. Regression coverage checks full one- and
  multi-character labels, digit-bearing labels, partial input, and case
  collisions. No local test or build was run; private JIT validation remains
  pending.


### December 31 Quick Select terminal hyperlinks

- Added visible OSC 8 links as Quick Select candidates, using the displayed
  label for selection and carrying the validated OSC 8 destination through to
  the existing explicit **Open Link** action.
- Terminal-provided links take priority over overlapping custom regex matches;
  selecting still checks the current frame revision. Added a headless test for
  a labeled hyperlink and its destination. No local test or build was run;
  private JIT validation remains blocked before job creation.


### December 31 Quick Select numbers

- Added standalone signed integer, decimal and exponent-form numeric targets.
  Automatic batch joining groups number targets with spaces.
- Headless coverage keeps IP addresses and hex hashes intact instead of
  splitting them into numbers. No local test or build was run; private JIT
  validation remains blocked before job creation.


### December 31 Quick Select target-type filters

- Added an accessible candidate-type picker for URLs and terminal hyperlinks,
  paths, file-and-line targets, IP addresses, numbers, hashes, words and custom
  patterns. Text filtering and hint matching apply within the selected type.
- Acceptance resolves only visible candidates in that type, including the
  uppercase copy-and-insert path. Added headless checks for available kinds and
  matching. No local test or build was run; private JIT validation remains
  blocked before job creation.


### January 1 Quick Select clipboard destinations

- Added reviewed Quick Select actions for the standard clipboard, the primary
  selection where the platform supports it, and bounded in-memory named buffers.
  Named buffers can be searched and pasted through the normal paste review;
  saving over an existing name is called out in the action review. Entering a
  private or privileged pane blocks named-buffer actions, and private-pane
  entry clears the buffers and closes related dialogs.
- Added system and primary selection destinations for Quick Select batches, plus
  coverage for platform primary-selection support, buffer name/count/size
  limits, aggregate UTF-8 capacity, overwrite, and privacy clearing. Validation
  is blocked by private runner startup/capacity; no local build or test was run.


### January 1 Quick Select multi-action review

- Added a multi-action chooser for one visible target. It lists the resolved URL,
  direct argument vector or clipboard destination for every configured action,
  then runs checked actions in settings order after rechecking the frame and
  action definitions. Named-buffer actions are unavailable in private or
  privileged panes; if a later action fails, the UI reports the count of prior
  effects that remain.
- Added headless coverage for the command-vector and named-buffer summaries.
  Private JIT validation remains blocked by runner startup/capacity; no local
  build or test was run.


### January 1 Quick Select batch named buffers

- Added a named-buffer save action to the multi-target menu. It rechecks every
  visible target, uses the selected joiner and index, previews the joined text,
  accepts a new or existing bounded ASCII buffer name, and reports capacity or
  privacy failures without saving a partial value.
- Private JIT validation remains blocked by runner startup/capacity; no local
  build or test was run.

### January 1 direct main integration and Slint local qualification

- Slint client work was integrated directly into `main` at `b671c500`, which
  closed PR #9. The final merged head passed the release library suite
  **183/183**, gateway tests **12/12** with `--locked`, desktop and TV bundle
  tests **10/10** and **6/6**, release and Wasm builds, and `wasm-pack test
  --node` **4/4**.
- Headless native X11, Openbox and Weston smoke checks passed. Chromium,
  Firefox and WebKit passed both the transfer-queue IndexedDB test and browser
  smoke. The additional Node interaction and browser preference tests passed.
  WebKit uses a disposable persistent profile for Blob-backed IndexedDB data.
- Private JIT Actions for `b671c500` are still queued: Linux run
  `53101428043`, Slint clients `53101428110`, Slint BSD `53101427992`, Fedora
  RPM `53101428066`, and Flatpak `53101428064`. The Linux and QML jobs were
  promoted in the private broker. Three superseded queued PR runs at the old
  `cd9ef5a` head were cancelled after capturing their statuses.
- The separate baseline 24-hour headless idle soak is still active against
  `18e7c71` in `kwing-k01-soak-bc894ed8-attempt1.service`; it started at
  `2027-01-01T05:04:20Z`. The candidate 72-hour soak is also active against
  `4464514b` in `kwing-k01-soak-72h-candidate-4464514b-attempt1.service`,
  started at `2027-01-01T10:29:00Z`. The controlled first-prompt and input
  response probe is now recorded below. K01 still needs both completed soaks,
  a paired performance improvement meeting the 10% bar, native
  compositor/hardware measurements and the supported-platform matrix. Human
  screen-reader and real IME qualification remain outstanding.

### January 1 Quick Select named capture actions

- Custom regex hints now preserve named capture groups in a bounded capture map.
  Reviewed HTTP(S) URL and direct-argv action templates can use
  `{{group:name}}`; URL values are percent-encoded and missing or oversized
  values are rejected before a side effect.
- Updated capture-bearing action previews and revalidation paths, with regression
  coverage for regex capture extraction, URL encoding, literal argv values,
  missing names and size limits. Private JIT validation remains blocked before
  job creation; no local build or test was run. Arbitrary user-defined Python matcher callbacks remain open; structured executable
  action handlers are covered in the January 1 section below.


### January 1 Quick Select actions for selected batches

- Added **Run Actions on Selected…** for a reviewed batch of visible targets.
  The preview shows the exact selected joiner, trailing-space policy and any
  named capture values shared by every target; each compatible action runs once
  in settings order with the joined target and capture values.
- The review revalidates every selected hint and capture map, the complete saved
  action definition set and the exact joined text before running. Delayed
  reviews reacquire current hint revisions by matching target coordinates, text,
  kind, destination and custom captures, so an intervening frame refresh does
  not make valid targets fail or weaken stale-target rejection. Batch copy,
  insert and named-buffer confirmation use the same revalidation path. Per-action
  capture fields that are missing from any selected target are omitted from the
  review. Headless coverage verifies ordered target and capture joining plus
  revision-independent hint identity. Private
  runner validation is still blocked before job creation; no local test or build
  was run.


### January 1 Structured Quick Select handlers

- Added `handler:PROGRAM [ARGUMENT…]` as a reviewed action. After review, kwiNG
  launches the executable directly and sends one compact JSON document on stdin
  with a version and screen-ordered matches, each including text, kind, cell
  coordinates, optional URL and regex-pattern metadata, and named captures. Single-target and selected-batch runs use the
  same schema; the exact JSON appears in review, and no shell or process-argument
  interpolation carries the match data.
- Payload generation rejects malformed entries, NULs, invalid capture maps and
  documents over 512 KiB; bidi controls are represented with JSON escapes. Handlers
  are unavailable in private or privileged panes. Headless regression cases cover
  parsing, argument preservation, schema, target ordering, capture values and the
  batch limit. Arbitrary Python match
  callbacks, output/status capture and broader platform qualification remain open.
  Private PR run `53103695038` ended before creating jobs; no local build or test
  was run.


### January 1 Quick Select custom matcher scripts

- Added a configurable direct executable matcher. Quick Select sends the visible
  screen text asynchronously as versioned JSON; the matcher returns up to 64
  end-exclusive Unicode-scalar ranges with named string captures and bounded
  JSON metadata. Results map back to terminal cells and are accepted only while
  the originating frame remains current. The matcher is excluded from private
  and privileged panes and times out after two seconds.
- Captures and metadata can flow to existing reviewed URL, command and handler
  actions. Added settings validation, persistence/reset coverage, Unicode range
  mapping and stale-revision regression coverage, plus the public protocol and
  Python example in `docs/quick-select-custom-matchers.md`. No local build or
  tests were run; private-runner validation is pending. kitty-specific
  in-process objects remain a documented difference.

### January 1 Per-preset cursor appearance

- Launch presets now store cursor shape and a tri-state cursor blinking policy
  that can follow the application, force blinking on, or force it off. The
  preset editor, live pane, KPart properties, reviewed portable JSON import and
  export, and encrypted profile sync carry the values. Old preset documents
  inherit the application defaults; sync merges shape and blinking separately.
- Added headless regression coverage for preset persistence, shape/blink
  validation, portable v5 round trips and v4 inheritance, profile-sync merging,
  and using an explicit preset on a new split. Validation will run through the
  private JIT runner; no local build or test was run.

### January 1 Per-preset scrollback retention

- Added follow-application, disabled, unlimited and capped line-count policies to
  launch presets. The effective limit updates live when a preset changes, and
  only inheriting panes follow later application-level limit changes. KPart
  history properties now report the session's effective policy.
- Local KConfig and portable preset formats are version 6 and preserve earlier
  versions with application-default inheritance. Reviewed transfer and
  encrypted profile sync carry the policy; sync merges it independently.
  Regression coverage checks validation, persistence, portable v5 inheritance,
  independent sync merge and split-pane inheritance/override behavior. No local
  build or tests were run; private JIT validation is pending.

### January 1 Per-preset application-title policy

- Launch presets now inherit, allow, or ignore application title changes.
  The policy applies to live panes, and the output-watch per-session permission
  takes precedence. Blocking title updates clears the current application title
  so the regular kwiNG title formatter takes over. Presets also control title
  query replies separately: CSI 21 t requests receive a sanitized OSC l title
  response only when enabled, and private panes do not answer. The parser keeps
  state across PTY chunks and ignores requests inside OSC and control strings.
- Preset editing, local KConfig and portable JSON version 8, reviewed transfer,
  and encrypted profile sync carry both policies; old versions inherit title
  change behavior and keep title reporting disabled. Sync merges each policy
  independently. Headless regression coverage checks invalid modes, persistence,
  v6/v7 inheritance, reviewed import, sync merges, live preset edits,
  output-watch precedence, split query sequences, sanitization, embedded-query
  rejection and private-pane suppression. No local build or tests were run;
  private JIT validation is pending.

### January 1 Per-preset mouse reporting policy

- Launch presets now independently inherit, allow or suppress application mouse
  tracking, wheel reports and click/drag reports, and can limit reports to the
  alternate screen. Existing Output Watch per-pane overrides remain the live
  higher-priority control.
- Local preset storage and portable JSON use version 9. Reviewed preset transfer
  and encrypted profile sync carry each value, old documents inherit current
  application behavior, and sync merges each mouse policy independently. The
  Presets editor exposes all four controls and transfer reviews state their
  effective choices.
- Added headless regression coverage for persistence, portable round trips,
  legacy v8 inheritance, invalid values, independent sync merging, live preset
  changes and Output Watch precedence. No local build or test was run; private
  runner validation is pending.

### January 1 Per-preset alternate-screen scrolling

- Presets now gate application-requested alternate scrolling, optionally turn
  it on automatically inside alternate-screen apps, choose vertical-only or
  horizontal and vertical wheel-to-arrow conversion, and disable drag-selection
  edge autoscroll in alternate-screen apps. Output Watch alternate-scroll
  overrides remain above preset policy, and live preset edits apply to existing
  panes.
- KConfig and portable preset JSON version 10 carry the four policies; reviewed
  transfer and encrypted profile sync preserve them and merge each one
  independently. Older presets inherit current behavior. Headless regression
  coverage was added for persistence, invalid settings, old-document migration,
  independent sync merges, automatic mode, Output Watch precedence, and
  alternate-screen selection behavior. No local build or tests were run; the
  private runner validation is pending.

### January 1 Per-preset terminal interaction controls

- Presets now carry scrollbar visibility and auto-hide, visual bell, bold font,
  bright colors for bold text, Sixel rightward cursor advance, multiline paste
  confirmation, copy-on-select and Ctrl-required link activation. Application
  defaults remain inheritable. Output Watch settings win where they expose the
  same control, and privilege-boundary panes always require paste confirmation.
- Local KConfig and portable JSON version 11 carry all nine policies through
  reviewed transfer and independent encrypted profile-sync merges. Changes
  update live panes. Headless regressions cover persistence, validation,
  v10 migration, transfer, independent sync merges and live updates. Validation
  is pending on the private JIT runner; no local build or tests were run.

### January 1 K01 first usable prompt and input response

- Extended the prompt qualification harness to wait for the shell prompt, send
  a safe controlled command, and measure its unique response. The app trace
  records process-to-response and prompt-to-response intervals; the worker
  separately records its own prompt-observation-to-input-dispatch interval.
  Input is sent immediately by default. `--input-dwell-ms` is an explicit
  option for compositor callback probes that need to leave time for a frame.
  Nested headless PTY tests cover immediate input and configured dwell.
- The first 30-trial Weston run used a fixed 250 ms worker dwell, so its
  prompt-to-response result mostly measured harness delay. Those figures are
  superseded by the corrected 30-trial no-dwell probe on the same
  `4464514b` application: all **30/30** controlled inputs completed. First
  prompt was **191.23/209.56 ms p50/p95**; prompt-to-input response was
  **0.098/0.150 ms**; worker prompt-to-dispatch was **0.00030/0.00060 ms**;
  process-to-input response was **191.35/209.65 ms**; and command round-trip
  was **0.103/0.143 ms**. The no-dwell run did not request a Wayland frame
  callback because the input response can precede the compositor callback.
  A separate five-trial headless Weston probe with a configured 250 ms dwell
  completed **5/5** callback checks and measured **31.47/31.89 ms p50/p95**.
  Both probes use software rendering and controlled shell input; they do not
  establish physical glyph presentation, keyboard latency or scanout. No
  comparative win is claimed. Corrected records are at
  `/home/keith/.codex/task-scratch/kwing-k01-scale-20261230/first-usable-prompt-wayland-20270101-attempt6/evidence.json` and
  `/home/keith/.codex/task-scratch/kwing-k01-scale-20261230/first-usable-prompt-wayland-20270101-attempt7/evidence.json`.
- A 30-pair randomized headless Weston comparison of baseline `18e7c71` and
  the `a58aa2a6` application source completed all pairs, with first-run order
  balanced 15/15. Paired response timings use the worker's marker observation
  on both builds; the older baseline does not have the app's input-response
  trace. First-prompt p50 changed **+2.26%** (95% bootstrap interval
  **[+0.12%, +3.64%]**), prompt-to-app-frame changed **+0.39%**
  (**[-3.33%, +1.52%]**), process-to-worker-response changed **+1.97%**
  (**[+0.26%, +3.50%]**), worker prompt-to-response changed **+4.14%**
  (**[-1.47%, +10.81%]**), and the Wayland frame callback changed **-0.15%**
  (**[-1.28%, +1.26%]**). None establishes a 10% improvement. The worker
  response measures controlled shell output, and the compositor callback is
  pacing acknowledgment; neither establishes physical key-to-presentation
  latency or scanout. Full pairs are at
  `/home/keith/.codex/task-scratch/kwing-k01-scale-20261230/first-usable-prompt-paired-wayland-20270101-attempt7/paired-startup.json`.
- The Release build, benchmark tests (**74/74**) and full headless CTest suite
  (**69/69**) passed. The baseline 24-hour soak against `18e7c71` and candidate
  72-hour soak against `4464514b` are both active. K01 remains open for soak
  completion, a paired 10% improvement, native compositor and hardware
  evidence, platform coverage, screen-reader runs and real IME qualification.

### January 1 headless Orca and tab-rail accessibility qualification

- The Release build ran under Xvfb with Openbox, software rendering and an
  isolated D-Bus session. Orca **51.2** enabled accessibility and selected
  kwiNG's application script. AT-SPI exposed the `kwiNG : sh` window, terminal,
  application-menu button, tab controls and a tab-rail resize handle named
  **Tab sidebar width** with keyboard instructions. The icon-only New Tab
  button is also named **New Tab** in the accessibility tree.
- Orca initially saw the tab-rail handle as an unknown role because QML marked
  it `Accessible.Grip`. The handle now uses `Accessible.Splitter`, matching
  pane dividers; AT-SPI reports it as `split pane`. The regression check
  verifies the splitter and New Tab roles and names, plus the resize
  description. The full headless Release CTest suite passed **69/69** and
  benchmark tests passed **74/74**.
- Audio was routed to a null device. This verifies Orca registration and the
  exported accessibility tree, not audible speech behavior, Braille hardware,
  physical display interaction or real IME behavior. K01 remains open for the
  active 24-hour and 72-hour soaks, a paired 10% performance improvement,
  native compositor/hardware evidence and the supported-platform matrix.
  Evidence is retained under
  `/home/keith/.codex/task-scratch/kwing-k01-scale-20261230/build-main-a11y-61938482/`
  and
  `/home/keith/.codex/task-scratch/kwing-k01-scale-20261230/orca-screen-reader-role-61938482/`.

### January 1 reviewed paste safety parity

- kitty's current `paste_actions` reference confirms terminal-control-code
  review and a separate `confirm-if-large` threshold above 16 KiB. iTerm2 also
  documents multiline confirmation, shell-prompt-specific confirmation, and an
  Advanced Paste editor. These give kwiNG's paste warnings separate, explicit
  reasons instead of treating every review as a multiline case.
- The terminal now detects unsafe C0/C1 control characters and UTF-8 payloads
  larger than 16 KiB. Control-code confirmation defaults on; large-paste
  confirmation defaults off. Both can inherit or be set per launch preset and
  can be overridden temporarily by Output Watch. Privilege-boundary panes
  require all three review classes.
- QML and the native KPart carry the same reason flags into review. The preview
  is built from the terminal's own paste sanitizer, so removed control bytes
  are not shown as if they will be sent. The reviewed target, terminal context
  revision, read-only check, bracketed framing policy and existing multiline
  preference remain in force. Portable preset schema and profile sync advanced
  to version 13 with independent merge keys and inherited defaults for older
  documents.
- Regression coverage now includes control-code and >16 KiB decisions,
  sanitizer output, compatibility forwarding, preset migration/import/export,
  independent sync merges, live preset settings and Output Watch setting
  acceptance. Validation is queued on the private Linux runner; no local build
  or test was run.


### January 1 saved recording annotations

- Added primary-source leads for Termius, MobaXterm, Tabby, Warp, and SecureCRT to the competitor register. Their remote-protocol, vault, session-log, workflow, block, and automation behaviors are comparison scope; the new leads do not claim parity or close their mapped areas.
- Corrected the iTerm2 clipboard comparison: kwiNG already has distinct Ask/Allow/Deny OSC 52 and Kitty clipboard/primary-selection read policies with temporary pane overrides. This slice did not count those existing policies as new work.
- Saved local recordings now accept a user-authored note capped at 1,024 characters and a bookmark. Bookmarked recordings sort first in the playback picker, and the short note appears in the list for quick recognition. When SSH process metadata is available at capture start, the resolved host name is stored; the SSH user name is not.
- Metadata lives in the owner-only recording file header, is atomically replaced under a per-recording lock, and is guarded by the header revision shown to the editor. Stale edits fail instead of replacing newer notes. Existing version-1 recordings load with empty metadata; portable asciicast exports omit local notes and bookmarks.
- The catalog now searches case-folded Unicode text across host, date, note, capture segment and recording type. Every whitespace-separated term must match, including across different fields; input is capped at 256 characters.
- Headless recording coverage checks resolved host metadata across rotated segments, preservation through note/bookmark edits, omission from portable exports, multi-field all-terms search and empty results, alongside persistence, note bounds, bookmarks and stale-revision rejection. Full validation is queued on the private JIT runner.

### January 1 inherited SSH proxy profiles

- Termius documents per-group HTTP and SOCKS5 routes for SSH and SFTP, alongside inherited credentials, ports and jump hosts ([Termius SSH features](https://termius.com/free-ssh-client-for-windows)). kwiNG now stores HTTP CONNECT and SOCKS5 endpoints as inherited host-group metadata, with per-host overrides and explicit direct-route resets. Reviewed portable host transfers include these non-secret endpoint settings and show their effective source.
- OpenSSH-backed SSH, SFTP console, Mosh bootstrap, one-off and managed forwarding, and remote system snapshots consume the resolved route. Jump chains are composed as nested OpenSSH `-W` ProxyCommands through kwiNG's internal network helper, so the proxy is used before the first jump and each jump remains an SSH hop. The helper speaks HTTP CONNECT and unauthenticated SOCKS5 and relays bytes through stdin/stdout; host-key verification remains owned by OpenSSH. The separate KDE SFTP browser uses libssh and warns that it cannot apply the selected OpenSSH proxy.
- Regression coverage now exercises group inheritance, host override/reset, portable review, generated SSH/SFTP/Mosh/forward/reconnect route arguments, and loopback HTTP CONNECT and SOCKS5 handshakes. No local build or test was run. Private JIT validation is queued for the pushed head.
- Proxy authentication and Windows helper transport remain open. Termius's current page does not specify proxy-auth behavior, so that comparison still needs a targeted edition-level check before marking authentication parity.
