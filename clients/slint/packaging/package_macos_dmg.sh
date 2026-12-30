#!/usr/bin/env bash
# SPDX-FileCopyrightText: 2026 SnapeTech contributors
# SPDX-License-Identifier: GPL-3.0-only
set -euo pipefail

app_bundle=${1:?usage: package_macos_dmg.sh APP_BUNDLE OUTPUT_DMG}
output_dmg=${2:?usage: package_macos_dmg.sh APP_BUNDLE OUTPUT_DMG}
app_bundle=$(cd "$(dirname "$app_bundle")" && pwd)/$(basename "$app_bundle")
if [[ ! -d "$app_bundle/Contents/MacOS" || ! -f "$app_bundle/Contents/Info.plist" ]]; then
    echo "macOS app bundle is incomplete: $app_bundle" >&2
    exit 1
fi

output_parent=$(dirname "$output_dmg")
mkdir -p "$output_parent"
output_dmg="$output_parent/$(basename "$output_dmg")"
staging=$(mktemp -d "${TMPDIR:-/tmp}/kwing-macos-dmg.XXXXXX")
cleanup() {
    rm -rf -- "$staging"
}
trap cleanup EXIT

ditto "$app_bundle" "$staging/kwiNG.app"
ln -s /Applications "$staging/Applications"
hdiutil create -quiet -volname 'kwiNG' -srcfolder "$staging" -ov -format UDZO "$output_dmg"
echo "Created unsigned macOS disk image: $output_dmg"
