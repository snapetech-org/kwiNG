<!-- SPDX-FileCopyrightText: 2026 SnapeTech contributors
     SPDX-License-Identifier: CC0-1.0 -->

# Workspace tools

Start with **Find an Action** (Ctrl+Shift+P). Search the action's name, group or shortcut. The palette reuses the menu actions and their safety checks. The application menu and menu bar group commands by task.

For a guide to keyboard use and assistive technology, see
[Accessibility and discoverability](accessibility.md). The
[documentation index](index.md) links all current guides.

## Contents

- [Search and pane privacy](#search-and-pane-privacy)
- [Workspace layouts](#workspace-layouts)
- [Runbooks and shortcut conflicts](#runbooks-and-shortcut-conflicts)
- [Keyboard and accessibility](#keyboard-and-accessibility)
- [Tabs and quick terminal](#tabs-and-quick-terminal)
- [Connection and console providers](#connection-and-console-providers)
- [Integrated remote tools](#integrated-remote-tools)
- [Output, local files and portability](#output-local-files-and-portability)
- [Data](#data)
- [Native credentials and team workflows](#native-credentials-and-team-workflows)
- [Continuous encrypted profile synchronization](#continuous-encrypted-profile-synchronization)
  - [Account-wide HTTPS sync and device recovery](#account-wide-https-sync-and-device-recovery)
- [Projects, Consoles & Extensions](#projects-consoles-extensions)
- [Secure Session Sharing](#secure-session-sharing)
- [Managed tunnel reconnection](#managed-tunnel-reconnection)
- [Multiplexers and programmable extensions](#multiplexers-and-programmable-extensions)
  - [Resume after restarting](#resume-after-restarting)
  - [Cloud account and resource explorer](#cloud-account-and-resource-explorer)
  - [Native serial providers and additional remote editor transports](#native-serial-providers-and-additional-remote-editor-transports)
  - [Graphical recording playback and sharing controls](#graphical-recording-playback-and-sharing-controls)
  - [Optional embedded official web consoles](#optional-embedded-official-web-consoles)
  - [Offline troubleshooting](#offline-troubleshooting)
  - [Portable reviewed workflows](#portable-reviewed-workflows)
  - [Legacy inline graphics in native terminal panes](#legacy-inline-graphics-in-native-terminal-panes)

| Menu | What you can do |
| --- | --- |
| File | Open tabs and windows, choose presets, manage workspaces and layouts, browse local files, save output, or close a tab. |
| Edit | Copy, paste, draft commands, select text, toggle read-only mode, or search history. |
| View | Change zoom, full screen, Focus Mode, or tab bar visibility, and inspect session or local system details. |
| Tabs | Duplicate, find, organize, move, or detach tabs. |
| Panes | Split or duplicate, find, resize, or detach panes, group input, or turn on private mode. |
| Output | Review recordings, command and attention histories, prompts, marks and watches; monitor activity; clear history; or reset the terminal. |
| Tools | Connect over SSH, manage tunnels, inspect remote files and systems, or use console, project, sharing, and workflow tools. |
| Settings | Configure the terminal, notifications, SSH key agent, or credential vault. |
| Help | Open Getting Started or workspace tools help, report an issue, or view About. |

## Search and pane privacy

- **Find a Pane** searches titles, hosts and directories in the current window.
- **Duplicate Pane** opens a fresh pane using the current launch preset and working-directory context, then focuses it. It does not copy the running process or shell-modified environment. The action is unavailable in a private pane so a private pane is not silently turned into a regular pane.
- **Session Details** shows the current process, profile, reported directory, grid and local SSH-client metadata. That does not verify the remote server's identity.
- **Find Across Panes** defaults to all windows and full retained history. Choose this window, or the smaller recent-output snapshot. Full history supports literal and regular-expression queries, Unicode case and whole-word filters, soft-wrapped logical lines, and preview with exact numbered matches. Select a marked command output range (1 for latest, 2 for previous, up to 100 independently per pane) if shell integration supplied the required marks; unmarked leading history is never substituted. Private and alternate-screen panes are excluded; geometry and incoming output invalidate stale matches. Size, regex and range limits are reported. No query or match is saved or transmitted.
- **Private Workspace Pane** excludes the marked pane from workspace output searches, saved layouts, group paste and the desktop automation interface. It also stops active recordings and removes this pane’s in-memory bookmarks, output rules, and command timeline. Previously saved recordings remain until deleted. The marker is not a general privacy guarantee: direct user actions, the running shell, clipboard and terminal process retain their normal behavior.
- **Monitor Next Activity** and **Monitor Next Period of Silence** disarm after one event. The normal monitor actions remain continuous.
- **Send Text to Selected Panes** starts with no recipients. Local paste and reviewed submit accept only non-private, non-busy interactive shells with verified idle foreground state. Paste sends one line without Enter; **Review and Submit** opens a second review before sending a command and Enter. **Start Live Broadcast** opens a separate recipient review; after confirmation, every key is sent immediately using each pane's keyboard mode. Pause to exclude a checked pane, resume to the remaining recipients, or stop with Escape or **Stop Broadcast Now**. Every key refreshes and rechecks recipient identity, privacy, foreground process, and revision; drift stops delivery before the next key. Enter and control/alt/meta shortcuts are delivered to the reviewed set and then end broadcast before another key can reach a running command or foreground program. SSH sessions require **Allow reviewed SSH sessions in live broadcast** and a second review with the configured account, host, and port. The preview does not verify the connected server's identity or expose a verified remote working directory. Remote foreground commands cannot be inspected; a key may answer a password prompt or control a remote program. Private and read-only panes stay excluded. Never use group input for passwords or secrets.

## Workspace layouts

**Workspaces** saves this window's arrangement by name. Select a workspace to
inspect its intended fresh local shells. Accept listed fallback paths, presets
and former remote/container panes only when that is what you intend. Opening
adds new tabs; it does not replace current tabs or replay previous commands.
Customize panes to enter replacement directories, choose existing presets, or
skip panes; review the resulting layout before opening. Import and export
portable saved layouts separately from launching them. A quick saved layout
remains available. A marked private pane prevents saving the window.

Choose **Manage Multi-window Sets…** to save all open regular terminal windows
under one name. A set records each window's tab and split layout, selected tab
and pane, normal size and position, and whether it was maximized or full
screen. The quick terminal is excluded. Review every saved pane and any missing
directory or preset before opening the set. **Open New Windows** creates one
new window per saved window and keeps existing windows open. Restored panes are
fresh local shells; commands, processes, terminal output and remote connections
are not resumed. Window placement and screen selection are best effort because
some desktop compositors restrict application-controlled positioning. Set
removal requires a second confirmation, and a changed saved revision must be
reviewed again.

To rearrange panes that are already running, open **Panes → Arrange Panes** and
choose columns, rows, grid, main-left or main-top. These arrangements only change
the split tree: each shell keeps its process, working directory, profile,
scrollback and pane identity. Main-left and main-top give the focused pane the
larger region and arrange the other panes along the opposite axis. **Undo Pane
Layout Change** and **Redo Pane Layout Change** reverse up to 64 recent
arrangements, equalize operations, divider edits and same-tab moves. They restore
the same pane sessions. Creating or closing a pane, or transferring one to
another tab or window, clears this history so undo never recreates or kills a
shell. These actions can also be assigned in the action editor or a custom
keyboard mode. Choose **Save Pane Layout as Template** to save the current split
tree and divider ratios under a name. **Saved Pane Layouts** applies a template
to the current tab when its pane count matches; every live shell stays in place
and only the layout changes. The template manager can overwrite or remove saved
entries.

Choose **Panes → Stack Panes** to show one existing pane at a time beneath an
accessible, horizontally scrollable pane-title strip. Selecting a title or
cycling pane focus reveals that session; every other shell keeps running.
Stacked presentation is included in saved workspaces and crash checkpoints.
Older version-1 workspace files open in split view.

Use **Float Pane** in a pane header, the pane menu or the action palette to
lift the focused live pane above its tiled slot. Drag its title bar to move it
and its lower-right handle to resize it. **Tile Pane** returns it to the same
slot. **Show or Hide Floating Panes** hides unpinned floats while their shells
keep running; **Pin Floating Pane** keeps the focused float visible during that
hide. Use the **Floating Stack** button in a floating pane header to stack it
with another live floating pane, merge stacks, bring a member forward, or remove
the current pane from its stack. Stack members share their position and size;
independent stacks can move separately. Saved templates and version-4 workspace
and recovery files preserve floating geometry, pin state, and stack membership.
Version-1 through version-3 workspace files remain readable. For keyboard
control, find **Move Floating Pane** and **Resize
Floating Pane** actions in the palette or assign their directional actions in a
custom keyboard mode. Each move or resize changes the position or size by a
bounded five percent step and participates in pane-layout undo and redo.

Use **Switch Workspace** on a saved set to open its layout as a new running
group and hide the currently visible group. **Open New Windows** remains
available when you want both groups visible. Hidden groups keep their original
terminal sessions and processes alive; choose the **running workspace** entry
in the same picker to reveal those exact windows again. Switching never
restarts a shell that is already running. Private panes stay in their live
window and are omitted from the live review. Closing a hidden window still
closes its sessions normally. **Switch to Previous Workspace** toggles between
the two most recently active groups and can be assigned a keyboard shortcut.

Each open window also keeps a small rolling crash checkpoint. Up to 16 stale
checkpoints are retained, with the oldest removed when another is needed. If the
process exits without closing normally, a checkpoint appears as **Recovered
workspace** in the workspace picker. Review missing paths and presets, then open
fresh local shells or discard it. Checkpoints store layout, directory, preset and title
metadata only; they never store commands, terminal output, process state,
secrets or a private pane. A private pane immediately deletes that window's
checkpoint. Cleanly closed windows remove their checkpoint. When two or more
regular terminal windows are open, kwiNG also keeps one bounded grouped
checkpoint with each window's geometry, state and layout. After an unclean
exit, **Manage Multi-window Sets…** lists it as a recovered window set. Review
all panes and restore them together into fresh local shells, or discard the
checkpoint. A private pane in any regular window disables the grouped
checkpoint; the quick terminal is excluded. Clean shutdown removes it. Neither
recovery mode resumes commands, processes, output or remote sessions, and
window placement remains compositor-dependent. After a successful grouped
restore, the matching per-window checkpoints are removed to avoid duplicate
recovery entries. Live workspace switching preserves already-running terminal
windows and lets you return to hidden groups. Persistent multiplexer
reattachment remains unavailable.

When reviewing a hidden **running workspace**, select **Preview Recent
Output…** on a pane to inspect up to 8,192 characters of its recent retained
text. Only one pane preview is shown at a time. The preview can contain
sensitive output, so kwiNG requests it only when selected; private panes and
alternate screens are unavailable. Preview text is cleared when the dialog
closes, is not copied or saved, and the hidden pane continues running without
input.

Use **Export Template…** on a saved set to write a portable multi-window JSON
file. It carries the window, tab and split layouts, pane directories and
profile references, but leaves screen positions and window state on the source
machine. **Import Template…** reviews every window and pane before saving it
under the name above. Import never opens shells. If that name already exists,
select **Replace the existing saved set**; missing paths and profiles are
reviewed again when you later open the imported set. The importer strips
unknown layout fields and rejects malformed, oversized or symlinked files.

In **Behavior**, enable **Restore last saved workspace when kwiNG starts** to
open the most recently saved quick layout in the initial window. This starts
fresh shells from the saved profiles and directories; it does not restore
processes, terminal output or shell state. Private panes cannot be saved. If a
saved directory or profile is no longer available, startup uses the default
shell instead. Explicit command, preset and working-directory launches take
precedence over workspace restore.

## Runbooks and shortcut conflicts

**Draft Command** holds editable text until you explicitly copy or paste it.
Filter saved snippet names in the selector with a temporary case-insensitive search.
The destination is pinned when the dialog opens; switching or closing it
invalidates the paste. No Enter is added. Existing multiline text may execute
commands in programs without bracketed paste. Save only reusable text, never
secrets; snippets are stored locally. Use `{{name}}` or `{{name:arg}}` for a
POSIX argument, `:host` and `:path` for quoted values of those kinds, `:int` or
`:port` for validated numbers, `:powershell` for a PowerShell single-quoted
literal, `:secret` for a masked ephemeral value, or `:raw` for explicit
unquoted input. A secret field can load a selected OS-vault label while its
target is a running private pane; loading does not paste anything. Review the
label, reveal the exact command separately, then paste it explicitly. Secret
templates are not copied to the clipboard or saved with values. Repeated names
share a value; conflicting types are rejected. For literal braces in other
languages, choose the literal-braces option. Quoting does not validate a
command or its options. A shell can still echo or store pasted values. Copy
Only does not send text to a terminal.

From **Draft Command → Edit macros…**, author and reorder up to 16 draft,
clipboard, note, local command or delay steps. Choose **Run Macros and
Runbooks…** from Edit, the action palette, or Draft Command to review a
saved recipe's exact shell and working directory (type a path or browse for a
local folder), then create/resume a checkpoint. Named runbooks also appear in
the searchable action palette. Pin a name with the bookmark button or Alt+P;
the pin stores a hash of the name, not a command. Opening a named result
selects the reviewed revision and never starts it.

- A command runs in a separate held local terminal using the displayed POSIX
  shell or PowerShell executable. It runs the literal saved script and advances only on the actual successful process exit.
  Command steps can declare up to eight shared non-secret typed inputs using
  `NAME:type` in Step execution options (text, integer, boolean, absolute path).
  Review runtime values before opening the journal. The command reads only
  its declared values through `KWI_INPUT_NAME` environment variables, e.g.
  `"$KWI_INPUT_TARGET"` in POSIX sh or `$env:KWI_INPUT_TARGET` in PowerShell.
  Reserved input variables inherited from the desktop process are removed before
  applying the reviewed bindings. A Flatpak host-only environment unknown to
  the desktop process is not a clean-room shell environment.
  Values are never interpolated into executable text. Treat values as data;
  never eval them. They may be visible to child processes or command output.
- In **Step execution options**, enable explicit prerequisites to convert an
  existing linear recipe to a graph with the same order. Edit which steps must
  complete before the selected step. Save rejects duplicate or missing IDs,
  self-dependencies and cycles. Default execution is deterministic serial topological order. Explicit graph
  recipes support reviewed parallel batches of two to four independent commands
  or delays; each wave completes before the next launches. A manual review or
  unsatisfied dependency forms a barrier. Skipping a prerequisite blocks
  its dependents, which must be explicitly skipped before continuing.
- Local commands and optional compensating commands can have a reviewed 1–3600
  second timeout (0 means no automatic stop). A command can explicitly accept
  up to eight exit codes (0–255; defaults to 0) for tools that report a normal
  nonzero result. Actual exit codes remain recorded. Only a recorded exit 0
  is eligible for authored compensation. A timeout stops the owned process
  and enters uncertain recovery, because effects may already have occurred.
- A delay is a whole number of seconds (1–3600). Consecutive reviewed commands
  and delays may run as a sequence. Drafts, literal clipboard actions and notes
  still require individual review; draft execution remains entirely manual.
- Pause new work, inspect individual owned terminals, or explicitly stop all
  active runner-owned processes and delays. Failure or interruption pauses new
  launches while already active work may finish; recovery blocks further execution until the operator
  inspects effects and confirms retry, completion or skip. No automatic replay
  or implicit rollback is attempted, including after a crash.
- Optionally author an exact compensating shell command for each forward
  command. After resolving interrupted or failed effects, **Review rollback…**
  lists compensations in reverse dependency/planned order, only for observed exit-zero
  commands. Manual completion and skipped/failed commands never qualify.
  Confirm to create a compensation checkpoint, then separately confirm its
  execution. The forward checkpoint is retained as evidence and can no longer
  execute; compensation recovery follows the same rules. A compensation is not
  guaranteed to undo every effect, and work without an authored compensation
  remains untouched.
- Progress is atomically saved in the local application-data
  `runbook-progress` directory. It records recipe revision, canonical
  working directory, shell, run identity, attempt count and exit result, not
  script text, terminal output or filled values. A parameterized checkpoint
  stores a run-salted binding digest (not a secret store) and requires the
  same reviewed values on recovery. Parallel checkpoints preserve sparse
  per-step results; in-flight work is treated as uncertain after an interruption.
  Only one runner per recipe
  may hold its checkpoint. A changed recipe, directory or shell cannot resume
  the old checkpoint. An unreadable bounded checkpoint can be archived without
  deleting evidence; unsafe paths and oversized files are refused. Discarding
  a checkpoint never undoes side effects.
- Private and alternate-screen panes cannot start or review execution.
  Switching to another pane pauses a sequence; a current command may finish
  in its own terminal. Closing the dialog pauses future automatic steps.
  Never store credentials in recipes or literal scripts.

In **Settings → Keyboard**, use the route inspector to check the actual
primary and alternative sequences, exact and prefix collisions, and likely
terminal intercepts before saving. On KDE builds it checks registered desktop
shortcuts for the entered sequence and shows the owning component and action.
It flags common system and window-manager combinations, plus defaults such as
tmux Ctrl+B, GNU Screen Ctrl+A and Zellij mode keys, and common shell routes.
These external routes are possibilities: users or desktop environments can
change them, remote foreground programs are not inspected, and most
compositors and operating systems do not expose a complete shortcut registry
to kwiNG. The inspector does not change bindings.

## Keyboard and accessibility

Use **Ctrl+Shift+P** and search **Focus Pane Divider** to move keyboard focus
from the active terminal to its nearest divider. Use the direction arrows shown
by the divider to resize panes; hold **Shift** for larger steps. Tab and
Shift+Tab move among application controls; when the terminal has focus, Tab is
sent to the shell. Icon-only controls expose their action name and show the
same hint on keyboard focus as on pointer hover. Search in the terminal
with Enter for the next result, Shift+Enter for the previous result, and
Escape to close the Find bar. Focus a tab and press Shift+F10 or the Menu key
to open its context menu. Workspace Tools Help returns focus to the terminal
when dismissed. The **Panes** menu and pane context menu include actions to move
the active divider in each direction. See the
[accessibility guide](accessibility.md) for the
expectations and the [native qualification matrix](native-qualification.md#manual-nvda-voiceover-orca)
for screen-reader testing status.

Use **Focus Mode** (Ctrl+F12) to hide kwiNG's tab strip, toolbar, message strip
and application menus while keeping the operating-system window controls and
pane headers. It is independent of Full Screen. Toggle it again with Ctrl+F12
or find it with Ctrl+Shift+P; **Appearance → Start new windows in Focus Mode**
sets the initial mode for newly opened windows.

In Appearance, **Tab width** sets horizontal tabs to **Equal**, **Title length**,
or **Compact**. Equal shares the row evenly; Title length sizes tabs to their
labels and controls; Compact shows inactive tabs by icon and keeps the active
title expanded. The left sidebar uses a consistent width for every tab. **New
tab position** places new tabs after the selected tab or at the end of the row.
**Keep tabs visible in full screen** overrides single-tab auto-hide while the
window is full screen.
**Show the terminal title in the window title bar** displays the active tab's
title; clear it to show the static kwiNG title. **Use acrylic material in the
tab row** makes that row 50% translucent and requests matching desktop blur in
open windows. **Auto-hide the tab bar when only one tab is open** controls
single-tab visibility; clear it to keep the row visible.

In **Manage Presets**, **New tab menu folder** groups a visible preset in a
submenu in both New Tab menus. Use slash-separated paths such as `Work/Build`
for nested folders. Clear the field to return the preset to the top level.
**Move up** and **Move down** change its persistent menu order;
folder submenus follow the first preset assigned to each folder. **Show a
divider before this entry** places a separator at its current menu position.
**New tab menu icon override** changes the menu icon without changing the
preset's profile icon. **Folder icon** sets the shared icon for the selected
preset's folder; presets in that folder use the same icon. Enter a theme icon
name or supported local image path, or clear the field for the default icon.
Add a folder path under **Menu folders** to create an empty folder or nested
folders without assigning a preset. Remove empty leaf folders there; move
assigned presets out and remove child folders first. **Keep empty folder**
keeps the selected folder visible with no entries. **Inline one entry** places
the sole visible item directly in its parent menu. These choices change menu
presentation only; launch settings stay with the preset.

In **Behavior → Confirmations**, **Confirm closing a window with multiple
tabs** asks before closing the window. **Do not ask again** turns off this
confirmation. It is independent of **Confirm quit when a command is running**.
Use **View → Always on Top** or find the action to keep all kwiNG windows
above other desktop windows.

## Tabs and quick terminal

- **Duplicate Tab** opens a fresh tab using the active launch preset, working-directory context and container. It does not clone the current process or its shell-modified environment. The action is unavailable in a private pane.
- **Organize Tabs** shows the current window's tabs by stable identity. Pin or unpin a selected tab, assign a group, explicitly sort by title/group or move focus to the tab. Pinned tabs are protected from individual closure; unpin to close. Pins do not make a window or its processes immortal. The arrangement and groups are stored with saved workspaces.
- **Recently closed** in Organize Tabs holds up to 16 explicitly closed local-shell layouts in this window. Review the directories before reopening with fresh system shells. No prior command, profile environment, remote/container transport or terminal history is replayed. Private panes are excluded; closing the window clears this list.
- **Summon Quick Terminal** creates one compact dedicated terminal window, or activates/minimizes the existing one without replacing its sessions. While kwiNG is running on KDE Plasma, a global shortcut defaults to F12 and can be changed in System Settings → Keyboard → Shortcuts. Behavior settings choose the display for a new window (active window, pointer, or primary display), set its width and height from 30–100% and 20–100% of that display, and optionally hide it after focus leaves. Display and size settings apply when a new quick terminal window is created. To start kwiNG when it is closed, or on another desktop, assign standalone `kwing --summon` in the desktop's global shortcut settings; it cannot be combined with other launch arguments. Closing the window still follows normal terminal-close behavior. X11 places the window at the top on initial creation; Wayland placement and focus are compositor decisions.

## Connection and console providers

The **Connections and Tunnels** dialog saves destination bookmarks, not credentials. Organize saved hosts under slash-separated nested group paths, add tags that work across groups, and search by name, destination, group or tag. Set a group's default username, port or jump-host alias; each host inherits the nearest ancestor's value per field. The dialog shows the effective values and the group path that supplied each one. Saving a selected host stores its group and tags, and connecting that bookmark passes the inherited settings as separate OpenSSH arguments. A portable one-host export includes its metadata and only the relevant ancestor defaults; import reviews destination, tags and group-setting conflicts before applying them.

For a saved host, set an OpenSSH identity file or public-key file, an optional user certificate, and an agent socket override. A public-key file can select its matching key from the agent; choosing an identity file limits authentication to that identity. Blank agent uses the system socket, `SSH_AUTH_SOCK` resolves the inherited environment variable, and `none` disables agent use. kwiNG stores only these local path references and never reads or copies private-key contents. Full and one-host portable exports omit identity, certificate and agent paths; reviewed updates preserve existing local authentication bindings.
Selecting that saved host for the terminal SFTP console, Mosh, or an SSH local/SOCKS tunnel carries the same host-scoped authentication and inherited route defaults into the provider command. The SFTP console maps OpenSSH login and port options to SFTP's `user@host` and `-P` forms; Mosh receives a safely shell-quoted SSH command for its initial authentication hop. The graphical KIO Remote Files browser continues to use its own explicit endpoint and provider authentication.

The dialog indexes literal Host aliases in the user’s `~/.ssh/config` and bounded static Include files and globs. Select an alias and choose **Inspect route** to review the statically resolved destination, account, port, jump route, identity and certificate paths, forwards, and supported transport settings before connecting. Each resolved value identifies the config file and line that won. The review also shows `UserKnownHostsFile`, `GlobalKnownHostsFile` and `HostKeyAlias` values with source locations; choose **Inspect resolved trust file** to carry the reviewed path, route alias, port and host-key alias into the host-key inventory. Default user/global stores are listed for route fields that are not overridden. Safe `UserKnownHostsFile` and `GlobalKnownHostsFile` tokens `%d`, `%h`, `%n`, `%p`, `%r`, `%u` and `%%` resolve from the inspected route and local account; unsupported tokens, environment variables, relative paths and conditional values remain visibly omitted. These trust settings are displayed for manual review and are not transferred into imported sessions. Neither view runs `Match exec` or other command text. System-wide config, unsupported tokens, dynamic includes, hostname canonicalization and conditional Match settings remain outside the static review; the installed client may resolve additional behavior. Refresh the inspection after editing the config, and inspect the full launch preview before importing. kwiNG does not bypass host verification.

Use **Inspect host keys** on the destination to review a selected OpenSSH known-hosts store, or choose a custom file and enter an explicit `HostKeyAlias`. When no route overrides them, the dialog lists every compiled default user and global store reported by the installed OpenSSH client. kwiNG asks `ssh -G` with a temporary empty config, so the inventory does not load user/system config or evaluate its commands. The review shows key type, marker, comment and OpenSSH-compatible SHA256 fingerprint. Removal requires reviewing the current file revision and a second explicit confirmation; kwiNG asks `ssh-keygen -R` to remove all entries for that host and port from that file, and OpenSSH retains its `.old` backup. Removal from a system file may fail when the current user cannot write it. kwiNG never adds or accepts a scanned key. A route review can carry each safe resolved configured user/global path and alias into this inventory; unresolved settings need manual selection.

| Mode | Local provider | Behavior |
|---|---|---|
| SSH terminal | ssh | Open authenticated interactive SSH console. |
| SFTP console | sftp | Interactive file transfer in a terminal; not a graphical file manager. |
| Roaming shell | mosh | Mosh's client and remote server manage roaming. |
| Local port forwarding | ssh | Bind strictly to 127.0.0.1 and forward to the reviewed target host/port. |
| Local SOCKS proxy | ssh | Listen on a reviewed loopback port. |
| Persistent local session | tmux | Discover supported names asynchronously, attach an exact-name session, or explicitly create if missing. |
| Linux serial console | picocom | Connect a recognized serial character device with baud/data/stop/parity/flow selections and the user’s existing permissions. |
| Legacy Telnet | telnet | Explicitly confirm the unencrypted connection before launching the installed client. Prefer SSH for sensitive data. |

Missing programs are shown in the dialog. Install them separately using the operating system's package manager. Mosh requires support on the remote host. Closing an interactive tunnel's client tab stops that process; consult the terminal for provider errors. tmux sessions can outlive a detached client. Serial tools do not request elevated privileges or change device access.

## Integrated remote tools

- **Managed SSH Tunnels** can start an ad hoc forward or a saved recipe. Recipes persist only the name, SSH destination, direction, ports, and reconnect preference; credentials and shell commands are excluded. Save, load, update, remove, and start local, SOCKS, and reverse recipes. Review an OpenSSH config alias to save its supported local, dynamic, and reverse TCP forwards; include-file changes invalidate imported recipes. Imported route launch disables the source config, so `Match exec`, `ProxyCommand`, `LocalCommand`, and unrelated forwards do not run. OpenSSH must authenticate without prompting and the host key must already be trusted. A reverse start requires fresh listener-exposure consent each time. Status confirms that OpenSSH accepted the forward, not that the final service responds. Live masters remain owned by the current window and stop when it closes. Tunnel recipes can also be reviewed and moved with **Import and Export Workflows**. Portable exports omit the source config path and fingerprint; on another machine, a saved destination uses that machine’s OpenSSH settings.
- **Remote Files (SFTP)** requires KDE's installed KIO SFTP worker. Enter explicit `user@host`, port and absolute directory; the provider handles authentication and host trust. Do not assume an SSH alias resolves identically in this provider. Browse directories, toggle hidden entries, filter names, and preview bounded regular UTF-8 text. Select a local folder for a download or a local regular file for an upload. Review the queued source, destination and progress before starting. Regular transfers reject existing destinations. Each file is copied through a randomly named sibling staging file; Pause or Retry / resume keeps it in the window-owned queue. The app compares each staged prefix byte against the original source, transfers only the remaining bytes, verifies the full result, and publishes via a no-overwrite rename. Retry is explicit; an owner-only endpoint journal automatically restores unfinished rows and owned staging metadata on reconnect to that endpoint. Review the entries before restarting writes. Removing an interrupted row leaves the named private partial for explicit cleanup. Do not edit staging files. Folder upload/download builds a bounded 128-item manifest with new directories followed by their children; links, special files and existing destinations are rejected. Review every path in the queue, then start. Cancellation or failure can leave a partial tree: inspect it before retrying. Enable Retry reads for three bounded retries of interrupted directory listings; no writes are replayed. Open a regular UTF-8 preview and choose Edit text. Save as a new sibling by default. Replacement is explicit; the remote source is re-read byte-for-byte, a sibling is staged, the source is rechecked again, and the SFTP worker is asked to rename it (never delete the original first). SFTP has no compare-and-swap guarantee: changes between comparison and rename, server rename semantics, and ownership/special metadata still need provider-specific verification.
- **Remote Linux System** accepts an SSH destination and queries fixed read-only metrics. It requires a trusted host key and noninteractive OpenSSH authentication. Request once, or opt into refresh every 15 seconds while the dialog is open. Optionally include process names for the authenticated remote user. A failed request stops periodic refresh; no arbitrary commands, logs or process-killing actions are supported.
- **SSH Key Agent** lists public fingerprints from the currently available OpenSSH agent. Use the reviewed action to choose an identity file, add/remove it, or lock/unlock the shared agent. Add can request a key lifetime or confirmation for each use; the agent controls support. Operations run `ssh-add` with separated arguments in a fresh private pane; any prompts are handled by that client, not by the application. The agent may be shared by other apps. This does not create a password vault or lock the application.
- Install OpenSSH and the KIO SFTP worker separately where the packaging system does not provide them. The Flatpak manifest allows networking for these tools; provider availability inside the sandbox still determines what works.

## Terminal file downloads

Completed files sent by a terminal with OSC 1337 `File` or multipart `MultipartFile` packets and `inline=0` (the protocol default) appear in **Edit → Terminal Downloads…**. kwiNG validates canonical Base64 and a sanitized filename before queuing the bytes in memory. The optional advertised size is treated as progress metadata and does not override the actual decoded-byte limit. Each unsaved file is limited to 16 MiB; a window holds at most eight unsaved files and 32 MiB total. No destination is written automatically. Use **Save…** to choose a local path. Saved items remain in a bounded per-window history of up to 24 entries, release their queued bytes, and offer **Open** and **Locate** actions while the local file remains available. Use **Remove** to discard an item; closing the window clears the queue and history. Saving uses an atomic owner-only file write and rejects non-local paths and symlink destinations. Streaming `File` and multipart transfers show live received-byte progress; an advertised size makes the bar determinate, and otherwise it stays indeterminate. Cancellation, malformed input and session exit clear the active row.

## Output, local files and portability

- **Terminal Recordings** captures incoming output only after you explicitly start. The pane shows recording or paused status. Pause skips output; resume starts a fresh playback screen. Stop saves a bounded local recording. In the recording dialog, play, seek or delete saved recordings; styled graphical playback and accessible text have no attached PTY. Portable asciicast exports have a separate **Review redacted export…** flow with temporary exact literal terms, an 8 KiB sample, cross-event matching and a revision check before saving a new copy; the stored recording is unchanged. Unmatched secrets may remain, and replacements inside graphics or terminal-control data can change behavior. Choose one to eight segments for visual recordings or timestamped logs. Each file holds up to 8 MiB under the existing 128 MiB / 64-file local quota. Complete visual groups preserve one continuous timeline: selecting any segment replays the entire capture and portable export writes the group as one asciicast; incomplete groups replay the saved prefix with a warning and cannot export. Deleting a visual capture removes its saved segments. Timestamped-log rotation commits the previous segment at 8 MiB, event-count or duration boundaries and continues with the next complete event. Visual capture rotates at file-size and event-count boundaries; its complete timeline is capped at 24 hours. Neither flow deletes older recordings. Stop and export UTC receipt timestamps, monotonic elapsed offsets and base64-encoded incoming bytes as JSON Lines to a new local file. Segment files retain a capture UUID and ordinal; **Export saved segments…** combines the listed contiguous segments into a version-2 JSONL file with explicit segment numbers and per-segment elapsed times. Timestamped log segments keep independent elapsed offsets; they do not reconstruct terminal state. Export never includes uncommitted live output and refuses missing/out-of-order segments or an existing destination. This is not reconstructed historical command time. Echoed commands and secrets can appear; inspect and remove sensitive recordings explicitly.
- **Bookmarks and Exit Watch** creates a bookmark at the selection start or viewport top, with an optional note. Jump to a retained position, edit or remove the note. Marks can expire and never persist across sessions. Process-exit watches hold the matched exited pane for review, rather than tracking every shell command.
- **Command Timeline** records shell-reported command results after Start tracking. It accepts OSC 133 and OSC 633 marks. Without integration, the dialog offers reviewed temporary setup for Bash 4.4+, Zsh, Fish, PowerShell ConsoleHost with PSReadLine, Nushell and Elvish; execute or paste it yourself. Nushell emits OSC 133 and OSC 633 by default, plus OSC 7 on non-Windows. Elvish and PowerShell setups append or wrap existing interactive hooks without editing startup files. PowerShell reports native process exit codes and leaves PowerShell errors or interrupted/empty input without an invented numeric status; Elvish leaves exceptions with unknown status. Results can include reported status, timing, a user label and shell-reported command text. Move through shell-marked commands, search by command or label, copy a command, or insert it into the current pane as an unsubmitted draft; insertion does not send Enter. Arm **Alert when this or the next command finishes** to get one completion notice without capturing command text or output. Command text capture is a separate opt-in, capped at 4 KiB per result, and can contain secrets. Output capture is a separate opt-in capped at 32 KiB per result and replays text only. Both timeline captures stay in memory; the timeline keeps at most 32 results. Other active recordings can preserve shell integration data. Markers can be emitted by any terminal program and are not verified process results. Clearing/resetting the pane or enabling private mode wipes timeline data.
- **Attention History** lists recent terminal bells, activity and silence alerts, output-watch matches, watched process exits and shell command completion or failure. Open **Output → Attention History** or find it in the action picker; use the arrow keys to move through recent events, press Enter to return to a still-open pane, dismiss individual events, or clear the list. The per-window list holds at most 100 events in memory and stores only event kind, time and an in-memory session reference; it never stores terminal output, command text or notification bodies. The list disappears when the window closes, and entering private mode removes that pane's events. In Settings → Behavior, filter desktop notifications independently by event type and optionally allow delivery while the pane is focused; filtered events can still appear in history. Operating-system notification settings still apply.
- **Quick Select Visible Text** finds URLs, paths, file-and-line references, IPv4 addresses, hexadecimal IDs and matches from custom patterns in the visible terminal viewport. It recognizes common unquoted diagnostic paths with spaces, quoted `path:line[:column]` references and Python `File "path", line N` traceback entries. In Appearance, enter up to 16 regular expressions, one per line and at most 128 characters each; the entire match becomes a target. Open Quick Select with Ctrl+Shift+Space or from the Output menu, then type a displayed keyboard label or filter the candidates. Enter selects and copies the current entry. **Quick Select a Word** also lists individual visible words. Check up to 64 targets to **Copy Selected** or **Insert Selected**. Choose line breaks (default), spaces, comma and space, or a JSON list as the joiner; batches stay in terminal order and are bounded to 1 MiB. Insertion uses the normal paste policy, including multiline confirmation, and never sends Enter. **Insert into Terminal** remains available for one target. **Open Link** appears for a selected URL and uses the desktop link handler only after you choose it. **Open in Editor…** appears for a selected path or file-and-line target in a local, non-private terminal. Review the canonical local file and line, choose an installed VS Code, VSCodium, Kate or JetBrains editor command, then confirm. The file is rechecked before launch; SSH and container targets are refused instead of being resolved against local files. VS Code accepts `--goto file:line[:character]`; Kate and JetBrains IDE launchers accept `--line` and `--column` ([VS Code CLI](https://code.visualstudio.com/docs/configure/command-line), [Kate handbook](https://docs.kde.org/stable_kf6/en/kate/kate/fundamentals.html), [JetBrains CLI](https://www.jetbrains.com/help/idea/opening-files-from-command-line.html)). Custom patterns match visible output only; they do not search scrolled-off history or execute the match.
- **Paste History** is per-window and starts off. Turn on **Remember in this window** to collect text copied from or successfully pasted into this terminal; unrelated clipboard changes are not read. Search the latest 20 entries (up to 32,768 characters each) and select one to paste through the normal read-only and multiline confirmation policy. Longer entries are skipped. History stays in memory, is not synchronized or written to disk, and is cleared and turned off when a private pane is entered. Use **Clear History** at any time. Treat collected commands and copied output as sensitive.
- **Paste Slowly** sends reviewed clipboard text in bounded chunks while preserving bracketed-paste framing. Multiline content goes through the usual preview and confirmation, and control characters are filtered before the paste is encoded. Enable **Prompt to convert tabs to spaces when pasting** in **Settings → Behavior** to choose four spaces, keep the tabs, or cancel when regular or slow paste contains tabs. The answer returns through the existing multiline review. Regular paste defaults to 1,024 bytes every 10 ms; slow paste defaults to 16 bytes every 125 ms. Set exact chunk sizes and delays in **Settings → Behavior → Paste pacing**: quick paste allows 64–16,384 bytes and 1–250 ms; slow paste allows 1–256 bytes and 1–1,000 ms. The saved rates apply to current and new sessions, including active transfers. Use **Paste Faster**, **Paste Slower**, **Paste Slowly Faster**, or **Paste Slowly Slower** from Edit to adjust the active pane's rate within those bounds. **Cancel Slow Paste** stops a transfer even after focus moves to another pane. Read-only mode and session exit stop pending chunks. The slow-paste input limit is 64 KiB of encoded bytes.
- **Render Selection Natively** opens selected terminal text in a read-only native Markdown preview. Toggle **Show source Markdown** to inspect the original text; embedded images are omitted, the terminal output and selection stay unchanged, and previews are limited to 128 Ki characters.
- **Advanced Paste** opens the current plain-text clipboard value in an editable review dialog. Choose a saved value through **Choose from Paste History…**; selection loads it into the editor without pasting it. The searchable picker combines this window's opt-in history with opt-in disk history and is unavailable in private panes. Load the current plain text, HTML rendered as plain text, a file/link list, or a bounded clipboard image encoded as PNG Base64 through **Clipboard representation** and **Load Representation**. Unsupported binary or app-specific formats are never pasted as raw bytes. Clipboard images are limited to 2,048 pixels per side, 2,097,152 pixels and 16 MiB decoded memory; the PNG and resulting Base64 text are capped at 3 MiB and 4 MiB. Replace each tab with 1–16 spaces using **Convert Tabs to Spaces** (4 spaces by default). Apply UTF-8 **Base64 Encode** or **Base64 Decode**, encode or decode a URL component with strict percent-escape and UTF-8 checks, pretty-print a valid JSON object or array, or enter a bounded regular expression and replacement. **Paste Escaping Special Characters** prefixes spaces and backslashes directly from the clipboard. **Paste File Base64-Encoded** reads exactly one local file URL from the clipboard, up to 16 MiB, and submits its Base64 text. Confirmed output uses the normal paste path, including multiline review; malformed Base64, invalid UTF-8, invalid expressions, and oversized inputs are rejected. Clipboard representations and transformed input are limited to 4 MiB each.
- **Save Output As** offers plain text or a structured JSON Lines file with a schema header, export-time UTC timestamp, and ordered UTF-8 text chunks. It streams retained history; it does not infer historical per-line timestamps. Use **Save Selected Text As** for the current selection (up to 8 MiB), with a review check before save. **Save Redacted Output** takes up to 16 unique, exact case-sensitive literal terms, previews up to 8 KiB of the selection or retained history, and replaces matches across stream chunk boundaries with `[REDACTED]`. JSONL redacted exports use schema version 2 and record that literal redaction was applied without recording the terms. Rules stay temporary; automatic password detection is not provided, unmatched secrets can remain, and private panes are refused. **Print Selected Text** uses a separate native print dialog, refuses stale or private selections and prints reviewed plain text only.
- **Output Watches** accepts one to four case-sensitive literal phrases, any/all/ordered matching within a bounded 4 KiB stream window, or a bounded regular expression with a 4 KiB line cap and PCRE match/depth limits. Regex watches wait for newline by default; the optional instant mode fires once per physical line as soon as a match appears, including on prompts without a newline. Each regex watch checks at most 64 lines per received output batch; overlong and over-budget lines are counted as skipped in the active rule. Event watches can match shell-reported prompts, command starts and completion with any/success/failure/exact exit-code filters, long-running commands after a 1–86,400 second threshold, terminal-session end, terminal bells, posted notifications with an optional bounded regex over the parsed title and body, progress-indicator appearance/disappearance/either transitions, no-output idle duration and the first output after idle, custom OSC identifier matches across split output chunks with BEL or ESC-backslash terminators, iTerm-style `OSC 1337;Custom=id=identity:payload` events filtered by the shared sender identity with identity/payload last captures kept in memory, and optional exact case-insensitive local foreground-job gates on literal, regex and event watches, local foreground-job start/end filtered by exact process name, OSC 1337 user-variable changes filtered by exact key while discarding the encoded value, shell-reported host/user changes from OSC 1337 RemoteHost or OSC 7 file URLs, or OSC 7 working-directory changes with an optional bounded regex path filter. Idle thresholds are 1–86,400 seconds and use elapsed time since the last terminal output. Shell prompt and command watches require Command Timeline shell integration to be running; local foreground-job watches and gates use process tracking and report the local SSH client rather than remote inner jobs; process polling runs only while a gated watch or job event watch is armed; host/user watches reflect terminal-reported values, not verified remote identity; directory watches depend on the shell or program reporting OSC 7. An optional sample runs a dry test. Watches inspect new stream bytes, including echoed input, and use a five-second repeat cooldown. They store alert and skipped counts/times in memory and never send text or execute commands automatically. Regex and event recipes can create an in-memory Send Text proposal with `{0}`–`{9}` substitutions. Regex `{0}` is the full match; regex groups and event values use `{1}`–`{9}`. The exact payload appears beside its matching line; mark it reviewed, then click **Send reviewed text to this pane (no Enter)**. Proposals are scoped to the originating pane, bounded, omitted from recipes, and cleared in private mode. Regex and event watches can set the pane and tab title from a bounded template: regex `{0}` is the full match, regex groups and event values use `{1}`–`{9}`. A manual title edit replaces the watch title, and private mode clears it. Regex and event watches can also set a bounded tab status subtitle from the same captures, choose optional status-dot and text colors; the dot follows the theme link color when unset. Clear the watch-set status manually; it stays until another watch status is set or cleared, and private mode removes it. Move active watches earlier or later to set rule priority; a regex or event watch can stop lower-priority watches for its matching line or event. A regex watch can also highlight matching text or the full logical line after its first match. Each watch can keep theme text/accent colors or independently choose custom six-digit foreground and background colors. The renderer matches against the current visible cell grid, so highlights follow scrolling, screen edits and reflow; wrapped rows share one line highlight, and disarming or removing the watch clears its overlay. Each pass scans at most 262,144 UTF-16 units across its rules and draws at most 512 ranges per rule. Save a named recipe to reuse the pattern, event and filter, terms, match mode, repeat setting, instant setting and optional local foreground-job gate; load it for review and choose **Add and Arm Watch** when ready. Older recipes without a job gate remain valid. Older regex recipes default to line-end matching. Samples and alert data are not saved. Custom escape recipes do save their shared identity filter, so keep them private. Updating or removing a recipe does not change active watches. Last custom-event identity/payload captures remain in memory only and clear when the watch is removed or private mode begins. An optional desktop notification body template supports `{1}`–`{9}` for values exposed by the matched event, with a 256-character recipe limit and a 512-character rendered limit. **Place a scrollback mark when this watch matches** adds a labeled, app-generated mark at the current terminal location; it contains no event captures, uses the existing 16 generated/64 total mark limits, and clears in private mode. Regex watches can also retain up to 64 sanitized matching stream lines per pane (4 KiB each), with a reviewed state and a jump to the associated mark while its scrollback position remains available. Captures stay in memory, are not added to recipes, may contain commands or secrets, and clear in private mode. Loading a recipe leaves it inert; review it and choose **Add and Arm Event Watch** to enable it. Captures stay in memory, and configured values may appear in system notification history. User-variable values are decoded only when a notification template requests them and stay in memory for that action; without a template they are discarded. Broader event captures, Run Command/Coprocess actions and scheduled workflows remain open.
- **Browse Local Files** opens a directory on this machine, not a remote filesystem. Filter the bounded listing, preview small UTF-8 text files, copy a path or open a fresh local shell. Edit explicitly and confirm replacement; files changed since preview are rejected. The editor is not a remote file manager or binary/encoding converter.
- **Local System Overview** displays an explicit refreshable local resource snapshot and a bounded list of current-user Linux processes. Copy a summary without names, paths, host name or command lines. The process overview does not kill or mutate processes.
- **Import and Export Workflows** uses versioned local JSON for snippets, SSH bookmarks, serial profiles, watch recipes and runbooks. Inspect incoming and existing values, select new rows or explicitly allow selected replacements, and import only after review. Importing never executes a command or opens a connection. Choose a portable workspace document in Workspaces to review and store layouts; the subsequent launch is separate.
- **Manage Presets** lets each launch preset override the terminal color scheme, font family, font size, background opacity and light/dark schemes. Leave each override at **Follow application setting** to inherit the Appearance defaults. Light and dark choices follow the system appearance reported by Qt. An unset preset choice falls back to its ordinary Terminal scheme, then to the application pair; an explicit preset choice for the active appearance takes precedence. Opacity uses the terminal renderer's platform behavior; desktop blur remains controlled by the application Appearance setting. Use **View → Toggle Background Transparency** or find the action to temporarily make a pane opaque, then restore the configured opacity. **View → Toggle CRT Effect** temporarily overrides the active pane’s preset; toggle it again to return to the preset choice. **Expand the focused profile image across all panes** in Appearance applies the active profile’s image underneath the terminal workspace. These actions do not change preset settings. Missing fonts or color schemes use the platform fallback. Reviewed portable JSON and legacy preset import/export can include supported launch and appearance fields independently; environment values are never transferred. **Import Terminal Preset** also accepts Windows Terminal `settings.json`: choose one profile from the file, review inherited defaults and profile overrides, then select whether to include its parsed command, a local absolute starting directory, font face/size, opacity, acrylic material, CRT scanlines, direct foreground/background/selection/cursor colors and complete named palettes included in the file. Paired light/dark palettes become separate kwiNG schemes and do not alter the application palette. The root-level tab width mode, new tab position, and image-across-panes preference are separate app-wide choices in that review. Built-in schemes absent from the file, custom pixel shader paths, source-managed commands, environment values, remote or unresolved paths, and other unsupported fields are listed in the review. The importer never executes a command or changes the default preset. Existing names are not automatically replaced and the source revision is checked before applying changes. In Appearance, **More Color Scheme Actions → Export** writes the selected terminal palette as a reusable Konsole `.colorscheme` file. Export uses a new local destination and refuses to overwrite existing files; the System palette is serialized into the same format.
- **Windows Terminal root settings** appear as separate app-wide choices in the reviewed preset import, including tab width, new tab position, full-screen tab visibility, title-bar title policy, acrylic tab-row material, single-tab visibility, multi-tab close confirmation, always-on-top mode, and image spanning. They apply only after the chosen profile imports successfully against the reviewed source revision.
- Windows Terminal's `showTabsInTitlebar` value is reviewed and reported, but its merged native-titlebar layout is not applied by kwiNG; `alwaysShowTabs` can affect the single-tab policy only when the source uses a separate title bar.
- **Review import…** under Windows Terminal menu reads the source `newTabMenu`, shows the normalized tree and any unresolved entries, then stores it without launching a command. Map each source profile to a visible kwiNG preset; exact name matches are selected automatically. `matchProfiles` compares exact names, command lines, and sources; `remainingProfiles` follows the source profile order. Both expand as a reviewed snapshot. Action entries map only to supported no-argument kwiNG actions, which run only when selected from the menu. Custom and argument-bearing actions remain unsupported. Clear the imported tree with **Use kwiNG menu layout** to return to manual ordering and folder controls.
- **Workspace Tools Help** is searchable by topic and intent. Open a tool through the same action and availability check used by menus. The action palette ranks exact and prefix matches, shortcuts and transient recent actions.

## Data

Snippets, hosts, named layouts and explicit recordings use bounded, versioned local files under Qt’s application data directory. Saves use atomic replacement with owner-only permissions. Workspace files contain layouts, paths, titles and profile references, not terminal transcripts. Changes are explicit; no automatic cloud synchronization or remote telemetry is added by these tools.

Provider reference: [OpenSSH client configuration](https://man.openbsd.org/OpenBSD-current/man5/ssh_config), [picocom 3.1 option reference](https://sources.debian.org/src/picocom/3.1-4/picocom.1.md/), and [tmux manual](https://man.openbsd.org/tmux).


## Native credentials and team workflows

**Credential Vault** uses Windows Credential Manager, macOS Keychain, or the installed Linux Secret Service `secret-tool` helper. Names are indexed locally; secrets are never written into profile JSON or a fallback plaintext store. To use a credential, enable Private Pane, select the exact running normal-screen pane, review the label and use the explicit paste action. The target is rechecked after retrieval; no clipboard or Enter is used. Vault values loaded into masked command-draft parameters expire after five minutes, can be cleared immediately, and are cleared when the draft closes or kwiNG becomes inactive; pending vault-to-draft delivery is discarded on deactivation. The vault dialog clears unsaved credential input and discards pending private-pane retrieval when kwiNG becomes inactive. Native provider errors distinguish missing items, denied access, cancelled authentication, locked interaction and unavailable stores where the OS API exposes them; Linux `secret-tool` failures remain provider-generic because its CLI does not provide a stable status taxonomy. Labels are not password-protected and should not contain secrets. Linux Flatpak/portal availability and OS-native permission prompts vary by installation.

**Encrypted Team Workflows** exports one selected preset, workspace, snippet or SSH host as a versioned `.kwisync` file (AES-256-GCM; random salt and nonce; PBKDF2-SHA256 with 600,000 iterations). Use a long unique passphrase and distribute it separately. Select a shared/synchronized directory to discover incoming packages. Authenticate and review exact contents and conflicts before applying; imported commands are never launched. Preset environment variables and vault secrets are excluded; command/directory/container and terminal appearance fields require explicit inclusion and import consent. A preset name conflict is refused. Workspace, host and snippet replacements require review-revision checks. For direct team collaboration, open **Team relay…** and join an independently deployed [encrypted package relay](../services/team-sync/README.md) using its verified HTTPS origin, team ID and an expiring scoped member token. Readers list and download; writers can publish reviewed already-encrypted packages. The client refreshes the index while connected, clears the member token on close, and hands downloads back to the local passphrase/conflict review. The relay has per-team ACLs, immutable ciphertext IDs and revocation; it is not a deployed public identity service, SSO, automatic conflict merge or device-key recovery system.

## Continuous encrypted profile synchronization

Choose a user-owned launch preset, existing synchronized folder and a common channel name/passphrase on each device. Use the same profile name on each device. Profile changes exchange immutable AES-GCM revisions every thirty seconds while kwiNG is running, independently of individual windows. A unique common ancestor enables automatic merges of separate field groups (command, directory mode/path, container/context, color scheme, light scheme, dark scheme, font settings and background opacity). The same field edited differently, a new device without known history, or ambiguous ancestry requires explicit resolution. Local environments are preserved during every write; no incoming profile launches a command. Independent passphrase is retained only in process memory while active. A local non-secret revision identifier enables reconnect after restarting and reentering the passphrase. History is capped at 128 encrypted revisions per channel; explicitly start a new channel when archiving. Files are never garbage-collected automatically. Keep an existing encrypted folder provider active on every device; this mode does not yet publish revisions over the HTTPS relay.

### Account-wide HTTPS sync and device recovery

In **Encrypted Team Workflows → Synchronize all profiles & recover devices**, enter the dedicated
HTTPS relay origin and account, a distinct writer token for this device, and the same
separate recovery passphrase used on your other devices. The app synchronizes each
editable launch profile, merges independent field edits via their authenticated common
ancestor, and asks you to review competing edits and profiles missing on this device.
The relay sees bounded encrypted revisions, not profile contents; credentials, environment
variables, session history and local profile deletions are never synchronized.

Sync continues across windows. Optionally select **Remember this account** to store the
address, scoped token and recovery passphrase in a separate non-pasteable OS credential
entry only after the first successful cycle. This enables reconnection when kwiNG starts.
Without that opt-in the secret is held only while the connection is active. **Forget saved
account** disables reconnection and removes the OS entry; it does not revoke the relay
grant or delete remote history or local profiles. Revoke the device grant separately on
the relay if necessary. If an entry was manually removed and the OS refuses the delete,
verify its absence in the credential manager before clearing the stale local marker.
Keep a separate recovery backup; the relay cannot recover the passphrase.

## Projects, Consoles & Extensions

- **Projects:** Choose a Git working directory. The installed Git provider returns a bounded, read-only worktree list. Select an exact worktree and open a fresh shell, local file manager, Code, VSCodium, Kate or IntelliJ launcher (installed executable on PATH). No project tasks or hooks are launched. With a reviewed worktree and an installed, authenticated GitHub CLI (gh) or GitLab CLI (glab), list up to 50 open GitHub issues, GitHub pull requests, or GitLab issues. Entries are read-only, bounded and validated; explicitly open the reviewed HTTPS URL in the system browser. No comments, issue edits, PR merges, repository writes or credentials collected by kwiNG.
- **IDE and editor integrations:** VS Code and VSCodium have a desktop extension; Neovim and Emacs have local plugins. Other IDEs can call `kwing --new-tab --workdir /absolute/project/path` as an external tool. See the [integration guides](../integrations/).
- **tmux:** Discover panes by stable session/window/pane IDs, explicitly switch focus or attach a new terminal client. Open Control Workspace to inspect the live styled layout. A separate input grant allows keyboard or foreground SGR, classic or UTF-8 mouse input to the selected pane only; disarm on focus loss, selection or topology change. The pane’s reported keyboard mode and extended-key format are visible. Supported tmux versions negotiate xterm or CSI-u extended keys; raw special-key dispatch rechecks the mode on the server. Reviewed multiline paste is available only while the selected foreground application requests bracketed paste: up to 2,048 UTF-8 bytes with LF/TAB, no other controls, no global paste buffer, and no implicit Enter. Dispatch rechecks the mode; ordinary reviewed single-line input remains separate. Native copy-mode navigation, literal/regex searches in either direction, repeat/reverse, cursor and selection operations are separate. Explicitly copy selected text into the shared tmux paste buffer; this does not change the system clipboard. Native mode captures and reported selection/match metadata are used when supported; retained-history fallback is clearly labeled. Live image placements are rendered if delivered by the provider. With tmux passthrough enabled, the control workspace incrementally decodes bounded inline Kitty graphics packets, rejecting wrapped non-graphics controls and file/shared-memory media. Placement retains tmux’s authoritative cursor. Copy mode reconstructs graphics from a matching replay of up to 4,096 physical lines received since control attach. Pre-attach output, paused-stream gaps, evicted graphics and text that does not match the replay stay text-only because tmux captures do not contain image payloads. Each control-pane replay has a 4 MiB image-storage budget. Ordinary Attach remains the compatibility path for unsupported modes and protocols. Focus changes may affect existing clients. tmux server and authentication state remain with the installed provider.
- **Cloud:** Enter an explicit AWS CLI profile + region, Azure subscription UUID + resource group, Google Cloud project ID + zone, or Kubernetes context + namespace. With review consent, Discover resources asks the installed authenticated CLI for up to 50 managed instances, VMs or running pods. Select an entry or enter an exact target manually; inspect the resulting argument preview and confirm a separate interactive console launch. Both discovery and launch use the same explicit scope. Status is provider-reported and not a reachability guarantee. The installed CLI owns authentication; kwiNG never requests cloud secrets. AWS/Azure/GCP official web consoles open in your system browser with its own account context on request, not an embedded web view or native OAuth broker. Inventory is bounded, not an exhaustive cross-account search.
- **Extensions:** Version 1 manifests are local JSON with an explicit review, install/update and remove flow. No binary code, background callbacks, terminal writes, environment variables or vault access. Each action is either a copy-only single-line draft or an HTTPS link. Invocation rechecks the reviewed manifest revision. Example:

```json
{
  "version": 1,
  "id": "example.devtools",
  "name": "Development tools",
  "actions": [
    {"id": "status", "label": "Git status", "type": "draft", "value": "git status --short"},
    {"id": "docs", "label": "Git documentation", "type": "https", "value": "https://git-scm.com/docs"}
  ]
}
```

## Secure Session Sharing

Share one running, non-private pane with up to eight individually invited guests. The host listener is IPv4 localhost only. For remote guests, first establish a verified, authenticated SSH port forward (e.g. `ssh -N -L 22222:127.0.0.1:<host-port> user@host`). Each invitation is a random 256-bit one-time token; mutual HMAC challenge proof avoids sending it as plaintext. The session is limited to ten minutes; the host may issue another invitation for each guest and revoke an individual or all guests. Transport encryption is provided by the authenticated SSH tunnel, not by the local protocol.

The view is a bounded raster of the actual terminal frame, including cell text, color, styling, cursor indication and embedded graphics, with a separate accessible text tab. It is not pixel-identical to the GPU renderer. The raster is kept in memory and encoded as bounded PNG; slow or malformed peers are disconnected independently. Guests never receive a PTY, clipboard or host keyboard control. Opt in separately before sharing alternate-screen experiences. Private mode, exit or other ineligibility immediately revokes all guests. Recent text and graphics can contain credentials; review the shared pane.

Optional draft suggestions require explicit host approval in the original current pane, identify the guest, and never send Enter. The visible window banner remains active when the dialog closes. No transcript, Internet listener, persistent invitation, or cloud session relay is stored.

## Managed tunnel reconnection

Opt in when saving or editing a tunnel recipe to retry an *established* forward after interruption using the same private owned OpenSSH master, strict host checking and reviewed endpoints. Three attempts at 2/4/8-second intervals. A reviewed recipe can be started again after kwiNG restarts; running masters are never resurrected automatically. Initial authentication failures are not retried indefinitely. Stop cancels a pending retry. Shell commands, terminal input and file writes are never replayed; use tmux or Mosh for resumable remote work.

For a normal interactive SSH tab, optionally enable reconnect in Connections. This separate mode requires a trusted host and noninteractive key/agent authentication and disables inherited remote commands, local hooks and forwarding. After a sustained client run, SSH status 255 triggers a fresh interactive shell in the same retained pane, at most three times. Status 255 can also be a remote exit code, not proof of transport failure. The reconnect banner shows the pending attempt and disables it; private-pane activation and close cancel it. The remote command history, environment and application state are not replayed or reconstructed.

## Multiplexers and programmable extensions
In **Projects, Consoles & Extensions → Multiplexers**, select tmux, Zellij or
GNU Screen, then Discover sessions. tmux exposes stable session/window/pane
identifiers and focus; Zellij exposes reviewed session names; GNU Screen lists
detached sessions for conservative `screen -r` attach. No forced detach,
kill, resurrection-command execution or provider installation occurs. Use
the explicit consent control before attaching. Installed local clients own
their terminal behavior and authentication.

The **Sandbox** tab accepts a reviewed signed Ed25519 `.kwiext` package or a raw WASI Preview 1 `.wasm` development module from
the [extension SDK](../integrations/extension-sdk/README.md). With the trusted
Wasmtime runtime installed, enter optional non-secret context, review SHA-256,
and explicitly invoke. For signed packages, compare the full publisher fingerprint against an independently obtained value and confirm it for the reviewed package before running. A valid self-contained signature establishes integrity and possession of the signing key, not a certified publisher identity. The program receives only the context JSON and
returns bounded results. Version 1 offers plain-text guidance and an optional
separately copyable draft. Signed v2 packages can propose reviewed copy, draft
paste, HTTPS and existing local folder actions. Signed v3 additionally proposes
new reusable snippets, runbook recipes and literal output watch recipes.
Select the permitted proposal kinds for this invocation only, then approve each
exact value separately. Workflow imports are create-only; nothing is pasted,
executed or armed by saving a definition. Private panes are never sampled as
extension context and cannot be the target of imported workflow proposals.

Review a signed file directly or browse a bounded local catalog. Discovery
checks signatures but does not trust publishers; selecting a discovered item
revalidates its exact bytes before review. Installed signed packages retain one
previous verified revision for explicit rollback. Disable, update, restore and
removal revoke previously reviewed runs and results across windows. No guest
filesystem, inherited environment, network or terminal access is granted.
Fuel, memory, output and wall-clock limits are enforced. The older reviewed
declarative extension registry remains separate. For VS Code
and VSCodium, the [IDE extension](../integrations/vscode/README.md) opens
reviewed local project roots via the native CLI, including an explicit workspace-folder
choice. For Remote SSH workspaces, it reviews a literal SSH configuration alias and absolute
POSIX remote path and opens a new local OpenSSH PTY in that directory. Authentication and
host verification remain with the local client; the editor credentials are not copied.
Opaque authorities, WSL, containers and unsupported remote providers are refused.

### Resume after restarting
On reconnect to the same SFTP endpoint, unfinished rows are restored automatically from
the local owner-only journal. A recovered row requires explicit review and Start/Resume;
the application never replays writes on startup. A damaged journal is refused.
For moving a checkpoint between installations or keeping a separate backup, pause a file
transfer (or open a failed transfer), then select **Save checkpoint…**.
The private JSON file records exact source/destination paths, endpoint identity,
size, modification time and a random transfer ID, not passwords or keys. Retain
the source and partial file. After restarting, connect to the same SFTP endpoint,
open Transfer Queue → Restore checkpoint, review the paths and start. The partial
location is derived from the destination and ID rather than trusted as an arbitrary
path. Existing source metadata, prefix bytes and final bytes are revalidated, and
an existing destination refuses the job. Keep checkpoint files private because
paths and account names may be sensitive. Delete after a successful transfer. A
crash before the journal records stage ownership may require manual inspection of the partial.

### Cloud account and resource explorer

From Projects, Consoles & Extensions → Cloud, choose a provider and review
**Choose account…** to list existing AWS profiles, Azure subscriptions, Google
Cloud projects or kubeconfig contexts (at most 50). Choosing a result fills the
scope without changing the CLI's global account. Enter the specific region,
resource group, zone or namespace, discover resources, then review **Inspect
resource…**. The native inspector projects a small allowlist of instance status,
platform/type/location fields, or pod identity and container names. It does not
request whole environment/configuration/credential documents for display.

Kubernetes container selection enables separately reviewed shell and recent log
actions. Logs are a read-only snapshot (at most 100 lines and 16 KiB), plain text
with unsafe control characters replaced. Closing the resource inspector drops
the data; it is not automatically recorded or exported. Logs may contain
application secrets. The exact account/context, location, resource and container
are pinned in the modal review; no automatic remote request follows selection.
Official provider browser consoles continue to use the system browser for
authentication; the embedded native inspector and PTY are distinct from a
vendor web-console clone.

### Native serial providers and additional remote editor transports

Named framing profiles store only baud, data bits, stop bits, parity and flow.
Select **Load saved framing…**, or type a new name and choose **Save New Profile**.
A loaded profile can be revised with **Update Profile** or removed with the
adjacent delete control. Refresh to see changes from another window. Loading
or saving never opens a port; choose the actual serial device separately.


Console Tools detects serial character devices on Linux and macOS (including
macOS call-out devices), or existing COM ports from the native Windows serial
device map. Linux/macOS use the installed picocom; Windows uses installed Plink
in serial mode. The chosen baud, data bits, parity, stop bits and flow control
are passed as fixed arguments; no arbitrary device path is interpreted as a
command. Actual access depends on OS permissions, adapter driver and whether
another application holds the device.

The VS Code/VSCodium desktop extension supports reviewed WSL project sessions
on Windows and Dev Container workspaces using an explicit Docker context or
Podman connection and exact running container ID. All remote directory fields
are literal validated POSIX paths. See the extension README for provider
requirements and commands.

### Graphical recording playback and sharing controls

Terminal Recordings has a read-only graphical viewport (terminal cells, colours,
styles, cursor and supported images) plus selectable accessible text, timeline
seeking and 0.5×/1×/2×/4× replay. It uses the existing isolated emulator; no PTY,
clipboard writes, links or shell commands are connected. The bounded display
is not a pixel-exact reproduction of the original font, theme or window.

Session Sharing defaults to the visible viewport rather than retained history.
Opt into history before hosting if desired. Set draft-suggestion permission
per connected guest; any revoked pending draft is discarded. Pause cancels
outstanding invitations and proposals, stops new screen/text frames and blanks
compatible viewers. Resume requires the host to review the current viewport,
and shares viewport-only text for the remainder of that session. Previously
received content cannot be recalled; if the current viewport contains paused
output, review/clear it before resuming. Private panes still revoke the session.
New pause and permission messages require updated desktop guests; old clients
that cannot interpret new messages disconnect rather than receiving further data.

### Optional embedded official web consoles

Build with `-DKWI_EMBEDDED_CLOUD_WEB=ON` and a security-supported matching Qt
WebEngine Quick SDK to enable the **Embedded web console…** button. This is a
separate opt-in build capability; regular packages retain the lighter native
CLI resource explorer and system-browser console. The viewer loads official
AWS/Azure/Google provider websites in a per-opening off-the-record profile
and displays the validated HTTPS origin. It has no application bridge, injected
script, keychain or editor credential access, local file transfer, unmanaged
popup, certificate bypass or persistent browser profile. Top-level and frame
navigation outside the known provider origins is blocked. Provider-specific or
federated sign-in, WebAuthn and other unsupported operations use the ordinary
system browser, not a workaround for provider authentication policies.

The WebEngine build workflow compiles the real viewer and tests the origin
policy without authenticating to accounts; run `ctest -R '^cloudwebtest$'` on
a non-root graphical machine with the optional SDK to qualify the blank viewer.
Actual console login and terminal workflows require authorized provider accounts.

### Offline troubleshooting

Open Draft Command → Troubleshoot… to review pasted error text or explicitly
preview recent output from the original non-private normal-screen pane. Choose
the actual shell (unknown, POSIX or PowerShell), then analyze the reviewed
excerpt. The bounded local matcher recognizes common SSH, Git, filesystem,
command resolution, network/TLS, container, Kubernetes, WSL and permissions
errors. It supplies diagnostic guidance, never a guessed root cause or
interpolated command from terminal output. Unknown input returns no guess.
Where appropriate it offers fixed read-only commands or a typed command
template. Selecting one places it into the existing Draft Command review, with
explicit replacement consent for an existing draft. It never pastes or executes
from the diagnostic result alone; no model, network, or persistent transcript
is involved.


### Output-watch user variables

A regex or event watch can set a named user variable from its bounded capture
template. Regex {0} is the full match and {1}–{9} are capture groups; event
{1}–{9} are the matched event values. Values stay in the originating pane's
memory, are visible in Session Details, and are limited to 128 names and 2,048
characters per value. An incoming OSC user-variable value is decoded only when
a matching watch has an explicit capture-using action; kwiNG does not retain
the source value automatically. Private mode and session end clear all user
variables. Saved recipes keep the reviewed name and template, never the
runtime value.

### Portable reviewed workflows

From **Import and Export Workflows**, choose command snippets, saved SSH hosts,
serial framing profiles, output watches, or macros/runbooks. The local JSON
file has a version and exact workflow type; incompatible or invalid documents
are refused. Inspect incoming and existing values, select new entries or
explicit replacements, and apply only against the reviewed revision. Import
only saves recipes; it never opens a connection, arms a watch or runs a
runbook step. Saving a portable file is explicit and owner-only. It can contain
sensitive user-authored text, so inspect entries before export. The dialog
closes and discards review on entry into a private pane.

### Legacy inline graphics in native terminal panes

kwiNG accepts the seven-bit iTerm2 OSC 1337 inline bitmap form, including
MultipartFile/FilePart/FileEnd, and bounded seven-bit DCS Sixel raster output.
Images use the same clipped native image placement/storage path as Kitty
graphics. PNG is supported by the existing decoder; JPEG, GIF and WebP
are decoded only when the installed Qt raster decoder is available. Animated
GIF and WebP use validated full-canvas Kitty animation frames, delays, and
source loop counts. Malformed or over-budget animations fall back to the
decoded first frame.
Animation decoding is bounded to 32 full frames, 8 MiB of decoded RGBA data,
and 11 MiB of base64 frame data. Dimensions in cells, pixels,
percent or auto and aspect ratio fitting are quantized to terminal cells.
`doNotMoveCursor=1` is
honored; otherwise the native Kitty placement cursor policy is used.
The Sixel subset supports repeat, absolute raster dimensions, transparent
background, RGB/HLS registers, carriage return, sixel-band advance and
explicit raster aspect ratio. DECSDM mode 80 set draws from home without
scrolling and restores the text cursor; reset is the default and scrolls the
image from the active text cursor through the active vertical margins. Cursor
restoration preserves a pre-existing delayed-wrap state. Sixel registers
0–15 start with the VT340 default color map; extended registers start black
until defined. Private/shared color register mode follows mode 1070, with
private registers enabled by default. Unpainted opaque pixels use the last
observed terminal background (black until available). Terminal identification
advertises static Sixel support to applications that probe DA1. XTSMGRAPHICS
reports the negotiated (1–256) color register count and bounded current and
maximum geometry. Reset restores 256 registers and clears the shared
palette; geometry is read-only and unsupported ReGIS requests report an
error. The maximum reported 2,048 × 1,024 rectangle fits the decoder's area
budget; other aspect ratios within the dimensional and area limits are also
accepted. Private/shared color register mode and DPI-aware iTerm cell-size
queries are supported.

Limits: 1 MiB compressed bitmap, 2 MiB encoded message/data, 2,048 pixels
per dimension, 2 Mi pixels decoded per frame, bounded Sixel repeat work and
per-feed translated-output budget. Inline UTF-8 text is emitted as selectable
terminal output. OSC 1337 Markdown renders bounded headings, emphasis, nested
lists, quote bars, task state, inline and fenced code, tables, footnotes and safe
explicit or bare links into scrollback. Tables align to the terminal width and
stack their cells when regular mode is too narrow; `mode=wide` preserves a wide
table row. Common JSON, Python, C/C++, JavaScript/TypeScript, Rust, Go, shell
and YAML code receives token coloring. Raw HTML is stripped and embedded images
become ordinary safe links, so remote images are never fetched. Markdown source
is capped at 256 KiB and 16,384 lines. **View Last Inline Document** opens the
latest supported inline text or Markdown payload in a read-only native reader
when requested. Regular mode wraps to the reader width; `mode=wide` keeps long
rows intact and scrolls horizontally. You can switch between rendered Markdown
and source, while the terminal copy remains selectable. Each window retains at
most one document of up to 256 KiB. Content from private panes is not retained,
and cached content is cleared when its pane becomes private. Unsupported code
languages retain monospace styling. Non-inline file transfers use the reviewed
queue described above; arbitrary paths are never opened or saved automatically.
When a file-backed Markdown document arrives from a local non-private pane,
local image references appear as placeholders in the reader. Select one to open
a native preview; relative paths resolve beside the Markdown file. Web images
stay links and are never fetched as images. SSH, container and private panes
never resolve local image paths. Preview reads are capped at 16 MiB per file,
2,048 pixels per side and two million decoded pixels; no more than 64
placeholders are retained at once.
Malformed or oversized controls are discarded until their terminator; valid
following terminal text continues. Existing Kitty image storage limits also
apply. This does not imply complete protocol support in other multiplexers.

Protocol references: [iTerm2 inline images](https://iterm2.com/documentation-images.html),
[Kitty terminal graphics](https://sw.kovidgoyal.net/kitty/graphics-protocol/),
[XTerm graphics queries](https://invisible-island.net/xterm/ctlseqs/ctlseqs.html),
and [Sixel protocol grammar](https://github.com/cfoust/vtdn.dev/blob/main/docs/graphics/sixel.mdx).

The Bookmarks and Exit Watch dialog also offers a pane-local, opt-in
application bookmark switch for iTerm-compatible OSC 1337 SetMark. These
markers refer to the actual output cursor at the time of receipt, not the
user's scrolled viewport. They are visibly labelled as application-generated;
up to sixteen are retained, and manual bookmarks are never displaced by
application output. Editing a generated bookmark promotes it to a manual
bookmark. Alternate-screen and private panes cannot create them; entering
private mode removes all bookmarks and turns off acceptance. Nothing is
persisted or sent to another pane.
