// SPDX-FileCopyrightText: 2026 Eike Hein <hein@kde.org>
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL

import QtQuick
import QtQuick.Controls as Controls
import org.kde.ki18n
import org.kde.kirigami as Kirigami

Controls.ToolButton {
    id: root

    required property Controls.Menu menu

    icon.name: "overflow-menu"
    display: Controls.AbstractButton.IconOnly
    Accessible.name: text
    Accessible.description: enabled
        ? menu.title
        : KI18n.i18nc("@info:accessibility", "This action is locked by the current configuration.")
    down: pressed || menu.visible
    Controls.ToolTip.text: text
    Controls.ToolTip.visible: (hovered || activeFocus) && !menu.visible
    Controls.ToolTip.delay: Kirigami.Units.toolTipDelay

    onClicked: menu.popup(root, 0, height)
}
