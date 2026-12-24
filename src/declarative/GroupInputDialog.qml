// SPDX-FileCopyrightText: 2026 SnapeTech contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL

pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls as Controls
import QtQuick.Layouts
import org.kde.ki18n
import org.kde.kirigami as Kirigami
import io.github.snapetech_org.kwing

Controls.Dialog {
    id: dialog

    required property TabModel sessionModel
    property var records: []
    property var selectedIds: []
    property string message: ""
    readonly property bool validInput: inputField.text.length > 0 && inputField.text.length <= 1024 && sessionModel.validDraft(inputField.text)
        && !/[\n\r\t]/.test(inputField.text)

    objectName: "groupInputDialog"
    modal: true
    anchors.centerIn: parent
    width: Math.min(parent.width - Kirigami.Units.largeSpacing * 2, Kirigami.Units.gridUnit * 40)
    height: Math.min(parent.height - Kirigami.Units.largeSpacing * 2, Kirigami.Units.gridUnit * 31)
    title: KI18n.i18nc("@title:window", "Send Text to Selected Panes")

    function refresh(): void {
        selectedIds = [];
        records = sessionModel.inputRecipients();
    }

    onAboutToShow: {
        inputField.clear();
        message = "";
        refresh();
    }
    onClosed: {
        inputField.clear();
        records = [];
        selectedIds = [];
        message = "";
    }

    contentItem: ColumnLayout {
        spacing: Kirigami.Units.smallSpacing
        Controls.Label {
            Layout.fillWidth: true
            wrapMode: Text.WordWrap
            text: KI18n.i18nc("@info", "Select up to 16 local idle shells. No panes are selected automatically. This is a one-time paste, not live keyboard broadcast. Private, remote, read-only, busy and full-screen panes cannot receive group input.")
        }

        RowLayout {
            Layout.fillWidth: true
            Controls.Label {
                Layout.fillWidth: true
                text: KI18n.i18ncp("@info", "%1 pane selected", "%1 panes selected", dialog.selectedIds.length)
            }
            Controls.Button {
                text: KI18n.i18nc("@action:button", "Refresh and Clear Selection")
                onClicked: dialog.refresh()
            }
        }

        Controls.ScrollView {
            Layout.fillWidth: true
            Layout.fillHeight: true
            contentWidth: availableWidth
            ListView {
                clip: true
                model: dialog.records
                delegate: Controls.CheckDelegate {
                    id: recipient
                    required property var modelData
                    width: ListView.view.width
                    checked: dialog.selectedIds.includes(modelData.id)
                    enabled: modelData.eligible && (checked || dialog.selectedIds.length < 16)
                    text: TextFormatting.escapeBidiControls(modelData.label)
                    Accessible.description: modelData.eligible ? modelData.context : KI18n.i18nc("@info", "Not an eligible local idle shell")
                    contentItem: ColumnLayout {
                        Controls.Label {
                            Layout.fillWidth: true
                            text: recipient.text
                            textFormat: Text.PlainText
                            elide: Text.ElideRight
                        }
                        Controls.Label {
                            Layout.fillWidth: true
                            text: recipient.modelData.eligible ? TextFormatting.escapeBidiControls(recipient.modelData.context) : KI18n.i18nc("@info", "Not an eligible local idle shell")
                            textFormat: Text.PlainText
                            elide: Text.ElideRight
                        }
                    }
                    onToggled: {
                        if (checked)
                            dialog.selectedIds = dialog.selectedIds.concat([modelData.id]);
                        else
                            dialog.selectedIds = dialog.selectedIds.filter(id => id !== modelData.id);
                    }
                }
            }
        }

        Controls.Label {
            Layout.fillWidth: true
            text: KI18n.i18nc("@label:textbox", "Text to paste into every selected pane")
            wrapMode: Text.WordWrap
        }
        Controls.TextField {
            id: inputField
            objectName: "groupInputText"
            Layout.fillWidth: true
            maximumLength: 1024
            placeholderText: KI18n.i18nc("@info:placeholder", "Single line; no Enter is sent")
            Accessible.name: KI18n.i18nc("@info:accessibility", "Reviewed group input")
        }
        Controls.Label {
            Layout.fillWidth: true
            wrapMode: Text.WordWrap
            text: KI18n.i18nc("@info", "Review the receiving shells and text. Never use group input for passwords. Foreground process information is best-effort; the receiving shell decides how to handle the paste.")
        }
        Controls.Label {
            Layout.fillWidth: true
            wrapMode: Text.WordWrap
            textFormat: Text.PlainText
            text: dialog.message
            visible: text.length > 0
            Accessible.role: Accessible.StatusBar
            Accessible.name: text
            onTextChanged: if (visible && text.length > 0) Accessible.announce(text, Accessible.Polite)
        }
    }

    footer: Controls.DialogButtonBox {
        Controls.Button {
            text: KI18n.i18nc("@action:button", "Close")
            Controls.DialogButtonBox.buttonRole: Controls.DialogButtonBox.RejectRole
        }
        Controls.Button {
            objectName: "groupPasteButton"
            text: KI18n.i18ncp("@action:button", "Paste to %1 Pane", "Paste to %1 Panes", dialog.selectedIds.length)
            Controls.DialogButtonBox.buttonRole: Controls.DialogButtonBox.ActionRole
            enabled: dialog.validInput && dialog.selectedIds.length > 0
            onClicked: {
                const selected = dialog.records.filter(record => dialog.selectedIds.includes(record.id));
                const result = dialog.sessionModel.pasteToPanes(selected, inputField.text);
                if (result.error.length > 0) {
                    dialog.message = result.error;
                } else {
                    dialog.message = KI18n.i18nc("@info", "Text accepted by %1 pane(s); %2 rejected. No automatic retry or Enter.", result.accepted, result.failed);
                    inputField.clear();
                }
                dialog.refresh();
            }
        }
    }
}
