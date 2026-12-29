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
| Terminal protocol and rendering | `vt100` screen with ANSI colors, common text styles, inverse video, a visible cursor, resize and bounded scrollback | Replace the prototype parser with the production Ghostty VT behavior; add graphics, selection, links, search, marks, IME, clipboard, mouse and complete keyboard protocols. |
| Session lifecycle | Local PTY on desktop targets behind `SessionTransport` | Add reviewed SSH, multiplexer, remote console and gateway transports with explicit target identity, generations, reconnect rules and revocation. |
| Workspace | One terminal view | Port tabs, panes, windows, layouts, reordering, recently closed state and automation IDs. |
| Configuration | No profile or settings store | Port versioned profiles, themes, key bindings, searchable settings, import/export and safe migration. |
| Security | No portable credential or host trust UI | Add native keychain/keystore integration, strict host-key verification, private-session controls, reviewed clipboard and bounded local storage. |
| Tools and workflows | No action catalog or operation UI | Port the discoverable action model, reviewed runbooks, snippets, files, system tools, collaboration and applicable integrations from the full-scope backlog. |
| Accessibility | Slint accessibility feature enabled in native builds | Port semantic terminal ranges and actions; qualify keyboard-only use and screen readers on each native OS. Web canvas accessibility needs a separate accessible interaction surface. |
| Localization | No translated client UI | Connect the existing translation sources, preserve stable action IDs and qualify layout expansion, RTL and platform input methods. |

## Platform gates

| Platform | Current evidence | Still required |
| --- | --- | --- |
| Linux desktop | Hosted Ubuntu build passed; Slint Winit uses X11/Wayland | KDE, GNOME, other Wayland compositors, X11, Flatpak, accessibility, IME, packaging and install/upgrade checks. |
| Windows | Hosted Windows build passed | Native input, fonts, credential store, screen readers, installer/portable packaging, upgrade and rollback. |
| macOS | Hosted desktop build is in the CI matrix | arm64 and supported Intel builds, keychain, VoiceOver, native input/menu behavior, signed and notarized package. |
| FreeBSD and other BSDs | No build qualification | Confirm Slint/Winit and PTY dependencies, build on native BSD CI or hardware, then qualify input, accessibility and packages. |
| Android | Hosted unsigned arm64 APK build passed | Device use, secure SSH/gateway transport, Android Keystore, TalkBack, soft keyboard, split-screen, rotation, offline behavior and Play package. |
| iOS | Unsigned simulator build is in the CI matrix | Physical-device build, Keychain, VoiceOver, touch/keyboard/rotation behavior, signing, archive and App Store package. |
| Browser | Hosted WebAssembly build passed | A working authenticated WSS gateway, browser storage/clipboard policy, reconnect handling, keyboard and screen-reader surface, CSP and hosted deployment. |
| Samsung Tizen | No package or device run | Tizen web-app wrapper, remote-control navigation, network permissions, signed package, emulator and supported physical TV qualification. |
| LG webOS | No package or device run | webOS app wrapper, remote-control navigation, network permissions, package and device qualification across supported web engines. |
| Amazon Fire TV / Vega | No package or device run | Confirm a supported web-app route or a separate Vega shell, remote-control navigation, package/store requirements and Fire TV device qualification. |

## Completion rule

A successful build proves only that one build target compiles. A platform is
complete only when its applicable capability rows work end to end on the
platform, native packaging installs and upgrades cleanly, required assistive
technology and input methods pass, and real-device or native-runner evidence is
recorded. Feature parity must be measured against the linked capability
backlog; a smaller mobile or TV surface needs an explicit, reviewed applicability
decision for each omitted desktop capability.
