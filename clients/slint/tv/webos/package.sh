#!/usr/bin/env bash
# SPDX-FileCopyrightText: 2026 SnapeTech contributors
# SPDX-License-Identifier: GPL-3.0-only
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
stage=$(mktemp -d "${TMPDIR:-/tmp}/kwing-webos.XXXXXX")
trap 'rm -rf -- "$stage"' EXIT
app_dir="$stage/app"
mkdir -p "$app_dir"
cp "$app_source/appinfo.json" "$app_dir/appinfo.json"
python3 "$repo_root/clients/slint/tv/embed_web_bundle.py" "$web_source" "$app_dir/index.html"
cp "$repo_root/logo.png" "$app_dir/icon.png"
cp "$repo_root/logo.png" "$app_dir/largeIcon.png"

"$ares_package" --check "$app_dir"
"$ares_package" --outdir "$stage" "$app_dir"
shopt -s nullglob
packages=("$stage"/*.ipk)
if (( ${#packages[@]} == 0 )); then
    echo "webOS CLI completed without producing an IPK package" >&2
    exit 1
fi
for package in "${packages[@]}"; do
    cp "$package" "$output_parent/"
done
printf 'Created %d webOS package(s) in %s\n' "${#packages[@]}" "$output_parent"
