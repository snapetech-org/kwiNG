#!/usr/bin/env bash
# SPDX-FileCopyrightText: 2026 SnapeTech contributors
# SPDX-License-Identifier: GPL-3.0-only
set -euo pipefail

repo_root=$(cd "$(dirname "${BASH_SOURCE[0]}")/../../../.." && pwd)
app_source="$repo_root/clients/slint/tv/vega"
web_source=${KWING_WEB_SOURCE:-"$repo_root/clients/slint/web"}
output_parent=${1:-"$app_source/build"}
vega_cli=${VEGA_CLI:-vega}

if [[ ! -f "$web_source/pkg/kwing_slint_client.js" ]]; then
    echo "Build the browser client first: cd clients/slint && wasm-pack build --target web --release --out-dir web/pkg" >&2
    exit 1
fi
if ! command -v "$vega_cli" >/dev/null 2>&1; then
    echo "Install Amazon Vega Developer Tools and make the vega CLI available on PATH" >&2
    exit 127
fi

mkdir -p "$output_parent"
stage=$(mktemp -d "$output_parent/kwing-vega.XXXXXX")
trap 'rm -rf -- "$stage"' EXIT
project="$stage/project"

"$vega_cli" project generate \
    --template vegaWebview \
    --name kwing \
    --packageId org.snapetech.kwing \
    --outputDir "$project"
mkdir -p "$project/assets/web" "$project/assets/image"
python3 "$repo_root/clients/slint/tv/embed_web_bundle.py" "$web_source" "$project/assets/web/index.html"
cp "$repo_root/clients/slint/tv/icon.png" "$project/assets/image/kwing.png"
cp "$app_source/manifest.toml" "$project/manifest.toml"
cp "$app_source/src/App.tsx" "$project/src/App.tsx"

(cd "$project" && "$vega_cli" project update-manifest --os-min 1.2 --os-version 2.0)
(cd "$project" && "$vega_cli" project install --fix)
(cd "$project" && npm_config_cache="$stage/npm-cache" npm install && "$vega_cli" project doctor && npm_config_cache="$stage/npm-cache" npx react-native build-vega)

shopt -s nullglob
packages=("$project"/build/*-release/*.vpkg)
if (( ${#packages[@]} == 0 )); then
    echo "Vega build completed without producing a release VPKG package" >&2
    exit 1
fi
for package in "${packages[@]}"; do
    cp "$package" "$output_parent/"
done
printf 'Created %d Vega package(s) in %s\n' "${#packages[@]}" "$output_parent"
