<!-- SPDX-FileCopyrightText: 2026 SnapeTech contributors -->
<!-- SPDX-License-Identifier: CC0-1.0 -->
# kwiNG for Amazon Vega OS

This wrapper hosts the shared Slint WebAssembly client in Amazon's Vega
WebView. The packager creates one HTML asset with the wasm-bindgen JavaScript
and Wasm bytes embedded, avoiding sibling-file fetches from a `file://` page.
The build uses the vendor `vegaWebview` project template, requests the Vega
input method, sets OS 1.2 as the minimum and OS 2.0 as the target, and emits
the architecture-specific `.vpkg` files.

Install [Amazon Vega Developer Tools](https://developer.amazon.com/docs/vega/latest/install-vega-sdk)
on Ubuntu or macOS, then build the WebAssembly client and run:

```sh
cd clients/slint
wasm-pack build --target web --release --out-dir web/pkg
tv/vega/package.sh
```

Set `VEGA_CLI` to use a CLI outside `PATH`, or set `KWING_WEB_SOURCE` to use a
browser bundle in another directory. The packages are copied to
`clients/slint/tv/vega/build/`. The hosted workflow runs on GitHub's native
Apple Silicon macOS 26 runner, installs the Vega SDK's documented Homebrew
prerequisites, skips the virtual device download, and uploads the generated
architecture-specific packages.
Package generation in CI does not qualify the simulator or a physical device;
installation and runtime checks are still required.

The app gives initial focus to an actionable browser control. The shared web
client uses directional keys to move focus through visible controls, opens
terminal text entry on selection, and handles Back inside dialogs and panels.
Install on a Vega Virtual Device for initial checks, then qualify on a
physical Fire TV device before claiming support. The canvas UI, gateway
connection, focus recovery, keyboard service behavior, accessibility and
Appstore submission remain unqualified.
