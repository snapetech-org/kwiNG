// SPDX-FileCopyrightText: 2026 Eike Hein <hein@kde.org>
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL

import QtQuick
import QtQuick.Layouts
import QtQuick.Controls as Controls
import org.kde.ki18n
import org.kde.kirigami as Kirigami

Kirigami.ScrollablePage {
    id: root

    property var preferences: null
    property string focusSetting: ""

    function findSetting(parentItem: Item): Item {
        if (!parentItem) return null;
        if (parentItem.objectName === root.focusSetting) return parentItem;
        for (const child of parentItem.children) {
            const match = root.findSetting(child);
            if (match) return match;
        }
        return null;
    }

    // Configuration pages and their form delegates can be loaded on
    // different frames. Stop looking as soon as the target is laid out.
    Timer {
        property int attempts: 0
        interval: 32
        repeat: true
        running: root.visible && root.focusSetting.length > 0 && attempts < 30
        onTriggered: {
            ++attempts;
            const view = root.flickable;
            const target = root.findSetting(view?.contentItem ?? null);
            if (!target?.visible || target.height <= 0 || view.height <= 0) return;
            if (target.enabled) target.forceActiveFocus(Qt.ShortcutFocusReason);
            const middle = target.mapToItem(view.contentItem, 0, target.height / 2).y;
            view.contentY = Math.max(view.originY, Math.min(view.originY + view.contentHeight - view.height, middle - view.height / 2));
            root.focusSetting = "";
        }
    }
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

    Controls.Dialog {
        id: confirmReset
        objectName: "confirmSettingsReset"
        parent: Controls.Overlay.overlay
        anchors.centerIn: parent
        modal: true
        width: Math.min(parent.width - 24, Kirigami.Units.gridUnit * 26)
        title: KI18n.i18nc("@title:window", "Restore defaults for %1?", root.title)
        contentItem: ColumnLayout {
            Controls.Label {
                Layout.fillWidth: true
                text: KI18n.i18nc("@info", "This resets all editable settings on this page. Reducing terminal history discards older output.")
                wrapMode: Text.WordWrap
            }
        }
        standardButtons: Controls.Dialog.Cancel | Controls.Dialog.Ok
        onOpened: standardButton(Controls.Dialog.Cancel).forceActiveFocus()
        onAccepted: root.restoreDefaultsRequested()
    }

    footer: Controls.ToolBar {
        visible: root.defaultsVisible
        padding: 0

        contentItem: Controls.DialogButtonBox {
            objectName: "settingsDefaultsButtons"
            alignment: Qt.AlignLeft
            padding: Kirigami.Units.largeSpacing
            standardButtons: Controls.DialogButtonBox.NoButton

            onReset: confirmReset.open()

            Controls.Button {
                visible: !!root.preferences?.saveFailed
                text: KI18n.i18nc("@action:button", "Save failed · Retry")
                icon.name: "view-refresh"
                Accessible.description: KI18n.i18nc("@info", "Preferences could not be saved. Check file permissions and retry.")
                onVisibleChanged: if (visible) Accessible.announce(Accessible.description, Accessible.Assertive)
                onClicked: root.preferences.saveChanges()
            }

            Controls.Button {
                objectName: "restoreDefaultsButton"
                text: KI18n.i18nc("@action:button", "Restore Defaults")
                icon.name: "edit-undo"
                enabled: root.defaultsEnabled
                Accessible.description: enabled
                    ? KI18n.i18nc("@info:accessibility", "Restore the default values for settings on this page. You can review the reset before applying it.")
                    : KI18n.i18nc("@info:accessibility", "There are no editable settings on this page to restore.")
                Controls.DialogButtonBox.buttonRole: Controls.DialogButtonBox.ResetRole
            }
        }
    }
}
