#!/usr/bin/env bash
# SPDX-License-Identifier: CC0-1.0
set -euo pipefail
version=0.17.1
case "$RUNNER_ARCH" in
    X64) arch=x86_64; sha=3581863e3cbcfd0fce0efc682ce7e9e93da96668a977791d356a26d2a7e9b17a ;;
    ARM64) arch=aarch64; sha=a1546d5646eb184437918d6635ca6b762a0e889eac09cef720ee7a1ed3fe7795 ;;
    *) echo "Unsupported Linux architecture $RUNNER_ARCH" >&2; exit 1 ;;
esac
dest="$(mktemp -d "$RUNNER_TEMP/zig-XXXXXXXX")"
archive="$dest/zig.tar.xz"
trap 'rm -f "$archive"' EXIT
curl -fsSL --proto '=https' --retry 3 --max-time 300 \
    "https://ziglang.org/download/$version/zig-$arch-linux-$version.tar.xz" -o "$archive"
printf '%s  %s\n' "$sha" "$archive" | sha256sum --check --status
tar -xJf "$archive" --strip-components=1 -C "$dest"
test "$("$dest/zig" version)" = "$version"
printf '%s\n' "$dest" >>"$GITHUB_PATH"
