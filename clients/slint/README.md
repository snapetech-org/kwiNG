<!-- SPDX-FileCopyrightText: 2026 SnapeTech contributors -->
<!-- SPDX-License-Identifier: CC0-1.0 -->
# kwiNG Slint client

This is the portable client foundation for kwiNG. The UI is written in Slint.
Desktop builds start a local PTY; native desktop, Android and iOS builds can
connect to SSH. `portable-pty` provides the desktop process transport, and the
shared `libghostty-vt` engine parses and renders terminal state on native and
WebAssembly targets.

## Terminal text size

Use **−** and **+** above the terminal for half-point adjustments. Click the
point value to return to the last saved size. In **App** mode, **Ctrl+−**
and **Ctrl++** adjust whole points and **Ctrl+0** restores the saved size. **Set Default** saves the current
size (6–72 pt) for future launches on this device. The initial size is 10.5 pt.
The grid and cursor use the same cell measurements as the text.

The Slint preference is separate from the Qt desktop configuration. It lives
in the user's configuration directory (app storage on mobile) or browser
local storage. If storage is unavailable, zoom still works and the control
offers to retry saving.

## Terminal graphics

The terminal displays Sixel DCS graphics with VT340 default colors, per-image
or shared color registers, transparent backgrounds, and terminal-compatible
cursor movement. Image dimensions, encoded input, draw work, and retained image
memory are bounded. The shared decoder and renderer are used by native and
WebAssembly builds; native mobile and browser rendering still needs device and
browser qualification.

Open **Settings** to choose a dark, light, or high-contrast theme. The choice
updates the app and all open terminal tabs, then persists on this device.

Settings also lets you choose the UI language or follow the device or browser
language. Automatic mode picks the first supported language from the platform's
preference list and notices changes while the app is open; choosing a language
keeps it fixed until you choose Automatic again. The selection persists locally
and travels in the portable settings profile. The client bundles the project's
available translations so it can switch languages offline; strings without a
matching translation remain in English.

Use the search field at the top of Settings to narrow the view by setting name
or task. Search ignores letter case and spaces, and an empty result explains
that no settings matched.

## Build and run

Install Rust 1.96 or newer and the native build prerequisites for Slint’s Winit
backend (on Linux, X11/Wayland development headers and `libxkbcommon`), then run:

```sh
cargo run --manifest-path clients/slint/Cargo.toml
```

The client uses the shell from `SHELL` (or `cmd.exe` on Windows) and
`TERM=xterm-256color`. The terminal view draws ANSI colors, common text styles,
inverse video and the cursor. Click the terminal area to focus keyboard input.

OSC 8 hyperlinks are underlined in the terminal. Activating one opens a review
dialog that shows the exact destination; links from terminal output never open
without selecting **Open link**. Only HTTP, HTTPS, mail, and local file URLs
are accepted. Unsupported schemes and oversized targets remain ordinary
terminal text. The native desktop, Android and iOS clients use the platform's
default browser or handler; the browser client opens through the current
browser.

The **CLI** button shows the default keyboard mode. Modified navigation
keys, function keys, Ctrl combinations and Alt combinations go to the
program. Click **CLI** to switch to **App** for local zoom shortcuts and
Shift+PageUp or Shift+PageDown scrollback. On the alternate screen the
program still receives those page keys. Click **App** to switch back.
A browser or operating system may reserve shortcuts before the client
receives them.

Use **Actions** in the terminal toolbar, or **Ctrl+Shift+P** in App shortcut
mode, to search current client operations by name or task. On macOS, use
**Command+Shift+P**. The list includes appearance, search and previous/next
match navigation, review, history,
text size, shortcut mode, session, and tab actions. It can reset text size or
save the current size as the device default. Profile import/export opens the
secret-free transfer editor; private-key actions are available only on
supporting native platforms. Pin an action with its star; up to 32 pins and the 12 most recently used actions stay on this device and appear first. It shows why a platform or session-dependent
action is unavailable before you select it.

In App shortcut mode, use **Ctrl+Shift+T** to open a tab and **Ctrl+Shift+W**
to request closing the current tab. Use **Ctrl+PageUp** and **Ctrl+PageDown**
to select the previous or next tab. On macOS, use **Command+T**,
**Command+W**, **Command+PageUp**, and **Command+PageDown**. Closing a live tab
still asks for confirmation. **Ctrl+1** through **Ctrl+9** (or **Command+1**
through **Command+9** on macOS) selects the matching existing tab. If there is
no tab on that side or at that number, the key is passed to the terminal when
the session is ready for input. Closing the app while a tab has an open
connection or retained terminal history asks before stopping sessions and
discarding their scrollback.

Scroll the wheel over the terminal or use the history arrows in the status
bar. **Latest** returns to the live prompt. These controls work in both
keyboard modes and stay out of full-screen applications. Sending input
successfully also returns to the live prompt. The terminal accepts keyboard
and touch input only while a session is ready. Nothing typed during connection
setup is queued for the new shell. Scroll the status area to read a long
failure message on a narrow display.

Use **Quick Select** to find targets in the visible terminal screen, including
URLs, visible OSC 8 terminal hyperlinks, paths, file-and-line references, IPv4 and IPv6 addresses, signed integers, decimals,
exponent-form numbers and hexadecimal IDs. The word mode also lists visible
words. Settings can hold up to 16 custom regular expressions; each pattern is
limited to 128 Unicode characters and pattern execution has a bounded
backtracking and scan budget. A named `target` capture selects only that part
of a custom match. Configure up to 16 reviewed HTTP(S) URL actions in Settings
using one `Name = URL` entry per line. Each action uses `{{target}}` once and
can use named custom-pattern captures such as `{{group:sha}}`; values are
percent encoded and the resolved destination gets the same explicit link
review as a terminal hyperlink. Filter candidates by text, hint or type, copy one candidate,
or include up to 64 in a batch joined by line breaks, spaces, comma and space,
no separator, JSON, automatic-by-type joining or a 1-based target index. Set
trailing space to automatic, always or never. Configure a unique 2–64 character
visible ASCII hint alphabet and a zero-based starting offset in Settings;
labels stay fixed-width when they cross an alphabet boundary. A full uppercase
hint copies its exact target and sends it to the regular paste review. Partial
filters never insert. Batch insertion goes through the same paste review and
never sends Enter. Quick Select rejects a selection if terminal output changed
after the targets were displayed. A terminal hyperlink displays its visible
label and keeps the validated OSC 8 destination for the separate **Open link**
review. Opening a URL shows its destination and requires a separate **Open link**
action. On browser and TV clients, the same
actions are available through labeled DOM controls. Paths can be copied or inserted; local
desktop builds also let you review absolute and home-relative local file paths,
choose an available line-aware editor, and open at a referenced line and column.
Quick Select also recognizes MSVC's `file.cpp(line,column)` references.
Relative paths resolve from the live local PTY directory when the OS exposes it,
or from an OSC 7, OSC 9, or iTerm2 current-directory report that identifies an
existing local folder. Otherwise Quick Select asks for an absolute path.
When an authenticated SSH session supports remote files, **Preview remote file**
opens a POSIX path through that session's SFTP or gateway file service. Relative
paths resolve from the current remote working directory reported by the active
SSH terminal; URI-based directory reports must identify the connected SSH host.
File-and-line targets place the preview cursor at the reported line and column.
Paths that escape the remote root and home-relative paths are refused. Android,
iOS, browser, and TV clients can preview remote files, but cannot open local
files in a desktop editor.

On native desktop, Android and iOS builds, **Connect SSH** opens the SSH form
for the current tab. Desktop builds also offer **Use desktop SSH agent**, and all native
builds offer **Use keyboard-interactive / MFA** and **Choose private-key file**.
Imported private-key text and its optional passphrase stay in memory for one
connection attempt and clear when the form closes or the attempt starts; they
are never included in a profile. Enter the server's SHA256
host-key fingerprint from a trusted channel; the client checks it before
authentication. For an OpenSSH server, an administrator can read it on that server with
`ssh-keygen -lf /etc/ssh/ssh_host_ed25519_key.pub`. The password field is
cleared after each attempt. An invalid port keeps the form open
and focuses the port field so you can correct it before attempting a connection.
After a successful connection, the host, port and verified fingerprint are saved
in the app's private configuration directory or browser local storage. Use
**Use saved host key** on the next connection. Passwords and gateway tokens are
never included in profiles. Native apps can optionally remember an SSH password
after a successful connection in the platform credential store, load it for a
later connection, or forget it. Browser passwords and gateway tokens remain
in memory only. The Connect SSH form can save and load named connection profiles
with the host, port, user, pin and optional HTTPS gateway URL. Profile files are
versioned and exclude passwords and gateway tokens. **Export profile JSON**
fills the JSON field; **Copy profile JSON** copies it to the clipboard. Paste it
into another client and choose whether matching names may be replaced before
importing. Desktop agent authentication reads `SSH_AUTH_SOCK` on Unix-like
systems and the standard OpenSSH agent pipe on Windows. Agent private keys stay
in the agent. Native private-key auth supports OpenSSH and PuTTY text key files
after the host pin matches; Android and iOS use their system document picker.
Linux and BSD use the XDG document portal with a Zenity fallback.
Native keyboard-interactive authentication supports repeated server challenges
and can complete additional factors after password, agent or private-key auth
when the server requests them; responses are cleared after submission and
never saved. Browser gateway connections support password authentication with
server-requested MFA, or keyboard-interactive authentication when selected in
the SSH form. The browser clears each response after submission. Browser SSH
agent and private-key authentication remain unavailable, so private keys are
never sent to the gateway.

Select **Start this as a private session** before connecting, or choose
**Mark private** during an active session. A private connection does not add a
host-key pin or remember a native SSH password, and saving its connection
profile is disabled. Marking an active session private omits its containing
native window from automatic and named workspace recovery. Turning privacy off
allows that window to appear in later recovery snapshots again. Private mode
does not delete profiles, host keys or passwords saved earlier; remove those
through their regular controls.

Open **Settings** to save up to eight named appearance and keyboard profiles on
this device. A profile includes the app theme, language, default terminal font
size and shortcut mode; it contains no connection details or credentials.
Saving over a matching name requires **Replace matching settings profile**.
Choose **Review saved settings** to inspect its portable JSON, then **Review
import** and apply the validated preview to activate it. You can also export
the current settings and copy the JSON to another Slint client. Imported and
saved settings profiles are limited to 4 KiB and reject unknown fields. The app
applies all preferences together after one successful local save.

## Command snippets

Open **Snippets** in the toolbar or choose **Saved command snippets** from
**Actions**. Save reusable command text with an optional group and comma
separated tags, then search by name, group or tag. Snippets stay in app-private
configuration storage or browser local storage, with a 1 MiB file limit and a
256-snippet limit.

Templates accept `{{name}}` or typed placeholders such as `{{path}}`,
`{{host:host}}`, `{{count:int}}`, `{{port:port}}`,
`{{shell:powershell}}`, `{{mode:choice:check|apply}}`, and
`{{token:secret}}`. Values must be single-line. Shell arguments use POSIX
single-word quoting, PowerShell values use PowerShell single quotes, numeric
types are validated, and raw values require a separate opt-in. Secret fields
are masked, bind to the active private terminal tab, require a separate reveal
action before the exact command can be reviewed, are blocked from **Copy Only**,
and are never saved with a snippet; enter them for each reviewed draft. Switching
tabs, hiding revealed values, or leaving the private session clears the secret
input and preview. Native clients can explicitly save, load, or forget a named
secret parameter in the platform credential store; browser and TV clients keep
secret values transient. Removing a snippet or replacing its secret placeholders
also forgets their saved vault entries. Choose **Copy Only** to copy a valid
non-secret preview without sending terminal input, or read the exact preview
before choosing **Paste reviewed text**. The client does not add Enter, and its
shared paste review still applies to long or risky text. Quoting does not
validate the rest of a command or its options.

Open **Transfer JSON** to export snippets or paste a versioned document from
another device. Import first validates the exact document and reports any name
conflicts; **Apply reviewed import** saves it only after that review. Choosing
**Replace matching snippets during import** is required to overwrite local
snippets. The 1 MiB transfer contains templates, groups and tags, never entered
placeholder values or credential-store secrets. Template format version 1 is
supported.

## Runbooks

The **Runbooks** toolbar opens portable, versioned `kwing-workflow` JSON with
the `macro-recipes` kind, which can also be exchanged with the Qt client. Import
validates recipe names, step count and size, dependency graph, typed
command-input declarations, timeouts and accepted exit codes before saving.
Existing names require the separate replacement option. Apply is bound to the
exact JSON and local saved revision that were reviewed. Choose a saved name to
load one recipe, then append draft, copy, note, command or wait steps in the
form. Select a step to update, remove or reorder it; dependency-bound steps
cannot be removed until their references are edited. Saved definitions can be
removed after a second confirmation bound to the current saved revision.
The selected step has a separate advanced-options JSON editor for dependency
IDs, typed inputs, timeouts, accepted exit codes, and rollback commands. It
validates the edited step with the whole dependency graph before updating the
draft, while the full portable document remains available for transfer. A
control can promote a plain step sequence into a dependency graph by assigning
step IDs and empty dependency lists; dependencies can then be edited per step.
For example, `{"id":"build","requires":["checkout"],"timeoutSeconds":300,"inputs":{"ROOT":"path"}}`
sets a step ID, dependency, command timeout, and typed path input. Every step
in a dependency graph needs an ID and a `requires` list.
On native desktop, the lower execution panel opens a progress-only checkpoint
after a separate review of the saved recipe revision, working directory, shell,
and typed inputs. It requires an active non-private local shell outside
alternate-screen and elevated contexts. **Run next commands** follows
dependency order and saves each step before it starts; it stops at the first
manual step, unresolved state, blocked dependency, or command failure. **Stop
sequence** prevents another command from starting after the active one ends,
and **Cancel active step** requests cancellation of the current process.
Draft and copy text stays in the panel for review, notes and waits have
explicit controls, and command steps run as non-interactive local shell
processes with captured output held in memory only. Declared values are
passed as `KWI_INPUT_NAME` environment variables and never interpolated into
command text. Input values are not saved; a digest binds a checkpoint to the
values entered when it was opened.

The native private checkpoint stores the recipe revision, directory, shell,
run ID and input digest, plus per-step state, attempt count, exit status,
rollback state, rollback attempt count and rollback exit status. A running
step recovered after interruption becomes **uncertain** and must be inspected
before retry, completion, or skip. Failed and cancelled steps also require an
explicit resolution. Releasing a
checkpoint leaves its progress on the device; discarding it requires reviewing
the exact checkpoint first. Browser, TV and mobile clients can open a separate
terminal-assisted checkpoint for an active, authenticated, non-private SSH
session outside alternate-screen or elevated contexts. This journal stores the
recipe revision, SSH-route digest, per-step and rollback states, and attempt
counts; it does not store command text, targets, typed values or output. A
selected command is checkpointed before the existing paste review shows it; confirmation pastes the
text and sends the terminal's encoded Enter key. The terminal session generation
and SSH route are rechecked before confirmation. A sent command stays awaiting
manual resolution because the terminal cannot provide a trustworthy process
exit status. Reconnects and tab switches invalidate pending paste review, and
saved progress never causes a command to be resent. Terminal-assisted runs can
accept the same transient typed inputs as the local runner. Select POSIX `sh`
or PowerShell for a command step with declared inputs; the client wraps the
command so those values are scoped to that invocation and exposed as
`KWI_INPUT_<NAME>` environment variables. For an input named `HOST`, read
`$KWI_INPUT_HOST` in POSIX `sh` or `$env:KWI_INPUT_HOST` in PowerShell. The
exact wrapper and values appear in the terminal paste review and may enter
remote shell history, so do not enter secrets. Inputs remain in memory while
the checkpoint is open and are never saved with progress. On native desktop,
**Run ready commands in parallel**
starts up to four unblocked command steps from an
explicitly declared dependency graph as one batch; it does not schedule a
later batch automatically. A command
step's rollback can be reviewed and started separately after the main step has
finished or needs manual resolution. Rollback attempts have their own saved
state; interrupted rollback work becomes uncertain and never retries itself.
Cancellation terminates the runner-owned Unix process group or Windows job.
If a Unix command deliberately detaches a descendant that keeps an output pipe
open, the executor stops waiting after a bounded drain period and marks the
step uncertain; a process detached outside the group may continue and needs
separate inspection.

## Session tabs

Native desktop, Android and iOS builds can keep several local or SSH sessions
open at once. Use **+** above the terminal to start a new tab, select a tab to
switch sessions, and use the left and right controls to reorder the active tab.
Use **×** to close a tab. A live tab asks before its process or remote
connection is stopped. Each tab keeps its own terminal screen,
scrollback and search state. Desktop tabs start a new local shell; mobile tabs
start empty so you can connect them to a host. Browser and TV tabs each keep an
independent session through the configured gateway.

Use **↶** or search the action palette for **Restore recently closed tab** to
reopen one of the last four closed tabs with its terminal screen, scrollback
and search state. Closing a tab stops its local or remote connection; restoring
it never reconnects automatically. Recently closed tabs stay in memory until
the app exits.

If an SSH or gateway session drops, choose **Reconnect SSH** in the session
toolbar or action palette. kwiNG opens a fresh tab with that tab's host, port,
user, verified fingerprint and privacy choice. Enter credentials again and
confirm the host fingerprint. The old tab keeps its terminal history. Typed
input and a reviewed tmux, Zellij or GNU Screen attach command are never
replayed; choose the multiplexer again if you want to attach in the new shell.

## Split terminal panes

Use **Split pane right** or **Split pane down** above the terminal, or find
those actions in **Actions**, to show up to four sessions in a nested split
layout. On desktop each split starts a local shell; on mobile and browser/TV it
opens an empty session that you can connect. Pane focus follows the session
tabs and the directional focus actions. Search **Expand current pane** or
**Shrink current pane** in **Actions** to adjust the divider in five-percent
steps, or drag a divider directly. Each visible pane keeps its own output,
scrollback and search state.
Scrolling, terminal mouse reporting, hyperlinks, selection review and terminal
graphics are available inside panes. Closing a pane uses the usual tab-close
review. Selecting a session outside the visible split layout shows that
session by itself.

Open **Settings → Saved pane layouts** to save the current arrangement by
name, reopen it as fresh sessions, or remove a saved layout. The layout file
stores split proportions and the active pane only. It does not store terminal
output, SSH targets, passwords or gateway tokens. Restoring a layout starts
new local shells on desktop and creates empty session slots on mobile and
browser/TV; it does not reconnect to remote hosts. Use **Transfer saved
layouts** in Settings to export or copy the versioned JSON, review an imported
profile, and choose whether matching names may be replaced.

On desktop, use **↗** or search **Open a new workspace window** in **Actions**
to open an independent terminal window. Each window has its own sessions and
saved layout selector. Use **Settings → Saved window sets**, or search for
**Manage saved workspace sets** in **Actions**, to save all visible desktop
windows together, open a saved set as fresh windows, or remove it. Search for
**Manage saved workspace sets** in **Actions** to open Settings.
Set profiles can be exported, copied, reviewed and imported with an explicit
choice to replace matching names. These files contain pane layouts and local
shell markers only; they omit terminal output, SSH targets and credentials.
The client keeps a small local recovery snapshot of visible session layouts.
On the next launch, it offers to restore fresh local shells and disconnected
SSH slots, or start a new workspace. It never resumes a remote connection.
On native desktop, Android, and iOS builds, open **Settings → Workspace
recovery** to turn this off; disabling it clears the current snapshot and
stops future saves. This setting only controls automatic workspace recovery.
Saved profiles and layouts keep their own explicit save and removal controls.

To switch from a running native shell, check **Replace the current session**.
The current shell continues running until the SSH server accepts both
the terminal and the shell. **Cancel** during startup keeps the original
session. Press Escape in the connection form to clear the password and
gateway token and return to the terminal.

**Disconnect** asks before ending a live session and clearing its history.
On desktop, **Local shell** opens a fresh shell after disconnecting or exiting.
Each browser tab has its own gateway session. Disconnect the current tab before
replacing its connection; other tabs stay connected.

On Android and iOS builds, the terminal also has a tap-to-type field for touch
keyboards. It masks text as it is entered and sends characters immediately; a
small key strip supplies Escape, Tab, Ctrl+C, Ctrl+D and all four arrow keys.

The WebAssembly build connects through the separately hosted gateway in
[`gateway`](gateway/README.md). The gateway opens SSH after checking the
manually supplied host-key fingerprint. It receives the SSH password, so only
use a gateway you operate and trust. The browser requires HTTPS for the ticket
request and WSS for the terminal stream. The gateway must use TLS, explicit
browser-origin and SSH-target allowlists, and a strong access token. Protocol-v2
gateway sessions also expose the remote SFTP browser, including reviewed
single-file upload and download capped at 64 MiB per file, with byte progress
shown during native and browser transfers. Native transfers retain an
interrupted partial in a hidden sibling stage. On retry, choose the same
upload source or desktop download destination; the client compares every
existing byte with the source before resuming and publishes the final file
only after verification. The staging file remains in place when verification
or publishing fails so you can inspect or remove it from the file browser.
Native desktop, Android and iOS SSH sessions also have a reviewed transfer
queue scoped to the verified endpoint. Queue records are atomically replaced
under an endpoint lock; on Unix, the queue directory and records use owner-only
permissions. They contain paths and transfer state, never credentials. Mobile
uploads are copied into private app storage before they are queued. Mobile
downloads stay in private app storage until you choose an export destination;
if export is cancelled or fails, the completed download stays queued for another
attempt. Recovered entries stay paused until you inspect them and start the
queue. Failed or interrupted items can be explicitly retried, which verifies
existing staged bytes before resuming. Marking a session private disables queue
persistence, and removing a queue row leaves its partial stage alone. If the
saved journal is unreadable, the queue offers a separate review before removing
that endpoint's journal; the review never deletes partial transfer files.
Browser and TV WebView clients keep reviewed transfers in an endpoint-scoped
IndexedDB queue. It stores upload file data and completed downloads until you
choose **Export** and confirm the browser saved the file; remove the queue row
after you confirm. Recovered work stays paused until you start it. The browser
queue is limited to 128 items, 128 MiB of staged file data, and 64 MiB per
file. An interrupted download starts again from the remote file. Browser
storage can be unavailable or cleared by the device, so the queue reports
storage errors and keeps transfer data out of local storage and connection
profiles.
Select **Preview** beside a remote
file to inspect or edit UTF-8 text up to 1 MiB in the client; previews reject
binary data and never follow symbolic links. **Save changes** stages a remote
temporary file and replaces the reviewed regular file with the SFTP
`posix-rename` extension. The gateway stages browser uploads in private
temporary files before forwarding them over SSH.
The remote file browser can also rename a file or folder within its current parent. Each rename is reviewed, rejects path separators, rechecks the source type, and refuses a destination name that already exists.

The other build entry points are:

```sh
# WebAssembly; serve clients/slint/web over HTTP(S) after the build.
rustup target add wasm32-unknown-unknown
cargo install wasm-pack
cd clients/slint && wasm-pack build --target web --out-dir web/pkg

# Android ABI-split APKs for armeabi-v7a, arm64-v8a, x86 and x86_64; requires
# Android SDK API 36, NDK r30+, Ninja 1.7.2+, Gradle 8.11.1 and cargo-ndk.
cargo install cargo-ndk
export ANDROID_NDK_ROOT="$ANDROID_HOME/ndk/30.0.16248370"
export ANDROID_NDK="$ANDROID_NDK_ROOT"
export ANDROID_PLATFORM=36
export ANDROID_JAR="$ANDROID_HOME/platforms/android-36/android.jar"
cd clients/slint/android && gradle :app:assembleDebug
# Unsigned Android App Bundle for signing with your Play upload key.
gradle :app:bundleRelease

# iOS simulator and unsigned arm64 device app; run on macOS with Xcode and XcodeGen installed.
rustup target add aarch64-apple-ios aarch64-apple-ios-sim
cd clients/slint/ios && xcodegen generate
xcodebuild -project kwiNG.xcodeproj -scheme kwiNG -destination 'generic/platform=iOS Simulator' CODE_SIGNING_ALLOWED=NO build

# User-managed browser SSH gateway.
cargo build --locked --release --manifest-path clients/slint/gateway/Cargo.toml
```

Successful **Slint clients** workflow runs upload Linux x64 and arm64
executables, Debian packages, Fedora RPMs and x64/arm64 Flatpak bundles, plus the Windows desktop
executable, macOS native executable plus an x86_64 build on Apple Silicon
runners, the WebAssembly site, four Android ABI-split debug APKs and an
unsigned Android App Bundle, unsigned iOS simulator and arm64 device apps,
webOS IPK, Vega VPKG packages and Linux gateway executable as 14-day GitHub
Actions artifacts. Tizen WGT creation still needs a locally configured Samsung
TV certificate profile and its distributor package ID.
The BSD workflow also uploads generic FreeBSD, NetBSD, and OpenBSD user-install
tarballs as 14-day artifacts.
The mobile artifacts are for device qualification; signed store packages are
not produced by this workflow. The gateway artifact is an unsigned server
binary and still needs an operator-managed TLS proxy and deployment. The
WebAssembly job also launches the built app in Chromium, Firefox, and
WebKit. It checks initial and responsive canvas sizing, accessible
connection-dialog focus, Escape dismissal, dialog containment on a narrow
viewport, Tizen-style D-pad focus and TV Back dismissal, and browser console
and network errors.

## Current platform status

| Target | UI/build path | Session transport |
| --- | --- | --- |
| Linux desktop | Slint Winit, X11 or Wayland; hosted X11 launch smoke with and without Openbox; hosted Debian, Fedora and x64/arm64 Flatpak packages with install and X11 launch checks; POSIX PTY shell output and resize regression; Secret Service credential-store round trip | Local PTY; pinned SSH password, imported private key, keyboard-interactive/MFA, and SSH agent through `SSH_AUTH_SOCK` |
| Windows desktop | Slint Winit; hosted x64 and native Windows 11 ARM64 build and launch checks; portable ZIP supports per-user install, upgrade and uninstall; hosted Credential Manager round trip | ConPTY through `portable-pty`; pinned SSH password, imported private key, keyboard-interactive/MFA, and Windows OpenSSH agent pipe |
| macOS desktop | Slint Winit; hosted Apple Silicon builds and launches arm64 and x86_64 app bundles from unsigned DMGs; POSIX PTY shell output and resize regression; hosted Keychain round trip | Local PTY; pinned SSH password, imported private key, keyboard-interactive/MFA, and SSH agent through `SSH_AUTH_SOCK` |
| BSD desktop | Hosted release builds and unit tests run on FreeBSD 15.2, NetBSD 11.1 and OpenBSD 8.0; tests exercise POSIX PTY shell output and resize; the hosted workflow generates generic user-install tarballs | Local PTY; pinned SSH password, imported private key, keyboard-interactive/MFA, and SSH agent through `SSH_AUTH_SOCK`; interactive PTY, compositor, input, native package-manager format and device qualification pending |
| Android | NativeActivity and Gradle project; Slint Android backend; min API 26, target API 36; `armeabi-v7a`, `arm64-v8a`, `x86`, and `x86_64`; hosted Android 16 x86_64 emulator installs and launches its ABI APK | Pinned SSH password, imported private key, or keyboard-interactive/MFA; touch keyboard input |
| iOS | XcodeGen app project; Slint Winit backend; iOS 15+; hosted simulator and unsigned arm64 device builds | Pinned SSH password, imported private key, or keyboard-interactive/MFA; touch keyboard input |
| WebAssembly | Slint Winit canvas backend, HTML host and authenticated WebSocket gateway client; host tests cover authorization, one-use tickets, target allowlisting, protocol-v2 capability negotiation, browser-protocol SFTP browse/upload/download byte checks against an in-process SSH/SFTP fixture, password plus MFA, keyboard-interactive MFA, and terminal I/O through local SSH servers; hosted Chromium, Firefox, and WebKit launch the built app and check responsive canvas layout, accessible SSH setup and MFA dialogs, masked challenge responses, Escape behavior, Tizen-style D-pad focus and TV Back; browser SFTP transfers use the authenticated gateway | Deployed gateway, external SFTP target and multi-session qualification pending |
| Samsung Tizen TV | Tizen TV manifest and WGT packaging script embed the shared WebAssembly build into one HTML file | Requires a local Samsung TV certificate profile and its 10-character distributor package ID; package, D-pad, text-entry, signing and TV qualification pending |
| LG webOS TV | Official webOS CLI packages a self-contained HTML entry point generated from the Slint WebAssembly build; minimum target webOS TV 5.0 | Hosted artifact, D-pad and text-entry behavior, and TV qualification pending |
| Amazon Fire TV (Fire OS) | Android TV remote navigation and Leanback launcher metadata; ABI-split `armeabi-v7a` and `arm64-v8a` APKs; min API 26 | Fire OS 5 and 6 expose only API 22 and 25, below Slint's minimum; qualify Fire OS 7+ install and lifecycle, remote text entry and VoiceView, and signed Appstore package |
| Amazon Fire TV (Vega OS) | React Native WebView wrapper embeds the shared WebAssembly build into one HTML asset; OS minimum 1.2, target 2.0; hosted VPKG lane | Package run, D-pad, text-entry, accessibility and physical Fire TV qualification pending |

Android targets API 36 to meet the current [Google Play target API requirement](https://support.google.com/googleplay/android-developer/answer/11926878).

Slint supports desktop, mobile, and WebAssembly applications, but that does not
make the terminal transport, app-store packaging, or remote-control behavior
automatic. Samsung documents a WebAssembly TV app container from Tizen 5.5;
LG ships different Chromium versions by webOS TV generation; and Amazon's Vega
WebView is a React Native component that can load packaged HTML. These are
routes for embedding the shared WebAssembly UI, not qualified kwiNG TV apps.
Each still needs a vendor package, remote navigation and text entry, secure
gateway use, and real-device qualification. See Samsung's
[WebAssembly TV guide](https://developer.samsung.com/smarttv/develop/extension-libraries/webassembly/overview.html),
LG's [web engine matrix](https://webostv.developer.lge.com/develop/specifications/web-api-and-web-engine),
and Amazon's [Vega WebView guide](https://developer.amazon.com/docs/vega/latest/overview-of-webview).

Native terminal surfaces expose visible rows as separate accessible text,
with viewport row IDs and OSC 133 prompt, command-input, and command-output
labels; hyperlink controls remain individually actionable. In the browser, the HTML controls
provide keyboard-accessible Connect SSH, cancel, disconnect confirmation, older/newer
scrollback, text-size controls, live session status, transcript, and select/copy
actions.
Scrollback Find has exact search, previous/next navigation, status, and Escape
handling. The connection form has labeled gateway and SSH fields, saved-host-key
lookup, validation status, Escape handling, and a focus trap.
The terminal transcript and review dialog use DOM text and controls so browser
assistive technology can reach and select output. When a shell emits OSC 133
markers, the accessible transcript labels prompt, command-input, and
command-output rows.
Screen-reader behavior still needs qualification on every native OS, browser,
and TV target.

On desktop, choose **Type** to open the platform text input for IME composition,
or choose **Paste** / use Ctrl+Shift+V (Command+V on macOS). On mobile, the
input field and **Paste** control sit beside the terminal key controls. Short
plain text is sent directly; multiline, control-containing, or large paste
opens a review with non-printing characters shown as escapes before you choose
to send it. Paste follows the application's bracketed paste mode. The client
drops escape and other control characters except tabs and line endings, and
rejects a pending paste if its session, privilege context, screen or paste
mode changes. Ordinary typed input uses the normal keyboard path.

On Unix desktops **Admin…** opens a local review for a private tab, split or
protected file edit. Check the provider, target account and exact arguments.
Auto prefers run0 on systemd hosts, followed by sudo and doas. Editing uses
sudo -e with one absolute local path. The system handles authentication.
The PRIV badge and optional accent show a local request, a recognized Linux
foreground helper or a reported privilege change. OSC 3008 labels can arrive
from remote sessions and are unverified. See [local administrator sessions](../../docs/workspace-tools.md#local-administrator-sessions).

In a browser session, paste with the browser shortcut while terminal input is
focused. **Type to terminal** opens a masked DOM text field so touch keyboards
can send text to the canvas terminal. Characters and completed IME compositions
are sent immediately.
The input panel includes Escape, Tab, Ctrl+C, Ctrl+D and arrow keys; focus
**Close keyboard** to return to the terminal canvas. The panel closes and
clears its field when the session ends or a dialog opens.

Drag across terminal cells or choose **Select** in the status bar to review a
read-only snapshot. In App mode, Ctrl+Shift+C also opens it. The shell keeps
running while the snapshot stays fixed. Select with a pointer, touch or the
keyboard, then use **Copy** or the platform copy shortcut. Use **Find exact
text** to step through individual case-sensitive occurrences, including
repeated matches on a line. Soft wraps join across scrollback pages. The
alternate screen only exposes its own rows. **Done** or Escape clears the
snapshot without sending input. Native builds copy through the platform
clipboard. In the browser, **Copy selection** uses the Clipboard API when the
page is a secure context and permission is available; the text area also
supports the browser's normal copy shortcut.

This client is an initial transport and UI slice, not feature parity with the
existing Qt/KDE application. Native SSH supports password, keyboard-interactive
and imported private-key authentication, plus desktop SSH-agent authentication,
after an exact host-key fingerprint match. It saves verified host pins and
supports independent native and browser session tabs. Toolbar Find uses the
terminal engine's bounded scrollback search; Ctrl+F opens it while App
shortcuts are active. The review dialog's **Find exact text** searches its
full snapshot across wrapped rows. The browser path uses the separately hosted
SSH gateway described above. The shared Ghostty encoder follows terminal
cursor, xterm modifyOtherKeys, and Kitty keyboard modes, including repeat and
release actions. App/terminal shortcut mode and terminal font size persist per
device. Native desktop, Android, and WebAssembly clients render static and
animated Kitty graphics with RGB, RGBA, grayscale, and bounded PNG data in the
protocol's z layers. Native desktop and mobile clients, plus the browser, can
explicitly send a validated PNG to the still-active terminal in bounded Kitty APC
chunks. The browser client supplies Ghostty's animation clock from the WebAssembly
monotonic clock; shared-memory image transmission remains unavailable there. Android
keeps Ghostty's Kitty graphics enabled by
isolating its Wuffs symbols from the Android renderer at link time.
Browser and native mobile graphics still need device qualification. Terminal IME
composition, physical-layout and platform-modifier handling, marks, and
per-target input qualification remain incomplete.

The WebAssembly backend draws its main terminal surface into a canvas and
requires WebGL 2. The HTML host checks that capability before downloading the
Slint runtime and shows a focused, accessible explanation when it is unavailable.
The HTML host also provides DOM-backed session controls, an SSH dialog, disconnect
confirmation, scrollback search, a transcript region, and a review dialog for
selection, search and copy. The browser SSH form uses the same gateway ticket
flow as the Slint canvas dialog; its password and gateway token fields are
cleared on submission or close. Screen-reader and real-browser behavior still
need qualification.

## Desktop bundles

The **Slint clients** workflow builds portable Linux tarballs, Windows zip
archives, and macOS app-bundle archives for its native desktop runners. The
Linux archive includes an install script that defaults to `~/.local`. These
are unsigned CI artifacts retained for 14 days; they are not store packages or
signed releases. Signing, native installation and upgrade checks, and rollback
qualification remain open.
