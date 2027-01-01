<!-- SPDX-FileCopyrightText: 2026 SnapeTech contributors
     SPDX-License-Identifier: CC0-1.0 -->

# Workspace tools

Start with **Find an Action** (Ctrl+Shift+P). Search the action's name, group or shortcut. You can also search individual preferences, such as “cursor blinking”, “paste warning”, “terminal shortcut mode” and “sidebar width”. Choose a setting to open its page and focus the control. Its value stays unchanged until you edit it. The palette reuses the menu actions and their safety checks. The application menu and menu bar group commands by task.

For a guide to keyboard use and assistive technology, see
[Accessibility and discoverability](accessibility.md). The
[documentation index](index.md) links all current guides.

## Contents

- [Font and window size](#font-and-window-size)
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
- [Projects, Consoles & Extensions](#projects-consoles-and-extensions)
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
| View | Set the default font size, change zoom, full screen, Focus Mode, or tab bar visibility, and inspect session or local system details. |
| Tabs | Duplicate, find, organize, move, or detach tabs. |
| Panes | Split or duplicate, find, resize, or detach panes, group input, or turn on private mode. |
| Output | Review recordings, command and attention histories, prompts, marks and watches; monitor activity; clear history; or reset the terminal. |
| Tools | Connect over SSH, manage tunnels, inspect remote files and systems, or use console, project, sharing, and workflow tools. |
| Settings | Configure the terminal, notifications, SSH key agent, or credential vault. |
| Help | Open Getting Started or workspace tools help, report an issue, or view About. |

## Font and window size

When tabs are on the left, drag the inner edge of the sidebar or focus the divider and press Left or Right. Double-click or press Home to reset. **Settings → Appearance → Tab sidebar width** also sets the width for new windows. Narrow windows limit the sidebar to leave room for the terminal.

Choose **View → Default Font Size…** or **Settings → Appearance → Text**.
Enter a size between 6 and 72 points. The arrows step by half a point and you
can type one decimal place. The preview and unzoomed terminals update immediately.
The size is saved for new windows, tabs and splits, including after a restart.
The system fixed-width family and size are independent. **Use System Size**
restores desktop size tracking and keeps your font family and OpenType options.

To try a size in one pane, use **Zoom In**, **Zoom Out** or Ctrl+mouse wheel.
The overlay shows the grid and point size. Choose **View → Use Current Font
Size as Default** to keep it. Other zoomed panes keep their displayed size.
**Reset Zoom** (Ctrl+0) returns the active pane to the default. Right-click
the terminal for the **Font Size** submenu, or search for “font” in **Find an Action**.

In **Settings → Behavior → Windows**, choose **Use Current Grid** to copy
the active pane’s columns and rows, or enter your own dimensions. These apply
to new windows at the default font size, subject to the minimum window size
and available screen area. Turn off **Use custom size for new windows** to
restore the last window size instead.

## Reviewing changes

- **Review Paste** shows the receiving terminal and sanitized text in pages when multiline, unsafe-control-code or enabled large-paste review applies. The dialog explains which checks matched; unsafe C0/C1 controls are shown as removed. Use **Last** to inspect the end, **Remove trailing newlines** to omit final line breaks, or **Edit in Draft…** to review supported text without sending it. Removing final line breaks still leaves any commands separated by internal newlines. Per-preset settings can independently require review for control-code content and UTF-8 pastes larger than 16 KiB; large-paste confirmation is off by default.
- **Restore Defaults** asks before resetting a page. Reducing scrollback can discard older output. If a preferences write fails, correct the configuration file permissions and choose **Retry** in Settings.
- **Quit** checks other windows for unsaved edits. Return to the affected editor to save or discard the changes. If the last shell exits while you are editing, the window stays open for review.

## Search and pane privacy

- **Find a Pane** searches titles, hosts and directories across windows in this instance. It lists panes from this window first. A private pane appears only in its own window. Picking a result brings its window forward.
- **Duplicate Pane** opens a fresh pane using the current launch preset and working-directory context, then focuses it. It does not copy the running process or shell-modified environment. The action is unavailable in a private pane so a private pane is not silently turned into a regular pane.
- **Session Details** shows the current process, profile, reported directory, grid and local SSH-client metadata. That does not verify the remote server's identity.
- **Find** searches this pane. Open **Find options** for **Match case**, **Whole word**, **Regular expression** or **Latest marked command output**. The filter button stays highlighted while filters are active. Each pane keeps its own choices. Press Enter to move toward older matches or Shift+Enter for newer matches. Both directions wrap. Escape closes Find. **Find Across Panes** carries the query and filters into full-history search.
- Filters search logical lines up to 65,536 UTF-16 units, with a 256-character query limit and up to 50,000 matches. The status indicates partial results. When the terminal changes, filtered results refresh after a brief pause in output. The command filter requires shell integration marks. If none are available, clear that filter to search the entire history.
- **Find Across Panes** defaults to all windows and full retained history. Choose this window, or the smaller recent-output snapshot. Full history supports literal and regular-expression queries, Unicode smart case (uppercase query letters enable case-sensitive matching), an explicit **Match case** override, whole-word filters, soft-wrapped logical lines, and preview with exact numbered matches. Full-history search refreshes after a 250 ms pause when the query or filters change; Enter or **Search** starts it immediately. Turn off **Smart case** to make lowercase and uppercase letters equivalent unless **Match case** is on. Select a marked command output range (1 for latest, 2 for previous, up to 100 independently per pane) if shell integration supplied the required marks; unmarked leading history is never substituted. Private and alternate-screen panes are excluded; geometry and incoming output invalidate stale matches. Size, regex and range limits are reported. No query or match is saved or transmitted.
- **Private Workspace Pane** excludes the marked pane from workspace output searches, saved layouts, group paste and the desktop automation interface. It also stops active recordings and removes this pane’s in-memory bookmarks, output rules, and command timeline. Previously saved recordings remain until deleted. The marker is not a general privacy guarantee: direct user actions, the running shell, clipboard and terminal process retain their normal behavior.
- **Monitor Next Activity** and **Monitor Next Period of Silence** disarm after one event. The normal monitor actions remain continuous.
- **Send Text to Selected Panes** starts with no recipients. Select up to 16 non-private, writable, unbuffered, non-full-screen interactive shells. Local shells must be idle with verified foreground state. Connected SSH shells require the displayed resolved `user@host:port` and alias to be reviewed and the remote-state acknowledgement checked; OpenSSH applies its configured host-key policy, while kwiNG cannot inspect the remote foreground program. Paste queues one line without Enter. **Review and Submit** opens a second dialog showing the exact command and every endpoint, then sends Enter to each selected shell. The model rechecks recipient identity, route and eligibility before dispatch; a process or connection change stops further sends, but already-submitted commands cannot be recalled. Clipboard/PTY writes may be rejected independently. The second review offers an opt-in **Remember this command in this window until it exits** checkbox. Remembered commands stay in memory, move to the top when reused, and are capped at 20; **Clear Recent** erases them. History starts empty and is off by default.
- **Live Input Broadcast** is a separate mode in that recipient dialog. Select 2–256 eligible panes in this window and include the focused pane as the source. Choose all eligible panes in the window, active panes in the current tab, or only panes currently visible in the active tab layout; maximize mode narrows the visible set to the focused pane. You can also select a named tab group plus the focused pane. Every shortcut fills the same reviewed, editable recipient list. Save up to 20 named recipient sets in this window and reload one later; a set stores pane identities only, refreshes current routes and eligibility, and refuses to load if any saved pane is missing or ineligible. Forget a set at any time. Use **Import…** or **Export…** to move versioned JSON sets between kwiNG installs. Import previews tab/pane positions and SSH routes, adds identities only, and sends no input. Export files can contain SSH host names, aliases and pane placement. Successful one-shot submissions can be remembered in the current window, with a separate per-command opt-in to save up to 20 command strings in local app settings across restarts; both options start off, and **Clear Recent** clears both histories. Device history is separate from shell history, shared with other windows, and may contain secrets, so leave persistence off for sensitive commands. Recipient sets stay in memory unless you explicitly choose to keep one on this device across restarts. A durable set stores its name, tab and pane positions, preset, and SSH route locally; it resolves only when every saved target matches exactly once, then shows the refreshed recipient list for a new review. Missing or ambiguous identities are refused. Local panes must be verified idle interactive shells. Connected interactive SSH sessions can join after a separate acknowledgement that shows the resolved `user@host:port` and any configured alias; OpenSSH applies its configured host-key policy, while kwiNG cannot inspect the program running on a remote host. After review, each encoded key or IME commit from the source is copied to the other selected panes; paste, one-shot group actions and programmatic sends do not enter the broadcast path. The inline status shows each recipient by pane title and context and offers **Pause**, **Resume**, **Change Recipients** and **Stop**; Ctrl+Shift+Backspace stops immediately. Changing recipients requires a fresh remote acknowledgement. While paused, the source pane continues receiving input and the status says how many other panes are excluded. A busy local recipient pauses fan-out; remote foreground activity cannot be observed. If a write is rejected after fan-out began, the stop status counts how many panes kwiNG accepted the latest input for; this does not confirm that a shell consumed the bytes. Changes to recipient identity or route, privacy, read-only state, terminal mode, input buffering, shell context or source focus stop it. Resume rechecks every pane. Inspect all recipients before retrying after a stop. Never use group input for passwords or other secrets.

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

Use **Switch Workspace** on a saved set to open its layout as a new running
group and hide the currently visible group. **Open New Windows** remains
available when you want both groups visible. Hidden groups keep their original
terminal sessions and processes alive; choose the **running workspace** entry
in the same picker to reveal those exact windows again. Switching never
restarts a shell that is already running. Private panes stay in their live
window and are omitted from the live review. Closing a hidden window still
closes its sessions normally. **Switch to Previous Workspace** toggles between
the two most recently active groups and can be assigned a keyboard shortcut.


## Terminal Workgroups

Open **Terminal Workgroups…** from the File menu to save or enter a named
Workgroup. A definition keeps the current session as its main session and adds
peer, split and tab companions in order. Peers share a pane and switch in place
with previous/next, numbered and optional per-peer keyboard shortcuts. A custom
shortcut uses one chord with at least two modifiers; a conflict reports
instead of choosing a peer arbitrarily. Splits let you choose an earlier split
or tab as parent, a side and a size.
Each companion can select its own terminal preset, launch command and mode.
Regular starts immediately. Diff shows a waiting message in Git repositories and
starts when staged, unstaged or untracked changes appear; outside Git it starts
immediately. Code Review asks for a multiline prompt, shows the exact resulting
commands, then starts them after you choose Start Review. Reusable named prompts
and a remembered model choice are available in the dialog. A command can include
`\(codeReviewModelFlag)` and `\(codeReviewPrompt)` to receive the optional model
flag and prompt as shell-quoted arguments. Save definitions separately or transfer
them through the workflow import/export dialog.

Enable **Automatically request a review when the main session becomes idle** on
a Workgroup with exactly one Code Review companion. Each local main-session
busy-to-idle transition sends the most recently saved review prompt to that
companion, or uses a built-in working-tree review request if no prompt is saved.
If a review is already running, kwiNG skips that idle event. SSH sessions keep
the manual prompt flow until remote idle detection is supported.

When Clippings is selected in a Workgroup session toolbar, use the **Clippings…** button to add titled findings
or notes to the active Workgroup, select entries to copy or send to its main
session, and remove entries when they are no longer useful. Multiple entries
are joined with a line containing `--`; sending uses the normal paste path and
does not press Enter. Workgroups can also enable **Automatically send review
clippings to the main session when review becomes idle**. On a local session,
that sends new entries added by the Code Review companion once after its
busy-to-idle transition. If the main session is busy then, delivery waits
until it becomes idle. Private-source entries are removed. **Archive and clear**
snapshots the live list; Back and Forward browse up to 20 bounded, read-only
snapshots and return to the live list. Archived entries can still be copied or
sent to main. Snapshots persist in an owner-only local file and return when you
exit and re-enter the same saved Workgroup revision. Entering a private pane
purges that pane's live and archived entries.

Review commands can manage the same shared list through kwiNG's automation API.
General `kwing --add-workgroup-clipping` and `--delete-workgroup-clipping`
commands can use an explicit `--target <session-id>`. Claude Code templates can
instead use `kwing --workgroup-review-add-clipping` and
`--workgroup-review-delete-clipping <id>`; these always use the calling pane's
`KWI_SESSION_ID` and reject `--target`. The generated owner-only settings JSON
exposes only these review-pane add/delete commands through
`\\(codeReviewSettingsFile)`. The versioned
`Automation1.WorkgroupClippingAction` operation exposes the underlying actions
through D-Bus and native activation.

Each saved Workgroup also lets you choose and order toolbar items independently
for the main session and every companion. The available tools are the peer
switcher, Git Navigator, Clippings, Review Prompt/model, Auto-Request Review,
Auto-Send Clippings, AI usage, and a flexible spacer.
Git Navigator keeps status, base selection, changed-file navigation, refresh, and a Copy Branch action
together in one panel. Each session can define a per-file command; the main
session and companions show its shell-quoted preview before running it in that
exact live session. You can assign per-session shortcuts to Previous File, Next
File, and Refresh; conflicting chords within a Workgroup recipe are rejected. Review Prompt/model opens the existing prompt editor; when
the Workgroup is already active, submitting a new request sends its previewed
command to each configured Code Review companion. Auto-Request Review toggles
on the main session, while Auto-Send Clippings toggles on the Code Review
session. Changes update the saved recipe only when its active revision still
matches. Saved Code Review system guidance is stored in an owner-only local file and is available to local command templates through the shell-quoted `\(codeReviewSystemPromptFile)` path. The default guidance asks local reviewers to publish actionable findings with `kwing --workgroup-review-add-clipping` and withdraw their own findings with `kwing --workgroup-review-delete-clipping`. The shell-quoted `\(codeReviewSettingsFile)` path provides a Claude Code JSON settings file that allows only these session-bound clipping commands. SSH prompt/settings-file delivery and settings formats for other providers remain open.

Add **AI usage** to a main or companion toolbar to show Claude's aggregate and
model-specific weekly usage bars with reset details. Click the item to open the
details and refresh. Leaving the command blank runs `claude -p /usage`; a custom
command may instead print `{"bars":[{"label":"Week","short":"W","fraction":0.25,"detail":"resets Monday"}],"error":null}`.
Fractions must be between 0 and 1. Polling defaults to 60 seconds and accepts
5 through 3600 seconds; a command is stopped after 40 seconds. Output and bar
fields are bounded before display. The built-in text parser reads Claude's
`Current week` lines. The gauge runs local commands only, so SSH and container
sessions show an availability message instead of running the command remotely.

Entering a Workgroup starts companions in the main session's current directory.
For an SSH main session, kwiNG reuses its reported host route and remote working
directory, keeps SSH host-key checks enabled, and does not forward the agent,
X11 or existing forwards. Exit Workgroup closes its companions and returns to
the original main session. Closing the main session also closes its companions;
closing a companion removes only that member. Output watches can enter a named
saved Workgroup or exit the active one.

By default, each active Workgroup session has a **Git Navigator** entry in its pane toolbar.
For local, non-container sessions it refreshes branch status and changed files,
lets you choose `HEAD`, a local/remote-tracking branch, or a tag as the comparison base,
and provides previous/next file navigation. A companion can define a per-file
command using `\(file)` and optionally `\(gitBase)`; kwiNG previews the fully
shell-quoted command before sending it to that session. The navigator does not
run commands for private, read-only, SSH or container sessions.

Saved review prompts and the last selected model live in application settings;
unsaved prompt text is transient and is not stored with the recipe. Other provider-specific Code Review settings formats, SSH Code Review prompt/settings-file delivery, SSH/container idle detection,
SSH/container Git navigation, SSH/tmux clipping delivery and auto-send remain
open. Container main sessions and crash recovery of active
Workgroup membership are not supported yet. SSH peers open new SSH connections
using the host's existing OpenSSH configuration and authentication path.

On the next normal launch, choose **Review recovery** to inspect an interrupted
workspace. **Later** leaves the checkpoint in Workspaces. Under **Settings →
Behavior**, turn on **Automatically recover workspaces after a crash** to open
a single unambiguous local window set or, if there is no set, one local window.
This takes priority over the last saved layout. Multiple candidates of the same
kind, missing folders or profiles, remote or container panes and multiplexer
attachments require review. Launching a command, directory, preset, new tab or
quick terminal leaves checkpoints alone.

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
terminal intercepts before saving. The inspector is read-only; external
desktop, shell and multiplexer bindings are not fully observable.

## Keyboard and accessibility

**Clear Scrollback**, **Reset Terminal** and a change to **Private Workspace
Pane** require confirmation. Check the pane named in the prompt. Escape
cancels the change. Use the separate **Stop** control to end sharing immediately.

Use **Ctrl+Shift+P** and search **Focus Pane Divider** to move keyboard focus
from the active terminal to its nearest divider. Use the direction arrows shown
by the divider to resize panes. Hold **Shift** for larger steps and press
**Escape** to return to the terminal. Press **Ctrl+Shift+F6** to focus tabs
or **Ctrl+Shift+F7** for the toolbar. Change these shortcuts under Keyboard.
Tab and Shift+Tab move among controls. With terminal focus, Tab goes to the shell. Icon-only controls expose their action name and show the
same hint on keyboard focus as on pointer hover. Search in the terminal
with Enter for the next result, Shift+Enter for the previous result, and
Escape to close the Find bar. Focus a tab and press Shift+F10 or the Menu key
to open its context menu. F1 in a workspace tool opens its help topic. Closing Help
restores the invoking control when it is still available. The **Panes** menu and pane context menu include actions to move
the active divider in each direction. See the
[accessibility guide](accessibility.md) for the
expectations and the [native qualification matrix](native-qualification.md#manual-nvda-voiceover-orca)
for screen-reader testing status.

Use **Focus Mode** (Ctrl+F12) to hide kwiNG's tab strip, toolbar, message strip
and application menus while keeping the operating-system window controls and
pane headers. It is independent of Full Screen. Toggle it again with Ctrl+F12
or find it with Ctrl+Shift+P; **Appearance → Start new windows in Focus Mode**
sets the initial mode for newly opened windows.

## Tabs and quick terminal

Scroll over the tab bar to see hidden tabs while keeping your current terminal active. The wheel moves up and down in the sidebar or across the top or bottom bar. Click a tab to switch to it.

Use **Tabs → Organize Tabs** to check individual tabs or **Select visible**
after filtering. Move the selection to either end of its pin section or
to a new window with its processes intact. Pin, unpin, group or review a
bulk close. Changing the filter clears the selection. Right-click a grouped
tab and choose **Collapse Group** or **Expand Group**. Active tabs, pins and
ringing tabs remain visible. Other tabs are still available in Organize Tabs.
Saved layouts and crash recovery preserve collapsed groups, tab colours and
custom icons. Adding a layout to an open window keeps the current state of
any matching groups.

Right-click any tab to act on it while leaving the selected tab in place. With keyboard focus on the tab, press **Shift+F10** or the **Menu** key. Right-click empty space in the tab bar to create a tab, choose a preset, reopen a layout, search or organize tabs, or change the bar position.

When the bar is full or hidden, choose **Tabs → Tab Options** for the active tab or **Tabs → Tab Bar Options** for the entire bar. Both actions are also in **Find an Action**. With a hidden bar, right-click the terminal to reach both menus. In **Search Tabs** and **Organize Tabs**, right-click any open tab’s row or use its **…** button to manage it without switching to it.

- **View Agent Browser** opens the local operator dashboard for the selected tab's active pane on systems with the Snape browser socket. **Take Control of Agent Browser…** requests a confirmation in that dashboard. Authenticate there, then choose **Return to agent** when finished. No operator key travels in the link. A tab with several matching sessions requires you to select one. Private panes and detected SSH sessions omit these controls.
- **Rename Tab** lets you give a tab a label of up to 128 UTF-16 units. Double-click the label or press **Ctrl+Alt+S** for the active tab. Enter saves and Escape cancels. Choose **Use Automatic Title** or save an empty label to follow the selected pane. **Restore Launch Name** brings back the original launcher label when available.
- **Tab Appearance** changes the colour marker and icon. Each icon has a bundled fallback if your desktop theme lacks it. Status badges remain visible and pending bells take priority. Labels, appearance and groups travel with saved workspaces and eligible recently closed layouts.
- **Duplicate Tab** opens a fresh tab using the active launch preset, working-directory context and container. It does not clone the current process or its shell-modified environment. The action is unavailable in a private pane.
- **New Tab Here** starts a fresh shell in the clicked tab’s selected local directory. **Duplicate Tab Layout** recreates eligible local shell panes, split ratios and directories with fresh shells. Neither action replays a command or reconnects a remote session.
- **Current Pane** offers right and downward splits, directory copy and open actions, and activity and silence monitoring. Directory actions require a readable local directory outside private, SSH and container sessions.
- **Tab Alerts** lets you visit a specific alerting pane or dismiss alerts on that tab while preserving unread-output markers.
- **Assign Group** creates, changes or removes a group. Move tabs within their pinned or unpinned section, transfer a live tab to another open window with **Move to Window**, or detach it to a new window.
- **Close Multiple Tabs** skips pinned tabs and asks for confirmation once, even if ordinary close prompts are disabled. Review the count, titles and running-command warning. Changes to the affected tabs or panes invalidate the confirmation.

The embedded KDE terminal has one pane per tab. Right-click inside the terminal for **Tab Options** and **Tab Bar Options**, including the option to show the bar for a single tab. Its tab menu provides naming, appearance, grouping, pins, local directory and session tools, tab recovery and bulk close. Splitting and moving tabs between application windows are available in the standalone app.

- **Missed bells** mark each affected tab with a bell and a highlight. The bell beside the application menu counts tabs waiting for attention across windows in this instance, including tabs scrolled out of view. Private panes only contribute to the count and list in their own window. Select the count to list just the ringing terminals. Repeated bells in the same tab count once. If several panes rang in that tab, the list shows each pane separately.
- **Clearing a bell** only affects the terminal you visit. Opening the list or returning to the window leaves the markers in place. If the ringing pane was already selected, click or type in it or select its tab again. Bells also appear in **Search Tabs** (Ctrl+Shift+O), **Organize Tabs** and **Find a Pane**, even when desktop notifications expire, status icons are hidden or the border flash is off.
- **Organize Tabs** shows the current window's tabs by stable identity. Pin or unpin a selected tab, assign a group, explicitly sort by title/group or move focus to the tab. Pinned tabs are protected from individual closure; unpin to close. Pins do not make a window or its processes immortal. The arrangement and groups are stored with saved workspaces.
- **Recently closed** in Organize Tabs holds up to 16 explicitly closed local-shell tabs and splits in this window. Reopening a split preserves the surviving pane and restores the previous split direction and ratio when its sibling is still available. Otherwise the shell opens in a new tab. Review the directories before reopening with fresh system shells. No prior command, profile environment, remote/container transport or terminal history is replayed. Private panes are excluded; closing the window clears this list.
- **Summon Quick Terminal** creates one compact dedicated terminal window, or activates/minimizes the existing one without replacing its sessions. While kwiNG is running on KDE Plasma, a global shortcut defaults to F12 and can be changed in System Settings → Keyboard → Shortcuts. Behavior settings choose the display for a new window (active window, pointer, or primary display), set its width and height from 30–100% and 20–100% of that display, and optionally hide it after focus leaves. Display and size settings apply when a new quick terminal window is created. To start kwiNG when it is closed, or on another desktop, assign standalone `kwing --summon` in the desktop's global shortcut settings; it cannot be combined with other launch arguments. Closing the window still follows normal terminal-close behavior. X11 places the window at the top on initial creation; Wayland placement and focus are compositor decisions.

## Connection and console providers

The **Connections and Tunnels** dialog saves destination bookmarks, not passwords or key material. Organize them with slash-separated nested group paths and up to twelve tags; selecting a parent group includes its child groups, and the tag filter matches every entered term. Group paths, tags, inherited settings and per-host overrides are included in reviewed portable exports and imports. Groups can provide an SSH login user, port, comma-separated jump-host chain, identity-file reference and environment rules. Enter one `NAME=value` rule per line; `-NAME` removes a value inherited from a parent group. Blank identity fields inherit the parent; hosts can override a group identity or reset to OpenSSH defaults. Defaults cascade from parent to child, then per-host rules override them; a `user@destination` login takes precedence for the user. Identity references point to readable local files; kwiNG checks the file again at launch and never reads or stores its contents. A portable export includes the path only, so import on another machine requires a matching local file. OpenSSH-backed SSH, SFTP console, Mosh bootstrap, forwarding and remote Linux snapshots receive `-i` and `IdentitiesOnly=yes`; this suppresses unrelated agent keys, while additional `IdentityFile` entries in SSH config can still be tried. The KDE SFTP browser applies the selected user and port but warns when libssh cannot apply a saved identity, jump chain or environment values. Environment values are portable, non-secret host metadata, and the destination server must allow each variable through `AcceptEnv`. kwiNG previews resolved values and their sources before launch, then passes them through OpenSSH `SetEnv` for SSH, SFTP console, Mosh setup and remote Linux snapshots. Forwarding has no remote session channel, so managed and one-off tunnels clearly say the saved environment is not sent. OpenSSH expands its supported tokens in environment values and a saved profile's explicit `SetEnv` list takes precedence over `SetEnv` declarations in the local SSH config. OpenSSH reads command-line settings ahead of config-file values ([ssh_config](https://github.com/openssh/openssh-portable/blob/master/ssh_config.5)); other options and host identity checks remain with OpenSSH. The dialog also indexes literal Host aliases in the user’s `~/.ssh/config` and bounded static Include files and globs. This is not a complete effective-route resolver: dynamic configuration and Match commands are not evaluated by discovery. The installed client interprets the rest of the real config; kwiNG does not bypass host-key verification.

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

**Local Files** and **Remote Files** show 250 entries per page, with folders
first. Enter part of a name to filter the entire folder, including later
pages. Back and Forward return to the previous folder, filter, page and
selection for this dialog. Disconnecting clears remote navigation. Paging
rescans the directory to avoid retaining every entry in memory. A remote
page can take time on a slow link. Cancel stops the read without starting
a transfer.

Keep the remote text editor open until the server confirms the save. If you see
a conflict, copy the draft or save a new sibling file and compare it with the
original. If staging succeeded but the final rename failed, inspect the reported
path before retrying. A draft is held in memory only while editing.

- **Managed SSH Tunnels** is an alternative to the interactive client-tab workflow. Select a destination and local, SOCKS or reverse mode; review the endpoints and acknowledge the remote listener for reverse mode. OpenSSH must be able to authenticate with a previously trusted host key without prompting. The status indicates whether OpenSSH accepted the request, not whether the final service responds. Stop the managed tunnel using its row. It remains active while its owning window is open and is stopped when that window closes. The server controls remote listener exposure; local binds are loopback only.
- **Remote Files (SFTP)** requires KDE's installed KIO SFTP worker. Enter explicit `user@host`, port and absolute directory; the provider handles authentication and host trust. Do not assume an SSH alias resolves identically in this provider. Browse directories, toggle hidden entries, filter names, and preview bounded regular UTF-8 text. Select a local folder for a download or a local regular file for an upload. Review the queued source, destination and progress before starting. Regular transfers reject existing destinations. Each file is copied through a randomly named sibling staging file; Pause or Retry / resume keeps it in the window-owned queue. The app compares each staged prefix byte against the original source, transfers only the remaining bytes, verifies the full result, and publishes via a no-overwrite rename. Retry is explicit; an owner-only endpoint journal automatically restores unfinished rows and owned staging metadata on reconnect to that endpoint. Review the entries before restarting writes. Removing an interrupted row leaves the named private partial for explicit cleanup. Do not edit staging files. Folder upload/download builds a bounded 128-item manifest with new directories followed by their children; links, special files and existing destinations are rejected. Review every path in the queue, then start. Cancellation or failure can leave a partial tree: inspect it before retrying. Enable Retry reads for three bounded retries of interrupted directory listings; no writes are replayed. Open a regular UTF-8 preview and choose **Edit text**. **Compare versions** reads a fresh server snapshot beside your draft. Switch to **Original** to check the version you opened. Escape cancels the read or returns to the draft. **Load snapshot** requires confirmation before discarding the draft. If the server changed, save your work as a new sibling or load the reviewed snapshot before editing again. Saving defaults to a new sibling. Replacement is explicit; the remote source is re-read byte-for-byte, a sibling is staged, the source is rechecked again, and the SFTP worker is asked to rename it (never delete the original first). SFTP has no compare-and-swap guarantee: changes between comparison and rename, server rename semantics, and ownership/special metadata still need provider-specific verification.
- **Remote Linux System** accepts an SSH destination and queries fixed read-only metrics. It requires a trusted host key and noninteractive OpenSSH authentication. Request once, or opt into refresh every 15 seconds while the dialog is open. Optionally include process names for the authenticated remote user. A failed request stops periodic refresh; no arbitrary commands, logs or process-killing actions are supported.
- **SSH Key Agent** lists public fingerprints from the currently available OpenSSH agent. Use the reviewed action to choose an identity file, add/remove it, or lock/unlock the shared agent. Add can request a key lifetime or confirmation for each use; the agent controls support. Operations run `ssh-add` with separated arguments in a fresh private pane; any prompts are handled by that client, not by the application. The agent may be shared by other apps. This does not create a password vault or lock the application.
- Install OpenSSH and the KIO SFTP worker separately where the packaging system does not provide them. The Flatpak manifest allows networking for these tools; provider availability inside the sandbox still determines what works.

## Local administrator sessions

Choose **New Elevated Tab**, **New Elevated Split** or **Edit Protected File** in
the File menu or action picker. Check the target account (initially `root`) and
the displayed arguments. These actions start a fresh private session on this
computer, including when the active pane is connected to another host.
The original pane stays open. The provider handles authorization and prompts.
kwiNG never asks for the administrator password in the launch dialog.

**Auto** prefers an installed `run0` on a systemd host, then `sudo`, then
`doas`. Choose a specific provider to require it. A rejected request ends
there. Protected editing always passes one absolute local path to `sudo -e`.
kwiNG remembers the provider and accent preference after launch. The account
and file fields are reset for each new request.

A **PRIV** badge and optional accent indicate an administrator request, an
observed foreground helper or a reported user change. Compatible applications
can report nested hosts, containers, virtual machines and account changes via
[OSC 3008](https://uapi-group.org/specifications/specs/osc_context/).
A reported name is a hint from terminal output. It can be missing, stale or
forged. SSH and multiplexers may filter it. Verify identity on the target host
before relying on it. Disabling the accent leaves the text indicator in place.

During a detected privilege change, group input and draft insertion are
blocked, active sharing stops and runbooks pause new steps. You can still
type and paste directly. Review multiline pastes even if you previously
disabled the general warning. Reopen a stale review after the context
changes. A manually elevated shell can still have an active recording or
timeline capture. Use a private pane before handling sensitive output.

## Output, local files and portability

Semantic OSC 133 prompt markers distinguish initial, secondary, continuation
and right-hand prompts. The timeline retains the bounded prompt kinds observed
for each result, and only the initial prompt begins a command result. When the
shell reports an `aid` value, the timeline shows it with the result and uses it
to prevent a different nested shell's marker from finishing that command.

- **Terminal Recordings** captures incoming output only after you explicitly start. The pane shows recording or paused status. Pause skips output; resume starts a fresh playback screen. Stop saves a bounded local recording. In the recording dialog, play, seek or delete saved recordings; styled graphical playback and accessible text have no attached PTY. Saved recordings can also be bookmarked and given a bounded plain-text note; bookmarks sort first. When kwiNG can resolve an SSH connection, the catalog stores its host name with the recording and does not store the SSH user name. These details are written locally with the recording and are excluded from portable playback exports. Alternatively choose **Start Timestamped Log** with one to eight segments. At each 8 MiB, event-count or duration boundary, rotation commits the previous segment and continues with the next complete event under the existing 128 MiB / 64-file local quota. No prior recordings are automatically deleted. Stop and export UTC receipt timestamps, monotonic elapsed offsets and base64-encoded incoming bytes as JSON Lines to a new local file. Segment files retain a capture UUID and ordinal; **Export saved segments…** combines the listed contiguous segments into a version-2 JSONL file with explicit segment numbers and per-segment elapsed times. Each segment starts an isolated replay screen; earlier terminal state is not reconstructed. Export never includes uncommitted live output and refuses missing/out-of-order segments or an existing destination. This is not reconstructed historical command time. Echoed commands and secrets can appear; inspect and remove sensitive recordings explicitly.
- **Saved recording search** filters the local recording catalog as you type. Search the resolved SSH host, capture date, note, segment number or recording type; every search word must match, and terms can match across different fields.
- **Bookmarks and Exit Watch** creates a bookmark at the selection start or viewport top, with an optional note. Jump to a retained position, edit or remove the note. Marks can expire and never persist across sessions. Process-exit watches hold the matched exited pane for review, rather than tracking every shell command.
- **Output Watches · Keep desktop awake while a job runs** can be set On or Off for one pane. When On, kwiNG asks the freedesktop idle-inhibit service to keep idle actions (including automatic suspend) from running only while that pane is busy with a foreground job. It releases the request on job completion, when the setting turns Off, when the pane becomes private, or when the session ends. A desktop without that service leaves the setting inactive.
- **Command Timeline** records shell-reported command results after Start tracking. It accepts OSC 133 and OSC 633 marks, and uses OSC 3008 command boundaries when shell marks are absent. Results indicate observed privilege changes. The OSC 3008 command line is ignored. Without integration, the dialog offers reviewed temporary setup for Bash 4.4+, Zsh, Fish, PowerShell ConsoleHost with PSReadLine, Nushell, Elvish, tcsh and Xonsh; execute or paste it yourself. Nushell emits OSC 133 and OSC 633 by default, plus OSC 7 on non-Windows. Elvish and PowerShell setups append or wrap existing interactive hooks without editing startup files. tcsh emits start, prompt and shell-reported status marks but not command text; its snippet replaces the special `precmd` and `postcmd` aliases for that shell session, so merge it by hand if they already contain custom commands. Xonsh uses interactive command events and reports shell-reported command text and status. PowerShell reports native process exit codes and leaves PowerShell errors or interrupted/empty input without an invented numeric status; Elvish leaves exceptions with unknown status. Results can include reported status, timing, a user label and shell-reported command text. Move through shell-marked commands, select the latest marked command output in the terminal, search by command or label, copy a command, or insert it into the current pane as an unsubmitted draft; insertion does not send Enter. Arm **Alert when this or the next command finishes** to get one completion notice without capturing command text or output. Command text capture is a separate opt-in, capped at 4 KiB per result, and can contain secrets. Optionally keep up to 200 shell-reported command lines in the local settings file across restarts; this saves only commands captured by the timeline and skips private or privilege-boundary results. Each saved command includes the local directory or remote OSC 7, OSC 9;9, or Report Directory file URL active at its command-output boundary, plus active-connection or regex-reported nested SSH user/host context. Local directories follow OSC 7 or Windows Terminal/ConEmu OSC 9;9 reports, including quoted Windows paths. Use **Scope command history** to show all contexts, the current local directory, remote directory, SSH user, host, or user/host pair. Remote URLs are display and search context only, never local paths. Other remote-provider directory protocols and full nested container context remain open. Turning persistence off erases saved commands and context. Output capture is a separate opt-in capped at 32 KiB per result and replays text only. Preview or copy a completed captured result from the timeline; copied output is the bounded text replay, not full-screen graphics. Timeline output stays in memory and the live timeline keeps at most 32 results. Other active recordings can preserve shell integration data. Markers can be emitted by any terminal program and are not verified process results. Clearing/resetting the pane or enabling private mode wipes that pane's timeline data.
### Attention history

- **Attention History** lists recent terminal bells, activity and silence alerts, output-watch matches, watched process exits and shell command completion or failure. Open **Output → Attention History** or find it in the action picker; use the arrow keys to move through recent events, press Enter to return to a still-open pane, dismiss individual events, or clear the list. The per-window list holds at most 100 events in memory and stores only event kind, time and an in-memory session reference; it never stores terminal output, command text or notification bodies. The list disappears when the window closes, and entering private mode removes that pane's events. In Settings → Behavior, filter desktop notifications independently by event type and optionally allow delivery while the pane is focused; filtered events can still appear in history. Operating-system notification settings still apply.
- **Quick Select Visible Text** finds URLs, visible OSC 8 terminal hyperlinks, paths, file-and-line references, IPv4 addresses, standalone numbers, hexadecimal IDs and matches from custom patterns in the visible terminal viewport. A hyperlink candidate shows its visible label and keeps the original destination for the explicit **Open Link** action. It recognizes unquoted diagnostic paths with spaces, quoted `path:line[:column]` references, MSVC `path(line[,column])` diagnostics, Python `File "path", line N` tracebacks and .NET `path:line N` locations. In Appearance, enter up to 16 regular expressions, one per line and at most 128 characters each. Name a `target` capture group to select only that part; otherwise the full match becomes a target. Other named groups stay attached to the match and are available to reviewed URL or command actions as `{{group:name}}`. A match is limited to 16 named groups and 8 KiB of captured text; over-limit matches are omitted. URLs encode captures and commands receive each expanded argument directly, without a shell. Open Quick Select with Ctrl+Shift+Space or from the Output menu, choose a target type, then type a displayed keyboard label or filter candidates by text. Enter selects and copies the current entry; typing a full uppercase hint copies and inserts its target through the normal paste policy. Partial filters never insert. **Quick Select a Word** also lists individual visible words. In Appearance settings, choose a hint alphabet of 2 to 64 unique visible ASCII characters and a zero-based starting offset; labels stay fixed-width and unambiguous across alphabet boundaries. Check up to 64 targets to **Copy Selected** or **Insert Selected**. Choose line breaks (default), spaces, comma and space, no separator, JSON, or an automatic joiner. Automatic uses spaces when all targets are words, URLs, IP addresses, numbers or hashes; it uses line breaks when paths, file-and-line targets or custom matches are present. Choose one target by its 1-based screen-order position when you only need one item from a batch. Set trailing space to automatic (appended only for multiple selected targets), always, or never. Copy batches are bounded to 1 MiB and insert batches to 256 KiB. Batches can copy to the system clipboard or the platform primary selection, or save the joined text to a named buffer after you review it; insertion uses the normal paste policy, including multiline confirmation, and never sends Enter. In Appearance, configure up to 16 named reviewed actions using an HTTP(S) URL template, a program with direct arguments, `handler:PROGRAM [ARGUMENT…]`, `clipboard:standard`, `clipboard:primary`, or `buffer:NAME`. Handler programs receive one bounded JSON document on standard input with a `version` field and a screen-ordered `matches` array containing each selected target, kind, screen coordinates, optional URL destination and custom pattern index, and named captures; the review shows the exact JSON, and kwiNG launches the configured executable directly without a shell. Use only a trusted program; handlers are disabled in private and privileged panes. Use **Use Multiple Actions…** to choose several for one target and review each resolved destination, direct argument or handler program; they run in settings order after kwiNG rechecks the terminal frame and saved actions. From the selected-target batch menu, **Run Actions on Selected…** previews the exact joined text and common named capture values, then runs compatible destinations once in settings order after rechecking every target, the joined values and the full action definitions. A later failure leaves earlier completed effects in place. Named buffers are temporary, bounded, searchable, and pasted through the same review path; entering a private pane clears them. **Insert into Terminal** remains available for one target. **Open Link** appears for a selected URL and uses the desktop link handler only after you choose it. **Open in Editor…** appears for a selected path or file-and-line target in a local, non-private terminal. Review the canonical local file and line, choose an installed VS Code, VSCodium, Kate or JetBrains editor command, then confirm. The file is rechecked before launch; SSH and container targets are refused instead of being resolved against local files. Custom patterns match visible output only; they do not search scrolled-off history or execute the match.
- **Paste History** starts off. Turn on **Remember copies and pastes here** to collect explicit terminal copies and accepted pastes from eligible local shells in this window. Collection pauses during detected privilege changes. Paste collection also skips busy, remote, container, alternate-screen and hidden canonical input. Hidden raw input also requires bracketed paste. Sessions without a reliable foreground check are skipped. Screen content alone cannot identify a password prompt. Unrelated clipboard changes are ignored. Search the latest 20 entries (up to 32,768 characters each) and select one to paste through the normal read-only and multiline confirmation policy. Longer entries are skipped. History is shared between kwiNG windows in the current process. It stays in memory unless **Keep on this device after restart** is enabled, which stores the bounded list in the local kwiNG settings file. Turning persistence off erases the saved copy; **Clear History** erases both saved and in-memory entries. Entering a private pane clears history and turns collection off in that window. History is not synchronized. Treat collected commands and copied output as sensitive.
- **Save Output As** offers plain text or a structured JSON Lines file with a schema header, export-time UTC timestamp, and ordered UTF-8 text chunks. It streams retained history; it does not infer historical per-line timestamps. Use **Save Selected Text As** for the current selection (up to 8 MiB), with a review check before save. **Save Redacted Output** takes up to 16 unique, exact case-sensitive literal terms, previews up to 8 KiB of the selection or retained history, and replaces matches across stream chunk boundaries with `[REDACTED]`. JSONL redacted exports use schema version 2 and record that literal redaction was applied without recording the terms. Rules stay temporary; automatic password detection is not provided, unmatched secrets can remain, and private panes are refused. **Print Selected Text** uses a separate native print dialog, refuses stale or private selections and prints reviewed plain text only.
- **Output Watches** accepts one to four case-sensitive literal phrases, any/all/ordered matching within a bounded 4 KiB stream window, a bounded line-end regular expression with optional Instant matching before newline and an exact case-insensitive foreground-job name gate, or session events. Event watches cover prompt marks, tracked command completion/failure, bounded OSC identifier/payload pairs, DCS/APC/PM/SOS control strings, directory and SSH identity changes, foreground jobs, long-running commands, idle/activity, bell, terminal notifications, progress-bar appearance/disappearance, kwiNG and OSC 1337 session variables, and session end. OSC filters match the identifier and expose `{0}` as the identifier and `{1}` as the payload. Variable Changed accepts variable:name-regex;value:value-regex, with an optional value filter, and exposes new value as {0} and variable name as {1}; older combined-regex filters remain supported. Control-string filters match bounded valid UTF-8 data in `FAMILY:payload` form, such as `DCS:q;item`; strings over 4 KiB or canceled before ST are ignored, and at most 64 OSC/control-string events are surfaced per incoming batch. Long-running command actions expose `{0}` as the command and `{1}` as elapsed seconds. Native prompt and command event watches consume shell integration markers; adding one starts metadata-only command tracking. An Instant regex Report Prompt action can supply a local semantic prompt boundary for shells without native OSC 133 marks. Event filters use bounded regular expressions or seconds (30-second idle and 60-second long-command defaults); command-finished/failed filters also accept success, failure, unknown, or exact `exit:N` status; a long-command filter can add a command-name regex after a semicolon. Regex output watches cap lines at 4 KiB and PCRE match/depth work; each checks at most 64 complete lines or partial-line updates per incoming batch, with skipped checks counted. Most watches use a five-second repeat cooldown and can be reordered to set priority; Report Prompt repeats every match without that cooldown. Actions can post an attention notification, request native window attention until the matching window becomes active without activating it, or start/stop per-session input buffering. The input buffer displays its byte count, blocks new input at 64 KiB, sends the exact ordered bytes when stopped, and clears on private mode, read-only mode or session end; choose **Send buffered input** or **Discard** in its status message. Actions can also ring the terminal bell, set a pane title, tab status or tab color, report an existing absolute local directory or user/host identity from a regex capture, emit an app-level prompt-detected event from a regex match, create a named mark at the active terminal position, create a capture-templated named mark, or stop scrolling on a mark, highlight matched text or its visible logical line in a user-selected color, set a named session-local variable, capture a matching line or event value, turn regex-matched text into a bounded HTTP(S) hyperlink, attach a reviewable note to a regex-matched line, open the credential vault from a regex match with an optional static exact saved label, change matched-text foreground/background or bold/italic/underline/strike style, show a local alert from a user-authored template, turn program marks, command failure/completion alerts, activity/silence monitoring, read-only input, text-watch inspection of alternate-screen apps, metadata-only command-timeline tracking, separate command-text/output capture, and terminal checkbox settings for scrollbar visibility/auto-hide, visual bell, cursor blink, bold font and bright bold colors, Sixel rightward scrolling, multiline-paste confirmation, copy-on-select, link-click modifiers, alternate-mouse-scroll, application-title, mouse-reporting and separate mouse-wheel, click/drag and alternate-screen-only permissions, and whether approved clipboard pastes use bracketed framing when the foreground app requests it. Alternate scroll follows the app request by default; disabling application title changes suppresses subsequent terminal title messages while manual kwiNG titles remain separate. Mouse reporting follows app-requested modes unless disabled per pane. Separate settings control wheel and click/drag delivery, and an optional alternate-screen restriction suppresses mouse reports outside full-screen apps. Turning alternate mouse scroll off suppresses its wheel-to-arrow conversion while preserving other scroll and mouse-reporting behavior. Turning bracketed framing off keeps paste sanitization, multiline confirmation and input safeguards. These overrides do not alter saved application preferences. Capture changes apply at shell command boundaries; turning capture off erases unfinished active command data, and captured text or output may contain secrets. Stopping timeline tracking keeps completed results. Event watches continue when alternate-screen text watches are off, enter or exit a named per-window tab group for the matched tab (without spawning additional sessions), prepare text for separate review, or send a user-authored template to the exact matching pane through the normal paste policy. **Send Text** preserves template spaces and never appends Enter; line-break templates and control-bearing captures are rejected, and finished, read-only and private targets are refused. **Run Command** submits the user-authored command to the exact matching pane and appends Enter when the watch fires; it rejects control-bearing captures and respects the pane's private, read-only, session, and input-buffer rules. Use it only for commands you intend the trigger to run automatically. **Run Coprocess** starts one local program per pane, forwards bounded PTY output to stdin and sends stdout back through the pane's normal interactive-input path; stderr is discarded and the active process has a stop control in this dialog. **Run Silent Coprocess** also diverts incoming bytes away from the visible terminal until the child exits while preserving session event processing. Capture substitutions are inserted into one argument after command-line splitting, never evaluated by a shell. Private, read-only and ended sessions cannot start a coprocess; privacy, read-only transitions and session end stop it. Set Named Mark creates a pane-local bookmark from a capture template; generated names must pass the existing 100-character name check. Regex watches can also fold retained output to the closest preceding mark with a matching name. The matched line stays visible; click the summary to restore the styled rows, and selecting or searching folded output expands the affected block. Output containing cursor-motion controls is skipped because its exact rendered row cannot be trusted. **Inject bytes into terminal input** accepts UTF-8 text and the escapes \a, \b, \e, \n, \r, \t, \xNN, \\, and \0 through \9 capture substitutions. Expansion is limited to 1 KiB and uses the pane's normal interactive input path, including its read-only and input-buffer checks. Alert messages use a bounded queue of eight pending entries; overflow is reported in a final summary. Alerts tied to live panes close if that pane becomes private or ends; a session-ended alert stays available once. Style changes use a bounded semicolon-separated definition such as `fg=#ffbf69;bold=on;underline=off`. They affect visible matched cells and can be removed with **Clear highlights and text styles**. The vault action opens the pane that matched and preselects only a saved label; the target stays fixed, must be private, and still requires native-store authentication and explicit confirmation before paste. It never inserts a credential by itself. Highlights, style changes and hyperlinks come only from regex text watches, stay bounded to visible terminal cells and clear on private mode or session exit. kwiNG retains at most 16 watch-link definitions, maps at most 32 visible occurrences per definition per logical line, limits matched text to 512 characters and URL templates to 1,024 characters, and accepts only HTTP(S) destinations without embedded credentials. Watch links use the normal explicit link activation gesture; choose **Clear watch links** in Output Watches to remove them sooner. Prepared text, captures, annotations, highlights, style changes and links are local, bounded and cleared on private mode or session exit. Copy captured text, or open either captured or prepared text in the review panel. The panel shows the exact text and requires explicit confirmation before inserting it into the current terminal input; insertion never sends Enter and follows the normal target, read-only, privilege, and full-screen checks. Select **Review captured export…** to preview the capture list and save that reviewed snapshot, including annotation notes, to a local text file; export is rejected if the captures change after review. **Stop lower-priority actions** suppresses later matching actions in the same event or incoming output batch. Variables appear in Session Details, and captures and prepared text appear in the watch dialog. A manual tab rename replaces a watch-set title. Report Directory accepts an existing absolute local directory or a validated absolute path in a detected SSH session. Remote paths stay as inert `file://host/path` context for command history and directory-change watches; they are never treated as local filesystem paths. A later native working-directory report wins, and privacy or an SSH host change clears the remote report. Report User & Host accepts `user@host`, `user@`, or `@host`, stores values as `reported.ssh.user` and `reported.ssh.host`, and emits user/host change events without changing SSH transport or authentication identity. Report Prompt Detected requires an Instant regex so it can act while the prompt is still at the cursor. It emits a prompt-detected event and adds a local semantic prompt boundary when the shell has not supplied native OSC 133 markers. This action repeats for cursor-ending matches. If a coalesced PTY chunk has already moved past the regex match, no synthetic boundary is added. Native shell markers remain authoritative, and the synthetic marker is never sent to the shell. Save a named recipe to reuse its match, action and repeat setting; loading it never arms the watch. Samples, matched output and runtime values are not saved. Updating or removing a recipe does not change active watches. Do not store sensitive phrases or values.
- **Browse Local Files** opens a directory on this machine, not a remote filesystem. Filter names throughout the folder, preview small UTF-8 text files, copy a path or open a fresh local shell. Choose **Edit** to start a draft. If another program changes the file, the replacement stops and **Compare File Versions** opens. You can also open it with **Compare / Save a Copy…** while editing. Compare your draft against the original or current disk version. **Keep Editing** preserves the draft. **Reload from Disk** asks before discarding edits and checks the file again. **Save a Copy** writes a new filename in the same folder, preserving the original line endings and UTF-8 byte order mark. It rejects existing names. **Copy Draft** copies the edited text to the clipboard.
- **Local System Overview** displays an explicit refreshable local resource snapshot and a bounded list of current-user Linux processes. Copy a summary without names, paths, host name or command lines. The process overview does not kill or mutate processes.
- **Import and Export Workflows** uses versioned local JSON for snippets, SSH bookmarks, serial profiles, watch recipes and runbooks. Inspect incoming and existing values, select new rows or explicitly allow selected replacements, and import only after review. Importing never executes a command or opens a connection. Choose a portable workspace document in Workspaces to review and store layouts; the subsequent launch is separate.
- **Manage Presets** lets each launch preset override the terminal color scheme, font family, font size, background opacity and light/dark schemes, plus cursor shape, cursor blinking, scrollback retention, application title changes and title-report replies. Scrollback can follow the application setting, be disabled, be unlimited, or retain a chosen count up to 100,000 lines. Title changes can follow the application default, be allowed, or be ignored; an output-watch per-session permission overrides the preset. Title reports are disabled by default and can be allowed or suppressed; enabled CSI 21 t queries receive a sanitized title, and private panes do not respond. Leave the report setting at **Default (disabled)** to preserve the safe default. Light and dark choices follow the system appearance reported by Qt. An unset preset choice falls back to its ordinary Terminal scheme, then to the application pair; an explicit preset choice for the active appearance takes precedence. Opacity uses the terminal renderer's platform behavior; desktop blur remains controlled by the application Appearance setting. Use **View → Toggle Background Transparency** or find the action to temporarily make a pane opaque, then restore the configured opacity. This does not change the preset. Missing fonts or color schemes use the platform fallback. Reviewed portable JSON export/import can include the appearance fields, command, directory and container independently; environment values are never exported or imported. Existing names are not automatically replaced and the source revision is checked before applying changes. Import stores a recipe; it never launches it. In Appearance, **More Color Scheme Actions → Import** can review up to 64 local Konsole `.colorscheme`, Ghostty/kitty `.conf`, Windows Terminal `.json`, and iTerm2 `.itermcolors` theme files in one batch. Only allowlisted color values are converted; Ghostty/kitty palette entries above ANSI 15 are reported as omitted. iTerm2 light/dark variants become separate schemes and are paired automatically when the reviewed theme is applied. Commands, includes, fonts, image paths and other settings are ignored. Duplicate names receive a visible suffix, source files are rechecked at confirmation, and applying the first imported scheme is optional. **Export** writes a selected terminal palette as a new local Konsole `.colorscheme` file and refuses to overwrite an existing destination; the System palette uses the same format.
- **Workspace Tools Help** is searchable by topic and intent. Open a tool through the same action and availability check used by menus. The action palette ranks exact and prefix matches, shortcuts and transient recent actions.

## Data

Snippets, hosts, named layouts and explicit recordings use bounded, versioned local files under Qt’s application data directory. Saves use atomic replacement with owner-only permissions. Workspace files contain layouts, paths, titles and profile references, not terminal transcripts. Changes are explicit; no automatic cloud synchronization or remote telemetry is added by these tools.

Provider reference: [OpenSSH client configuration](https://man.openbsd.org/OpenBSD-current/man5/ssh_config), [picocom 3.1 option reference](https://sources.debian.org/src/picocom/3.1-4/picocom.1.md/), and [tmux manual](https://man.openbsd.org/tmux).


## Native credentials and team workflows

**Credential Vault** uses Windows Credential Manager, macOS Keychain, or the installed Linux Secret Service `secret-tool` helper. Names are indexed locally; secrets are never written into profile JSON or a fallback plaintext store. To use a credential, enable Private Pane, select the exact running normal-screen pane, review the label and use the explicit paste action. The target is rechecked after retrieval; no clipboard or Enter is used. Labels are not password-protected and should not contain secrets. Linux Flatpak/portal availability and OS-native permission prompts vary by installation.

**Encrypted Team Workflows** exports one selected preset, workspace, snippet or SSH host as a versioned `.kwisync` file (AES-256-GCM; random salt and nonce; PBKDF2-SHA256 with 600,000 iterations). Use a long unique passphrase and distribute it separately. Select a shared/synchronized directory to discover incoming packages. Authenticate and review exact contents and conflicts before applying; imported commands are never launched. Preset environment variables and vault secrets are excluded; command/directory/container, terminal appearance, title permission and scrollback fields require explicit inclusion and import consent. A preset name conflict is refused. Workspace, host and snippet replacements require review-revision checks. For direct team collaboration, open **Team relay…** and join an independently deployed [encrypted package relay](../services/team-sync/README.md) using its verified HTTPS origin, team ID and an expiring scoped member token. Readers list and download; writers can publish reviewed already-encrypted packages. The client refreshes the index while connected, clears the member token on close, and hands downloads back to the local passphrase/conflict review. The relay has per-team ACLs, immutable ciphertext IDs and revocation; it is not a deployed public identity service, SSO, automatic conflict merge or device-key recovery system.

## Continuous encrypted profile synchronization

Choose a user-owned launch preset, existing synchronized folder and a common channel name/passphrase on each device. Use the same profile name on each device. Profile changes exchange immutable AES-GCM revisions every thirty seconds while kwiNG is running, independently of individual windows. A unique common ancestor enables automatic merges of separate field groups (command, directory mode/path, container/context, color scheme, light and dark schemes, font settings, background opacity, cursor shape and cursor blinking). The same field edited differently, a new device without known history, or ambiguous ancestry requires explicit resolution. Local environments are preserved during every write; no incoming profile launches a command. Independent passphrase is retained only in process memory while active. A local non-secret revision identifier enables reconnect after restarting and reentering the passphrase. History is capped at 128 encrypted revisions per channel; explicitly start a new channel when archiving. Files are never garbage-collected automatically. Keep an existing encrypted folder provider active on every device; this mode does not yet publish revisions over the HTTPS relay.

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

## Projects, Consoles and Extensions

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

Opt in before starting a tunnel to retry an *established* forward after interruption using the same private owned OpenSSH master, strict host checking and reviewed endpoints. Three attempts at 2/4/8-second intervals. Initial authentication failures are not retried indefinitely. Stop cancels a pending retry. Shell commands, terminal input and file writes are never replayed; use tmux or Mosh for resumable remote work.

For a normal interactive SSH tab, optionally enable reconnect in Connections. This separate mode requires a trusted host and noninteractive key/agent authentication and disables inherited remote commands, local hooks and forwarding. After the client runs for ten seconds, SSH status 255 triggers up to three retries in the same pane with delays of 2, 4 and 8 seconds. A client run of at least one minute resets the retry budget. A remote program can also return status 255. The banner counts down each attempt. Choose **Retry now** to skip the wait or try again after an early failure or exhausted retries. **Disable reconnect**, switching the pane to private, and closing it cancel pending retries. The remote command history, environment and application state are not replayed or reconstructed.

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
per-feed translated-output budget. Non-inline file downloads, arbitrary
paths, links, PDF/SVG/Markdown and other media are not opened or saved.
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
