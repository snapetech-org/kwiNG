#!/usr/bin/env bash
# SPDX-FileCopyrightText: 2026 SnapeTech contributors
# SPDX-License-Identifier: GPL-3.0-only
set -euo pipefail

repo_root=$(cd "$(dirname "${BASH_SOURCE[0]}")/../../../.." && pwd)
app_source="$repo_root/clients/slint/tv/tizen"
web_source=${KWING_WEB_SOURCE:-"$repo_root/clients/slint/web"}
output_parent=${1:-"$app_source/build"}
tizen_cli=${TIZEN_CLI:-tizen}
certificate_profile=${KWING_TIZEN_CERTIFICATE_PROFILE:-}
package_id=${KWING_TIZEN_PACKAGE_ID:-}

if [[ ! -f "$web_source/pkg/kwing_slint_client.js" ]]; then
    echo "Build the browser client first: cd clients/slint && wasm-pack build --target web --release --out-dir web/pkg" >&2
    exit 1
fi
if ! command -v "$tizen_cli" >/dev/null 2>&1; then
    echo "Install Tizen Studio and make the tizen CLI available on PATH" >&2
    exit 127
fi
if [[ -z "$certificate_profile" ]]; then
    echo "Set KWING_TIZEN_CERTIFICATE_PROFILE to a local Samsung TV certificate profile" >&2
    exit 2
fi
if [[ ! "$package_id" =~ ^[[:alnum:]]{10}$ ]]; then
    echo "Set KWING_TIZEN_PACKAGE_ID to the 10-character package ID from the distributor certificate" >&2
    exit 2
fi

mkdir -p "$output_parent"
stage=$(mktemp -d "$output_parent/kwing-tizen.XXXXXX")
trap 'rm -rf -- "$stage"' EXIT
sed "s/__KWINGPKG__/$package_id/g" "$app_source/config.xml" > "$stage/config.xml"
cp "$repo_root/clients/slint/tv/icon.png" "$stage/icon.png"
python3 "$repo_root/clients/slint/tv/embed_web_bundle.py" "$web_source" "$stage/index.html"

"$tizen_cli" build-web -- "$stage"
"$tizen_cli" package -t wgt -s "$certificate_profile" -- "$stage/.buildResult"
package_path=$(find "$stage" -type f -name '*.wgt' -print -quit)
if [[ -z "$package_path" ]]; then
    echo "Tizen CLI completed without producing a WGT package" >&2
    exit 1
fi
artifact="$output_parent/kwing-0.1.0.wgt"
cp "$package_path" "$artifact"
printf 'Created signed Samsung TV package at %s\n' "$artifact"
