// SPDX-FileCopyrightText: 2026 SnapeTech contributors
// SPDX-License-Identifier: GPL-3.0-only
package io.github.snapetech_org.kwing;

final class AndroidBackNavigation {
    private Boolean imeVisible;
    private boolean imeHidePending;

    void onImeVisibilityChanged(boolean visible) {
        if (imeVisible == null) {
            imeVisible = visible;
            if (!visible) imeHidePending = false;
            return;
        }
        if (imeVisible.booleanValue() == visible) return;
        imeVisible = visible;
        imeHidePending = false;
    }

    boolean shouldHideIme(boolean fallbackVisible) {
        if (imeHidePending) {
            imeHidePending = false;
            imeVisible = false;
            return false;
        }
        boolean visible = imeVisible != null ? imeVisible : fallbackVisible;
        if (!visible) return false;
        imeHidePending = true;
        return true;
    }
}
