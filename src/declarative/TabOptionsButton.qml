// SPDX-FileCopyrightText: 2026 SnapeTech contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL
pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls as Controls
import org.kde.ki18n
import org.kde.kirigami as Kirigami
import io.github.snapetech_org.kwing

Controls.ToolButton {
    id: button
    required property Item row
    required property TerminalTab tab
    signal requested(TerminalTab target, Item anchor)

    objectName: "tabOptionsButton"
    visible: tab !== null
    icon.name: "overflow-menu"
    icon.source: "qrc:/icons/tabs/overflow-menu.svg"
    display: Controls.AbstractButton.IconOnly
    text: KI18n.i18nc("@action:button", "Tab Options")
    Accessible.name: KI18n.i18nc("@info:accessibility", "Options for %1", tab?.title ?? "")
    Controls.ToolTip.visible: hovered || activeFocus
    Controls.ToolTip.text: text
    Controls.ToolTip.delay: Kirigami.Units.toolTipDelay
    onClicked: requested(tab, button)

    TapHandler {
        parent: button.row
        enabled: button.visible
        acceptedButtons: Qt.RightButton
        onTapped: button.requested(button.tab, null)
    }
}
