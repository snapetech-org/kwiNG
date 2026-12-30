<!-- SPDX-FileCopyrightText: 2026 SnapeTech contributors -->
<!-- SPDX-License-Identifier: CC0-1.0 -->
# kwiNG for LG webOS TV

This directory contains the webOS TV app manifest and a packaging script for
the shared Slint WebAssembly client. It creates an `.ipk` from the browser
build; successful packaging proves the files are present, not that the
client's remote-control input or SSH session works on a TV.

## Build the package

Build the browser client first:

```sh
cd clients/slint
wasm-pack build --target web --release --out-dir web/pkg
```

Install the [webOS CLI](https://webostv.developer.lge.com/develop/tools/cli-introduction)
and make `ares-package` available on `PATH`, then run:

```sh
clients/slint/tv/webos/package.sh
```

The script generates a self-contained HTML entry point from the WebAssembly
bundle, stages it with app metadata in a temporary directory, validates it
with the vendor CLI, includes LG's required 80×80 and 130×130 app icons, and
copies only the `.ipk` to
`clients/slint/tv/webos/build/`. Set `ARES_PACKAGE` if the CLI executable has
a different name or path. The **Slint clients** workflow also uploads the
resulting `.ipk` artifact after the browser build passes. Signing and store
submission remain separate. Set `KWING_WEB_SOURCE` to use a browser bundle in
another directory.

## Qualification still required

The package targets webOS TV 5.0 and newer. LG lists Chromium 68 for webOS TV
5.0 and Chromium 53 for 4.0, so older TVs are outside this WebAssembly
client's target. The metadata schema does not provide an install-time minimum
version field, so the target is documented here rather than enforced by the
package manager.

The shared web client detects webOS and uses directional keys to move focus
through visible controls; Back closes the active in-app dialog or panel.
Install the package in the webOS TV simulator and on supported physical TVs.
Qualify the minimum Chromium engine, secure gateway requests, remote text entry,
focus recovery and long-running terminal output. The Slint browser
backend draws to a canvas, so package success does not establish screen-reader
support or TV usability. Store signing, seller review and upgrade behavior are
not covered by the CI artifact.
