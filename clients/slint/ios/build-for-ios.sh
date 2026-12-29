#!/usr/bin/env bash
# SPDX-FileCopyrightText: 2026 SnapeTech contributors
# SPDX-License-Identifier: GPL-3.0-only
set -euo pipefail

case "$SDK_NAME" in
    iphonesimulator*) rust_target=aarch64-apple-ios-sim ;;
    iphoneos*) rust_target=aarch64-apple-ios ;;
    *) echo "Unsupported iOS SDK: $SDK_NAME" >&2; exit 2 ;;
esac

export CARGO_TARGET_DIR="$DERIVED_FILE_DIR/cargo/targets"
cargo build \
    --locked \
    --manifest-path "$SRCROOT/rust/Cargo.toml" \
    --lib \
    --release \
    --target "$rust_target"

mkdir -p "$DERIVED_FILE_DIR/cargo"
cp "$CARGO_TARGET_DIR/$rust_target/release/libkwing_slint_ios_bridge.a" \
    "$DERIVED_FILE_DIR/cargo/libkwing_slint_ios_bridge.a"
