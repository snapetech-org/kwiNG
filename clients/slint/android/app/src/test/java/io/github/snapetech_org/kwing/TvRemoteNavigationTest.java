// SPDX-FileCopyrightText: 2026 SnapeTech contributors
// SPDX-License-Identifier: GPL-3.0-only
package io.github.snapetech_org.kwing;

import static org.junit.Assert.assertEquals;

import android.view.KeyEvent;
import org.junit.Test;

public class TvRemoteNavigationTest {
    @Test
    public void directionalKeysBecomeTabNavigation() {
        assertEquals(KeyEvent.KEYCODE_TAB, TvRemoteNavigation.tabKeyCode(KeyEvent.KEYCODE_DPAD_LEFT));
        assertEquals(KeyEvent.KEYCODE_TAB, TvRemoteNavigation.tabKeyCode(KeyEvent.KEYCODE_DPAD_UP));
        assertEquals(KeyEvent.KEYCODE_TAB, TvRemoteNavigation.tabKeyCode(KeyEvent.KEYCODE_DPAD_RIGHT));
        assertEquals(KeyEvent.KEYCODE_TAB, TvRemoteNavigation.tabKeyCode(KeyEvent.KEYCODE_DPAD_DOWN));
        assertEquals(KeyEvent.KEYCODE_ESCAPE, TvRemoteNavigation.tabKeyCode(KeyEvent.KEYCODE_BACK));
        assertEquals(KeyEvent.KEYCODE_ENTER, TvRemoteNavigation.tabKeyCode(KeyEvent.KEYCODE_ENTER));
    }

    @Test
    public void leftAndUpReverseTheFocusOrder() {
        assertEquals(KeyEvent.META_SHIFT_ON, TvRemoteNavigation.tabMetaState(KeyEvent.KEYCODE_DPAD_LEFT, 0));
        assertEquals(KeyEvent.META_SHIFT_ON, TvRemoteNavigation.tabMetaState(KeyEvent.KEYCODE_DPAD_UP, 0));
        assertEquals(0, TvRemoteNavigation.tabMetaState(KeyEvent.KEYCODE_DPAD_RIGHT, KeyEvent.META_SHIFT_ON));
        assertEquals(0, TvRemoteNavigation.tabMetaState(KeyEvent.KEYCODE_DPAD_DOWN, KeyEvent.META_SHIFT_ON));
        assertEquals(
            KeyEvent.META_ALT_ON | KeyEvent.META_SHIFT_ON,
            TvRemoteNavigation.tabMetaState(KeyEvent.KEYCODE_DPAD_LEFT, KeyEvent.META_ALT_ON)
        );
    }
}
