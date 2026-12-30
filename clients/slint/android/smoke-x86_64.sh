#!/usr/bin/env bash
# SPDX-FileCopyrightText: 2026 SnapeTech contributors
# SPDX-License-Identifier: GPL-3.0-only
set -euo pipefail

apk=${1:?usage: smoke-x86_64.sh PATH_TO_APK}
avd_name=kwing-ci-x86_64
emulator_log=${RUNNER_TEMP:-${TMPDIR:-/tmp}}/kwing-android-emulator.log
emulator_pid=
android_sdk=${ANDROID_HOME:-${ANDROID_SDK_ROOT:-}}
device_serial=${KWING_ANDROID_DEVICE_SERIAL:-}
adb_cmd=(adb)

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
        "${adb_cmd[@]}" logcat -d -s AndroidRuntime:E 2>/dev/null || true
    fi
    return "$result"
}
trap cleanup EXIT

if [[ -n "$device_serial" ]]; then
    adb_cmd=(adb -s "$device_serial")
else
    avdmanager create avd --force --name "$avd_name" \
        --package 'system-images;android-36;google_apis;x86_64' --device pixel_2 <<< "no"
    emulator -avd "$avd_name" -no-window -no-audio -no-boot-anim \
        -gpu swiftshader_indirect -no-snapshot -wipe-data >"$emulator_log" 2>&1 &
    emulator_pid=$!
    if ! timeout 90s "${adb_cmd[@]}" wait-for-device; then
        echo "Android emulator did not connect to ADB within 90 seconds" >&2
        exit 1
    fi
fi

boot_completed=
for _ in $(seq 1 120); do
    boot_completed=$("${adb_cmd[@]}" shell getprop sys.boot_completed | tr -d '\r')
    if [[ "$boot_completed" == 1 ]]; then break; fi
    sleep 2
done
if [[ "$boot_completed" != 1 ]]; then
    echo "Android x86_64 emulator did not finish booting" >&2
    exit 1
fi

if [[ "${KWING_ANDROID_CLEAR_APP_DATA:-0}" == 1 ]]; then
    "${adb_cmd[@]}" shell pm clear io.github.snapetech_org.kwing >/dev/null
fi
timeout 120s "${adb_cmd[@]}" install -r "$apk"
timeout 30s "${adb_cmd[@]}" shell am start -W -n io.github.snapetech_org.kwing/.MainActivity
sleep 3
if ! timeout 10s "${adb_cmd[@]}" shell pidof io.github.snapetech_org.kwing >/dev/null; then
    echo "kwiNG did not remain running after launch in the Android emulator" >&2
    exit 1
fi

"${adb_cmd[@]}" shell input tap 270 64
sleep 2
ime_state=$("${adb_cmd[@]}" shell dumpsys input_method | tr -d '\r')
if ! grep -q 'mInputShown=true' <<< "$ime_state"; then
    echo "Settings did not show the Android keyboard" >&2
    exit 1
fi

"${adb_cmd[@]}" shell input keyevent 4
sleep 2
ime_state=$("${adb_cmd[@]}" shell dumpsys input_method | tr -d '\r')
if ! grep -q 'mInputShown=false' <<< "$ime_state"; then
    echo "The first Android Back did not hide the keyboard" >&2
    exit 1
fi

"${adb_cmd[@]}" shell input keyevent 4
sleep 2
if ! timeout 10s "${adb_cmd[@]}" shell pidof io.github.snapetech_org.kwing >/dev/null; then
    echo "The second Android Back terminated the app instead of dismissing Settings" >&2
    exit 1
fi
activity_state=$("${adb_cmd[@]}" shell dumpsys activity activities | tr -d '\r')
if ! grep -E 'topResumedActivity=.*io\.github\.snapetech_org\.kwing/\.MainActivity' <<< "$activity_state" >/dev/null; then
    echo "The second Android Back did not leave kwiNG in the foreground" >&2
    exit 1
fi

"${adb_cmd[@]}" shell input tap 270 64
sleep 2
ime_state=$("${adb_cmd[@]}" shell dumpsys input_method | tr -d '\r')
if ! grep -q 'mInputShown=true' <<< "$ime_state"; then
    echo "The second Android Back did not close Settings" >&2
    exit 1
fi
"${adb_cmd[@]}" shell input keyevent 4
sleep 2
"${adb_cmd[@]}" shell input keyevent 4
sleep 2
if ! timeout 10s "${adb_cmd[@]}" shell pidof io.github.snapetech_org.kwing >/dev/null; then
    echo "Repeated Android Back navigation terminated kwiNG" >&2
    exit 1
fi
echo "Android Back smoke passed: first hides the IME, second dismisses Settings, and kwiNG stays foreground."
