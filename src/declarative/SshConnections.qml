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
    required property PresetCatalog terminalPresets
    property var records: []
    property var routeReview: ({valid: false})
    property string message: ""
    property bool deleting: false
    readonly property string mode: modeBox.currentValue ?? "ssh"
    readonly property bool providerAvailable: sessionModel.remoteProviderAvailable(mode)
    readonly property bool tunnel: mode === "forward" || mode === "socks"

    objectName: "sshConnections"
    modal: true
    anchors.centerIn: parent
    width: Math.min(parent.width - Kirigami.Units.largeSpacing * 2, Kirigami.Units.gridUnit * 33)
    title: KI18n.i18nc("@title:window", "Connections and Tunnels")
    height: Math.min(parent.height - Kirigami.Units.largeSpacing * 2, Kirigami.Units.gridUnit * 33)

    function refresh(): void {
        records = sessionModel.sshHosts();
        savedBox.currentIndex = -1;
        aliasesBox.model = sessionModel.sshAliases();
        aliasesBox.currentIndex = -1;
        routeReview = ({valid: false});
    }

    function inspectRoute(alias: string): void {
        routeReview = terminalPresets.inspectOpenSshAlias(alias);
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
        modeBox.currentIndex = 0;
        reconnectShell.checked = false;
        localPort.value = 8080;
        targetHost.text = "localhost";
        targetPort.value = 80;
        routeReview = ({valid: false});
    }
    onOpened: destination.forceActiveFocus()
    onClosed: {
        nameField.clear();
        destination.clear();
        records = [];
        aliasesBox.model = [];
        routeReview = ({valid: false});
        deleting = false;
    }

    contentItem: Controls.ScrollView {
        id: connectionScroll
        contentWidth: availableWidth
        ColumnLayout {
        width: connectionScroll.availableWidth
        spacing: Kirigami.Units.smallSpacing

        Controls.Label {
            Layout.fillWidth: true
            text: KI18n.i18nc("@info", "Open a new tab using the system's SSH client. Host checks, authentication, ports and jump hosts use your OpenSSH configuration. No password is stored here.")
            wrapMode: Text.WordWrap
        }

        Controls.ComboBox {
            id: modeBox
            Layout.fillWidth: true
            textRole: "label"
            valueRole: "value"
            model: [
                {label: KI18n.i18nc("@item", "SSH terminal (ssh)"), value: "ssh"},
                {label: KI18n.i18nc("@item", "SFTP file-transfer console (sftp)"), value: "sftp"},
                {label: KI18n.i18nc("@item", "Roaming shell (mosh)"), value: "mosh"},
                {label: KI18n.i18nc("@item", "Local port forwarding (ssh)"), value: "forward"},
                {label: KI18n.i18nc("@item", "Local SOCKS proxy (ssh)"), value: "socks"}
            ]
            Accessible.name: KI18n.i18nc("@info:accessibility", "Connection type")
        }

        Controls.Label {
            Layout.fillWidth: true
            wrapMode: Text.WordWrap
            visible: !dialog.providerAvailable || dialog.tunnel || dialog.mode === "mosh" || dialog.mode === "sftp"
            text: !dialog.providerAvailable
                ? KI18n.i18nc("@info", "Install the selected provider on this machine before connecting.")
                : dialog.tunnel
                    ? KI18n.i18nc("@info", "Listens only on 127.0.0.1. Keep the tunnel tab open; close it to stop forwarding.")
                    : dialog.mode === "mosh"
                        ? KI18n.i18nc("@info", "Mosh must also be available on the remote host and permitted by its network.")
                        : KI18n.i18nc("@info", "Use the interactive SFTP console to list, upload or download files.")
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

        RowLayout {
            Layout.fillWidth: true
            Controls.ComboBox {
                id: aliasesBox
                Layout.fillWidth: true
                displayText: currentIndex < 0 ? KI18n.i18nc("@info:placeholder", "Aliases from SSH config and static includes…") : currentText
                Accessible.name: KI18n.i18nc("@info:accessibility", "SSH configuration aliases")
                onActivated: {
                    destination.text = currentText;
                    nameField.clear();
                    savedBox.currentIndex = -1;
                    dialog.inspectRoute(currentText);
                }
            }
            Controls.Button {
                icon.name: "view-refresh"
                text: KI18n.i18nc("@action:button", "Refresh")
                onClicked: {
                    aliasesBox.model = dialog.sessionModel.sshAliases();
                    aliasesBox.currentIndex = -1;
                }
            }
        }
        Controls.Label {
            Layout.fillWidth: true
            wrapMode: Text.WordWrap
            text: KI18n.i18nc("@info", "Select an alias to inspect its supported static route before connecting. SSH may apply system-wide, dynamic or conditional settings that this review cannot resolve.")
        }

        Controls.Button {
            objectName: "sshInspectRoute"
            Layout.alignment: Qt.AlignRight
            text: KI18n.i18nc("@action:button", "Inspect route")
            enabled: aliasesBox.currentIndex >= 0
            onClicked: dialog.inspectRoute(aliasesBox.currentText)
        }

        ColumnLayout {
            objectName: "sshRouteReview"
            Layout.fillWidth: true
            visible: dialog.routeReview.valid === true
            spacing: Kirigami.Units.smallSpacing
            Controls.Label {
                Layout.fillWidth: true
                text: KI18n.i18nc("@title", "Resolved SSH route for %1", dialog.routeReview.alias ?? "")
                font.bold: true
            }
            Controls.Label {
                Layout.fillWidth: true
                text: (dialog.routeReview.routeLimitations ?? []).join(" ")
                textFormat: Text.PlainText
                wrapMode: Text.WordWrap
            }
            Repeater {
                model: dialog.routeReview.routeDetails ?? []
                delegate: ColumnLayout {
                    Layout.fillWidth: true
                    spacing: 0
                    Controls.Label {
                        Layout.fillWidth: true
                        text: KI18n.i18nc("@info", "%1: %2", modelData.name, modelData.value)
                        textFormat: Text.PlainText
                        wrapMode: Text.WrapAnywhere
                    }
                    Controls.Label {
                        Layout.fillWidth: true
                        visible: (modelData.source ?? "").length > 0
                        text: KI18n.i18nc("@info", "From %1", modelData.source ?? "")
                        textFormat: Text.PlainText
                        font: Kirigami.Theme.smallFont
                        wrapMode: Text.WrapAnywhere
                    }
                }
            }
            Controls.Label {
                Layout.fillWidth: true
                visible: (dialog.routeReview.omittedFields?.length ?? 0) > 0
                text: KI18n.i18nc("@info", "Not resolved or imported: %1", (dialog.routeReview.omittedFields ?? []).join(", "))
                textFormat: Text.PlainText
                wrapMode: Text.WrapAnywhere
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
            onTextChanged: if (dialog.routeReview.valid && text.trim().toLocaleLowerCase() !== (dialog.routeReview.alias ?? "").toLocaleLowerCase()) dialog.routeReview = ({valid: false})
        }
        RowLayout {
            Layout.fillWidth: true
            visible: dialog.tunnel
            Controls.Label { text: KI18n.i18nc("@label:spinbox", "Local port") }
            Controls.SpinBox {
                id: localPort
                from: 1
                to: 65535
                value: 8080
                editable: true
                Accessible.name: KI18n.i18nc("@info:accessibility", "Loopback listening port")
            }
        }

        RowLayout {
            Layout.fillWidth: true
            visible: dialog.mode === "forward"
            Controls.Label { text: KI18n.i18nc("@label:textbox", "Remote target") }
            Controls.TextField {
                id: targetHost
                Layout.fillWidth: true
                text: "localhost"
                maximumLength: 255
                Accessible.name: KI18n.i18nc("@info:accessibility", "Host reached from the SSH server")
            }
            Controls.SpinBox {
                id: targetPort
                from: 1
                to: 65535
                value: 80
                editable: true
                Accessible.name: KI18n.i18nc("@info:accessibility", "Remote target port")
            }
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

        Controls.CheckBox {
            id: reconnectShell
            Layout.fillWidth: true; visible: dialog.mode === "ssh"
            text: KI18n.i18nc("@option:check", "Reconnect after interrupted SSH shell")
        }
        Controls.Label {
            visible: reconnectShell.visible && reconnectShell.checked
            Layout.fillWidth: true; wrapMode: Text.WordWrap
            text: KI18n.i18nc("@info", "Requires an already-trusted host and noninteractive key/agent authentication. On SSH status 255 after a sustained connection, open a fresh shell up to three times. Earlier commands and terminal input are never replayed. Use tmux or Mosh to recover remote working state.")
        }
        Controls.Label {
            Layout.fillWidth: true
            visible: dialog.message.length > 0
            text: dialog.message
            wrapMode: Text.WordWrap
            textFormat: Text.PlainText
            Accessible.role: Accessible.StatusBar
            Accessible.name: text
            onTextChanged: if (visible && text.length > 0) Accessible.announce(text, Accessible.Polite)
        }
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
            enabled: dialog.providerAvailable && destination.text.trim().length > 0
            onClicked: {
                if (dialog.mode === "ssh" && reconnectShell.checked ? dialog.sessionModel.connectSshWithReconnect(destination.text.trim()) : dialog.sessionModel.connectRemote(dialog.mode, destination.text.trim(), localPort.value, targetHost.text.trim(), targetPort.value)) {
                    dialog.close();
                } else {
                    dialog.message = KI18n.i18nc("@info", "Could not launch the selected provider. Check the destination, port settings, and installed client.");
                }
            }
        }
    }
}
