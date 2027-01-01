#!/usr/bin/env bash
# SPDX-License-Identifier: BSD-2-Clause
set -euo pipefail
root="$(cd "$(dirname "$0")/../.." && pwd)"
sdk="$(cd "${1:?native SDK prefix}" && pwd)"
output="${2:?absolute output directory}"
sign="${3:-unsigned}"
case "$sign" in signed|unsigned) ;; *) echo "Expected signed or unsigned" >&2; exit 2;; esac
# Validate signing inputs before spending time building. The default local
# runner mode never exports an enrolled private key or notarization password.
if [[ "$sign" == signed ]]; then
    source_mode="${KWI_MACOS_SIGNING_SOURCE:-runner}"
    identity="${KWI_MACOS_SIGNING_IDENTITY:-${KWI_LOCAL_MACOS_SIGNING_IDENTITY:-}}"
    team="${KWI_APPLE_TEAM_ID:-${KWI_LOCAL_APPLE_TEAM_ID:-}}"
    [[ "$team" =~ ^[A-Z0-9]{10}$ && "$identity" == "Developer ID Application: "*" ($team)" ]] ||
        { echo "A Developer ID Application identity pinned to the approved Apple team is required" >&2; exit 2; }
    case "$source_mode" in
        runner)
            keychain="${KWI_MACOS_KEYCHAIN:?Absolute path to existing enrolled signing keychain}"
            notary_keychain="${KWI_MACOS_NOTARY_KEYCHAIN:-$keychain}"
            notary_profile="${KWI_MACOS_NOTARY_PROFILE:?Existing notarytool keychain profile}"
            [[ "$keychain" == /* && -f "$keychain" && "$notary_keychain" == /* && -f "$notary_keychain" ]] ||
                { echo "Local signing and notarization keychains must already exist" >&2; exit 2; }
            [[ "$notary_profile" =~ ^[A-Za-z0-9_.-]{1,128}$ && "$notary_profile" != -* ]] ||
                { echo "Invalid notarytool profile name" >&2; exit 2; }
            if ! security find-identity -v -p codesigning "$keychain" | grep -F -- "\"$identity\"" >/dev/null; then
                echo "Approved Developer ID signing identity not available in the selected keychain" >&2; exit 2
            fi
            ;;
        secrets)
            : "${KWI_MACOS_P12_BASE64:?}" "${KWI_MACOS_P12_PASSWORD:?}" "${KWI_APPLE_ID:?}" "${KWI_APPLE_APP_PASSWORD:?}"
            ;;
        *) echo "Unknown signing credential source: expected runner or secrets" >&2; exit 2;;
    esac
fi
stage="$output/stage"; artifacts="$output/artifacts"
mkdir -p "$stage" "$artifacts"
version="$(sed -nE 's/^project\(kwi VERSION ([0-9.]+) .*/\1/p' "$root/CMakeLists.txt")"
test -n "$version"
export PATH="$sdk/bin:$PATH" CMAKE_PREFIX_PATH="$sdk"
cd "$root"
(
    # Relocated Craft frameworks still refer to their build prefix. Restrict
    # overrides to the build so the packaged app must resolve its own libraries.
    export DYLD_LIBRARY_PATH="$sdk/lib" DYLD_FRAMEWORK_PATH="$sdk/lib"
    args=(-DKWI_PACKAGE_NATIVE=ON "-DCMAKE_INSTALL_PREFIX=$stage")
    if [[ -f "$sdk/lib/cmake/KF6Kirigami/KF6KirigamiConfig.cmake" ]]; then
        args+=("-DKF6Kirigami_DIR=$sdk/lib/cmake/KF6Kirigami")
    fi
    cmake --preset native-desktop "${args[@]}"
    cmake --build --preset native-desktop --parallel 4
    ctest --preset native-desktop
    cmake --install build/native-desktop --prefix "$stage"
)
app="$stage/kwing.app"
test -x "$app/Contents/MacOS/kwing"
# Include packaged application data rather than referring back to the SDK.
if [[ -d "$stage/share" ]]; then
    mkdir -p "$app/Contents/Resources/share"
    ditto "$stage/share" "$app/Contents/Resources/share"
fi
# Refuse any unresolved build-host references. Qt's deploy script fixes Qt and
# scanned QML dependencies; a curated SDK must ship its non-Qt dependencies too.
while IFS= read -r -d '' candidate; do
    if file -b "$candidate" | grep -q 'Mach-O'; then
        while IFS= read -r dependency; do
            case "$dependency" in
                /System/Library/*|/usr/lib/*|@rpath/*|@loader_path/*|@executable_path/*) ;;
                /*) echo "Unbundled Mach-O dependency: $dependency" >&2; exit 1 ;;
            esac
        done < <(otool -L "$candidate" | tail -n +2 | sed -E 's/^[[:space:]]*([^ ]+).*/\1/')
    fi
done < <(find "$app" -type f -print0)
env -i HOME="$HOME" PATH=/usr/bin:/bin:/usr/sbin:/sbin "$app/Contents/MacOS/kwing" --version
if [[ "$sign" == signed ]]; then
    umask 077
    temp="$(mktemp -d)"
    disposable_keychain=""
    cleanup(){
        if [[ -n "$disposable_keychain" ]]; then security delete-keychain "$disposable_keychain" >/dev/null 2>&1 || true; fi
        rm -rf "$temp"
    }
    trap cleanup EXIT
    if [[ "$source_mode" == secrets ]]; then
        keychain="$temp/sign.keychain-db"
        disposable_keychain="$keychain"
        notary_keychain="$keychain"
        notary_profile="kwing-notary"
        password="$(openssl rand -hex 32)"
        printf '%s' "$KWI_MACOS_P12_BASE64" | base64 -D > "$temp/certificate.p12"
        security create-keychain -p "$password" "$keychain"
        security unlock-keychain -p "$password" "$keychain"
        security import "$temp/certificate.p12" -k "$keychain" -P "$KWI_MACOS_P12_PASSWORD" -T /usr/bin/codesign
        security set-key-partition-list -S apple-tool:,apple: -s -k "$password" "$keychain"
        xcrun notarytool store-credentials "$notary_profile" --keychain "$notary_keychain" --apple-id "$KWI_APPLE_ID" --password "$KWI_APPLE_APP_PASSWORD" --team-id "$team"
        rm -f "$temp/certificate.p12"
    fi
    # Never unlock, modify or delete a runner-managed keychain; it must be
    # enrolled and usable by the authorized signing account already.
    if ! security find-identity -v -p codesigning "$keychain" | grep -F -- "\"$identity\"" >/dev/null; then
        echo "Approved Developer ID signing identity not available in the selected keychain" >&2; exit 1
    fi
    sign_code(){ codesign --force --timestamp --options runtime --keychain "$keychain" --sign "$identity" "$1"; }
    verify_team(){
        local details
        details="$(codesign --display --verbose=4 "$1" 2>&1)"
        grep -Fx "TeamIdentifier=$team" <<< "$details" >/dev/null ||
            { echo "Signed artifact does not match the enrolled Apple team" >&2; return 1; }
    }
    notarize(){
        local result="$temp/notary-result.json" status
        xcrun notarytool submit "$1" --keychain "$notary_keychain" --keychain-profile "$notary_profile" --wait --output-format json > "$result"
        status="$(plutil -extract status raw -o - "$result")"
        [[ "$status" == Accepted ]] || { echo "Notarization was not accepted (status: $status)" >&2; return 1; }
    }
    # Sign nested Mach-O code first, then enclosing bundles, outer app last.
    while IFS= read -r -d '' candidate; do
        if file -b "$candidate" | grep -q 'Mach-O'; then sign_code "$candidate"; fi
    done < <(find "$app/Contents" -type f -print0)
    while IFS= read -r -d '' bundle; do sign_code "$bundle"; done < <(find "$app/Contents" -depth -type d \( -name '*.framework' -o -name '*.app' -o -name '*.xpc' -o -name '*.plugin' -o -name '*.bundle' \) -print0)
    sign_code "$app"
    codesign --verify --deep --strict --verbose=2 "$app"
    verify_team "$app"
    ditto -c -k --keepParent "$app" "$temp/kwing.zip"
    notarize "$temp/kwing.zip"
    xcrun stapler staple "$app"
    xcrun stapler validate "$app"
    spctl --assess --type execute --verbose=2 "$app"
fi
image="$artifacts/kwiNG-$version-macos-$(uname -m).dmg"
dmgstage="$output/dmg-stage"
mkdir -p "$dmgstage"
ditto "$app" "$dmgstage/kwiNG.app"
ln -s /Applications "$dmgstage/Applications"
hdiutil create -srcfolder "$dmgstage" -volname kwiNG -format UDZO "$image"
if [[ "$sign" == signed ]]; then
    codesign --force --timestamp --keychain "$keychain" --sign "$identity" "$image"
    verify_team "$image"
    notarize "$image"
    xcrun stapler staple "$image"
    xcrun stapler validate "$image"
    codesign --verify --verbose=2 "$image"
fi
(cd "$artifacts"; shasum -a 256 ./*.dmg > SHA256SUMS)
