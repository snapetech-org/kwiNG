<!--
SPDX-FileCopyrightText: 2026 SnapeTech contributors
SPDX-License-Identifier: CC0-1.0
-->
# Desktop automation

Use `kwing` to put a task in a visible terminal. A harness that needs to stream
input and output, collect the command's exit status, or enforce a sandbox
should launch the process through its own PTY or execution tool. New launches
through kwiNG can be forwarded to the existing desktop process. The CLI's
exit status then reports whether kwiNG accepted the launch.

## Launch a workspace

The installed desktop entry supports the proposed XDG Default Terminal Execution
Specification for command arguments, working directory, and hold behavior. Choose
`io.github.snapetech_org.kwing.desktop` in the XDG terminal preference list to
use it with `xdg-terminal-exec`. Neither the desktop entry nor the D-Bus tools
change the user's terminal preference.

```sh
kwing --new-tab --workdir "$PWD" --tab-title 'Project shell'
kwing --new-tab --hold --workdir "$PWD" -e /usr/bin/git status --short
```

A shell started in a standalone kwiNG pane gets `KWI_SESSION_ID`. Use it to
split that pane even when another window or tab is selected.

```sh
kwing --split right --target "$KWI_SESSION_ID" --workdir "$PWD"
```

`--split` accepts `left`, `right`, `above`, or `below`. Pass the program and its
arguments individually after `-e` or `--`. Use `--preset` to select a configured
preset by name.

## Editor integrations

Use the native CLI from editor integrations without a shell:

```sh
kwing --new-tab --workdir /absolute/project/path
```

The [VS Code and VSCodium integration](../integrations/vscode/README.md),
[Neovim plugin](../integrations/neovim/README.md), and
[Emacs integration](../integrations/emacs/README.md) provide editor commands.
Other IDEs can configure an external tool with the same executable and
arguments. Remote editor paths must use kwiNG's reviewed provider-specific
flows instead of being passed as local working directories.

## Discover and focus panes

The desktop process exports the `io.github.snapetech_org.kwing.Automation1`
interface on the desktop session bus while kwiNG is running.

```sh
service=io.github.snapetech_org.kwing
path=/io/github/snapetech_org/kwing/Automation
interface=$service.Automation1

busctl --user --json=short call "$service" "$path" "$interface" ListSessions
busctl --user call "$service" "$path" "$interface" FocusSession s "$KWI_SESSION_ID"
```

`ListSessions` returns `av`, an array of variants that each contain a dictionary
(`a{sv}`) with these fields.

| Field | D-Bus type | Meaning |
| --- | --- | --- |
| `sessionId` | `s` | Pane UUID. It matches `KWI_SESSION_ID` and survives moving the pane. A restored layout starts fresh sessions with new IDs. |
| `windowIndex` | `i` | Zero-based window position in this snapshot. |
| `tabIndex` | `i` | Zero-based tab position within that window. |
| `paneIndex` | `i` | Zero-based pane position in the tab's split tree order. |
| `selected` | `b` | The pane is selected in its window, which may be in the background. |
| `title` | `s` | Current terminal session title. |
| `cwd` | `s` | Last reported working directory; empty when the shell has not reported one. |
| `columns` | `i` | Current terminal grid width in cells. |
| `rows` | `i` | Current terminal grid height in cells. |

Use IDs for subsequent actions since positions can change as the UI changes.
Private panes are omitted, along with any tabs or windows containing only
private panes. Positions are counted over the panes visible to this interface.
`FocusSession(s) → b` selects a pane and requests window activation from the
compositor. `true` means kwiNG selected the pane. The compositor decides whether
its window can take foreground focus. A private, malformed, or stale ID returns `false`.

## Versioned D-Bus contract

`GetCapabilities() → a{sv}` describes the D-Bus interface's `schemaVersion`,
operation names, argument and result types, side effects, and access scope.
Schema version 1 is available to clients on the current desktop user's session
bus. Read-only discovery is available in that boundary. Focus requires a named,
revocable `focusSession` grant created under **Settings → Automation**.
`GetSessionsSnapshot() → a{sv}`
returns the same session records under a versioned `sessions` field and a
monotonically increasing `revision` during the lifetime of the service.

Clients can subscribe to `SessionsChanged(a{sv})` and disconnect their D-Bus
signal match to unsubscribe. Each event has `schemaVersion`,
`eventType: "sessionSnapshotChanged"`, the next `revision`, and the full public
`sessions` snapshot. Re-read `GetSessionsSnapshot` after reconnecting and
compare revisions to recover missed events. Pane additions/removals, privacy
changes, tab ordering, selection, title, working directory, and grid-size
updates are reflected; private panes stay omitted. Version 1 operations are
bounded synchronous calls and do not support request cancellation.

`FocusSessionAuthorizedResult(sessionId, token) → a{sv}` returns a stable
`code` and `ok` value after checking the stored `focusSession` grant.
`focused` means kwiNG selected the pane and requested window activation;
`unavailable` deliberately combines stale, private, and missing panes so a
private pane's existence is not disclosed; `invalid_id` means the argument was
not a UUID. The old `FocusSessionResult` and boolean `FocusSession` methods stay
available for interface compatibility but return `authorization_required` or
`false` without changing focus.

```sh
busctl --user --json=short call "$service" "$path" "$interface" GetCapabilities
busctl --user call "$service" "$path" "$interface" GetSessionsSnapshot
busctl --user call "$service" "$path" "$interface" FocusSessionAuthorizedResult ss "$KWI_SESSION_ID" "$KWING_AUTOMATION_TOKEN"
```

The command line provides the versioned JSON list and focus contract on all
desktop platforms:

```sh
kwing --automation-capabilities
kwing --list-sessions
kwing --preview-focus-session "$KWI_SESSION_ID"
KWING_AUTOMATION_TOKEN="$token" kwing --focus-session "$KWI_SESSION_ID"
```

Create a named focus grant in **Settings → Automation**. kwiNG displays its
high-entropy token once and stores only a salted hash. Save it in the calling
client's environment as `KWING_AUTOMATION_TOKEN`; do not place it in command
arguments. Revoke a grant from the same settings page. Every grant is scoped to
the `focusSession` operation. Listing and watching pane metadata remain
read-only operations in the current desktop user's session.

`--automation-capabilities` prints the same schema used by `GetCapabilities`,
including the active transport, authorization boundary, supported operations,
CLI entry points, and event behavior. Automation clients can inspect this
before choosing an operation.

`--preview-focus-session` is a read-only dry run. It reports whether the ID is
currently public and whether focus would select the pane and request window
activation, along with the session revision. It never moves focus. A private,
missing, or stale ID returns `unavailable`; a client must still use the actual
focus result because the layout may change after a preview.

`kwing --watch-sessions` prints an initial revisioned snapshot and then one
JSON snapshot per line when public panes or selection change. Leave it running
to keep the subscription; terminating the client disconnects and unsubscribes.
On Linux it listens to `SessionsChanged`; Windows and macOS use the native
activation socket's streaming subscription.

Both commands print one compact JSON object with `schemaVersion: 1`. Listing
returns `ok` and a `sessions` array with the same public fields as D-Bus. Focus
returns the `FocusResult1` fields above. A successful query exits with status 0;
an unavailable service, invalid ID, unavailable pane, or missing/revoked token
emits a structured error result and exits with status 1. These query options
cannot be combined with terminal launch options and do not start a terminal
process.

Linux clients use the D-Bus service. Windows and macOS clients send the same
requests through kwiNG's per-user native activation socket to the running app.
Both transports omit private panes and preserve the existing launch-forwarding
contract. A focus token is carried only on the local request and is checked by
the running instance. The query returns `service_unavailable` when kwiNG is not
running.
Native clients can request `subscribeSessions` over the version 2 socket
protocol; the server sends an initial revisioned snapshot followed by change
events until the client disconnects.

The session bus is for applications in the same desktop session. The returned
fields describe pane positions, selection, and IDs.
Programs that run inside a pane can use the terminal's existing OSC support for
their own visible titles and status. Use the launch CLI to start a new program.
