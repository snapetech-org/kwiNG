#!/usr/bin/env bash
# SPDX-FileCopyrightText: 2026 SnapeTech contributors
# SPDX-License-Identifier: GPL-3.0-only
set -euo pipefail

apk=${1:?usage: smoke-x86_64.sh PATH_TO_APK}
avd_name=kwing-ci-x86_64
emulator_log=${RUNNER_TEMP:-${TMPDIR:-/tmp}}/kwing-android-emulator.log
emulator_pid=
android_sdk=${ANDROID_HOME:-${ANDROID_SDK_ROOT:-}}

if [[ -n "$android_sdk" ]]; then
    export PATH="$android_sdk/emulator:$android_sdk/platform-tools:$android_sdk/cmdline-tools/latest/bin:$PATH"
fi

if [[ ! -f "$apk" ]]; then
    echo "Android APK not found: $apk" >&2
    exit 1
fi
for tool in adb avdmanager emulator; do
    if ! command -v "$tool" >/dev/null 2>&1; then
        echo "Android SDK tool is missing from PATH: $tool" >&2
        exit 127
    fi
done

cleanup() {
    local result=$?
    if [[ -n "$emulator_pid" ]]; then
        kill "$emulator_pid" 2>/dev/null || true
        wait "$emulator_pid" 2>/dev/null || true
    fi
    if (( result != 0 )); then
        if [[ -f "$emulator_log" ]]; then cat "$emulator_log"; fi
        adb logcat -d -s AndroidRuntime:E 2>/dev/null || true
    fi
    return "$result"
}
trap cleanup EXIT

avdmanager create avd --force --name "$avd_name" \
    --package 'system-images;android-35;google_apis;x86_64' --device pixel_2 <<< "no"
emulator -avd "$avd_name" -no-window -no-audio -no-boot-anim \
    -gpu swiftshader_indirect -no-snapshot -wipe-data >"$emulator_log" 2>&1 &
emulator_pid=$!
if ! timeout 90s adb wait-for-device; then
    echo "Android emulator did not connect to ADB within 90 seconds" >&2
    exit 1
fi

boot_completed=
for _ in $(seq 1 120); do
    boot_completed=$(adb shell getprop sys.boot_completed | tr -d '\r')
    if [[ "$boot_completed" == 1 ]]; then break; fi
    sleep 2
done
if [[ "$boot_completed" != 1 ]]; then
    echo "Android x86_64 emulator did not finish booting" >&2
    exit 1
fi

timeout 120s adb install -r "$apk"
timeout 30s adb shell am start -W -n io.github.snapetech_org.kwing/.MainActivity
sleep 3
if ! timeout 10s adb shell pidof io.github.snapetech_org.kwing >/dev/null; then
    echo "kwiNG did not remain running after launch in the Android emulator" >&2
    exit 1
fi
