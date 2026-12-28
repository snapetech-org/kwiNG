# KwiNG Flutter client

This is the Flutter client foundation for platforms where Flutter has a
maintained target or a vendor-supported runtime. It currently provides an
adaptive terminal workspace and a local PTY backend for Linux, macOS, Windows,
and Android. The terminal screen and platform boundary are in `lib/terminal/`.

The current terminal renderer is `xterm_plus`. It makes the first Flutter
client usable while a shared `libghostty-vt` FFI renderer is designed and
implemented. Terminal connections remain behind `TerminalBackend` so local
PTYs, SSH connections, and platform-specific session providers share the
workspace. SSH host keys are checked against a local known-hosts store and
unknown keys require a fingerprint review before password authentication.

## Keyboard, touch and screen readers

Open **Terminal actions** with the overflow button, Ctrl+Shift+F6, or the
remote select button when the terminal has focus. Ctrl+Shift+F1 opens the
offline guide. Unmodified Tab and F1 stay available to the shell. Adjust
terminal text size from the actions menu. Use **Input line** to enter one
line with a standard editable field. Only **Send** delivers the line and Enter.

**Review output** takes a selectable snapshot of the current buffer, including
retained lines. It stays still until you refresh it. Search filters whole
lines. Output can contain secrets. The app announces session state, errors
and bells separately so it need not announce the live output stream.
The web client exposes the controls to assistive technology on startup.

Opening another shell asks for confirmation before replacing a session.
An unsuccessful connection keeps the original session and scrollback.
The bell badge is independent of typing and remains until acknowledged
or the session is replaced. [Accessibility checks](../../docs/accessibility.md)
cover shared behavior and device-specific verification.

## Platform status

| Platform | Flutter client | Local shell | Remaining work |
| --- | --- | --- | --- |
| Linux | Configured | Yes | Build and runtime verification on supported distributions and desktop environments |
| macOS | Configured | Yes | Build, sign, test, and package on macOS |
| Windows | Configured | Yes, backend needs Windows verification | Build, test, package, and validate ConPTY behavior |
| Android | Configured | Yes, app sandbox shell | Verify local and SSH sessions on phones, Android TV and Fire TV |
| iOS | Configured | No | Verify SSH sessions on Apple toolchains; add key/agent authentication |
| Web | Configured | No | Connect through a user-managed WSS binary proxy; validate browser input and storage |
| FreeBSD and other BSDs | Not configured | No | Add or maintain a Flutter embedder and PTY backend, or keep the native client |
| Samsung Tizen TV | Vendor Flutter path exists; not configured here | No | Vendor SDK integration, TV navigation, packaging, and device validation |
| LG webOS TV | Vendor Flutter path exists; not configured here | No | Vendor SDK integration, TV navigation, packaging, and device validation |
| Amazon Fire OS | Android target can cover Android-based devices | Depends on device/API | Fire TV layout and remote testing, store packaging, and policy review |
| Amazon Vega OS | Flutter is not the target path | No | Separate React Native client using Vega SDK and terminal transport |

The Flutter framework does not grant a desktop shell to sandboxed mobile,
browser, or TV applications. iOS and native Flutter targets can use the SSH
client. Browsers require a user-managed WSS gateway that forwards binary frames
to the selected SSH host; this repository does not deploy that gateway. Current
SSH authentication in the Flutter client uses a password and does not yet read
OpenSSH config, private-key files, or a system SSH agent. The Vega client needs
a separate framework target while sharing session behavior.

## Build

From this directory:

```sh
flutter pub get
flutter analyze
flutter test
flutter build linux
flutter build apk
```

For Apple targets, build on macOS with Xcode installed. Windows requires the
Flutter Windows toolchain. TV vendor targets require their own SDKs and build
tools. Generated binaries and local SDK configuration stay out of version
control.
