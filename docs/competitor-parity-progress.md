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

See [Workspace tools](workspace-tools.md) for usage. The separate [desktop automation guide](automation.md) documents local discovery, focus and CLI launching.

## 49-area checklist

| ID | Area | Status in this series | Outstanding work |
|---|---|---|---|
| K01 | Rendering and process cost | Existing renderer | Reproducible cold-start, idle and throughput benchmarks; profiling and budgets; hardware matrix. |
| K02 | Text, fonts and input methods | Existing font controls | IME, grapheme, ligature, bidi, font fallback and keyboard-layout qualification. |
| K03 | Terminal compatibility and recovery | Existing libghostty-vt | Protocol fixtures, DECRQSS/OSC compatibility, malformed/large stream recovery and long-running PTY tests. |
| K04 | Accessibility | Accessible labels and standard controls in new dialogs | Full keyboard navigation and screen reader/AT-SPI qualification, contrast and focus audits. |
| K05 | Input, clipboard and privacy | Control rejection, reviewed paste, private panes | System-wide secret detection, clipboard policies, opt-in logging privacy, remote consent. |
| K06 | Session diagnostics | Session Details and explicit source context | Live diagnostic subscriptions, copy redacted report, local resource usage and process tree. |
| K07 | Embedding/KPart | Existing project architecture | Embedded workflow tool APIs, host integration and KPart tests, no forced desktop UI. |
| K08 | Action discovery | Action palette with real actions and shortcuts | Ranking, recent/pinned actions, aliases, dedicated contextual disabled reasons. |
| K09 | Keys | Existing configurable key routing | Conflict reports across layers, key chord editor, terminal/application routing help. |
| K10 | Help | Contextual guidance and workspace guide | Searchable help center, onboarding, per-feature tutorials, translation QA. |
| K11 | Tabs | Existing tab rail; exact-pane chooser | Tab grouping, pinning, close/reopen history, rich sorting. |
| K12 | Panes | Existing split/move/resize; exact-pane chooser | Template layouts, spatial hints, richer drag/drop affordances, multi-window search. |
| K13 | Appearance | Existing palettes and settings | Per-profile overrides, focus distinction and preview/export coherence. |
| K14 | Profiles | Existing presets; stable ID-based workspace restore | Profile sharing, preflight/editor UX, per-profile keyboard and transport options. |
| K15 | Context | SSH/client and local process metadata | Container and privilege provenance, verified remote identity and context changes. |
| K16 | Touch/compact | Existing touch toolbar | Responsive review dialogs, swipe/gesture and mobile keyboard qualification. |
| K17 | Attention | One-shot activity and silence | Exit/success/failure predicates, run IDs, rate-limited background notifications. |
| K18 | Quick terminal | Open | Compositor-supported dropdown/quick summon and fallback behavior. |
| K19 | Commands/results | Existing semantic prompt jump and output copy | Command cards, status/runtime/output ranges, shell integration, failure filters. |
| K20 | History/record/replay | Bounded recent extraction | Explicit private recording, quotas, rotation, isolated playback and redaction. |
| K21 | Marks/notes/highlights | Open | Logical-line anchors, expiring marks, named notes and bounded pattern rendering. |
| K22 | Find | Literal recent cross-pane search | Full cancellable history search, regex budget, exact hit anchors, all windows and command filters. |
| K23 | Selection/copy | Existing keyboard and mouse selection | More copy formats, column selection fidelity and accessible selection QA. |
| K24 | Links | Existing link chooser and URL actions | Rich detected file/path links, remote/local previews and trust cues. |
| K25 | Output export | Existing save output | Structured/selection export, timestamped logs, print and format options. |
| K26 | Media | Existing Kitty graphics handling | Sixel/iTerm protocol audit, resource bounds, image error UI, accessibility. |
| K27 | Compose | Transient reviewed text editor | Parameter prompt UI, transformations, shell-aware hints, syntax assistance and preflight. |
| K28 | Snippets/bookmarks | Named local snippets and SSH bookmarks | Tags, groups, import/export review, typed params, secret prompts, variable quoting. |
| K29 | Workspaces | Named trees, revision check and restore preview | Per-pane Locate/Choose/Skip, optional remote reattach, portable file import, last-good recovery. |
| K30 | SSH hosts | Saved aliases and direct destinations | Include-aware read-only config index, groups, effective route display, advanced profiles. |
| K31 | Vault/locks | Open | Native keychain providers, SSH agents, authenticated unlock, no secret sync by default. |
| K32 | Tunnels | Local loopback SSH and SOCKS provider launches | Managed tunnel registry, live status, remote/reverse forwarding, lifecycle controls. |
| K33 | Multiplexers | tmux attach/create via installed client | Session discovery, tmux control-mode panes, detach/reattach state reconciliation, screen/zellij. |
| K34 | Roaming | Mosh via installed client | Reconnect lifecycle and status; transport-independent resumable sessions. |
| K35 | Files | Interactive SFTP console | Integrated provider-backed local/remote file browsers, transfer queue/progress, overwrite review. |
| K36 | Preview/edit | Open | Safe local/remote file preview, transfer-to-edit, change conflicts and external-editor integration. |
| K37 | Serial | Linux picocom console | Baud and framing profiles, parity/flow control, device hotplug, Windows/macOS adapters. |
| K38 | Legacy consoles | Open | Telnet/legacy encoding provider interfaces, opt-in insecure transport warnings and testing. |
| K39 | Group input | Reviewed one-shot local idle-shell text only | Explicit remote allowlist, generation-fresh transport checks and carefully isolated live broadcast. |
| K40 | Automation/API | Separate desktop D-Bus list/focus and CLI launch | Versioned capability registry, authorized operations, automation privacy and integration fixtures. |
| K41 | Rules/macros | Open | Safe bounded event/condition/action engine, dry run, rate limits and execution logs. |
| K42 | Server tools | Open | Read-only provider dashboards, process/disk/log/container views, audited changes and handoffs. |
| K43 | Dev/project tools | Existing CLI and presets | IDE/editor/project/worktree integration and environment/context adapters. |
| K44 | Extensions | Open | Permission-scoped extension manifest, lifecycle, trust review and safe API. |
| K45 | Sync/teams | Local files only | Portable settings and snippets, conflict resolution, encrypted optional team/host sync. |
| K46 | Sharing | Open | Expiring view-only and write-capable session grants, revoke/control, audit, privacy gates. |
| K47 | Browser/cloud consoles | Open | Provider-specific authentication, secure handoff and browser/cloud terminal UX. |
| K48 | Assistance | Open | Optional local-first assistance, reviewed drafts, explicit per-provider consent and privacy. |
| K49 | Deploy/platforms | Existing Linux DEB/RPM/Flatpak/AppImage work | Windows ConPTY, macOS PTY and native integration, signing/installers and platform qualification. |

A status is complete only after the feature's native workflow tests, failure handling, accessibility checks and applicable platform/provider verification pass. A successful build alone is not feature qualification.
