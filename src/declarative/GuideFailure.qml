// SPDX-FileCopyrightText: 2026 SnapeTech contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL
pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Layouts
import QtQuick.Controls as Controls
import org.kde.ki18n

ColumnLayout {
    id: root
    required property string url
    visible: url.length > 0
    Controls.Label {
        Layout.fillWidth: true
        text: KI18n.i18nc("@info", "Could not open a browser. Copy the guide link and open it later.")
        wrapMode: Text.Wrap
        Accessible.role: Accessible.AlertMessage
        onVisibleChanged: if (visible) Accessible.announce(this.text, Accessible.Polite)
    }
    RowLayout {
        Layout.fillWidth: true
        Controls.TextField {
            id: address
            Layout.fillWidth: true
            readOnly: true
            text: root.url
            Accessible.name: KI18n.i18nc("@info", "Guide address")
        }
        Controls.Button {
            text: KI18n.i18nc("@action:button", "Copy link")
            onClicked: { address.selectAll(); address.copy(); }
        }
    }
}
