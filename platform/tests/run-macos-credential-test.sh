#!/usr/bin/env bash
# SPDX-License-Identifier: BSD-2-Clause
set -euo pipefail
# Security.framework cannot record an NFS executable's access control entry
# (OSStatus 100019). Keep only this test binary on the local filesystem.
umask 077
stage="$(mktemp -d /private/tmp/kwing-credential-test.XXXXXXXX)"
keychain=
cleanup() {
    rm -f "$stage/native-credential-test"
    rmdir "$stage"
    if [[ -n "$keychain" ]]; then
        security delete-keychain "$keychain"
    fi
}
trap cleanup EXIT
# The PTY workflow prepares its own keychain. The full desktop test suite
# also invokes this test and can start with an empty runner keychain list.
if ! security default-keychain -d user >/dev/null 2>&1; then
    [[ -z "$(security list-keychains -d user)" ]] || exit 1
    password="$(openssl rand -hex 32)"
    candidate="${RUNNER_TEMP:?}/${stage##*/}.keychain-db"
    security create-keychain -p "$password" "$candidate"
    keychain="$candidate"
    security unlock-keychain -p "$password" "$keychain"
    security default-keychain -d user -s "$keychain"
    security list-keychains -d user -s "$keychain"
    unset password
fi
install -m 700 "$1" "$stage/native-credential-test"
"$stage/native-credential-test"
