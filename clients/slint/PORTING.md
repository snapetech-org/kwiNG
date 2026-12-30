<!-- SPDX-FileCopyrightText: 2026 SnapeTech contributors -->
<!-- SPDX-License-Identifier: CC0-1.0 -->
# Slint client port status

The Slint client is the cross-platform direction for kwiNG. It is not yet a
replacement for the existing Qt/KDE application. The capability inventory and
release requirements remain in the [full-scope plan](../../docs/full-scope-plan.md)
and [capability backlog](../../docs/capability-backlog.md); this file records
what the Slint tree actually implements.

## Current capability status

| Area | Current implementation | Work required before parity |
| --- | --- | --- |
| Terminal protocol and rendering | Shared `libghostty-vt` state, parser, render snapshot, colors and text styles on native and WebAssembly; terminal-mode-aware key encoding for cursor keys, xterm modifyOtherKeys and Kitty keyboard protocol, including repeat and release actions; terminal query replies; mouse press, release, motion and wheel reporting through the terminal's active tracking mode; bounded scrollback; incremental engine search across history; frozen review snapshots across soft wraps; validated OSC 8 hyperlinks with destination review before opening; accessible transcript labels for OSC 133 primary and continuation prompt rows; static Kitty graphics on native targets where the backend enables them, including RGB, RGBA, grayscale and bounded PNG data, clipped and composited by layer; per-session terminal state | Add IME composition and finish physical-layout and platform-modifier handling; bring image rendering to Android and WebAssembly with compatible backends; add animated Kitty frames and Sixel; add explicit clipboard-write consent; qualify hyperlink opening, selection, rendering and input behavior on each target. |
| Session lifecycle | Local PTY on desktop; pinned SSH password, keyboard-interactive/MFA and imported OpenSSH or PuTTY private keys on native targets; desktop SSH-agent auth via SSH_AUTH_SOCK on Unix-like systems and the standard OpenSSH agent pipe on Windows; browser gateway with one-use tickets, origin and target allowlists, and bounded password-authenticated sessions | Add multiplexer and remote-console sessions, reconnect rules and end-to-end gateway deployment qualification. |
| Workspace | Native and browser/TV clients support multiple session tabs, each with an independent transport, parser, scrollback and search state; closing a live tab asks first; accessible controls move the active tab left or right. Browser and TV tabs connect through separate one-use gateway tickets. | Add panes, windows, layouts, recently closed state and automation IDs. |
| Configuration | Versioned SSH connection profiles persist a name, host, port, username, host-key pin and optional HTTPS gateway URL in app-private config or browser local storage; JSON import, export and copy support explicit profile replacement; text size and App/terminal shortcut mode persist per device | Add full appearance and keyboard profiles, searchable settings and safe migration. |
| Security | SSH rejects a server key unless its SHA256 fingerprint matches the value entered by the user; successful connections save host, port and verified pin in app-private config or browser local storage; native clients can explicitly save, load and forget SSH passwords through the platform credential store after host-key verification; connection profiles exclude passwords, MFA responses, private keys and gateway tokens; imported key text and passphrases stay in memory for one attempt and clear on attempt or form close; agent private keys stay in the agent; users explicitly select text before copying it, with browser copy routed through a DOM text area | Qualify native credential-store access, backup and lock behavior on every OS; add private-session controls and bounded local storage; qualify clipboard permission, secure-context and copy behavior on every browser and TV WebView. |
| Tools and workflows | No action catalog or operation UI | Port the discoverable action model, reviewed runbooks, snippets, files, system tools, collaboration and applicable integrations from the full-scope backlog. |
| Accessibility | Native terminal surfaces expose the visible text viewport as one accessible text value, including OSC 133 primary and continuation prompt labels; Android/iOS and browser clients provide masked touch text input with terminal key controls; the browser host provides DOM session controls and status, zoom, older/newer scrollback, search, a labeled SSH dialog, saved-host-key lookup, disconnect confirmation, transcript, and review/copy controls; hyperlink activation uses a focused confirmation dialog that exposes the destination | Add semantic terminal ranges and actions; qualify keyboard-only use, IME, touch keyboard, hyperlink dialogs and screen readers on each native OS, browser, and TV WebView. |
| Localization | No translated client UI | Connect the existing translation sources, preserve stable action IDs and qualify layout expansion, RTL and platform input methods. |

## Platform gates

| Platform | Current evidence | Still required |
| --- | --- | --- |
| Linux desktop | Hosted x64 and arm64 Ubuntu build lanes; X11 window launch smoke; headless Weston launch verifies a committed Wayland surface; SSH password storage uses Secret Service | KDE, GNOME, other desktop sessions, compositor-specific behavior, Flatpak, Secret Service runtime, accessibility, IME, packaging and install/upgrade checks. |
| Windows | Hosted desktop build lane; hosted CI launches the native window; SSH password storage uses Windows Credential Manager | Native input, fonts, credential-store runtime, screen readers, installer/portable packaging, upgrade and rollback. |
| macOS | Hosted native desktop build and event-loop launch smoke; Apple Silicon runners also cross-build x86_64; SSH password storage uses Keychain | arm64 and Intel window/input qualification, Keychain runtime, VoiceOver, native menu behavior, signed and notarized package. |
| FreeBSD and other BSDs | Hosted release builds passed on FreeBSD 15.2, NetBSD 11.1 and OpenBSD 8.0 at `a97b07f`; SSH password storage uses Secret Service where available | Qualify local PTY, display/compositor integration, Secret Service runtime, input, accessibility, packages and physical devices. |
| Android | Native SSH UI/transport, keyboard-interactive/MFA prompts and masked touch keyboard input; optional SSH password storage uses Android Keystore; hosted unsigned arm64 and x86_64 APK builds; hosted x86_64 emulator install/launch smoke; Android API 26+ | Physical device, Android network behavior, Keystore runtime, TalkBack, split-screen, rotation, offline behavior and Play package. |
| iOS | Native SSH UI/transport, keyboard-interactive/MFA prompts and masked touch keyboard input; optional SSH password storage uses Keychain; iOS 15+; hosted simulator and unsigned arm64 device build lanes | Physical-device run, Keychain runtime, VoiceOver, touch/keyboard/rotation behavior, signing, archive and App Store package. |
| Browser | WebAssembly client uses an authenticated WSS gateway; separate session tabs use independent one-use tickets; browser and gateway builds are in hosted CI; DOM session controls, SSH/disconnect dialogs, saved non-secret SSH profiles with JSON import/export/copy, transcript/review actions, and a masked touch-keyboard input panel accompany the canvas | Qualify concurrent end-to-end sessions and deployment, text composition and virtual keyboards, browser storage and clipboard policy, reconnect handling, keyboard-only and screen-reader behavior, CSP and hosted deployment. |
| Samsung Tizen | Tizen TV manifest and WGT packaging script embed the shared WebAssembly app in one HTML asset; packaging requires a local TV certificate profile and its 10-character distributor package ID | Run the vendor packaging flow, verify the signed artifact, then qualify remote navigation and text entry, gateway policy, accessibility, emulator and supported physical TVs. |
| LG webOS | LG webOS CLI packages a self-contained HTML entry point generated from the WebAssembly build; webOS TV 5.0 is the minimum target; no TV install or run | Hosted package artifact, remote navigation and text entry, gateway policy, and device qualification across supported web engines. |
| Amazon Fire TV (Fire OS) | Android arm64 and x86_64 debug APK builds with API 26 minimum; Fire OS installation not qualified | Remote-control navigation, Fire OS install and lifecycle qualification, and signed Appstore package. |
| Amazon Fire TV (Vega OS) | React Native WebView wrapper, manifest and hosted VPKG build lane use a self-contained HTML entry point generated from the WebAssembly app; OS minimum 1.2 and target 2.0; package run is pending | Qualify remote navigation and text entry, gateway policy, accessibility, and a physical Fire TV before store submission. |

## Completion rule

A successful build proves only that one build target compiles. A platform is
complete only when its applicable capability rows work end to end on the
platform, native packaging installs and upgrades cleanly, required assistive
technology and input methods pass, and real-device or native-runner evidence is
recorded. Feature parity must be measured against the linked capability
backlog; a smaller mobile or TV surface needs an explicit, reviewed applicability
decision for each omitted desktop capability.
