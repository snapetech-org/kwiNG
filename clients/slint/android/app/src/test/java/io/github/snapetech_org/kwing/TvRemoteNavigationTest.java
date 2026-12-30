// SPDX-FileCopyrightText: 2026 SnapeTech contributors
// SPDX-License-Identifier: GPL-3.0-only
package io.github.snapetech_org.kwing;

import static org.junit.Assert.assertEquals;

import android.view.KeyEvent;
import org.junit.Test;

public class TvRemoteNavigationTest {
    @Test
    public void directionalKeysBecomeTabNavigationOnlyOnTelevision() {
        assertEquals(KeyEvent.KEYCODE_TAB, TvRemoteNavigation.keyCode(KeyEvent.KEYCODE_DPAD_LEFT, true));
        assertEquals(KeyEvent.KEYCODE_TAB, TvRemoteNavigation.keyCode(KeyEvent.KEYCODE_DPAD_UP, true));
        assertEquals(KeyEvent.KEYCODE_TAB, TvRemoteNavigation.keyCode(KeyEvent.KEYCODE_DPAD_RIGHT, true));
        assertEquals(KeyEvent.KEYCODE_TAB, TvRemoteNavigation.keyCode(KeyEvent.KEYCODE_DPAD_DOWN, true));
        assertEquals(KeyEvent.KEYCODE_DPAD_LEFT, TvRemoteNavigation.keyCode(KeyEvent.KEYCODE_DPAD_LEFT, false));
        assertEquals(KeyEvent.KEYCODE_ENTER, TvRemoteNavigation.keyCode(KeyEvent.KEYCODE_ENTER, true));
    }

    @Test
    public void backAlwaysBecomesEscapeForAppPanelDismissal() {
        assertEquals(KeyEvent.KEYCODE_ESCAPE, TvRemoteNavigation.keyCode(KeyEvent.KEYCODE_BACK, false));
        assertEquals(KeyEvent.KEYCODE_ESCAPE, TvRemoteNavigation.keyCode(KeyEvent.KEYCODE_BACK, true));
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
