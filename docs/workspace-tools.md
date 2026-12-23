<!-- SPDX-FileCopyrightText: 2026 SnapeTech contributors
     SPDX-License-Identifier: CC0-1.0 -->

# Workspace tools

Start with **Find an Action** (Ctrl+Shift+P). Search the action's name, group or shortcut. The palette reuses the menu actions and their safety checks. You can also reach the new tools through the application menu.

- **Find a Pane** searches titles, hosts and directories in the current window.
- **Session Details** shows the current process, profile, reported directory, grid and local SSH-client metadata. That does not verify the remote server's identity.
- **Draft Command** holds editable text until you explicitly copy or paste it. The destination is pinned when the dialog opens; switching or closing it invalidates the paste. No Enter is added. Existing multiline text may execute commands in programs without bracketed paste. Save only reusable text, never secrets; snippets are stored locally. Use literal `{{name}}` as a reminder to fill in a template before paste. Copy Only does not send to a terminal.
- **Workspaces** saves this window's arrangement by name. Select a workspace to inspect its intended fresh local shells. Accept listed fallback paths, presets and former remote/container panes only when that is what you intend. Opening adds new tabs; it does not replace current tabs or replay previous commands. A quick saved layout remains available. A marked private pane prevents saving the window.
- **Find Across Panes** searches a deliberately limited snapshot of recent output in the current window. A result opens the pane's regular Find bar. It is not an exact timestamped anchor and older output remains searchable via ordinary Find. It does not save or transmit the query or results.
- **Private Workspace Pane** excludes the marked pane from workspace output searches, saved layouts, group paste and the desktop automation interface. The marker is not a general privacy guarantee: direct user actions, the running shell, clipboard and terminal process retain their normal behavior.
- **Monitor Next Activity** and **Monitor Next Period of Silence** disarm after one event. The normal monitor actions remain continuous.
- **Send Text to Selected Panes** starts with no recipients. Only local, non-private, non-busy interactive shells with recognized foreground identity are eligible. Check the exact receiving panes and paste a single line. The tool sends no Enter and does not continuously mirror typing. Clipboard/PTY writes may be rejected independently. Never use this for passwords.

## Connection and console providers

The **Connections and Tunnels** dialog saves destination bookmarks, not credentials. It lists individual literal Host aliases from the user's top-level `~/.ssh/config`; it does not evaluate Match directives or Include files. The installed client interprets the real config. Configure ports, jump hosts, identities, agent integration and host-key policies in OpenSSH; kwiNG does not override them or bypass verification.

| Mode | Local provider | Behavior |
|---|---|---|
| SSH terminal | ssh | Open authenticated interactive SSH console. |
| SFTP console | sftp | Interactive file transfer in a terminal; not a graphical file manager. |
| Roaming shell | mosh | Mosh's client and remote server manage roaming. |
| Local port forwarding | ssh | Bind strictly to 127.0.0.1 and forward to the reviewed target host/port. |
| Local SOCKS proxy | ssh | Listen on a reviewed loopback port. |
| Persistent local session | tmux | Attach an exact-name session, optionally create it if missing. |
| Linux serial console | picocom | Connect a recognized serial character device at a chosen baud rate, with the user's existing permissions. |

Missing programs are shown in the dialog. Install them separately using the operating system's package manager. Mosh requires support on the remote host. Closing the tunnel's client tab stops the local forwarding process; consult the terminal for provider errors. tmux sessions can outlive a detached client. Serial tools do not request elevated privileges or change device access.

## Data

New snippets, hosts and named layouts use bounded, versioned local JSON under Qt's application data directory. Saves use atomic replacement with owner-only permissions. Workspace files contain layouts, paths, titles and profile references, not terminal transcripts. Changes are explicit; no automatic cloud synchronization or remote telemetry is added by these tools.
