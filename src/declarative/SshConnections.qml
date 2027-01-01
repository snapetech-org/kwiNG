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
    property string selectedGroupPath: ""
    readonly property string mode: modeBox.currentValue ?? "ssh"
    readonly property bool providerAvailable: sessionModel.remoteProviderAvailable(mode)
    readonly property bool tunnel: mode === "forward" || mode === "socks"
    readonly property var filteredRecords: sessionModel.filterSshHosts(selectedGroupPath, tagFilter.text)

    objectName: "sshConnections"
    modal: true
    anchors.centerIn: parent
    width: Math.min(parent.width - Kirigami.Units.largeSpacing * 2, Kirigami.Units.gridUnit * 33)
    title: KI18n.i18nc("@title:window", "Connections and Tunnels")
    height: Math.min(parent.height - Kirigami.Units.largeSpacing * 2, Kirigami.Units.gridUnit * 33)

    function refresh(): void {
        records = sessionModel.sshHosts();
        const groups = new Set();
        records.forEach(record => {
            const parts = (record.groupPath ?? "").split("/").filter(part => part.length > 0);
            let path = "";
            parts.forEach(part => {
                path = path.length > 0 ? path + "/" + part : part;
                groups.add(path);
            });
        });
        const options = [{label: KI18n.i18nc("@item:inlistbox", "All groups"), value: ""}];
        Array.from(groups).sort((a, b) => a.localeCompare(b)).forEach(path => options.push({label: path, value: path}));
        groupFilter.model = options;
        groupFilter.currentIndex = 0;
        dialog.selectedGroupPath = "";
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
        groupPathField.clear();
        tagField.clear();
        tagFilter.clear();
        message = "";
        deleting = false;
        modeBox.currentIndex = 0;
        reconnectShell.checked = false;
        localPort.value = 8080;
        targetHost.text = "localhost";
        targetPort.value = 80;
    }
    onOpened: destination.forceActiveFocus()
    onClosed: {
        nameField.clear();
        destination.clear();
        groupPathField.clear();
        tagField.clear();
        tagFilter.clear();
        records = [];
        aliasesBox.model = [];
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

        RowLayout {
            Layout.fillWidth: true
            Controls.ComboBox {
                id: groupFilter
                Layout.fillWidth: true
                textRole: "label"
                valueRole: "value"
                model: [{label: KI18n.i18nc("@item:inlistbox", "All groups"), value: ""}]
                Accessible.name: KI18n.i18nc("@info:accessibility", "Filter saved connections by group")
                onActivated: dialog.selectedGroupPath = currentValue ?? ""
            }
            Controls.TextField {
                id: tagFilter
                Layout.fillWidth: true
                maximumLength: 256
                placeholderText: KI18n.i18nc("@info:placeholder", "Filter by tag…")
                Accessible.name: KI18n.i18nc("@info:accessibility", "Filter saved connections by tags")
            }
        }

        Controls.ComboBox {
            id: savedBox
            Layout.fillWidth: true
            model: dialog.filteredRecords
            textRole: "name"
            displayText: currentIndex < 0 ? KI18n.i18nc("@info:placeholder", "Saved connections…") : currentText
            Accessible.name: KI18n.i18nc("@info:accessibility", "Saved SSH connections")
            onActivated: {
                const record = dialog.filteredRecords[currentIndex];
                if (record) {
                    nameField.text = record.name;
                    destination.text = record.value;
                    groupPathField.text = record.groupPath ?? "";
                    tagField.text = (record.tags ?? []).join(", ");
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
            text: KI18n.i18nc("@info", "Discovered names are a static index, not verified routes. Conditional configuration, dynamic tokens and Match commands are evaluated only by SSH when you connect.")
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
                id: groupPathField
                Layout.fillWidth: true
                maximumLength: 160
                placeholderText: KI18n.i18nc("@info:placeholder", "Group path, for example Production/Database")
                Accessible.name: KI18n.i18nc("@info:accessibility", "Nested SSH connection group path")
            }
            Controls.TextField {
                id: tagField
                Layout.fillWidth: true
                maximumLength: 400
                placeholderText: KI18n.i18nc("@info:placeholder", "Tags, separated by commas")
                Accessible.name: KI18n.i18nc("@info:accessibility", "SSH connection tags")
            }
        }
        Controls.Label {
            Layout.fillWidth: true
            wrapMode: Text.WordWrap
            text: KI18n.i18nc("@info", "A nested group filter includes its child groups. Tags stay attached to the saved connection and travel with reviewed exports.")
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
                    const tags = tagField.text.split(",").map(tag => tag.trim()).filter(tag => tag.length > 0);
                    const ok = dialog.sessionModel.saveSshHost(nameField.text.trim(), destination.text.trim(), groupPathField.text.trim(), tags);
                    dialog.message = ok ? KI18n.i18nc("@info", "Connection saved.") : KI18n.i18nc("@info", "Could not save. Check the destination, nested group path and unique tags.");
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
            text: KI18n.i18nc("@info", "Requires an already-trusted host and noninteractive key/agent authentication. After at least 10 seconds, SSH exit status 255 triggers retries in 2, 4 and 8 seconds. A minute of connection resets the limit. Retry now or disable reconnect from the pane. Earlier commands and terminal input are never replayed. Use tmux or Mosh to recover remote working state.")
        }
        Controls.Label {
            Layout.fillWidth: true
            visible: dialog.message.length > 0
            text: dialog.message
            wrapMode: Text.WordWrap
            textFormat: Text.PlainText
            Accessible.role: Accessible.StatusBar
            Accessible.name: text
            onTextChanged: if (visible && this.text.length > 0) Accessible.announce(this.text, Accessible.Polite)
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
