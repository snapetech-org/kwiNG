// SPDX-FileCopyrightText: 2026 SnapeTech contributors
// SPDX-License-Identifier: GPL-3.0-only
package io.github.snapetech_org.kwing;

import static org.junit.Assert.assertFalse;
import static org.junit.Assert.assertTrue;

import org.junit.Test;

public class AndroidBackNavigationTest {
    @Test
    public void firstBackHidesImeAndSecondBackReachesAppBeforeInsetsUpdate() {
        AndroidBackNavigation navigation = new AndroidBackNavigation();
        navigation.onImeVisibilityChanged(true);

        assertTrue(navigation.shouldHideIme(true));
        assertFalse(navigation.shouldHideIme(true));
    }

    @Test
    public void appliedHiddenInsetsOverrideStaleRootInsets() {
        AndroidBackNavigation navigation = new AndroidBackNavigation();
        navigation.onImeVisibilityChanged(true);

        assertTrue(navigation.shouldHideIme(true));
        navigation.onImeVisibilityChanged(false);

        assertFalse(navigation.shouldHideIme(true));
    }

    @Test
    public void showingImeAgainRestoresFirstBackImeDismissal() {
        AndroidBackNavigation navigation = new AndroidBackNavigation();
        navigation.onImeVisibilityChanged(false);
        assertFalse(navigation.shouldHideIme(false));

        navigation.onImeVisibilityChanged(true);

        assertTrue(navigation.shouldHideIme(true));
    }
}
