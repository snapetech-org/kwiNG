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
    objectName: "remoteSystemDialog"
    required property TabModel sessionModel
    RemoteSystem { id: probe }
    readonly property var snapshot: probe.snapshot
    readonly property bool valid: !!snapshot.valid
    property var selectedConnection: null

    function requestSnapshot(): void {
        if (probe.busy) return;
        const route = selectedConnection ?? {};
        probe.query(destination.text.trim(), processes.checked, route.connectionUser ?? "",
            route.connectionPort ?? 0, route.connectionJumpHost ?? "", route.connectionEnvironment ?? [],
            route.connectionIdentityFile ?? "", route.connectionProxyType ?? "", route.connectionProxyHost ?? "",
            route.connectionProxyPort ?? 0);
    }
    function routeDescription(): string {
        if (!selectedConnection) return "";
        const parts = [];
        if (selectedConnection.connectionUser) parts.push(KI18n.i18nc("@info", "user %1 from %2", selectedConnection.connectionUser, selectedConnection.connectionUserSource));
        if ((selectedConnection.connectionPort ?? 0) > 0) parts.push(KI18n.i18nc("@info", "SSH port %1 from %2", selectedConnection.connectionPort, selectedConnection.connectionPortSource));
        if (selectedConnection.connectionJumpHost) parts.push(KI18n.i18nc("@info", "jump chain %1 from %2", selectedConnection.connectionJumpHost, selectedConnection.connectionJumpHostSource));
        if (selectedConnection.connectionIdentityFile) parts.push(KI18n.i18nc("@info", "identity file %1 from %2", selectedConnection.connectionIdentityFile, selectedConnection.connectionIdentityFileSource));
        else if (selectedConnection.connectionIdentityFileSource) parts.push(KI18n.i18nc("@info", "OpenSSH default identity from %1", selectedConnection.connectionIdentityFileSource));
        if (selectedConnection.connectionProxyType) parts.push(KI18n.i18nc("@info", "%1 proxy %2:%3 from %4",
            selectedConnection.connectionProxyType, selectedConnection.connectionProxyHost,
            selectedConnection.connectionProxyPort, selectedConnection.connectionProxySource));
        (selectedConnection.connectionEnvironment ?? []).forEach(assignment => parts.push(KI18n.i18nc("@info", "environment %1", assignment)));
        return parts.join(" · ");
    }

    modal: true
    anchors.centerIn: parent
    width: Math.min(parent.width - Kirigami.Units.largeSpacing * 2, Kirigami.Units.gridUnit * 42)
    height: Math.min(parent.height - Kirigami.Units.largeSpacing * 2, Kirigami.Units.gridUnit * 32)
    title: KI18n.i18nc("@title:window", "Remote Linux System")
    standardButtons: Controls.Dialog.Close
    onAboutToShow: {
        connections.model = sessionModel.sshHosts();
        aliases.model = sessionModel.sshAliases();
        connections.currentIndex = -1;
        aliases.currentIndex = -1;
        selectedConnection = null;
        destination.clear();
        processes.checked = false;
        periodic.checked = false;
    }
    onOpened: destination.forceActiveFocus()
    onClosed: { periodic.checked = false; probe.clear(); destination.clear(); query.clear(); selectedConnection = null; }
    Connections {
        target: probe
        function onChanged(): void {
            if (!probe.busy && !dialog.valid && periodic.checked) periodic.checked = false;
        }
    }
    Timer {
        interval: 15000
        repeat: true
        running: dialog.visible && periodic.checked && destination.text.trim().length > 0
        onTriggered: dialog.requestSnapshot()
    }
    function gib(kib: double): string { return (kib / 1048576).toFixed(2); }
    contentItem: ColumnLayout {
        Controls.Label {
            Layout.fillWidth: true
            text: KI18n.i18nc("@info", "Request a fixed read-only Linux snapshot through OpenSSH. A trusted host key and noninteractive authentication are required. The selected saved identity file and environment profile are applied through OpenSSH; arbitrary command input, passwords and process-killing actions are not collected or executed.")
            wrapMode: Text.WordWrap
        }
        GridLayout {
            columns: width < Kirigami.Units.gridUnit * 24 ? 1 : 2
            Layout.fillWidth: true
            Controls.ComboBox {
                id: connections
                Layout.fillWidth: true
                textRole: "name"
                displayText: currentIndex < 0 ? KI18n.i18nc("@info:placeholder", "Saved connections…") : currentText
                Accessible.name: displayText
                enabled: !probe.busy && !periodic.checked
                onActivated: {
                    dialog.selectedConnection = model[currentIndex];
                    destination.text = model[currentIndex].value;
                }
            }
            Controls.ComboBox {
                id: aliases
                Layout.fillWidth: true
                displayText: currentIndex < 0 ? KI18n.i18nc("@info:placeholder", "SSH aliases…") : currentText
                Accessible.name: displayText
                enabled: !probe.busy && !periodic.checked
                onActivated: { dialog.selectedConnection = null; destination.text = currentText; }
            }
            Controls.TextField {
                id: destination
                Layout.fillWidth: true
                placeholderText: KI18n.i18nc("@info:placeholder", "alias or user@host")
                Accessible.name: placeholderText
                maximumLength: 255
                enabled: !probe.busy && !periodic.checked
            }
            Controls.Button {
                text: probe.busy ? KI18n.i18nc("@action:button", "Cancel request") : KI18n.i18nc("@action:button", "Request snapshot")
                enabled: probe.busy || (probe.available && destination.text.trim().length > 0)
                onClicked: {
                    if (probe.busy) { periodic.checked = false; probe.cancel(); }
                    else dialog.requestSnapshot();
                }
            }
            Controls.CheckBox {
                id: processes
                text: KI18n.i18nc("@option:check", "Include current remote user's process names")
                enabled: !probe.busy && !periodic.checked
            }
            Controls.CheckBox {
                id: periodic
                text: KI18n.i18nc("@option:check", "Refresh every 15 seconds while open")
                enabled: checked || (dialog.valid && !probe.busy && dialog.snapshot.destination === destination.text.trim())
            }
        }
        Controls.Label {
            Layout.fillWidth: true
            visible: dialog.routeDescription().length > 0
            textFormat: Text.PlainText
            wrapMode: Text.WordWrap
            text: KI18n.i18nc("@info", "Saved route: %1", dialog.routeDescription())
            Accessible.name: text
        }
        Kirigami.InlineMessage {
            Layout.fillWidth: true
            visible: !probe.available
            type: Kirigami.MessageType.Warning
            text: KI18n.i18nc("@info", "OpenSSH is unavailable.")
        }
        Controls.Label {
            Layout.fillWidth: true
            textFormat: Text.PlainText
            font.bold: true
            visible: dialog.valid
            text: dialog.snapshot.destination ?? ""
        }
        Controls.Label {
            Layout.fillWidth: true
            textFormat: Text.PlainText
            visible: dialog.valid
            text: (dialog.snapshot.arch ?? "") + " · " + (dialog.snapshot.kernel ?? "") + " · " + (dialog.snapshot.updated ?? "")
            wrapMode: Text.WordWrap
        }
        GridLayout {
            Layout.fillWidth: true
            visible: dialog.valid
            columns: width < Kirigami.Units.gridUnit * 25 ? 1 : 2
            ColumnLayout {
                Layout.fillWidth: true
                Controls.Label { text: KI18n.i18nc("@label", "Remote memory"); font.bold: true }
                Controls.Label {
                    Layout.fillWidth: true
                    text: KI18n.i18nc("@info", "%1 GiB available / %2 GiB total", dialog.gib(dialog.snapshot.memoryAvailable ?? 0), dialog.gib(dialog.snapshot.memoryTotal ?? 0))
                    wrapMode: Text.WordWrap
                }
                Controls.ProgressBar {
                    Layout.fillWidth: true
                    value: dialog.snapshot.memoryTotal ? 1 - dialog.snapshot.memoryAvailable / dialog.snapshot.memoryTotal : 0
                    Accessible.name: KI18n.i18nc("@info:accessibility", "Used remote memory")
                }
            }
            ColumnLayout {
                Layout.fillWidth: true
                Controls.Label { text: KI18n.i18nc("@label", "Remote root filesystem"); font.bold: true }
                Controls.Label {
                    Layout.fillWidth: true
                    text: KI18n.i18nc("@info", "%1 GiB available / %2 GiB total", dialog.gib(dialog.snapshot.diskAvailable ?? 0), dialog.gib(dialog.snapshot.diskTotal ?? 0))
                    wrapMode: Text.WordWrap
                }
                Controls.ProgressBar {
                    Layout.fillWidth: true
                    value: dialog.snapshot.diskTotal ? dialog.snapshot.diskUsed / dialog.snapshot.diskTotal : 0
                    Accessible.name: KI18n.i18nc("@info:accessibility", "Used remote filesystem")
                }
            }
            Controls.Label {
                Layout.fillWidth: true
                text: KI18n.i18nc("@info", "Load (1/5/15 min): %1", (dialog.snapshot.load ?? []).join(" / "))
                wrapMode: Text.WordWrap
            }
            Controls.Label {
                Layout.fillWidth: true
                text: KI18n.i18nc("@info", "Uptime: %1 hours", ((dialog.snapshot.uptime ?? 0) / 3600).toFixed(1))
                wrapMode: Text.WordWrap
            }
        }
        Controls.TextField {
            id: query
            Layout.fillWidth: true
            visible: dialog.valid && (dialog.snapshot.processes?.length ?? 0) > 0
            placeholderText: KI18n.i18nc("@info:placeholder", "Filter remote processes by name or PID")
            Accessible.name: placeholderText
        }
        Controls.ScrollView {
            Layout.fillWidth: true
            Layout.fillHeight: true
            contentWidth: availableWidth
            WorkspaceList {
                listName: KI18n.i18nc("@region", "Remote processes")
                readingOnly: true
                clip: true
                model: (dialog.snapshot.processes ?? []).filter(row => (row.name + " " + row.pid).toLocaleLowerCase().includes(query.text.toLocaleLowerCase()))
                delegate: RowLayout {
                    Accessible.role: Accessible.ListItem
                    Accessible.focusable: true
                    Accessible.focused: activeFocus
                    Accessible.name: KI18n.i18nc("@info", "%1, PID %2, parent %3, %4 MiB RSS", modelData.name, modelData.pid, modelData.ppid, (modelData.rss / 1024).toFixed(1))
                    required property var modelData
                    width: ListView.view.width
                    Controls.Label { Layout.fillWidth: true; text: modelData.name; textFormat: Text.PlainText; elide: Text.ElideRight }
                    Controls.Label { text: KI18n.i18nc("@info", "PID %1 · PPID %2", modelData.pid, modelData.ppid) }
                    Controls.Label { text: KI18n.i18nc("@info", "%1 MiB RSS", (modelData.rss / 1024).toFixed(1)) }
                }
            }
        }
        Controls.Label {
            Layout.fillWidth: true
            visible: dialog.valid && (dialog.snapshot.processes?.length ?? 0) > 0
            text: KI18n.i18nc("@info", "Up to 128 process rows belonging to the authenticated remote user. Names are supplied by the remote host.")
            wrapMode: Text.WordWrap
        }
        Controls.Label {
            Layout.fillWidth: true
            text: probe.message
            textFormat: Text.PlainText
            wrapMode: Text.WordWrap
            Accessible.role: Accessible.StatusBar
            Accessible.name: text
            onTextChanged: if (visible && this.text.length > 0) Accessible.announce(this.text, Accessible.Polite)
        }
    }
}
