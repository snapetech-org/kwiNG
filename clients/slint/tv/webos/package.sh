#!/usr/bin/env bash
set -euo pipefail

repo_root=$(cd "$(dirname "${BASH_SOURCE[0]}")/../../../.." && pwd)
app_source="$repo_root/clients/slint/tv/webos"
web_source=${KWING_WEB_SOURCE:-"$repo_root/clients/slint/web"}
output_parent=${1:-"$app_source/build"}
ares_package=${ARES_PACKAGE:-ares-package}

if [[ ! -f "$web_source/pkg/kwing_slint_client.js" ]]; then
    echo "Build the browser client first: cd clients/slint && wasm-pack build --target web --release --out-dir web/pkg" >&2
    exit 1
fi
if ! command -v "$ares_package" >/dev/null 2>&1; then
    echo "Install the webOS CLI and make ares-package available on PATH" >&2
    exit 127
fi

mkdir -p "$output_parent"
output_dir=$(mktemp -d "$output_parent/kwing-webos.XXXXXX")
app_dir="$output_dir/app"
mkdir -p "$app_dir"
cp "$app_source/appinfo.json" "$app_dir/appinfo.json"
cp "$web_source/index.html" "$app_dir/index.html"
cp "$repo_root/logo.png" "$app_dir/icon.png"
cp "$repo_root/logo.png" "$app_dir/largeIcon.png"
cp -a "$web_source/pkg" "$app_dir/pkg"

"$ares_package" --check "$app_dir"
"$ares_package" --outdir "$output_dir" "$app_dir"
printf 'Created webOS package in %s\n' "$output_dir"
