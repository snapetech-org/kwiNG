<!-- SPDX-FileCopyrightText: 2026 SnapeTech contributors
     SPDX-License-Identifier: CC0-1.0 -->

# Competitor parity implementation progress

This tracker corresponds to the 49 implementation areas in the terminal competitor audit (141 competitor profiles). It distinguishes working code paths from full parity. Existing upstream features are not newly implemented features, and an optional-provider launch is not an integrated replacement for the provider. Linux remains the supported platform; native macOS and Windows ports need independent backends and verification.

## Implemented in this series

- **Find an action:** Ctrl+Shift+P searches the actual configurable actions, including their contextual availability, current toggle state, shortcut and preset actions. Dispatch reuses the existing action and confirmation paths.
- **Find a pane:** search individual panes by title, host and directory; select with a stable session UUID rather than a tab number. Session Details exposes local process and SSH-client metadata without claiming verified remote identity.
- **Draft Command:** editable 16 KiB local draft; explicit Copy Only or Paste Reviewed Text, no implicit Enter; stable destination UUID, read-only and full-screen guards; hidden control-character rejection; local named snippets with explicit replacement/removal and no implicit capture.
- **Workspaces:** named layout trees preserve profile IDs, tabs, pane ratios and pane titles; preview fresh local shell launches and explicitly accept missing-path/profile or former remote/container substitutions. The document revision is checked before reopening. Old single-layout files remain readable. Private panes block layout saves.
- **Find Across Panes:** explicit bounded recent snapshots, literal case and whole-word filters, preview grouped per pane, return to its regular Find bar. Screens in alternate mode and private panes are excluded. Up to 16 panes, 256 rows and 128 KiB per pane, with a time budget.
- **Watches:** existing continuous activity and silence monitoring plus one-shot variants which disarm after their first event.
- **Private workspace panes:** exclude from workspace output search, group input and layout saves. The independently added desktop automation interface also excludes private panes. This does not change shell history, the clipboard, program output, system logs or the visibility of the current terminal screen.
- **Selected pane input:** explicit one-time, single-line paste to at most 16 known local idle shells, no automatic recipients, no Enter or continuous keyboard mirroring. Reject stale context, unknown foreground process, remote/container, private, read-only or full-screen targets. PTY writes are not transactional; report accept/reject counts.
- **Connections:** local named SSH destinations and literal top-level Host names from the user's OpenSSH config. SSH, SFTP console, Mosh, loopback-only local SSH tunnels and SOCKS proxies delegate authentication and routing to installed programs. No passwords, key material or remote commands are stored in these bookmarks.
- **Console tools:** exact-name tmux attach / explicit create-if-missing; Linux serial-device listing and picocom launch with a recognized character device and current permissions. Missing client programs are surfaced rather than installed automatically.

- **Record and replay:** consent-based incoming-output capture with pane recording/paused cues, 8 MiB per recording, 128 MiB aggregate reservations, bounded events/duration and owner-only atomic local files. Pause skips output and starts a fresh replay screen on resume. Seek and play in a standalone emulator with no PTY or clipboard-write handler. Playback is currently a text view, not a full graphical or colored reproduction.
- **Pane bookmarks and process-exit watch:** named retained-grid positions with optional in-memory notes, jump/edit/remove, expiry on history clear/reset/reflow, and removal when private mode is enabled. One-shot any/success/failure process-exit watches keep a matching exited pane open for review. These are terminal-process exit statuses, not status for every interactive shell command.
- **Typed command templates:** prompt once per unique parameter, POSIX argument quoting in an unquoted argument position, integer validation, masked ephemeral secret values and explicit raw-text acknowledgement. Separate template and exact expanded-text review; no automatic Enter or persistence of entered values.
- **Local files:** bounded directory browsing and filtering, local/remote context cues, hidden entries, path copy and fresh local shells. Preview regular UTF-8 files up to 128 KiB; explicit edit/replace with byte-revision checks, atomic save and preservation of BOM and uniform CRLF. Symlink files, special files, binary files and unsupported encodings are not previewed/edited.
- **Output watches:** up to eight in-memory literal stream rules per pane, sample dry run, one-shot or five-second repeating alerts, bounded cross-chunk overlap and counts/last match. Rules only request attention; no arbitrary command execution or transcript export. Private mode removes them.
- **Workflow transfer:** versioned portable snippet and SSH destination documents, explicit destination, reviewed incoming/existing values, no default selections, conflict consent and source/destination revision checking. No automatic launch or cloud sync. Portable named layouts are also importable/exportable with a review and explicit replacement, with unknown fields omitted from the imported layout.
- **Workspace customization:** choose a different existing directory or preset, or skip individual panes. Empty split branches collapse; the planned layout and current substitutions are previewed and revision-checked before any fresh shell is launched.
- **Local system overview:** explicit local memory, volume, load and architecture snapshot, bounded current-user Linux process list with parent PID, memory and pane relevance, and copyable summary omitting host name, paths, process names, command lines and environment. This is not a remote dashboard or live sampling.
- **Console refinements:** tmux discovery via an asynchronous, bounded local client query; serial device refresh with baud/data bits/stop bits/parity/flow selection; opt-in unencrypted Telnet client. Static literal SSH Include files are indexed with depth, file, byte, glob and cycle limits; dynamic tokens and Match execution are not evaluated.
- **Discovery and help:** action search ranking, transient palette recency, search synonyms, specific context-disabled reasons, searchable tool usage and consent notes, and direct links to the same real actions. The file browser, portable workflow review and help adapt their layouts for narrower windows.

See [Workspace tools](workspace-tools.md) for usage. The separate [desktop automation guide](automation.md) documents local discovery, focus and CLI launching.

## 49-area checklist

| ID | Area | Status in this series | Outstanding work |
|---|---|---|---|
| K01 | Rendering and process cost | Existing renderer | Reproducible cold-start, idle and throughput benchmarks; profiling and budgets; hardware matrix. |
| K02 | Text, fonts and input methods | Existing font controls | IME, grapheme, ligature, bidi, font fallback and keyboard-layout qualification. |
| K03 | Terminal compatibility and recovery | Existing libghostty-vt | Protocol fixtures, DECRQSS/OSC compatibility, malformed/large stream recovery and long-running PTY tests. |
| K04 | Accessibility | Accessible labels and standard controls in new dialogs | Full keyboard navigation and screen reader/AT-SPI qualification, contrast and focus audits. |
| K05 | Input, clipboard and privacy | Reviewed paste, private panes, explicit recording consent, ephemeral template values | Secret detection/redaction, clipboard policies, remote consent and platform qualification. |
| K06 | Session diagnostics | Session Details, local resource/process snapshot, redacted summary | Live subscriptions, deeper process tree, remote diagnostics and provider verification. |
| K07 | Embedding/KPart | Existing project architecture | Embedded workflow tool APIs, host integration and KPart tests, no forced desktop UI. |
| K08 | Action discovery | Real action palette, ranking, transient recency, synonyms, contextual disabled reasons | Persistent pins, richer shortcut conflict feedback, complete keyboard/AT qualification. |
| K09 | Keys | Existing configurable key routing | Conflict reports across layers, key chord editor, terminal/application routing help. |
| K10 | Help | Searchable in-app workflow topics with direct tool actions; workspace guide | Onboarding, expanded terminal/key/protocol tutorials and translation QA. |
| K11 | Tabs | Existing tab rail; exact-pane chooser | Tab grouping, pinning, close/reopen history, rich sorting. |
| K12 | Panes | Existing split/move/resize; exact-pane chooser | Template layouts, spatial hints, richer drag/drop affordances, multi-window search. |
| K13 | Appearance | Existing palettes and settings | Per-profile overrides, focus distinction and preview/export coherence. |
| K14 | Profiles | Existing presets; stable ID-based workspace restore | Profile sharing, preflight/editor UX, per-profile keyboard and transport options. |
| K15 | Context | SSH/client and local process metadata | Container and privilege provenance, verified remote identity and context changes. |
| K16 | Touch/compact | Existing touch toolbar, adaptive file/transfer/help layouts | Full compact dialog sweep, swipe/gesture and mobile keyboard qualification. |
| K17 | Attention | One-shot activity/silence, terminal-process exit/success/failure and output phrase watches | Per-command run IDs, semantic status correlation and actual notification delivery across platforms. |
| K18 | Quick terminal | Open | Compositor-supported dropdown/quick summon and fallback behavior. |
| K19 | Commands/results | Existing semantic prompt jump and output copy | Command cards, status/runtime/output ranges, shell integration, failure filters. |
| K20 | History/record/replay | Bounded recent extraction, consented local recording, quotas, pause/seek/play on isolated renderer | Full visual replay (colors/images), redaction, optional rotation policies, portable recordings and long-run tests. |
| K21 | Marks/notes/highlights | Named tracked retained-grid bookmarks, in-memory notes, expiry and jump | Persistent logical-line marks across reflow, bounded pattern highlighting and renderer stress tests. |
| K22 | Find | Literal recent cross-pane search | Full cancellable history search, regex budget, exact hit anchors, all windows and command filters. |
| K23 | Selection/copy | Existing keyboard and mouse selection | More copy formats, column selection fidelity and accessible selection QA. |
| K24 | Links | Existing link chooser and URL actions | Rich detected file/path links, remote/local previews and trust cues. |
| K25 | Output export | Existing save output | Structured/selection export, timestamped logs, print and format options. |
| K26 | Media | Existing Kitty graphics handling | Sixel/iTerm protocol audit, resource bounds, image error UI, accessibility. |
| K27 | Compose | Reviewed typed template parameters, POSIX argument quoting, secret/raw controls, exact preview | Shell-specific parsing/transformations, richer syntax assistance and command-specific preflight. |
| K28 | Snippets/bookmarks | Named snippets and hosts, typed prompts, ephemeral secret values, reviewed portable import/export | Tags, groups, richer template types, searching and credential-store integration. |
| K29 | Workspaces | Named trees, portable reviewed import/export, per-pane directory/preset/skip and plan review | Optional remote reattach, versioned last-good recovery, cross-window templates and stress tests. |
| K30 | SSH hosts | Destination bookmarks, bounded static Include alias index, portable review | Groups, explicit effective-route inspection, advanced host-profile editor, system/dynamic config coverage. |
| K31 | Vault/locks | Open | Native keychain providers, SSH agents, authenticated unlock, no secret sync by default. |
| K32 | Tunnels | Local loopback SSH and SOCKS provider launches | Managed tunnel registry, live status, remote/reverse forwarding, lifecycle controls. |
| K33 | Multiplexers | tmux attach/create and bounded asynchronous session discovery via installed client | Integrated control-mode panes, lifecycle reconciliation, screen/zellij providers and native transport tests. |
| K34 | Roaming | Mosh via installed client | Reconnect lifecycle and status; transport-independent resumable sessions. |
| K35 | Files | Integrated local folder navigation and interactive SFTP console | Graphical remote provider, upload/download queue, progress and conflict review. |
| K36 | Preview/edit | Bounded local UTF-8 preview/edit with conflict review, atomic replacement | Remote transfer-to-edit, encoding/binary formats, external-editor handoff and race/sandbox qualification. |
| K37 | Serial | Linux picocom console, explicit baud/data/stop/parity/flow and visible device refresh | Saved framing profiles, actual hardware qualification and Windows/macOS adapter implementations. |
| K38 | Legacy consoles | Explicitly confirmed unencrypted Telnet via installed client | Legacy character encodings, other protocols and client interoperability tests. |
| K39 | Group input | Reviewed one-shot local idle-shell text only | Explicit remote allowlist, generation-fresh transport checks and carefully isolated live broadcast. |
| K40 | Automation/API | Separate desktop D-Bus list/focus and CLI launch | Versioned capability registry, authorized operations, automation privacy and integration fixtures. |
| K41 | Rules/macros | Bounded literal output rules, dry run, repeat cooldown, attention-only actions and in-memory alert counts | Composable conditions, persistent reviewed rule sets, richer audited actions and explicit macro consent. |
| K42 | Server tools | Local read-only resource/process dashboard and file preview | Authenticated remote metrics, process/log/container provider views, audited handoffs and actions. |
| K43 | Dev/project tools | Existing CLI and presets | IDE/editor/project/worktree integration and environment/context adapters. |
| K44 | Extensions | Open | Permission-scoped extension manifest, lifecycle, trust review and safe API. |
| K45 | Sync/teams | Portable snippets, SSH hosts and workspace layouts with explicit conflict review | Full portable settings/profile set, encrypted opt-in team/host synchronization and key management. |
| K46 | Sharing | Open | Expiring view-only and write-capable session grants, revoke/control, audit, privacy gates. |
| K47 | Browser/cloud consoles | Open | Provider-specific authentication, secure handoff and browser/cloud terminal UX. |
| K48 | Assistance | Open | Optional local-first assistance, reviewed drafts, explicit per-provider consent and privacy. |
| K49 | Deploy/platforms | Existing Linux DEB/RPM/Flatpak/AppImage work | Windows ConPTY, macOS PTY and native integration, signing/installers and platform qualification. |

A status is complete only after the feature's native workflow tests, failure handling, accessibility checks and applicable platform/provider verification pass. A successful build alone is not feature qualification.

## Qualification boundaries

The Linux build gate exercises the focused `workflowfeatures` integration suite, including the recording/privacy/replay, marks/exit, template, local-file conflict, rules, portable workflow, local system, provider argument/alias and workspace review cases. The dialog smoke test opens the new QML surfaces through their real actions without starting connections or recordings and checks template expansion in the UI.

This is an implementation ledger, not a claim of 100% competitor parity. A Linux compile/package test is not proof of serial hardware, real SSH/SFTP/Mosh/tmux interoperability, advanced terminal protocols, screen reader coverage or a macOS/Windows port. Keep those qualification tasks open. In particular, do not substitute provider launch for graphical remote files, a local snapshot for remote server monitoring, or a terminal-process result for a shell-command run.
