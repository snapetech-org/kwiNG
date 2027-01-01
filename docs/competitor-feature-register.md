# Competitor Feature Register

First sourced pass: 2026-12-28. This is a working inventory, not a claim that
every edition, platform, plugin, or historical behavior has been compared.
Product documentation can describe optional or version-limited capabilities;
each row below is a research lead until its exact workflow, defaults, limits,
failure behavior, and kwiNG counterpart are checked against an identified
release.

The January 1, 2027 source pass adds Termius, MobaXterm, Tabby, Warp, and
SecureCRT. Those are additional research leads, not a claim that the roster is
complete or that every edition has been tested.

The durable comparison method and evidence fields are in
[`full-scope-plan.md`](full-scope-plan.md#3-how-to-establish-parity-and-then-outperform).
Existing kwiNG coverage and its known qualifications are recorded in
[`capability-backlog.md`](capability-backlog.md) and
[`competitor-parity-progress.md`](competitor-parity-progress.md). K IDs below
are the parent areas, not proof of feature completion.

## Verified feature leads

| Product | Behavior found in primary documentation | kwiNG area | Next comparison question |
| --- | --- | --- | --- |
| **WezTerm** | Quick Select combines built-in URL/path/hash/IP/number patterns with configured regexes. Typing a hint copies it; uppercase hints copy and paste. Workspaces group tabs/windows, and startup events can predefine each workspace's window/tab/pane layout. Local or SSH multiplexing domains support reconnecting to remote mux sessions. Shell integration consumes OSC 7 directories, OSC 133 semantic prompt zones and OSC 1337 user variables. | K12, K19, K23, K24, K29, K33 | Compare candidate matching, wrapped text, label reachability, explicit paste policy, command context, SSH reconnect/recovery, and workspace restore across releases. [Quick Select](https://wezterm.org/quickselect.html), [workspaces and startup layout](https://wezterm.org/recipes/workspaces.html), [shell integration](https://wezterm.org/shell-integration.html), [custom patterns](https://wezterm.org/config/lua/config/quick_select_patterns.html) |
| **kitty** | Hints select visible URLs, terminal hyperlinks, paths, file-and-line locations, words, and custom regex matches with capture-group selection; Python customization scripts can replace the matching and action handlers; multi-select can copy, insert, or send all selected values to an action, with configurable joining (space, newline, empty, JSON, automatic by target type, one selected index, configurable trailing-space behavior, and a configurable keyboard-hint alphabet and starting offset). Kittens also provide a command palette, Unicode picker, diff, and a theme picker with searchable live previews, recent themes, user themes, and automatic light/dark selection from OS appearance. Clipboard reads and writes have separate configurable permission sets, paste actions can confirm control codes or content larger than 16 KiB, and copy_on_select may target the system clipboard or a named private buffer. Text session files define OS windows, tabs and layouts; optional geometry saving records OS window size, position and state. Saving foreground programs can re-run them when a session is restored, with an explicit warning about command safety. | K08, K13, K23, K24, K29, K40, K44 | Compare theme source coverage, preview rollback, automatic appearance-change handling, hint offsets and label ergonomics, custom matching/action scripts and extension trust boundaries, and reviewed session reattachment. [Hints kitten](https://sw.kovidgoyal.net/kitty/kittens/hints/), [clipboard configuration](https://sw.kovidgoyal.net/kitty/conf/), [Themes kitten](https://sw.kovidgoyal.net/kitty/kittens/themes/), [Sessions](https://sw.kovidgoyal.net/kitty/sessions/) |
| **Alacritty** | Vi-style scrollback navigation, search, multiple windows, and regex hints for matching terminal text. | K11, K22, K23, K24 | Record the installed release and compare selection state, hint targets, and multi-window lifecycle. |
| **foot** | Client/server mode shares one process and glyph cache; URL jump mode assigns keyboard labels; working directory can propagate to newly opened terminals. | K11, K12, K24, K29 | Compare server lifetime, reconnect behavior, cross-window working-directory rules, and label input. |
| **Ghostty** | Shell integration exposes prompt and command navigation, output selection, working-directory propagation, and command-finished notices. Current docs list automatic integration for Bash, Elvish, Fish, Nushell and Zsh; PowerShell is not in that set. Command palette, quick terminal, rich copy, and undo/redo extend window workflows. Its `background-opacity` setting adjusts terminal transparency and can be toggled with an action. Clipboard reads and writes have separate allow/ask/deny settings, including OSC 52 and the Kitty clipboard protocol, and bracketed paste has an independent safety policy. `unfocused-split-opacity` and `unfocused-split-fill` style inactive splits. It ships hundreds of themes and accepts distinct light/dark theme names that follow system appearance. | K08, K13, K17, K20, K23, K29 | Compare theme breadth, source imports, preview rollback, automatic appearance-change handling, shell-integration failure, and command lifecycle. [Shell integration](https://ghostty.org/docs/features/shell-integration), [themes](https://ghostty.org/docs/features/theme), [configuration reference](https://ghostty.org/docs/config/reference), [opacity toggle](https://ghostty.org/docs/config/keybind/reference) |
| **iTerm2** | Shell integration is compatible with Bash, Fish, Nushell, tcsh, Xonsh (3.6.10+), and Zsh. Regex triggers also react to session events including prompt, command exit, directory, host/user, idle/activity, bell, long-running command with an optional command-line regex, custom escape, notification, progress, foreground job, and variable changes. Regex triggers can run instantly before newline or only while a case-insensitive foreground job name is active. The documented action catalog includes annotation, dock bounce, input buffering, capture, highlight, script/coprocess execution, hyperlinks, password manager, Send Text, automatic Workgroup entry/exit with leader-only exit scope, marks, title/tab status, profile setting, alert, and Stop Processing. An Advanced checkbox controls whether triggers run in alternate-screen interactive apps. It supports live input broadcast to the current tab or all tabs, with per-session toggle/exclusion and receiver background indication. It also has smart selection, paste and command history, instant replay, command marks, output selection, automatic profile switching, and Python automation. Disk-backed copy/paste history is opt-in, keeps the last 20 values, and disabling the feature erases saved entries. Profiles also set retained scrollback lines, can choose unlimited retention, and can disable terminal-controlled paste bracketing. kwiNG has preset and temporary pane policies for bracketed-paste framing and terminal clipboard writes; OSC 52 and Kitty clipboard and primary-selection reads have separate Ask/Allow/Deny policies with temporary pane overrides. | K08, K17, K19, K20, K23, K39, K40, K41 | Compare recipient review, exclusions and remote shell broadcast, retention bounds, preview/redaction, remote shell integration, trigger ordering, replay fidelity, command exit-status filters, other event filters/captures, exact prompt-match offsets in coalesced PTY chunks, other remaining actions, Workgroup session modes/toolbars, tmux integration, container sessions, crash recovery, exact SSH route/auth reuse, and scripting permissions. [Terminal profile preferences](https://iterm2.com/documentation-preferences-profiles-terminal.html), [Broadcast input](https://iterm2.com/3.7/documentation-menu-items.html) Bounce Dock Icon maps to a native window attention request that remains until the matching kwiNG window becomes active without taking focus. Set Mark and Set Mark (Stop Scrolling) create pane-local bookmarks at the active terminal position, with the latter pinning the viewport there as new output arrives. Set Named Mark expands a capture template into a valid pane-local bookmark name. Regex Fold to Named Mark folds retained physical rows from the closest preceding same-name tracked mark up to the matched line. It captures per-line PTY row checkpoints, refuses ambiguous cursor-motion output, keeps the matched line visible, preserves styled cells and graphics in the projected scrollback, and expands the hidden block on click or when selection/search reaches it. Buffer Input holds user-originated bytes in a bounded per-session memory buffer, shows a byte-count indicator, blocks additional input at capacity and sends the ordered bytes when stopped; privacy, read-only and session-end transitions discard it. Open Password Manager maps to kwiNG's regex-only credential-vault handoff with an optional exact saved label, a fixed private target, and explicit store authentication and paste review. Change Style maps to bounded screen-aware foreground/background and bold/italic/underline/strike overrides on visible matched text. Show Alert maps to a local bounded queue of user-authored messages; live-pane alerts close on privacy or pane removal, while session-ended alerts remain one-shot. Set Profile Setting maps to a searchable, category-labeled picker and explicit pane-local On/Off controls for program marks, command failure/completion alerts, activity/silence monitors, read-only input, alternate-screen text-watch inspection, metadata-only Command Timeline tracking, and separate command-text/output capture, plus per-pane On/Off overrides for scrollbar visibility/auto-hide, visual bell, cursor blink, bold font and bright bold colors, Sixel rightward scrolling, multiline-paste confirmation, copy-on-select, link-click modifiers, per-pane alternate-scroll, application-title and mouse-reporting permissions, and whether approved clipboard pastes use bracketed framing when the foreground app requests it; launch presets can follow or disable that framing and allow or deny OSC 52/Kitty terminal clipboard writes, with temporary pane overrides. Terminal clipboard and primary-selection reads have separate OSC 52/Kitty permission policies. Alternate scroll follows the terminal mode by default; Off suppresses its wheel-to-arrow conversion while retaining existing scroll and mouse-reporting behavior. The application-title setting controls terminal title messages while manual kwiNG titles remain separate. Mouse reporting follows application-requested modes by default and can be suppressed per pane; a separate wheel setting controls wheel delivery, a click/drag checkbox independently controls pointer events, and a pane may restrict all mouse reports to alternate-screen apps. The bracketed-paste setting defaults to the application request; turning it off suppresses framing while retaining sanitization, multiline confirmation, read-only and target checks. These live terminal overrides do not change saved application preferences. Capture changes apply at shell command boundaries; switching capture off clears unfinished active command data and retained completed results remain available. Set Profile Setting also offers an opt-in **Keep desktop awake while a job runs** override. On Linux, the standard freedesktop idle inhibitor is acquired only while that pane is busy and released on job completion, setting-off, privacy or session end; desktops without the service ignore the request. Broader profile checkbox coverage remains open. It also maps all seven desktop-notification categories (bell, activity, silence, output watch, process exit, command failure and command completion) plus focused-pane notification delivery to per-session overrides that fall back to saved application settings until set; privacy clears these overrides. Other profile checkbox settings remain a parity gap; presets now independently inherit, allow or suppress mouse tracking, wheel reporting and clicks/drags, and can restrict reports to the alternate screen, with Output Watch pane overrides taking priority. KConfig and portable preset version 9, reviewed transfer and encrypted profile sync retain these values while old presets inherit current behavior. Presets also gate application-requested alternate scrolling, optionally enable it automatically in alternate-screen apps, allow horizontal wheel-to-arrow keys and disable edge autoscroll for drag selection in alternate-screen apps. Version 10 local and portable preset storage, reviewed transfer and encrypted profile sync preserve these settings and merge them independently; Output Watch remains the higher-priority alternate-scroll control. Send Text preserves the template's spacing and inserts it into the exact matching live pane through kwiNG's normal paste policy; templates containing line breaks are rejected, captured control characters are refused, and Enter is never appended. Run Command submits a bounded user-authored template to the exact matching pane with Enter; control-bearing captures are refused. Inject Data accepts byte escapes and capture substitutions, caps expansion at 1 KiB, and uses the same session input path. Run Coprocess and Run Silent Coprocess launch at most one local process per pane. A coprocess receives bounded PTY output on stdin and returns stdout through the matching session's normal guarded input path; stderr is discarded, a stop control is available in the watch editor, and privacy or session end tears it down. Capture substitutions are inserted as one argument after command-line splitting and are not evaluated by a shell. Silent mode diverts subsequent PTY bytes away from the visible terminal while continuing session event processing, then restores rendering when the process exits. Saved kwiNG Workgroups now define peer, split and tab companions, per-session terminal presets, commands and Regular/Diff/Code Review modes; Code Review collects a prompt, previews the exact expanded command, offers reusable named prompts and a remembered model choice, and shell-quotes prompt/model substitution, and writes editable reusable Code Review system guidance to an owner-only local file exposed through the shell-quoted `\(codeReviewSystemPromptFile)` path for local review commands. A separate shell-quoted `\(codeReviewSettingsFile)` token points to an owner-only Claude Code settings JSON file that grants only session-bound Workgroup clipping add/delete CLI operations. Auto-Request Review When Idle runs on local main-session busy-to-idle transitions when exactly one Code Review companion is configured, reusing the latest saved prompt or a built-in request and skipping a transition while that review is already running. Workgroups now also share bounded in-memory Clippings with type/title/body, multi-select copy and send to main, removal, bounded owner-only local archive snapshots that survive exiting and re-entering the same Workgroup revision, with Back/Forward browsing, session-scoped CLI/D-Bus/native add/delete/archive actions, and local Auto-Send of new review findings on reviewer idle. Per-session toolbar composition is saved and ordered; it can show the peer switcher, Git Navigator, Clippings, Review Prompt/model action, Auto-Request Review, Auto-Send Clippings, AI usage and a flexible spacer, with Git status/base/file selection/navigation/refresh grouped in the navigator. iTerm2 also offers a toolbar AI Usage gauge that polls Claude Code’s `/usage`, shows aggregate and per-model weekly fractions and reset details, accepts a custom JSON-output command, refreshes every 60 seconds by default (minimum 5) and stops commands after 40 seconds. kwiNG now provides Claude aggregate and model-specific weekly bars per session, with reset details, the 60-second default, 5-second minimum, 40-second timeout and a bounded custom JSON contract; SSH/container execution remains open. [Workgroups](https://iterm2.com/documentation-workgroups.html) Auto-Request Review and Auto-Send Clippings can be placed in the main and Code Review session toolbars; live changes persist to the named recipe only when its active revision still matches. Git Navigator also supports optional per-session shortcuts for Previous File, Next File and Refresh. Workgroups also save split parent/side/ratio and a persistent named recipe. Enter starts companions in the main session directory; a reported SSH directory and host route are carried to remote companions with agent/X11 forwarding disabled and host-key checks retained. Peer sessions switch in place in one pane with previous/next, numbered and optional per-peer shortcuts. Custom shortcuts use one chord with at least two modifiers; conflicting active shortcuts report the conflict instead of switching arbitrarily. Exit closes spawned companions and keeps the original main session. Workgroups can be entered and exited manually or from output watches; exit watches can be limited to the main session, and definitions can be reviewed and transferred. The local Git Navigator adds branch/status refresh, an explicit Copy Branch action, selectable Git bases, changed-file navigation, per-session Previous File/Next File/Refresh shortcuts, and a previewed, shell-quoted per-file command on the main session and each companion. Remaining gaps include SSH/container AI Usage support, SSH/container Git navigation, other provider-specific Code Review settings formats and SSH Code Review prompt/settings-file delivery, SSH/container idle detection for Auto-Request Review When Idle, SSH/tmux clipping delivery, tmux server integration, container main sessions, restart recovery, and exact SSH transport/auth reuse. [Workgroups](https://iterm2.com/documentation-workgroups.html), [Clippings](https://iterm2.com/documentation-clippings.html) Report Directory maps regex captures to validated existing local working directories or absolute remote SSH paths stored as inert file URLs, emits the normal directory-change event, and yields to native OSC 7, host changes or privacy. Report User & Host stores validated session-local values and emits user/host change events without changing the SSH transport identity. Report Prompt emits an app-level prompt-detected event and adds a local OSC 133 semantic prompt boundary at the terminal cursor from an Instant regex when the shell has not supplied native prompt markers. It repeats for matches whose full regex ends at the current terminal cursor; trailing bytes in a coalesced PTY chunk suppress the synthetic boundary. Native markers remain authoritative, and the synthetic marker is never sent to the shell. Exact earlier-match offsets within coalesced chunks remain open. Variable Changed accepts a variable-name regex and optional new-value regex, exposing new value as {0} and variable name as {1}; older combined-regex recipes remain supported. [Triggers](https://iterm2.com/documentation-triggers.html), [Advanced profile settings](https://iterm2.com/documentation-preferences-profiles-advanced.html), [Session preferences](https://iterm2.com/documentation-preferences-profiles-session.html), [Terminal profile preferences](https://iterm2.com/documentation-preferences-profiles-terminal.html), [Windows Terminal advanced profile settings](https://learn.microsoft.com/en-us/windows/terminal/customize-settings/profile-advanced), [History behavior](https://iterm2.com/3.7/documentation-preferences-general.html), [freedesktop idle-inhibit interface](https://whot.pages.freedesktop.org/xdg-specs/idle-inhibit-spec/latest/re01.html), [Qt Quick Window alert](https://doc.qt.io/qt-6/qml-qtquick-window.html) |
| **Windows Terminal** | Searchable action palette, extensive split/focus/resize/duplicate actions, read-only panes, focus and quake modes, dynamic shell profiles, startup layout actions, keyboard Mark Mode and optional `copyOnSelect`. Each profile can define its color scheme, font face and point size, plus opacity and acrylic; color schemes may pair light and dark variants. Its `historySize` setting controls per-profile scrollback retention. `copyOnSelect` copies completed mouse selections when enabled; keyboard selection changes still require an explicit copy action. OSC 133 marks are stable since 1.21; the docs show PowerShell prompt integration and note CMD cannot report exact exit status. Focus Mode hides the title bar and tabs independently of Full Screen, and can be selected as a startup launch mode. Duplicate Tab copies the current tab's profile and directory; `splitMode: duplicate` launches a new pane with the focused pane's profile. `persistedWindowLayout` automatically saves all open windows for startup and crash recovery, including geometry and tab/pane/profile structure plus reported working directories, but not pane contents. | K08, K11, K12, K13, K14, K19, K23, K29, K39 | Check default discoverability, global shortcut conflicts, profile detection, layout restore, read-only guarantees, Mark Mode navigation and copy/selection formatting. [Shell integration](https://learn.microsoft.com/windows/terminal/tutorials/shell-integration), [profile appearance](https://learn.microsoft.com/en-us/windows/terminal/customize-settings/profile-appearance), [Startup settings](https://learn.microsoft.com/en-us/windows/terminal/customize-settings/startup), [actions](https://learn.microsoft.com/en-us/windows/terminal/customize-settings/actions), [focus and full-screen modes](https://learn.microsoft.com/en-us/windows/terminal/tips-and-tricks), [selection](https://learn.microsoft.com/en-us/windows/terminal/selection) |
| **ConEmu** | Named tasks launch one or more configured tabs and commands; startup can save and restore open tabs and panes. | K11, K12, K29 | Compare which command, working directory, environment and pane details survive, and how restore handles unavailable paths or commands. [Startup settings](https://conemu.github.io/en/SettingsStartup.html), [tasks](https://conemu.github.io/en/Tasks) |
| **Termius** | SSH, SFTP, Telnet, Mosh, local terminal and port forwarding share saved host profiles. Workspaces restore connections, layouts, working directories and eligible running commands. Encrypted personal and team vaults sync/share hosts, keys, snippets and port-forward rules; team session logs are associated with hosts and can be bookmarked or annotated. | K05, K20, K29, K30, K31, K34, K45 | kwiNG now stores the resolved SSH host beside locally bookmarked and annotated recordings, with all-terms search across host, date, note, segment and type. Compare local/offline versus cloud vault lifecycle, host-linked log retention and review, connection restoration, mobile continuation, SFTP edit conflict handling, proxy and agent-forwarding routes, and team access revocation. [Termius SSH client and session logs](https://termius.com/free-ssh-client-for-windows), [vault](https://termius.com/vault) |
| **MobaXterm** | A Windows remote-work suite combines local Unix utilities and a tabbed terminal with SSH, Telnet, Rlogin, RSH, RDP, VNC, XDMCP, FTP, SFTP and serial sessions. It includes an X server, SSH SFTP sidebar and remote text editing, jump gateways, tunnel builder, multi-execution, embedded servers, plugins and terminal macros. | K06, K11, K12, K30, K31, K32, K35, K36, K39 | Compare the supported protocol and platform matrix, X11 desktop lifecycle and clipboard/security policy, SFTP edit conflict handling, multi-execution target review, macro privacy and portability, and embedded server exposure. [MobaXterm features](https://mobaxterm.mobatek.net/features.html), [documentation](https://mobaxterm.mobatek.net/documentation.html) |
| **Tabby** | A cross-platform terminal combines local shell profiles with SSH and serial clients, nested panes, saved tab/pane restoration, optional quake/global-hotkey mode, configurable shortcuts, encrypted SSH configuration, jump/proxy and agent forwarding, X11/port forwarding, SFTP and Zmodem transfer, and quick commands for one or all tabs. | K11, K12, K14, K18, K29, K30, K31, K35, K39, K44 | Compare restore identity and command replay, serial framing and device reconnect, Zmodem failure/recovery, extension/plugin trust, encrypted config sync and secret boundaries, and one-to-all command review. [Tabby feature overview](https://tabby.sh/), [Tabby project and plugins](https://github.com/Eugeny/tabby) |
| **Warp** | Shell commands and their output form selectable blocks; the input editor can pin to the top or bottom. Current Warp also groups terminal work with AI coding agents, code review/editing and cloud automation workflows. | K06, K19, K20, K22, K27, K41, K44, K45 | Compare block boundaries and navigation with incomplete shell integration, command editing and replay, stored workflow sharing, AI agent permission/recovery boundaries, platform/account tiers and offline behavior. [Warp overview](https://docs.warp.dev/), [terminal blocks](https://docs.warp.dev/terminal/blocks/block-basics/) |
| **SecureCRT** | Cross-platform terminal emulation and remote access use saved hierarchical session folders, tabbed or tiled layouts, temporary tab groups, active-session status, startup session restoration, a named Command Manager, customizable per-session button bars, key mapping and VBScript/JScript/PerlScript/Python automation. SSH sessions also offer SFTP and X/Y/Zmodem or Kermit transfers. | K11, K12, K14, K30, K31, K35, K36, K39, K40, K41 | Compare full session/folder startup semantics, temporary groups, live command targeting and partial failure, button-bar portability and script permissions, keyboard map portability, protocol-specific transfers, and platform-specific feature limits. [SecureCRT feature catalog](https://www.vandyke.com/products/securecrt/features.html), [session management](https://www.vandyke.com/products/securecrt/session_management.html) |
| **Contour** | Daemon-hosted terminal sessions can outlive a GUI window and accept another client; named layouts describe tabs, commands, working directories, profiles and splits. Its command blocks and CLI/control API expose session structure and command results to automation clients, including an MCP server. | K12, K17, K20, K29, K40, K44 | Compare daemon lifetime and reconnect guarantees, command block provenance, API permissions, and which remote/control workflows require extra grants. [Maintainer releases](https://github.com/contour-terminal/contour/releases) |
| **Konsole** | Profiles, tab and split workflows, output saving, bookmarks, search, and activity/silence monitoring. | K11, K12, K17, K20, K28 | Compare profile migration, monitoring semantics, saved output fidelity, and screen-reader operation. |
| **GNOME Terminal** | Per-profile custom commands/shells, SSH or GNU Screen launch profiles, profile cloning, search, and disable-input controls. | K14, K22, K33, K39 | Compare command exit policy, keyboard lock affordance, profile defaults, and remote-shell scope. |
| **Terminator** | Saved layouts and profiles, arbitrary splits, grouped simultaneous input with off/group/all modes, scrollback search, and configurable URL handlers. The grouping UI marks potential receivers; the manual warns hidden tabs/windows can still receive broadcast input and calls out IME composition problems. | K12, K22, K24, K39 | Compare recipient review and visibility, destructive-input safeguards, layout fidelity, and handler trust. [Grouping and broadcast](https://gnome-terminator.readthedocs.io/en/latest/grouping.html) |
| **Tilix** | Reorder/detach tiled terminals; synchronized input replicates commands typed in one terminal to the others; save/reload layouts, custom profiles, and a quake window. | K12, K18, K29, K39 | Confirm restored sessions create fresh terminals, then compare synchronized-input review and Wayland limitations. [Project README](https://github.com/gnunn1/tilix/blob/master/README.md) |
| **Yakuake** | KDE drop-down terminal with a top-of-screen reveal, tabs, configurable size and animation, a D-Bus interface, and a configurable global shortcut (commonly F12). | K11, K12, K13, K18, K40 | Compare shortcut registration/conflicts, monitor and workspace targeting, animation and geometry, D-Bus scope, and behavior when the app is not running. [KDE feature page](https://apps.kde.org/yakuake/), [shortcut configuration](https://wiki.archlinux.org/title/Yakuake) |
| **Guake** | GNOME drop-down terminal with a configurable global hotkey (F12 by default), tabs, customizable tab and appearance shortcuts, startup scripting, and documented multi-monitor support. | K11, K12, K13, K18, K29 | Compare compositor integration, whether selection follows pointer or a fixed display in the current release, monitor hotplug, focus return, hotkey conflicts, and settings available on each desktop. [Official manual](https://guake.readthedocs.io/en/stable/) |
| **Rio** | Vi mode, keyboard hints, hyperlinks, shell integration, split panels, and multiple windows; its standalone terminal core exposes scrollback, selection, search, PTY, and graphics facilities. | K12, K22, K23, K24, K33 | Verify release/platform availability and compare hints, shell metadata, and core/frontend boundaries. |
| **tmux** | Detachable sessions, windows and panes, copy mode, layouts, pane history capture, and a control protocol for external clients. | K12, K20, K23, K33, K40 | Compare nested operation, server/session lifecycle, protocol recovery, and exact history/graphics fidelity. |
| **Zellij** | Layouts, persistent and resurrectable sessions, session manager with previews, floating panes, notifications, command status, plugins, and web client. Resurrected command panes can require a deliberate Enter before commands run; plugin panes are not restored by the documented serialization path. | K12, K17, K29, K33, K44, K46 | Compare persistence guarantees, command rearming, crash/reboot recovery, plugin trust, web authorization, and session preview privacy. [Session resurrection](https://zellij.dev/documentation/session-resurrection.html), [features](https://zellij.dev/features/) |
| **Wave** | Workspaces combine terminal, browser, file preview, and widgets; saved workspaces restore layout and terminal/AI histories; SSH/WSL connections can expose remote widgets. | K12, K29, K43, K47, K48 | Compare state completeness, unsaved-change recovery, remote widget boundaries, and local-first alternatives. |
| **Warp** | Block-oriented output, editable command input, command search across history/workflows/notebooks, reusable YAML workflows with named arguments, defaults and enumerated choices, and local/background/cloud agents with permission and review controls. | K17, K20, K22, K28, K40, K48 | Compare shell portability, block boundaries, history privacy, workflow interchange, agent permissions, and offline operation. [YAML workflows](https://docs.warp.dev/terminal/entry/yaml-workflows), [Warp Drive workflow arguments](https://docs.warp.dev/knowledge-and-collaboration/warp-drive/workflows/) |
| **VS Code integrated terminal** | Shell integration adds command boundaries/status, command text through OSC 633 E, navigation, output selection, sticky scroll and contextual fixes. Its current docs list Bash, Fish, PowerShell and Zsh on Linux/macOS, and Git Bash plus PowerShell on Windows; profiles, tasks, editor embedding, and persistent terminal sessions support project workflows. The editor CLI can open a file at a line and optional character position with `--goto`. | K17, K19, K20, K22, K24, K29, K43, K48 | Compare shell coverage, command-text fidelity, editor/path resolution, cross-window session restore, task lifecycle, and workspace trust. [Shell integration](https://code.visualstudio.com/docs/terminal/shell-integration), [CLI](https://code.visualstudio.com/docs/configure/command-line) |
| **Nushell** | Interactive shells emit OSC 133 prompt, command and exit-status marks by default; when `$env.TERM_PROGRAM` is `vscode`, OSC 633 marks replace OSC 133 marks and include command text. OSC 7 directory reporting is enabled by default except on Windows; OSC 9;9 reporting is enabled by default on Windows. Each protocol family is configurable. | K15, K17, K19, K29 | Compare native command-line reporting, Windows cwd and status behavior, nested-shell handling and current protocol details. [Terminal integration](https://www.nushell.sh/book/line_editor.html#terminal-integration), [configuration reference](https://www.nushell.sh/book/config_reference.html) |
| **Elvish** | The editor provides appendable before-readline, after-readline and after-command hooks; after-command reports an exception value and duration. | K17, K19 | Compare empty input, multiline commands, failure status provenance, hook coexistence and prompt timing. [Editor hooks](https://elv.sh/ref/edit.html#hooks) |
| **tcsh** | Special `postcmd` and `precmd` aliases run before each command and before each prompt, respectively. Existing aliases may already contain user commands and need to be preserved when adding integration. | K19 | Compare command text availability, exact status timing, alias coexistence, multiline input and startup versus temporary setup. [Special aliases](https://manpages.debian.org/trixie/tcsh/tcsh.1.en.html) |
| **Xonsh** | Interactive events expose the final transformed command before execution, its result and output after execution, and a hook immediately before each prompt. | K19 | Compare cancellation, multiline input, Python-mode commands, transformed command text and nested-shell boundaries. [Built-in events](https://xon.sh/events.html) |
| **Tabby** | SSH and serial sessions, SFTP and ZModem, remembered tab/split layouts, global summon, encrypted SSH secrets, and a JavaScript plugin ecosystem. | K11, K12, K29, K33, K44, K46 | Compare secret-store guarantees, serial parity, transfer interruption, plugin isolation, and restored connection state. |
| **Hyper** | User-installed Node.js plugins can compose terminal UI behavior and keymaps; settings control shells and windows. | K11, K40, K44 | Identify extension permissions, process boundaries, update behavior, and recovery from incompatible plugins. |
| **Termius** | SSH/local terminal, SFTP, forwarding, nested host groups, cross-group tags and search, inherited credentials/port/jump-host chains, reusable key/password/certificate credentials, group-level HTTP/SOCKS5 proxy settings, host environment variables, agent forwarding, host/config imports, and encrypted synchronization of host and connection data. | K28, K30, K31, K33, K45, K46 | Compare every inherited protocol/auth field and explicit identity choice, proxy route behavior, environment delivery and server `AcceptEnv` requirements, import fidelity, key custody/recovery, team boundaries, and offline behavior by plan and platform. [Host groups, credentials, proxy and environment features](https://termius.com/free-ssh-client-for-windows) |
| **Termux** | Android terminal and Linux package environment with Bash/Zsh, apt-installed developer tools, Git, file tools and SSH. | K16, K30, K33, K49, X06 | Compare mobile keyboard and touch workflows, scoped shared-storage access, app lifecycle/background limits, package lifecycle, external display and local/remote boundaries. [Project](https://github.com/termux), [Android listing](https://play.google.com/store/apps/details?id=com.termux) |
| **Blink Shell** | iOS/iPadOS terminal with SSH, Mosh and local command-line tools; integrates with VS Code for Web, GitHub Codespaces and Gitpod and supports device sync. | K16, K28, K34, K45, K47, X06 | Compare roaming recovery, external keyboard/display behavior, device-to-device state, web IDE handoff, offline CLI and credential scope. [Official site](https://blink.sh/), [Mosh guide](https://docs.blink.sh/advanced/advanced-mosh) |
| **Prompt 3** | Native Mac/iOS/iPadOS/Vision Pro terminal with local, SSH, Mosh and Eternal Terminal connections, jump hosts, forwarding, synced clips and server/key/password data, hardware-backed authentication and mouse support. | K16, K28, K31, K32, K34, K45, X06 | Compare per-server clip context, secure key custody, jump and forwarding setup, reconnect across sleep/network loss, mobile keyboard ergonomics and sync recovery. [Official product page](https://www.panic.com/prompt/), [release notes](https://help.panic.com/releasenotes/prompt3/) |
| **MobaXterm** | Saved SSH/Telnet/RDP/VNC/XDMCP/FTP/serial sessions, SFTP browser, X11 server, multi-execution, and SSH gateway/jump support. | K33, K39, K43, X01 | Compare protocol coverage, trust boundaries for broadcast input, tunnel failures, and native platform limits. [Documentation](https://mobaxterm.mobatek.net/documentation.html) |
| **SecureCRT** | Multi-protocol saved sessions, a command window that stages text until Enter and can target the active session, all sessions, selected tab groups, or visible sessions; editable command history; button bar, SFTP tabs, scripting, configurable session logs, custom per-line log data, and daily log rotation. | K25, K28, K33, K39, K40 | Compare session import, endpoint review, target groups, exclusions and stale-target cancellation, staged history, script permissions, logging and rotation. [Command window](https://www.vandyke.com/support/tips/chatsendcom.html), [multiple-session scripting](https://www.vandyke.com/support/scripting/scripting-examples/command-window-automation.html), [logging features](https://www.vandyke.com/products/securecrt/features.html?print=yes) |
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
| Global summon and transient drop-down | Hotkey registration and conflicts; app-not-running launch; toggle/minimize behavior; monitor/workspace choice; top/side geometry, animation and resize; keyboard focus return; compositor/portal availability and fallback. KDE Plasma kwiNG registers F12 only while its process is running; the CLI command can be bound separately to launch it when closed. New windows can target the active window, pointer or primary display, set width/height percentages and optionally hide on focus loss; Wayland controls placement. | K11, K12, K18, K40 | [Yakuake](https://apps.kde.org/yakuake/), [Guake](https://guake.readthedocs.io/en/stable/), [KGlobalAccel](https://api.kde.org/kglobalaccel.html), [XDG Global Shortcuts portal](https://flatpak.github.io/xdg-desktop-portal/docs/doc-org.freedesktop.portal.GlobalShortcuts.html) |
| Shell prompt and command lifecycle | Prompt/command/output zones; OSC 133 and OSC 633 command lifecycle, command text and status; semantic OSC 133 A/N/P prompt kinds and `aid` shell association; command-output selection/navigation; local and remote OSC 7 working-directory propagation; Windows Terminal/ConEmu OSC 9;9 local CWD reports; command-boundary directory and SSH identity; context-scoped persistent history; shell coverage and version floors; prompt preservation; nested/remote shell behavior; injection vs explicit setup and rollback. | K17, K19, K20, K23, K29 | [Ghostty shell integration](https://ghostty.org/docs/features/shell-integration), [VS Code shell integration](https://code.visualstudio.com/docs/terminal/shell-integration), [Windows Terminal shell integration](https://learn.microsoft.com/windows/terminal/tutorials/shell-integration), [WezTerm shell integration](https://wezterm.org/shell-integration.html), [Nushell integration](https://www.nushell.sh/book/line_editor.html#terminal-integration), [Elvish hooks](https://elv.sh/ref/edit.html#hooks), [iTerm2 semantic prompt sequence reference](https://iterm2.com/documentation-escape-codes.html), [iTerm2 shell integration and history](https://iterm2.com/documentation-shell-integration.html), [iTerm2 history persistence](https://iterm2.com/documentation-preferences-general.html) |
| Notifications and attention | Bell presentation; activity, silence, process-exit, command-completion and long-running alerts; user-generated terminal notifications; per-profile filtering; focus-based suppression; event grouping, recency and return-to-source navigation. | K17, K19, K41 | [iTerm2 alerts and event triggers](https://iterm2.com/documentation-one-page.html), [WezTerm notification policy](https://wezterm.org/config/lua/config/notification_handling.html) and [bell events](https://wezterm.org/config/lua/window-events/bell.html), [Windows Terminal bell settings](https://learn.microsoft.com/en-us/windows/terminal/customize-settings/profile-advanced) |
| Quick selection and command context | Regex hints with capture-group selection; URL/path/hash/IP and file:line targets; keyboard labels; single and multi-target copy/insert/open actions; reviewed URL, command, standard/primary clipboard and named-buffer destinations; choose and review multiple actions for one target or a joined batch with capture groups common to all targets; executable custom result handlers receive bounded JSON for selected matches, named captures and matcher metadata; asynchronous executable custom matchers receive bounded visible-screen JSON and return Unicode-scalar ranges plus bounded metadata; batch joiners; prompt and command boundaries; command status navigation. | K17, K20, K22, K23, K24 | [WezTerm Quick Select](https://wezterm.org/quickselect.html), [kitty hints](https://sw.kovidgoyal.net/kitty/kittens/hints/), [Alacritty features](https://github.com/alacritty/alacritty/blob/master/docs/features.md), [VS Code shell integration](https://code.visualstudio.com/docs/terminal/shell-integration), [Ghostty shell integration](https://ghostty.org/docs/features/shell-integration) |
| Input and paste safety | Multiline and trailing-newline warnings; unsafe terminal control-code filtering and review; large-paste confirmation threshold; reviewed transformations; bracketed-paste framing; clipboard read/write consent and data formats. kitty documents control-code confirmation and a >16 KiB large-paste action; iTerm2 also offers a reviewed Advanced Paste workflow and shell-prompt-specific multiline warnings. kwiNG reviews multiline, control-code and opt-in >16 KiB paste cases through a context-bound preview, sanitizes dangerous controls before delivery, and stores the two new policies per preset. OSC 52 and Kitty 5522 reads return requested MIME data behind separate per-preset ask/allow/deny policies for the clipboard and primary selection, temporary pane overrides, and context-bound text/raster-image and requested-format previews; Kitty permission grants and format listing are supported, private panes and Deny stop reads before clipboard data is fetched, and read responses have a 64 MiB safety ceiling. A user paste in Kitty mode 5522 sends available MIME types and a one-time grant only when reads are permitted; Deny or private-pane context keeps the manual plain-text path, and text needing sanitation remains on the reviewed path. The reviewed competitors expose write-size limits, not a matching read-size preference. | K05, K13, K41 | [kitty paste and clipboard configuration](https://sw.kovidgoyal.net/kitty/conf/), [Kitty clipboard protocol](https://sw.kovidgoyal.net/kitty/clipboard/), [Kitty paste event mode](https://rockorager.dev/misc/bracketed-paste-mime/), [iTerm2 paste options](https://iterm2.com/3.1/documentation-menu-items.html), [Ghostty clipboard configuration](https://ghostty.org/docs/config/reference) |
| Search, history, and replay | Current viewport vs full history; literal/regex; search scope; command/output grouping; persistent history; paste history; replay formats; redaction and retention. | K20, K22, K23, K45 | [iTerm2 history and instant replay](https://iterm2.com/3.7/documentation-preferences-general.html), [asciicast v3 format](https://docs.asciinema.org/manual/asciicast/v3/), [asciicast v2 format](https://docs.asciinema.org/manual/asciicast/v2/), [Warp command search](https://docs.warp.dev/terminal/entry/), [Atuin manual](https://man.atuin.sh/) |
| Inline graphics and replay | Kitty graphics, iTerm images and Sixel; palette/register defaults; fixed and scrolling modes; cursor wrap and placement; multiplexed passthrough; historical capture limits. | K20, K26, K33 | [XTerm Sixel behavior](https://invisible-island.net/xterm/manpage/xterm.html), [XTerm control sequences](https://invisible-island.net/xterm/ctlseqs/ctlseqs.html), [DEC VT340 Programmer Reference](https://bitsavers.org/pdf/dec/terminal/vt340/EK-VT3XX-GP-001_VT330_VT340_Graphics_Programming_Mar87.pdf), [tmux control mode](https://github.com/tmux/tmux/wiki/Control-Mode), [tmux manual](https://github.com/tmux/tmux/blob/master/tmux.1) |
| Layout, broadcast, and profile safety | Arbitrary splits; saved layout semantics; broadcast recipient state, review and cancellation; profiles as launch recipes; toggleable read-only/input lock; platform summon limits. | K12, K14, K18, K29, K39 | [Terminator docs](https://gnome-terminator.readthedocs.io/en/latest/index.html), [Tilix README](https://github.com/gnunn1/tilix/blob/master/README.md), [Tilix quake mode](https://gnunn1.github.io/tilix-web/manual/quake/), [GNOME Terminal profiles](https://help.gnome.org/gnome-terminal/pref-profiles.html), [Apple Terminal profiles](https://support.apple.com/en-mide/guide/terminal/trml107/mac) |
| Workspaces and persistence | Templates; cross-window grouping; startup commands; saved layouts; session persistence; crash/reboot resurrection; live preview and metadata; quick switching and return-to-previous navigation; partial/failed restore. WezTerm swaps GUI windows to live mux windows, kitty switches between named session files, Zellij previews and resurrects sessions, and Windows Terminal restores window layout on startup. | K11, K12, K29, K33 | [WezTerm workspaces](https://wezterm.org/recipes/workspaces.html), [kitty sessions](https://sw.kovidgoyal.net/kitty/sessions/), [Zellij session manager](https://zellij.dev/documentation/session-manager-alias.html), [Zellij resurrection](https://zellij.dev/documentation/session-resurrection), [Windows Terminal startup](https://learn.microsoft.com/en-us/windows/terminal/customize-settings/startup) |
| Mobile terminal and cross-device continuity | Touch and hardware keyboards; modifier rows; text selection; external displays; app suspension and background limits; SSH/Mosh/Eternal Terminal reconnect; local vs remote files; secure device-bound keys; synchronized hosts, clips and layouts; offline and lost-device recovery. | K16, K28, K31, K34, K45, X06, K49 | [Termux](https://github.com/termux), [Blink Shell](https://blink.sh/), [Prompt 3](https://www.panic.com/prompt/), [Apple platform support](https://help.panic.com/releasenotes/prompt3/) |
| Remote connections and file work | SSH config and jump hosts; multiplexing; RDP/VNC/X11/serial; SFTP; forwarding; host key and identity review; reconnect; transfer queues and conflicts; session log privacy. | K20, K28, K33, K43, X01 | [MobaXterm](https://mobaxterm.mobatek.net/features.html), [Termius](https://termius.com/), [Tabby](https://tabby.sh/), [Remmina](https://remmina.org/remmina-features/), [SecureCRT](https://www.vandyke.com/products/securecrt/key_features.html), [PuTTY 0.84 manual](https://www.puttyssh.org/0.84/htmldoc/Chapter3.html) |
| Extensibility and automation | Action APIs; scripting; plugins; custom matchers; web clients; extension trust, permissions, compatibility, and revocation. | K40, K44, K46 | [kitty kittens](https://sw.kovidgoyal.net/kitty/kittens_intro/), [Zellij features](https://zellij.dev/features/), [iTerm2 Python API](https://iterm2.com/python-api/), [Hyper extension API](https://hyper.is/), [Warp agents](https://docs.warp.dev/agents/) |
| Multi-target and team operation | Broadcast input; session sharing; synchronized configuration; encrypted vaults; collaborator permissions; audit and recovery. | K39, K45, K46 | [kitty kittens](https://sw.kovidgoyal.net/kitty/kittens_intro/), [Termius](https://termius.com/), [Zellij FAQ](https://zellij.dev/faq/), [Warp agents](https://docs.warp.dev/agents/) |
| Graphical and IDE workflows | Inline graphics; file previews; web panes; project/file/line resolution; remote editor support; browser/cloud console context. | K24, K43, K47, X01 | [Wave getting started](https://docs.waveterm.dev/gettingstarted), [Warp SSH support](https://docs.warp.dev/code/ssh-feature-support/), [MobaXterm](https://mobaxterm.mobatek.net/features.html), [Rio features](https://rioterm.com/docs/features) |

## Primary source index

The first research pass was checked against these official product documents or
maintainer repositories on 2026-12-28. Paste confirmation details were rechecked
against current kitty, iTerm2 and Ghostty documentation on 2027-01-01. Unless a release is named, the source is
the current documentation snapshot and does not pin a tested product build.

- WezTerm: [Quick Select](https://wezterm.org/quickselect.html), [workspaces](https://wezterm.org/recipes/workspaces.html), [multiplexing](https://wezterm.org/multiplexing.html).
- kitty: [hints](https://sw.kovidgoyal.net/kitty/kittens/hints/), [kittens](https://sw.kovidgoyal.net/kitty/kittens_intro/), [theme picker](https://sw.kovidgoyal.net/kitty/kittens/themes/), [remote control](https://sw.kovidgoyal.net/kitty/remote-control/).
- Alacritty: [features](https://github.com/alacritty/alacritty/blob/master/docs/features.md) and [official site](https://alacritty.org/) (site showed 0.17.0 on access date).
- foot: [maintainer repository](https://codeberg.org/dnkl/foot) (project server/client mode and keyboard URL hints are documented in its README).
- XTerm: [current manual](https://invisible-island.net/xterm/manpage/xterm.html) and [control-sequence reference](https://invisible-island.net/xterm/ctlseqs/ctlseqs.html). DEC's [VT330/VT340 graphics programmer reference](https://bitsavers.org/pdf/dec/terminal/vt340/EK-VT3XX-GP-001_VT330_VT340_Graphics_Programming_Mar87.pdf) is the source for the 16-entry VT340 color map.
- tmux: [control mode](https://github.com/tmux/tmux/wiki/Control-Mode) and [current manual](https://github.com/tmux/tmux/blob/master/tmux.1).
- Ghostty: [features](https://ghostty.org/docs/features), [shell integration](https://ghostty.org/docs/features/shell-integration) (checked 2026-12-31 for shell-marked command-output selection), and [1.4.0 release notes](https://ghostty.org/docs/install/release-notes/1-4-0).
- iTerm2: [one-page documentation](https://iterm2.com/documentation-one-page.html), [command selection](https://iterm2.com/documentation-command-selection.html), [shell integration](https://iterm2.com/documentation-shell-integration.html), [profile advanced settings](https://iterm2.com/documentation-preferences-profiles-advanced.html), and [copy/paste history preferences](https://iterm2.com/3.7/documentation-preferences-general.html). Its documented alert events include silence, activity after idle, session end, bell and long-running commands.
- Windows Terminal: [shell integration](https://learn.microsoft.com/en-us/windows/terminal/tutorials/shell-integration) (checked 2026-12-31 for OSC 9;9 syntax, quoted PowerShell paths, and BEL/ST termination), [actions](https://learn.microsoft.com/en-us/windows/terminal/customize-settings/actions), [startup](https://learn.microsoft.com/en-us/windows/terminal/customize-settings/startup), [profile bell and scroll-mark settings](https://learn.microsoft.com/en-us/windows/terminal/customize-settings/profile-advanced), and [tips](https://learn.microsoft.com/en-us/windows/terminal/tips-and-tricks).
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
- Tabby: [official feature page](https://tabby.sh/) and [documentation](https://tabby.sh/docs/).
- Hyper: [official documentation and extension API](https://hyper.is/) and [plugin store](https://hyper.is/plugins).
- Termius: [SSH client features](https://termius.com/free-ssh-client-for-windows) and [official product page](https://termius.com/).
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

## Implementation slice: clipboard history

iTerm2 documents an opt-in disk-backed list of recent copied and pasted text,
retaining the last 20 values and erasing saved information when the option is
turned off. kwiNG now captures only explicit terminal copy and accepted-paste
operations, retains at most 20 entries capped at 32,768 characters each, and
never polls the system clipboard. Collection is enabled per window; the
in-memory list is shared across kwiNG windows in the process. A separate,
off-by-default setting keeps that bounded list in the local settings file
across restarts. Turning persistence off erases the saved entries, and Clear
History erases both the saved and in-memory list. Opening a private pane clears
history and stops collection in that window. Selecting an entry uses kwiNG's
existing read-only and multiline-paste policy. Shell-integrated command,
directory and host history remain outside this feature.

## Implementation slice: shell command history

iTerm2 shell integration tracks command history, current working directory and
remote user/host; its general preference can persist those histories and erase
them when disabled. kwiNG's Command Timeline has a separate off-by-default
setting for keeping captured command text in local settings, capped at 200
commands of up to 4 KiB each. A saved command carries the local directory or
remote OSC 7/9;9 or Report Directory file URL active at its command-output
boundary, plus active or regex-reported SSH user/host context. The timeline can scope history by local directory, remote
directory, SSH user, SSH host, or their pair. Remote URLs are display and search
context only; kwiNG never resolves them as local paths. Tracking, command-text
capture and persistence still require separate explicit choices. Private panes
and results marked at a privilege boundary are not added, and legacy
string-only records migrate when next saved. Local context follows OSC 7 and
Windows Terminal/ConEmu OSC 9;9 reports, including quoted PowerShell paths and
BEL or ST termination. In SSH contexts, OSC 9;9 POSIX and Windows paths are retained as inert
remote file URLs when an active or regex-reported host is available. Regex
Report User & Host updates command-boundary identity context; a host change
drops stale remote directory context. Reports are associated with command
boundaries in stream order. Other remote-provider protocols and full nested
container context remain open; shell setup remains explicit rather than
automatic. [Windows Terminal shell integration](https://learn.microsoft.com/en-us/windows/terminal/tutorials/shell-integration), [iTerm2
Shell Integration](https://iterm2.com/documentation-shell-integration.html),
[iTerm2 history persistence](https://iterm2.com/documentation-preferences-general.html)

## Implementation slice: duplicate pane

Windows Terminal exposes a pane split mode that uses the focused pane's profile
for the new pane. kwiNG now adds **Duplicate Pane** as a searchable and
menu-accessible action. It opens a fresh shell from the active launch preset and
working-directory context, focuses it, and does not clone the process or its
modified environment. The action is disabled for private panes because the new
shell would otherwise be non-private.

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
recorded. Local batch import reviews Konsole `.colorscheme`, Ghostty/kitty
`.conf`, Windows Terminal JSON schemes and iTerm2 XML plist presets together,
previews parsed colors, ignores every non-color setting, and checks source
revisions again before saving. It imports ANSI colors 0–15 and reports Ghostty
or kitty extended palette entries that the current palette model cannot store.
iTerm2 light/dark variants become separate schemes; applying the first theme
sets both appearance-specific schemes as a pair when both are present. Applying
is optional. **Browse Online** searches the shared iTerm2 Color Schemes catalog
on explicit request; kwiNG downloads one selected `.itermcolors` file over
HTTPS and routes it through the same color-only review before import. The
catalog listing is capped at 4 MiB, each theme at 256 KiB, redirects and cookies
are disabled, and only paths from the expected repository `schemes/` directory
are accepted. Cross-platform appearance qualification remains open. Vendor
format references: [Ghostty themes](https://ghostty.org/docs/features/theme),
[kitty themes](https://sw.kovidgoyal.net/kitty/kittens/themes/),
[Windows Terminal color schemes](https://learn.microsoft.com/en-us/windows/terminal/customize-settings/color-schemes)
and [iTerm2 color presets](https://github.com/gnachman/iTerm2/blob/master/plists/ColorPresets.plist).
The online catalog is sourced from [iTerm2 Color Schemes](https://github.com/mbadolato/iTerm2-Color-Schemes).

## Implementation slice: unfocused pane dimming

Ghostty styles unfocused splits with `unfocused-split-opacity` and an optional
fill, and iTerm2 provides an **Dim inactive split panes** appearance option.
kwiNG now saves an **Inactive pane dimming** value from 0% to 50% (15% by
default). An ignored, input-transparent overlay blends each inactive terminal
with that pane's resolved terminal background color; zero turns dimming off.
The focused pane, pane routing, scrollback, and accessibility tree remain
unchanged. This is a global appearance preference; per-profile split styling
and text-only dimming remain open. [Ghostty split appearance](https://ghostty.org/docs/config/reference),
[iTerm2 appearance settings](https://iterm2.com/documentation-preferences-appearance.html).

## Implementation slice: cross-desktop quick-terminal shortcuts

Plasma continues to use KGlobalAccel. On other Linux desktops, kwiNG now opens
an `org.freedesktop.portal.GlobalShortcuts` session, registers one stable
**Summon Quick Terminal** action with F12 as its preferred trigger, and routes
the portal's activation signal through the existing show/hide toggle. The
desktop portal owns the actual binding and may present its own configuration
flow; kwiNG exposes the portal's ConfigureShortcuts method where version 2 is
available and starts a fresh bind on older portal versions. The existing
active-window, pointer and primary display choice still controls the quick
terminal's target screen. Desktops without the portal retain the documented
`kwing --summon` desktop-shortcut route. A private D-Bus test covers session
creation, binding, configuration and activation. Real backend prompt, denial,
persistence and compositor placement qualification remain open, as do
workspace targeting and show/hide animation. [XDG GlobalShortcuts
portal](https://flatpak.github.io/xdg-desktop-portal/docs/doc-org.freedesktop.portal.GlobalShortcuts.html),
[Guake quick access and multi-monitor behavior](https://guake.github.io/).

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

Saved multi-window sets now perform one read-only availability check for each
multiplexer provider represented in the set. The review identifies each
unavailable or unverified target on its pane row. Restore is tied to that exact
set revision and target snapshot; a changed snapshot requires a fresh review.
After accepting the fallback, only the stale attachment is converted into a
fresh local shell, while other saved targets keep their requested behavior.
Coverage includes stale tmux and Zellij targets in separate windows and rejects
a changed review token before any windows open. Provider interruption stress,
geometry qualification and broader grouped-recovery acceptance remain open.

## Implementation slice: Sixel protocol boundaries

The bounded Sixel adapter initializes registers 0–15 with the RGB values in
DEC's VT340 default color map, starts extended registers black, and implements
private/shared registers and DECSDM. Its default 1024-register capacity,
XTSMGRAPHICS read/set/reset negotiation, and 16-bit shared-palette indices
match xterm's default VT420 identity and register range. Fixed-screen Sixel
uses the terminal formatter to replay the glyph at the saved last-column cursor
and re-arm an existing pending-wrap state because libghostty-vt exposes a
getter but no direct setter. The replay is restored relative to DEC origin,
horizontal and vertical margins. Local regression tests cover ordinary wrap,
wrap-driven scrolling at the active bottom margin, and Sixel scrolling through
the active vertical region. Scrolling-mode images retain their natural raster
height and advance with IND through libghostty-vt's active scrolling region;
DECSDM fixed-screen images retain their natural raster scale, clip at the
viewport edge instead of shrinking to fit, and leave the cursor unchanged. The
XTerm/RLogin `?8452` cursor-to-right mode is tracked, queryable and applied
after the image's last row. Its persisted `sixelScrollsRight` preference and
`?8452` override wrap at the active right margin, resume at the active left
margin, and scroll only the active horizontal and vertical region. Regression
coverage checks all 16 documented VT340 default RGB registers, black extended
registers, the 1023 boundary, and shared-palette recoloring above register 255.
Shared `?1070` reset mode retains register-index
and drawn-pixel data for each native Sixel image; later successful register
definitions, including a palette-only DCS, recolor earlier shared images.
Private-register images remain isolated. Metadata has a separate 64 MiB budget
and follows the native image generation so an overwritten
Kitty image cannot inherit stale Sixel colors. Cross-engine DEC/xterm fixtures
for palette, margin, wrap, resize and image-height interactions remain open.
tmux 3.9 can retain and display Kitty images and convert Sixel to Kitty or text.
Its control-mode `%output` contains new pane output, and `capture-pane` returns
pane text plus optional attributes; kwiNG can therefore reconstruct images
from output observed since control attach, while older retained images remain
unavailable through these APIs. See [tmux image support](https://github.com/tmux/tmux/blob/master/CHANGES),
[control-mode pane output](https://github.com/tmux/tmux/wiki/Control-Mode) and
[capture-pane output](https://libtmux.org/tmux/latest/manual/capture-pane/).
Cross-engine DEC/xterm fixtures for palette, margin, wrap, resize and
image-height interactions remain open. See
[XTerm's `privateColorRegisters` and `sixelScrollsRight` behavior](https://invisible-island.net/xterm/manpage/xterm.html),
the [XTerm control-sequence reference](https://invisible-island.net/xterm/ctlseqs/ctlseqs.html),
and DEC's [VT340 default color map](https://bitsavers.org/pdf/dec/terminal/vt340/EK-VT3XX-GP-001_VT330_VT340_Graphics_Programming_Mar87.pdf#page=49).

## Implementation slice: shell command timeline

The timeline accepts OSC 133 and OSC 633 lifecycle markers, including OSC 633 E
command text with the protocol's escaped delimiter/control representation. It
recognizes semantic OSC 133 A/N/P prompt forms, retains the bounded set of
prompt kinds seen for each result and its shell association ID, and only starts
results from the initial prompt kind. Mismatched nested-shell IDs cannot
consume a pending prompt or finish a different shell's result. The built-in
snippets continue to emit the portable basic marker forms.
Command text is a separate opt-in capped at 4 KiB per result; output is a
separate opt-in capped at 32 KiB. At most 32 in-memory results are kept. Search
matches command text and labels, selected commands can be copied or inserted as
unsubmitted drafts, and prompt navigation moves between shell-marked commands.
Completed captured output can be previewed or copied as text from its selected
history entry; graphics and exact visual formatting are not restored. The terminal
can select the latest marked command output as a native screen range; associating
every retained timeline entry with an independently navigable grid range remains
open.
Reviewed temporary setup is available for Bash, Zsh, Fish, PowerShell, Nushell
and Elvish. Nushell's native OSC 133/633 integration is enabled by default, with
OSC 7 enabled by default on non-Windows. Elvish exception status remains unknown
because its hook does not provide a portable numeric exit code. Local
working-directory provenance accepts OSC 7 file URLs and Windows
Terminal/ConEmu OSC 9;9 filesystem paths at their observed stream position,
including quoted paths and BEL/ST terminators. Current-directory history scope
uses the latest valid shell report when available and otherwise follows kwiNG's
current local directory; remote OSC 7 URLs remain distinct inert context. Shell
matrix coverage, historical command-range anchors and verified status provenance
remain open. Active terminal recordings may separately preserve shell integration
data.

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

## Implementation slice: ordered output-watch actions

iTerm2 triggers combine text matches or session events with actions and capture
substitutions. kwiNG now lets a user order up to eight bounded output or event
watches. Event sources cover prompt marks, command completion/failure, bounded
OSC identifier/payload events, directory and SSH identity changes, foreground
jobs, long-running commands, idle/activity, bell, terminal notifications,
progress-bar appearance/disappearance, kwiNG session variables, and OSC 1337
`SetUserVar` updates. The shared OSC 1337 encoding covers both iTerm2 and
WezTerm user-variable events. OSC event filters match the identifier and
expose the payload as an action substitution. DCS, APC, PM and SOS control
strings are matched as bounded, valid UTF-8 `FAMILY:payload` data; sequences
over 4 KiB or canceled before ST are ignored. Per PTY batch, at most 64 OSC and
control-string events are surfaced.
Command and prompt events rely on shell integration marks; command-finished and
command-failed filters support success, known failure, unknown status and exact
exit codes while retaining bounded regex filters. Long-running command thresholds
use tracked command duration and can filter by the foreground command name or
explicitly captured command text. Actions include templated attention
notification, pane title, tab status and tab color; terminal bell; named mark;
session-local variable; session-local captured output or event data; text
prepared for a visible review before it can be inserted into the current
terminal input without Enter; a Run Command action that submits a user-authored
bounded command to the exact matching pane with Enter; escaped byte injection
into the matching session's input stream; normal and silent coprocess actions that forward bounded PTY bytes to one pane-local process and return its stdout through guarded input; regex hyperlinks that bind visible matched text
to a bounded HTTP(S) URL template; and regex annotations that attach a bounded
note and exact match to the captured output line. Annotations appear in the
watch review list and revision-bound export. Hyperlinks follow current screen
rows, reuse explicit link activation and clear with private mode or session end.
Regex text watches can highlight only the match or its visible logical line in
a selected color; overlays follow current screen rows and clear with private
mode or session end. A regex-only Change Style action can override the matched
text's foreground or background and toggle bold, italic, underline or strike.
Its strict semicolon-separated definition is capped at 256 characters, uses
six-digit RGB colors, and leaves unspecified attributes unchanged. Styled
regions follow visible screen rows and share the bounded visual-effect cleanup
path. Captures can be copied, sent through the same
reviewed input path, or exported as a local text file after reviewing a
revision-bound preview. Regex filters and substitutions are bounded; Stop
Processing suppresses lower-priority actions for the same event or incoming
output batch. Recipes save definitions only. Runtime values, pending reviewed
text and the 32-entry capture list clear on private mode and session end.
Variable Changed uses variable:name-regex;value:value-regex, with {0} for new value and {1} for variable name, while existing combined-regex filters remain compatible. Remaining gaps include other shell-variable protocols and broader profile checkbox coverage. Workgroup layout and companion lifecycle are implemented with per-session presets and commands, Regular, Diff and Code Review modes, prompt gating, exact command preview, reusable named prompts, remembered model selection, shell-quoted prompt/model expansion, an owner-only local system-prompt file, and a Claude Code settings JSON file with session-bound clipping permissions, plus previous/next, numbered and optional per-peer shortcuts. The local Git Navigator adds branch/status refresh with Copy Branch, selectable Git bases, changed-file navigation, per-session Previous File, Next File and Refresh shortcuts, plus a previewed, shell-quoted per-file command on the main session and each companion. SSH/container AI Usage support and SSH/container Git navigation, other provider-specific Code Review settings formats and SSH Code Review prompt/settings-file delivery, SSH/container idle detection for Auto-Request Review When Idle, SSH/tmux clipping delivery, tmux support, restart recovery and exact SSH transport/auth reuse remain open.
**Inject Data** accepts UTF-8 literals, \a, \b, \e, \n, \r, \t, \xNN, \\, and
\0 through \9 capture substitutions. Expanded input is limited to 1 KiB and
goes through the per-session interactive-input path, so read-only panes reject
it and active input buffering stores the exact bytes under the existing 64 KiB
cap. Private panes cannot run watches. Set Named Mark expands captures into a valid name of at most 100 characters and creates a pane-local mark at the active terminal position. Regex Fold to Named Mark collapses styled retained scrollback from the closest preceding same-name mark up to the matched line, which stays visible; clicking or selecting the summary expands it. Cursor-motion output is skipped because its exact row cannot be trusted.
Change Style maps to bounded screen-aware foreground, background and
text-attribute overrides for visible matched cells. Show Alert maps to a local
bounded queue of user-authored messages. Live-pane alerts close on privacy or
pane removal; session-ended alerts remain one-shot. Open Password
Manager maps to the regex-only **Open credential
vault** action: it accepts an optional static exact saved label, opens the
existing vault review flow, and requires a private fixed target plus explicit
authentication and paste confirmation. The trigger cannot expand captures into
labels or send a credential itself. Set Profile Setting maps to pane-local On/Off
controls for program marks, command failure/completion alerts, activity/silence
monitors, read-only input, and text-watch inspection during alternate-screen apps,
without changing the saved preset. It also maps all seven desktop-notification
filters (bell, activity, silence, output watch, process exit, command failure and
command completion) and focused-pane delivery to per-session overrides that fall
back to saved application settings until set. Privacy clears these overrides.
Event watches continue while alternate-screen text watches are off; other profile
checkbox settings remain open. Run Command submits a bounded user-authored template to the exact
matching live pane with Enter; control-bearing captures are refused, and private,
read-only and finished targets cannot receive the command. Other listed actions
remain explicit K41 gaps until kwiNG has a reviewed equivalent or the register
documents why a capability is intentionally outside the product. [iTerm2 Triggers](https://iterm2.com/documentation-triggers.html)
documents the event and action catalog; [iTerm2 Proprietary Escape Codes](https://iterm2.com/documentation-escape-codes.html)
documents OSC 1337 user-variable updates.

iTerm2's **Report Directory** trigger action takes a value from a text match and
updates the session's current directory. kwiNG accepts a bounded regex template
for either an existing absolute local directory or an absolute remote path in a
verified SSH session. Remote paths are validated and retained as inert
`file://host/path` context; they never become local filesystem paths. Both forms
emit the normal directory-changed event. Relative paths, invalid URLs and local
files or missing directories are ignored. A later native working-directory
report takes precedence, and privacy or a changed SSH host clears remote context.

iTerm2's **Report User & Host** action accepts a full `user@host` value, only a
user as `user@`, or only a host as `@host`. kwiNG validates these parts and stores
them in session variables `reported.ssh.user` and `reported.ssh.host`, emitting
the existing user/host change events when each part changes. The report does not
change SSH process metadata, connection routing or authentication identity.

iTerm2's **Prompt Detected** action marks where a shell prompt begins so the
terminal can navigate semantic prompt boundaries. kwiNG's regex-only **Report
Prompt Detected** action emits the existing app-level prompt event and adds a
local OSC 133 semantic prompt boundary at the terminal cursor from an Instant
regex when the shell has not supplied native prompt markers. The action repeats
on each match, native markers remain authoritative, and the synthetic marker is
never sent to the shell.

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

## Implementation slice: Quick Select batch joiners

kitty's hints support multi-selection with space, newline, empty, JSON and
automatic joiners, plus an index that selects one value from the collected
matches. kwiNG Quick Select now offers those joiners with its existing comma
option and 64-target bound. Automatic uses spaces when every target is a word,
URL, IP address or hash; paths, file-and-line targets and custom matches use
line breaks. **Use one target** exposes a one-based screen-order position.
Copy remains bounded to 1 MiB and insert to 256 KiB through the normal guarded
paste path, which never sends Enter. The custom executable matcher and
configurable hint alphabet are covered in later slices. Kitty-native callback
objects remain an extensibility difference. [kitty Hints](https://sw.kovidgoyal.net/kitty/kittens/hints/)
documents the modes, separator rules and index-based selection.

### Implementation slice: Quick Select target-type filters

kitty hints can be launched in modes for URLs, paths, file locations, IPs,
hashes, words, regexes and terminal hyperlinks. kwiNG now offers a target-type
filter in the Quick Select dialog for URLs and hyperlinks, paths, file-and-line
locations, IP addresses, numbers, hashes, words and custom patterns. The
selection label and existing copy, open and reviewed insert actions stay tied
to the filtered visible candidate set. Text search and keyboard-hint matching
work inside the chosen type; Enter and uppercase-hint handling cannot select a
candidate hidden by that filter. Headless coverage checks the supported kinds
and the filter predicate. [kitty Hints](https://sw.kovidgoyal.net/kitty/kittens/hints/)
documents the typed matching modes.

### Implementation slice: Quick Select named regex targets

kitty's custom regex mode can select one numbered capture group instead of the
whole regular-expression match and pass named groups to a configured program.
kwiNG now supports a named `target` capture group in each configured Quick
Select pattern. The captured cell range and captured text become the candidate;
patterns without that group still use the full match. Empty captures are
ignored, and the existing bounded regex scan and overlap checks still apply.
Headless coverage checks group-only selection, empty captures, full-match
fallback and the mapped terminal selection. [kitty Hints regex options and
custom processing](https://sw.kovidgoyal.net/kitty/kittens/hints/) document
capture selection and custom actions.

### Implementation slice: Quick Select hint offsets

kitty exposes a nonnegative offset for its keyboard hint numbering and a
prefix-free mode. kwiNG now lets users set a zero-based starting offset in
Appearance settings, from 0 to 999,999. Its fixed-width label generation
accounts for both the offset and candidate count, so wrapping into another
alphabet position does not create a label that prefixes another one. The
default remains zero to preserve existing labels. Settings and generated-label
regressions cover persistence, reset, boundary crossings and negative-input
clamping. [kitty Hints](https://sw.kovidgoyal.net/kitty/kittens/hints/)
documents `--hints-offset`, `--prefix-free` and alphabet behavior.

### Implementation slice: Quick Select compiler locations

Compiler and runtime traces use more than the `path:line[:column]` format.
kwiNG now recognizes MSVC-style `path(line[,column])` locations, including
paths with spaces, and .NET `path:line N` frames alongside the existing quoted
locations and Python `File "path", line N` tracebacks. The editor review parser
preserves line and column values before resolving the path. The existing
review still canonicalizes local paths and refuses private, SSH and container
sessions. Headless regression coverage checks target extraction and parsing
for MSVC, .NET, Python and colon-separated references. Microsoft documents
parenthesized source locations in [MSVC diagnostics](https://learn.microsoft.com/en-us/cpp/c-language/translation-diagnostics?view=msvc-170)
and [full-path diagnostics](https://learn.microsoft.com/en-us/cpp/build/reference/fc-full-path-of-source-code-file-in-diagnostics?view=msvc-180).
Python documents formatted file and line traceback entries in its
[traceback module](https://docs.python.org/3/library/traceback.html), and
.NET documents stack frames as `in FileName :line LineNumber` in
[Environment.StackTrace](https://learn.microsoft.com/en-us/dotnet/api/system.environment.stacktrace).

### Implementation slice: Quick Select numbers

WezTerm lists numbers among its built-in Quick Select targets. kwiNG now
recognizes standalone signed integers, decimal values and exponent-form values.
IPv4 addresses, file-and-line matches and hashes keep their more specific
candidate types, and automatic batch joining treats number targets as
space-separated. Headless coverage checks all three numeric forms and verifies
that IPv4 and hexadecimal hash targets remain intact. [WezTerm Quick Select](https://wezterm.org/quickselect.html)
documents its built-in number matching.

### Implementation slice: Quick Select terminal hyperlinks

kitty's hints can target terminal-provided hyperlinks as a distinct mode.
kwiNG Quick Select now includes visible OSC 8 link labels and carries each
validated destination into the existing explicit **Open Link** action. The
candidate uses the same visible-cell bounds and frame revision checks as other
hints. It takes precedence over regex matches that overlap its label, so a
custom pattern cannot replace the actual terminal-provided destination. A
headless terminal test covers selection of a labeled link and its destination.
[kitty Hints](https://sw.kovidgoyal.net/kitty/kittens/hints/) documents the
hyperlink mode and configurable hint processing.

### Implementation slice: Quick Select uppercase hints

WezTerm copies when a Quick Select hint is typed and copies plus pastes when
its full uppercase form is typed. kwiNG now accepts that full uppercase form
as a one-target copy-and-insert action through the current pane's normal paste
policy. Exact configured hint labels remain copy-only, partial text filters
cannot insert, and read-only panes keep the copied target without attempting
terminal input. Headless coverage checks full labels, multi-character labels,
partial input, mixed case, digit-bearing labels, and case-colliding alphabets.
[WezTerm Quick Select](https://wezterm.org/quickselect.html) documents the
uppercase behavior.

### Implementation slice: reviewed Quick Select actions

kitty Hints can pass selected regex captures to configurable processing
programs. kwiNG now supports up to 16 named Quick Select actions: reviewed
HTTP(S) URL templates or configured external programs. URL actions percent-
encode the selected target. Program actions pass it as one argument through
an explicit argument vector without invoking a shell. Both show the selected
text and resolved destination or program arguments for review, then recheck
the terminal frame and saved action before execution. Invalid schemes,
credentials, hosts, templates, names, duplicate actions and command argument
templates are rejected. Headless regression coverage checks URL encoding,
CRLF lists, command argument boundaries, clipboard destination parsing, buffer
limits and privacy clearing, persistence and legacy migration.
Quick Select also supports kitty's clipboard destinations: `clipboard:standard`
copies to the system clipboard, `clipboard:primary` copies to the platform
primary selection when available, and `buffer:NAME` saves a selected target to
a named in-memory buffer. Buffer names use ASCII letters, numbers, hyphens and
underscores; up to 16 buffers are retained, with 32,768 characters per buffer
and 256 KiB total UTF-8 data. Existing contents are replaced only after the
action review identifies that destination. Buffers can be searched and pasted
through kwiNG's normal paste review, and are cleared when entering a private
pane. Batch selection can copy to the system clipboard or primary selection
and insert through the guarded paste path. **Use Multiple Actions** lets a user
choose several configured actions for one target, reviews each resolved URL,
destination or direct command argument, then runs them in settings order after
rechecking the target frame and action definitions. A failure after earlier
actions reports that those effects remain. A selected batch can also be saved
to a named buffer after reviewing the exact joined text and buffer name.
Remaining kitty gaps include Python callbacks that replace matching and
processing behavior.
[kitty Hints](https://sw.kovidgoyal.net/kitty/kittens/hints/) documents the
special paste, standard and primary clipboard destinations, named buffers,
multiple programs, named regex captures and custom processing scripts.

## Remaining research queue

This first pass is not the 141-profile inventory. Continue with exact releases,
platform editions, plugins and official docs for Terminal.app, xterm, Hyper,
Terminator, Tilix, GNOME Console, PowerShell/Windows shell workflows, OpenSSH
clients, serial consoles, additional IDE terminals, and mobile clients. Recover
the prior profile matrix if available; otherwise reconcile identities, add each
behavior with a unique requirement ID, and publish verified/missing/blocked
counts by platform as required by the full-scope plan.


### Implementation slice: Quick Select named capture actions

kitty Hints lets a user replace its matching and selected-result handlers with
Python code. kwiNG now keeps each custom regex named capture in a bounded map
and can expand `{{group:name}}` in reviewed HTTP(S) URL templates and direct
command arguments. Command arguments remain separate argv values and are never
passed through a shell; URL captures are percent-encoded, missing capture names
refuse resolution, and expansions are size-limited. The existing `{{target}}`
placeholder is still required exactly once.

This established capture-aware actions. The following matcher slice adds a
bounded executable replacement for custom matching while tracking kitty-native
in-process callback objects as a separate extensibility difference.


### Implementation slice: Quick Select joined-batch actions

The selected-target menu now offers **Run Actions on Selected…** for up to 64
visible hints. kwiNG joins targets using the existing reviewed separator, index
and trailing-space settings, joins a named capture only when every selected
target provides it, and previews the resolved HTTP(S) destination or direct
argument vector. The user can choose several compatible actions; each runs once
against the joined values in settings order after the terminal candidates,
capture values and complete action definitions are checked again. Actions that
require a named capture missing from any target are omitted from that batch
review. A later failure reports how many earlier effects completed.


### Implementation slice: Quick Select custom matcher scripts

kitty lets a Python customization replace its visible-text matcher and attach
JSON-serializable per-match data. kwiNG now runs a configured executable
asynchronously when Quick Select opens. It receives the visible screen text in a
versioned JSON request and returns end-exclusive Unicode-scalar ranges, string
captures and bounded JSON metadata. kwiNG maps those ranges back to the current
terminal frame and feeds captures and metadata into existing reviewed actions.
The direct executable has a two-second limit and 512 KiB input/output bounds;
private and privileged panes are excluded, and results are rejected if the
frame changes before matching or review. See
[the matcher protocol](quick-select-custom-matchers.md).

The remaining difference is kitty's in-process Python context: kwiNG matchers
receive visible text and return ranges and data, while kitty callbacks can
access kitty-specific objects such as its window manager. kwiNG actions receive
selected-match JSON in a separate configured executable.


### Implementation slice: live full-history search

Find Across Panes now cancels stale results immediately and starts a refreshed
search 250 ms after the query or search filters change. Pressing Enter or
choosing **Search** starts the current query immediately. Smart case is on by
default: uppercase query letters enable case-sensitive matching, with separate
controls to force matching or disable smart case. The headless Qt regression
types without pressing Enter, verifies live filter changes and checks that a
mixed-case query finds the exact pane. Million-line responsiveness and native
mixed-script and reflow qualification remain open.

The mapped-history scanner now uses its elapsed-time UI slice without an
additional 64-row cap. A headless regression searches a 100,000-row retained
history while an independent heartbeat timer runs; million-line throughput
still requires the private runner result and broader qualification.


### Implementation slice: cursor, scrollback and title policy in launch presets

Windows Terminal exposes profile-level suppression of application title-change
messages. iTerm2's similarly named option controls replies to requests for the
current window title, a separate protocol behavior. kwiNG presets now control
both independently: title-change policy can inherit, allow, or ignore changes;
title reporting can inherit, allow, or suppress CSI 21 t requests. Allowed
replies use OSC l with a sanitized title, and private panes do not answer.
Konsole and the same profile systems also expose terminal appearance settings.
kwiNG launch presets store block, beam or underline cursor shape and an
independent On, Off or Follow application setting for blink. They also set
scrollback to the application limit, disabled, unlimited, or a chosen cap up to
100,000 lines, and choose whether terminal programs may change the visible
title. The title policy can inherit the application default, allow changes, or
ignore them. Output-watch per-session permission overrides the preset policy.
The settings apply when a pane selects the preset and update live after preset
edits; title updates suppressed by a new policy are cleared immediately. KPart's
effective history properties include the selected scrollback policy. Local
KConfig and portable preset JSON version 8 carry both title policies and
scrollback; older documents retain the prior application-default behavior.
Encrypted profile sync merges each policy independently. The preset editor and
review dialog show the choices.
[iTerm2 Terminal Profile Preferences](https://iterm2.com/documentation-preferences-profiles-terminal.html),
[Konsole profiles](https://docs.kde.org/stable_kf6/en/konsole/konsole/profiles.html),
[Windows Terminal advanced profile settings](https://learn.microsoft.com/en-us/windows/terminal/customize-settings/profile-advanced),
[XTerm control sequences](https://invisible-island.net/xterm/ctlseqs/ctlseqs.html)

### January 1 Per-preset terminal interaction controls

Ghostty exposes scrollbar visibility, bold-text color, and modifier-gated URL
activation through profile configuration; kitty exposes copy-on-select and
modifier-aware link opening. kwiNG carries its existing scrollbar, bell, bold,
Sixel, paste-confirmation, selection-copy and link-safety controls into launch
presets, with application-default inheritance, live updates, reviewed portable
transfer and independent encrypted sync merges. Output Watch per-pane values
take precedence where available, and privilege-boundary panes keep multiline
paste confirmation enabled. [Ghostty configuration reference](https://ghostty.org/docs/config/reference),
[kitty configuration reference](https://sw.kovidgoyal.net/kitty/conf/),
[iTerm2 terminal profile settings](https://iterm2.com/documentation-preferences-profiles-terminal.html)
