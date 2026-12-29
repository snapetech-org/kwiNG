<!-- SPDX-FileCopyrightText: 2026 SnapeTech contributors -->
<!-- SPDX-License-Identifier: CC0-1.0 -->
# kwiNG Slint client

This is the portable client foundation for kwiNG. The UI is written in Slint
and the Rust host starts a local PTY on desktop targets. `portable-pty` provides
the desktop process transport and `vt100` maintains its current screen.

## Build and run

Install Rust 1.95 or newer and the native build prerequisites for Slint’s Winit
backend (on Linux, X11/Wayland development headers and `libxkbcommon`), then run:

```sh
cargo run --manifest-path clients/slint/Cargo.toml
```

The client uses the shell from `SHELL` (or `cmd.exe` on Windows) and
`TERM=xterm-256color`. The terminal view draws ANSI colors, common text styles,
inverse video and the cursor. Shift+PageUp and Shift+PageDown move through the
parser's bounded scrollback without sending those keys to the foreground
program. Click the terminal area to focus keyboard input.

The other build entry points are:

```sh
# WebAssembly; serve clients/slint/web over HTTP(S) after the build.
rustup target add wasm32-unknown-unknown
cargo install wasm-pack
cd clients/slint && wasm-pack build --target web --out-dir web/pkg

# Android arm64 APK; requires Android SDK API 35, NDK r30+, Gradle 8.10.2,
# and cargo-ndk.
cargo install cargo-ndk
export ANDROID_NDK_ROOT="$ANDROID_HOME/ndk/30.0.16248370"
export ANDROID_PLATFORM=35
export ANDROID_JAR="$ANDROID_HOME/platforms/android-35/android.jar"
cd clients/slint/android && gradle :app:assembleDebug

# iOS simulator; run on macOS with Xcode and XcodeGen installed.
rustup target add aarch64-apple-ios aarch64-apple-ios-sim
cd clients/slint/ios && xcodegen generate
xcodebuild -project kwiNG.xcodeproj -scheme kwiNG -destination 'generic/platform=iOS Simulator' CODE_SIGNING_ALLOWED=NO build
```

## Current platform status

| Target | UI/build path | Session transport |
| --- | --- | --- |
| Linux desktop | Slint Winit, X11 or Wayland | Local PTY |
| Windows desktop | Slint Winit | ConPTY through `portable-pty` |
| macOS desktop | Slint Winit | Local PTY |
| BSD desktop | Slint Winit target is unqualified | Local PTY depends on the target toolchain |
| Android | NativeActivity and Gradle project; Slint Android backend | Secure remote gateway still needed |
| iOS | XcodeGen app project; Slint Winit backend | Secure remote gateway still needed |
| WebAssembly | Slint Winit canvas backend and HTML host | WebSocket gateway still needed |
| Samsung/LG TVs and Amazon Vega | Vendor packaging and input support unqualified | Not implemented |

Slint supports desktop, mobile, and WebAssembly applications, but that does not
make the terminal transport, app-store packaging, or remote-control behavior
automatic. Samsung documents WebAssembly support on Tizen 5.5 and newer; each
TV target still needs packaging, remote navigation, authentication, and device
qualification. Amazon Vega’s documented app frameworks are React Native and
web apps, so Slint does not currently provide a direct Vega target.

This client is an initial transport and UI slice, not feature parity with the
existing Qt/KDE application. It does not include the existing libghostty-vt
engine, SSH/key management, gateway, settings, tabs, panes, terminal selection,
search or complete terminal accessibility features. Those need to move behind
portable session and UI interfaces before this client can replace the Linux
application.

Slint’s current WebAssembly backend renders into a canvas and does not expose
its UI to browser screen readers, so the web canvas build needs an accessibility
plan before it can be treated as a general web client.
