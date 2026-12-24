<!-- SPDX-FileCopyrightText: 2026 SnapeTech contributors
     SPDX-License-Identifier: CC0-1.0 -->

# Workspace tools

Start with **Find an Action** (Ctrl+Shift+P). Search the action's name, group or shortcut. The palette reuses the menu actions and their safety checks. You can also reach the new tools through the application menu.

- **Find a Pane** searches titles, hosts and directories in the current window.
- **Session Details** shows the current process, profile, reported directory, grid and local SSH-client metadata. That does not verify the remote server's identity.
- **Draft Command** holds editable text until you explicitly copy or paste it. The destination is pinned when the dialog opens; switching or closing it invalidates the paste. No Enter is added. Existing multiline text may execute commands in programs without bracketed paste. Save only reusable text, never secrets; snippets are stored locally. Use `{{name}}` or `{{name:arg}}` for an unquoted POSIX argument position, `:int` for numeric text, `:secret` for a masked ephemeral value, or `:raw` for explicit unquoted input. Fill and review parameters before pasting. Repeated names share a value; conflicting types are rejected. For literal braces in other languages, choose the literal-braces option. Quoting does not validate a command or its options. Values are not saved; a shell can echo or store them. Copy Only does not send to a terminal.
- **Workspaces** saves this window's arrangement by name. Select a workspace to inspect its intended fresh local shells. Accept listed fallback paths, presets and former remote/container panes only when that is what you intend. Opening adds new tabs; it does not replace current tabs or replay previous commands. Customize panes to enter replacement directories, choose existing presets, or skip panes; review the resulting layout before opening. Import and export portable saved layouts separately from launching them. A quick saved layout remains available. A marked private pane prevents saving the window.
- **Find Across Panes** searches a deliberately limited snapshot of recent output in the current window. A result opens the pane's regular Find bar. It is not an exact timestamped anchor and older output remains searchable via ordinary Find. It does not save or transmit the query or results.
- **Private Workspace Pane** excludes the marked pane from workspace output searches, saved layouts, group paste and the desktop automation interface. It also stops active recordings and removes this pane’s in-memory bookmarks and output rules. Previously saved recordings remain until deleted. The marker is not a general privacy guarantee: direct user actions, the running shell, clipboard and terminal process retain their normal behavior.
- **Monitor Next Activity** and **Monitor Next Period of Silence** disarm after one event. The normal monitor actions remain continuous.
- **Send Text to Selected Panes** starts with no recipients. Only local, non-private, non-busy interactive shells with recognized foreground identity are eligible. Check the exact receiving panes and paste a single line. The tool sends no Enter and does not continuously mirror typing. Clipboard/PTY writes may be rejected independently. Never use this for passwords.

## Connection and console providers

The **Connections and Tunnels** dialog saves destination bookmarks, not credentials. It indexes literal Host aliases in the user’s `~/.ssh/config` and bounded static Include files and globs. This is not an effective-route resolver: dynamic environment/percent tokens and Match commands are not evaluated by discovery. The installed client interprets the real config. Configure ports, jump hosts, identities, agent integration and host-key policies in OpenSSH; kwiNG does not override them or bypass verification.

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

Missing programs are shown in the dialog. Install them separately using the operating system's package manager. Mosh requires support on the remote host. Closing the tunnel's client tab stops the local forwarding process; consult the terminal for provider errors. tmux sessions can outlive a detached client. Serial tools do not request elevated privileges or change device access.

## Output, local files and portability

- **Terminal Recordings** captures incoming output only after you explicitly start. The pane shows recording or paused status. Pause skips output; resume starts a fresh playback screen. Stop saves a bounded local recording. In the recording dialog, play, seek or delete saved recordings; playback has no PTY and shows text. Echoed commands and secrets can appear; inspect and remove sensitive recordings explicitly.
- **Bookmarks and Exit Watch** creates a bookmark at the selection start or viewport top, with an optional note. Jump to a retained position, edit or remove the note. Marks can expire and never persist across sessions. Process-exit watches hold the matched exited pane for review, rather than tracking every shell command.
- **Output Watches** accepts a case-sensitive literal phrase and an optional sample for a dry run. It watches new stream bytes instead of reconstructing terminal text, can match echoed input and has a five-second repeat cooldown. It stores alert counts/times in memory and never executes commands.
- **Browse Local Files** opens a directory on this machine, not a remote filesystem. Filter the bounded listing, preview small UTF-8 text files, copy a path or open a fresh local shell. Edit explicitly and confirm replacement; files changed since preview are rejected. The editor is not a remote file manager or binary/encoding converter.
- **Local System Overview** displays an explicit refreshable local resource snapshot and a bounded list of current-user Linux processes. Copy a summary without names, paths, host name or command lines. The process overview does not kill or mutate processes.
- **Import and Export Workflows** uses versioned local JSON for snippets and SSH bookmarks. Inspect incoming and existing values, select new rows or explicitly allow selected replacements, and import only after review. Importing never executes a command or opens a connection. Choose a portable workspace document in Workspaces to review and store layouts; the subsequent launch is separate.
- **Workspace Tools Help** is searchable by topic and intent. Open a tool through the same action and availability check used by menus. The action palette ranks exact and prefix matches, shortcuts and transient recent actions.

## Data

Snippets, hosts, named layouts and explicit recordings use bounded, versioned local files under Qt’s application data directory. Saves use atomic replacement with owner-only permissions. Workspace files contain layouts, paths, titles and profile references, not terminal transcripts. Changes are explicit; no automatic cloud synchronization or remote telemetry is added by these tools.

Provider reference: [OpenSSH client configuration](https://man.openbsd.org/OpenBSD-current/man5/ssh_config), [picocom 3.1 option reference](https://sources.debian.org/src/picocom/3.1-4/picocom.1.md/), and [tmux manual](https://man.openbsd.org/tmux).
