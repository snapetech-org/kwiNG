<!-- SPDX-FileCopyrightText: 2026 SnapeTech contributors -->
<!-- SPDX-License-Identifier: CC0-1.0 -->
# kwiNG for Samsung Tizen TV

This wrapper packages the shared Slint WebAssembly client as a Tizen TV WGT.
Samsung documents TV WebAssembly support from Tizen 5.5 and requires a signed
WGT for installation on a TV.

Build the browser client first, then install [Tizen Studio](https://developer.samsung.com/smarttv/develop/getting-started/using-sdk/command-line-interface.html?device=htv)
and create a TV certificate profile in Certificate Manager. Keep its certificate material in
the local Tizen profile; this repository needs only the profile name:

```sh
cd clients/slint
wasm-pack build --target web --release --out-dir web/pkg
KWING_TIZEN_CERTIFICATE_PROFILE=my-tv-profile tv/tizen/package.sh
```

Set `TIZEN_CLI` if the `tizen` executable is not on `PATH`. Set
`KWING_WEB_SOURCE` to use a browser bundle in another directory. The signed
WGT is written to `clients/slint/tv/tizen/build/kwing-0.1.0.wgt`.

The manifest allows outbound connections because the user supplies the HTTPS
gateway address at runtime. The gateway must still enforce its own origin and
SSH-target allowlists. The wrapper has not been installed or qualified on a
Samsung TV. D-pad control, remote text entry, focus recovery, the web engine
baseline, WebAssembly compatibility, accessibility and store submission still
need device evidence.
