// SPDX-FileCopyrightText: 2026 SnapeTech contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL

pragma ComponentBehavior: Bound

import QtQuick.Dialogs as Dialogs
import io.github.snapetech_org.kwing
import org.kde.ki18n

Dialogs.ColorDialog {
    property TerminalTab targetTab: null

    signal colorChosen(var tab, var selectedColor)
    signal dismissed()

    title: KI18n.i18nc("@title:window", "Choose Tab Colour")

    onAccepted: {
        colorChosen(targetTab, selectedColor);
        targetTab = null;
    }
    onRejected: {
        targetTab = null;
        dismissed();
    }
}
