#!/usr/bin/env bash
# SPDX-FileCopyrightText: 2026 SnapeTech contributors
# SPDX-License-Identifier: GPL-3.0-only
set -euo pipefail

case "$SDK_NAME" in
    iphonesimulator*) rust_target=aarch64-apple-ios-sim ;;
    iphoneos*) rust_target=aarch64-apple-ios ;;
    *) echo "Unsupported iOS SDK: $SDK_NAME" >&2; exit 2 ;;
esac

export CARGO_TARGET_DIR="$DERIVED_FILE_DIR/cargo"
cargo build \
    --manifest-path "$SRCROOT/../Cargo.toml" \
    --bin kwing-slint \
    --release \
    --target "$rust_target"

mkdir -p "$(dirname "$TARGET_BUILD_DIR/$EXECUTABLE_PATH")"
cp "$CARGO_TARGET_DIR/$rust_target/release/kwing-slint" "$TARGET_BUILD_DIR/$EXECUTABLE_PATH"

if [[ "${CODE_SIGNING_ALLOWED:-NO}" == YES ]]; then
    if [[ -z "${EXPANDED_CODE_SIGN_IDENTITY:-}" ]]; then
        echo "Xcode enabled signing but did not provide a signing identity" >&2
        exit 1
    fi
    sign_args=(--force --sign "$EXPANDED_CODE_SIGN_IDENTITY" --timestamp=none)
    if [[ -n "${CODE_SIGN_ENTITLEMENTS:-}" ]]; then
        entitlements="$CODE_SIGN_ENTITLEMENTS"
        if [[ "$entitlements" != /* ]]; then
            entitlements="$SRCROOT/$entitlements"
        fi
        if [[ -f "$entitlements" ]]; then
            sign_args+=(--entitlements "$entitlements")
        fi
    fi
    /usr/bin/codesign "${sign_args[@]}" "$CODESIGNING_FOLDER_PATH"
fi
