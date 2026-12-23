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
    property string message: ""
    property bool deleting: false

    objectName: "sshConnections"
    modal: true
    anchors.centerIn: parent
    width: Math.min(parent.width - Kirigami.Units.largeSpacing * 2, Kirigami.Units.gridUnit * 33)
    title: KI18n.i18nc("@title:window", "SSH Connections")

    function refresh(): void {
        records = sessionModel.sshHosts();
        savedBox.currentIndex = -1;
        aliasesBox.model = sessionModel.sshAliases();
        aliasesBox.currentIndex = -1;
    }

    function exists(name: string): bool {
        return records.some(record => record.name === name);
    }

    onAboutToShow: {
        refresh();
        nameField.clear();
        destination.clear();
        message = "";
        deleting = false;
    }
    onOpened: destination.forceActiveFocus()
    onClosed: {
        nameField.clear();
        destination.clear();
        records = [];
        aliasesBox.model = [];
        deleting = false;
    }

    contentItem: ColumnLayout {
        spacing: Kirigami.Units.largeSpacing

        Controls.Label {
            Layout.fillWidth: true
            text: KI18n.i18nc("@info", "Open a new tab using the system's SSH client. Host checks, authentication, ports and jump hosts use your OpenSSH configuration. No password is stored here.")
            wrapMode: Text.WordWrap
        }

        Controls.ComboBox {
            id: savedBox
            Layout.fillWidth: true
            model: dialog.records
            textRole: "name"
            displayText: currentIndex < 0 ? KI18n.i18nc("@info:placeholder", "Saved connections…") : currentText
            Accessible.name: KI18n.i18nc("@info:accessibility", "Saved SSH connections")
            onActivated: {
                const record = dialog.records[currentIndex];
                if (record) {
                    nameField.text = record.name;
                    destination.text = record.value;
                    dialog.deleting = false;
                }
            }
        }

        Controls.ComboBox {
            id: aliasesBox
            Layout.fillWidth: true
            displayText: currentIndex < 0 ? KI18n.i18nc("@info:placeholder", "Literal aliases from ~/.ssh/config…") : currentText
            Accessible.name: KI18n.i18nc("@info:accessibility", "SSH configuration aliases")
            onActivated: {
                destination.text = currentText;
                nameField.clear();
                savedBox.currentIndex = -1;
            }
        }

        Controls.Label {
            text: KI18n.i18nc("@label:textbox", "SSH destination")
        }
        Controls.TextField {
            id: destination
            objectName: "sshDestination"
            Layout.fillWidth: true
            placeholderText: KI18n.i18nc("@info:placeholder", "alias or user@host")
            maximumLength: 255
            Accessible.name: KI18n.i18nc("@info:accessibility", "SSH destination")
        }
        Controls.Label {
            text: KI18n.i18nc("@label:textbox", "Saved name (optional)")
        }
        RowLayout {
            Layout.fillWidth: true
            Controls.TextField {
                id: nameField
                Layout.fillWidth: true
                maximumLength: 100
                placeholderText: KI18n.i18nc("@info:placeholder", "Connection name")
                Accessible.name: KI18n.i18nc("@info:accessibility", "Saved connection name")
                onTextChanged: dialog.deleting = false
            }
            Controls.Button {
                text: dialog.exists(nameField.text.trim()) ? KI18n.i18nc("@action:button", "Replace Saved") : KI18n.i18nc("@action:button", "Save")
                enabled: nameField.text.trim().length > 0 && destination.text.trim().length > 0
                onClicked: {
                    const ok = dialog.sessionModel.saveSshHost(nameField.text.trim(), destination.text.trim());
                    dialog.message = ok ? KI18n.i18nc("@info", "Connection saved.") : KI18n.i18nc("@info", "Could not save. Enter a name and a valid SSH destination without command-line options.");
                    if (ok)
                        dialog.refresh();
                }
            }
            Controls.Button {
                text: dialog.deleting ? KI18n.i18nc("@action:button", "Confirm Removal") : KI18n.i18nc("@action:button", "Remove")
                enabled: dialog.exists(nameField.text.trim())
                onClicked: {
                    if (!dialog.deleting) {
                        dialog.deleting = true;
                        return;
                    }
                    const ok = dialog.sessionModel.removeSshHost(nameField.text.trim());
                    dialog.message = ok ? KI18n.i18nc("@info", "Connection removed.") : KI18n.i18nc("@info", "Could not remove the connection.");
                    dialog.deleting = false;
                    dialog.refresh();
                }
            }
        }

        Controls.Label {
            Layout.fillWidth: true
            visible: dialog.message.length > 0
            text: dialog.message
            wrapMode: Text.WordWrap
            textFormat: Text.PlainText
        }
    }

    footer: Controls.DialogButtonBox {
        Controls.Button {
            text: KI18n.i18nc("@action:button", "Cancel")
            Controls.DialogButtonBox.buttonRole: Controls.DialogButtonBox.RejectRole
        }
        Controls.Button {
            objectName: "connectSshButton"
            text: KI18n.i18nc("@action:button", "Connect in New Tab")
            Controls.DialogButtonBox.buttonRole: Controls.DialogButtonBox.ActionRole
            enabled: destination.text.trim().length > 0
            onClicked: {
                if (dialog.sessionModel.connectSsh(destination.text.trim())) {
                    dialog.close();
                } else {
                    dialog.message = KI18n.i18nc("@info", "Could not launch SSH. Check that OpenSSH is installed and the destination is a literal alias or user@host.");
                }
            }
        }
    }
}
