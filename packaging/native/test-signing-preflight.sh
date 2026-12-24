#!/usr/bin/env bash
# SPDX-License-Identifier: BSD-2-Clause
set -euo pipefail
script="$(cd "$(dirname "$0")" && pwd)/macos.sh"
tmp="$(mktemp -d)"
trap 'rm -rf "$tmp"' EXIT
mkdir "$tmp/sdk"
# These are rejection-only synthetic inputs. No certificate, signing binary,
# notary account, network connection, installer, or signed artifact is used.
reject() {
    local mode="$1"
    shift
    if env -i PATH="$PATH" HOME="$tmp" "$@" bash "$script" "$tmp/sdk" "$tmp/output" "$mode" > "$tmp/result" 2>&1; then
        echo "Unexpected signing-preflight success" >&2
        exit 1
    fi
    test ! -e "$tmp/output"
}
reject typo
reject signed
reject signed KWI_LOCAL_MACOS_SIGNING_IDENTITY='Developer ID Application: Invalid fixture (AAAAAAAAAA)' KWI_LOCAL_APPLE_TEAM_ID=BBBBBBBBBB
reject signed KWI_LOCAL_MACOS_SIGNING_IDENTITY='Developer ID Application: Invalid fixture (AAAAAAAAAA)' KWI_LOCAL_APPLE_TEAM_ID=AAAAAAAAAA KWI_MACOS_KEYCHAIN="$tmp/absent" KWI_MACOS_NOTARY_PROFILE=fixture
reject signed KWI_LOCAL_MACOS_SIGNING_IDENTITY='Developer ID Application: Invalid fixture (AAAAAAAAAA)' KWI_LOCAL_APPLE_TEAM_ID=AAAAAAAAAA KWI_MACOS_SIGNING_SOURCE=secrets
echo "Signing preflight rejected all five invalid cases before build."
