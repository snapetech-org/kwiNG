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
