// SPDX-FileCopyrightText: 2026 SnapeTech contributors
// SPDX-License-Identifier: GPL-3.0-only
package io.github.snapetech_org.kwing;

import android.view.KeyEvent;

final class TvRemoteNavigation {
    private TvRemoteNavigation() {}

    static int keyCode(int keyCode, boolean television) {
        if (keyCode == KeyEvent.KEYCODE_BACK) return KeyEvent.KEYCODE_ESCAPE;
        if (!television) return keyCode;
        switch (keyCode) {
            case KeyEvent.KEYCODE_DPAD_LEFT:
            case KeyEvent.KEYCODE_DPAD_UP:
            case KeyEvent.KEYCODE_DPAD_RIGHT:
            case KeyEvent.KEYCODE_DPAD_DOWN:
                return KeyEvent.KEYCODE_TAB;
            default:
                return keyCode;
        }
    }

    static int tabMetaState(int keyCode, int metaState) {
        switch (keyCode) {
            case KeyEvent.KEYCODE_DPAD_LEFT:
            case KeyEvent.KEYCODE_DPAD_UP:
                return metaState | KeyEvent.META_SHIFT_ON;
            case KeyEvent.KEYCODE_DPAD_RIGHT:
            case KeyEvent.KEYCODE_DPAD_DOWN:
                return metaState & ~KeyEvent.META_SHIFT_ON;
            default:
                return metaState;
        }
    }
}
