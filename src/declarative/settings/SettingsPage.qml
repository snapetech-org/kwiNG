// SPDX-FileCopyrightText: 2026 Eike Hein <hein@kde.org>
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL

import QtQuick
import QtQuick.Controls as Controls
import org.kde.ki18n
import org.kde.kirigami as Kirigami

Kirigami.ScrollablePage {
    id: root

    property bool defaultsVisible: false
    property bool defaultsEnabled: true
    function lockSuffix(locked: bool): string {
        return locked ? KI18n.i18nc("@info", " (Locked by configuration)") : "";
    }

    signal restoreDefaultsRequested

    function lockedSettingDescription(locked: bool): string {
        return locked
            ? KI18n.i18nc("@info:accessibility", "This setting is locked by the current configuration and cannot be changed here.")
            : "";
    }

    footer: Controls.ToolBar {
        visible: root.defaultsVisible
        padding: 0

        contentItem: Controls.DialogButtonBox {
            objectName: "settingsDefaultsButtons"
            alignment: Qt.AlignLeft
            padding: Kirigami.Units.largeSpacing
            standardButtons: Controls.DialogButtonBox.NoButton

            onReset: root.restoreDefaultsRequested()

            Controls.Button {
                objectName: "restoreDefaultsButton"
                text: KI18n.i18nc("@action:button", "Restore Defaults")
                icon.name: "edit-undo"
                enabled: root.defaultsEnabled
                Accessible.description: enabled
                    ? KI18n.i18nc("@info:accessibility", "Restore the default values for settings on this page. The change is applied immediately.")
                    : KI18n.i18nc("@info:accessibility", "There are no editable settings on this page to restore.")
                Controls.DialogButtonBox.buttonRole: Controls.DialogButtonBox.ResetRole
            }
        }
    }
}
