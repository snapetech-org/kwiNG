// SPDX-FileCopyrightText: 2026 SnapeTech contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL

pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls as Controls
import QtQuick.Dialogs as Dialogs
import QtQuick.Layouts
import org.kde.ki18n
import org.kde.kirigami as Kirigami
import io.github.snapetech_org.kwing

Controls.Dialog {
    id: dialog

    required property TabModel sessionModel
    required property PresetCatalog terminalPresets
    property var records: []
    property var filteredHosts: []
    property var defaultHostStores: []
    property var routeReview: ({valid: false})
    property var trustReview: ({valid: false})
    property string message: ""
    property string selectedSavedName: ""
    property bool deleting: false
    property bool trustRemovalArmed: false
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
        defaultHostStores = sessionModel.defaultKnownHostFiles();
        selectedSavedName = "";
        applySavedFilter();
        savedBox.currentIndex = -1;
        aliasesBox.model = sessionModel.sshAliases();
        aliasesBox.currentIndex = -1;
        routeReview = ({valid: false});
        trustReview = ({valid: false});
        trustRemovalArmed = false;
    }

    function applySavedFilter(): void {
        const query = hostSearch.text.trim().toLocaleLowerCase();
        filteredHosts = records.filter(record => {
            const tags = (record.tags ?? []).join(" ");
            const haystack = [record.name, record.value, record.group ?? "", tags].join(" ").toLocaleLowerCase();
            return query.length === 0 || haystack.includes(query);
        }).map(record => {
            const details = [record.group ?? "", (record.tags ?? []).map(tag => "#" + tag).join(" ")].filter(value => value.length > 0).join(" · ");
            return {name: record.name, value: record.value, group: record.group ?? "", tags: record.tags ?? [],
                    identityFile: record.identityFile ?? "", certificateFile: record.certificateFile ?? "", identityAgent: record.identityAgent ?? "", port: record.port ?? 0,
                    label: details.length > 0 ? record.name + " — " + details : record.name};
        });
        if (savedBox) savedBox.currentIndex = -1;
    }

    function loadGroupDefaults(): void {
        const path = groupPath.text.trim();
        const saved = sessionModel.sshHostGroups().find(item => item.group === path);
        groupUser.text = saved ? saved.user : "";
        groupPort.value = saved ? saved.port : 0;
        groupJump.text = saved ? saved.jumpHost : "";
    }

    function parsedTags(): var {
        return tagsField.text.split(",").map(tag => tag.trim()).filter(tag => tag.length > 0);
    }

    readonly property var effectiveGroupSettings: sessionModel.sshHostGroupSettings(groupPath.text.trim())

    function inspectRoute(alias: string): void {
        routeReview = terminalPresets.inspectOpenSshAlias(alias);
    }

    function inspectRouteTrustFile(path: string): void {
        const route = routeReview;
        if (route.portResolved === false) {
            message = KI18n.i18nc("@info", "The configured SSH port could not be resolved safely. Review the route before inspecting host keys.");
            return;
        }
        const routeDestination = route.alias ?? "";
        const port = route.port ?? 22;
        const alias = route.hostKeyAlias ?? "";
        destination.text = routeDestination;
        knownHostPort.value = port;
        knownHostsPath.text = path;
        hostKeyAlias.text = alias;
        trustReview = sessionModel.inspectKnownHost(routeDestination, port, path, alias);
        trustRemovalArmed = false;
    }

    function inspectKnownHost(): void {
        const inheritedPort = effectiveGroupSettings.port;
        const port = inheritedPort > 0 ? inheritedPort : knownHostPort.value;
        knownHostPort.value = port;
        trustReview = sessionModel.inspectKnownHost(destination.text.trim(), port,
                                                    knownHostsPath.text.trim(), hostKeyAlias.text.trim());
        trustRemovalArmed = false;
    }

    function removeReviewedHostKeys(): void {
        if (!trustRemovalArmed) {
            trustRemovalArmed = true;
            message = KI18n.i18nc("@info", "Review this exact host and known-hosts file, then choose Confirm removal again.");
            return;
        }
        const removed = sessionModel.removeKnownHost(destination.text.trim(), knownHostPort.value,
                                                     trustReview.revision ?? "", true,
                                                     knownHostsPath.text.trim(), hostKeyAlias.text.trim());
        trustRemovalArmed = false;
        message = removed ? KI18n.i18nc("@info", "The matching known-host entries were removed. OpenSSH kept its known_hosts.old backup.")
                          : KI18n.i18nc("@info", "The known-host file changed or could not be updated. Inspect it again before retrying.");
        inspectKnownHost();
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
        selectedSavedName = "";
        trustReview = ({valid: false});
        trustRemovalArmed = false;
        hostSearch.clear();
        groupPath.clear();
        tagsField.clear();
        identityFileField.clear();
        certificateFileField.clear();
        identityAgentField.clear();
        hostPort.value = 0;
        groupUser.clear();
        groupPort.value = 0;
        groupJump.clear();
        localPort.value = 8080;
        targetHost.text = "localhost";
        targetPort.value = 80;
        knownHostPort.value = 22;
        knownHostsPath.clear();
        hostKeyAlias.clear();
        routeReview = ({valid: false});
    }
    onOpened: destination.forceActiveFocus()
    onClosed: {
        nameField.clear();
        destination.clear();
        hostSearch.clear();
        knownHostsPath.clear();
        hostKeyAlias.clear();
        groupPath.clear();
        tagsField.clear();
        identityFileField.clear();
        certificateFileField.clear();
        identityAgentField.clear();
        hostPort.value = 0;
        selectedSavedName = "";
        trustReview = ({valid: false});
        trustRemovalArmed = false;
        records = [];
        filteredHosts = [];
        aliasesBox.model = [];
        routeReview = ({valid: false});
        deleting = false;
    }

    Dialogs.FileDialog {
        id: identityChooser
        title: KI18n.i18nc("@title:window", "Choose SSH Identity or Public Key")
        fileMode: Dialogs.FileDialog.OpenFile
        onAccepted: identityFileField.text = selectedFile.toLocalFile()
    }
    Dialogs.FileDialog {
        id: certificateChooser
        title: KI18n.i18nc("@title:window", "Choose OpenSSH User Certificate")
        fileMode: Dialogs.FileDialog.OpenFile
        onAccepted: certificateFileField.text = selectedFile.toLocalFile()
    }
    Dialogs.FileDialog {
        id: knownHostsChooser
        title: KI18n.i18nc("@title:window", "Choose OpenSSH known-hosts File")
        fileMode: Dialogs.FileDialog.OpenFile
        onAccepted: knownHostsPath.text = selectedFile.toLocalFile()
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

        Controls.TextField {
            id: hostSearch
            objectName: "sshHostSearch"
            Layout.fillWidth: true
            placeholderText: KI18n.i18nc("@info:placeholder", "Search saved hosts by name, destination, group or tag")
            Accessible.name: KI18n.i18nc("@info:accessibility", "Search saved SSH hosts by name, destination, group or tag")
            onTextChanged: dialog.applySavedFilter()
        }

        Controls.ComboBox {
            id: savedBox
            objectName: "sshSavedHostBox"
            Layout.fillWidth: true
            model: dialog.filteredHosts
            textRole: "label"
            displayText: currentIndex < 0 ? KI18n.i18nc("@info:placeholder", "Saved connections…") : currentText
            Accessible.name: KI18n.i18nc("@info:accessibility", "Saved SSH connections")
            onActivated: {
                const record = dialog.filteredHosts[currentIndex];
                if (record) {
                    dialog.selectedSavedName = record.name;
                    dialog.trustReview = ({valid: false});
                    dialog.trustRemovalArmed = false;
                    nameField.text = record.name;
                    destination.text = record.value;
                    groupPath.text = record.group;
                    tagsField.text = record.tags.join(", ");
                    identityFileField.text = record.identityFile;
                    certificateFileField.text = record.certificateFile;
                    identityAgentField.text = record.identityAgent;
                    hostPort.value = record.port;
                    dialog.deleting = false;
                }
            }
        }
        Controls.Label {
            Layout.fillWidth: true
            visible: dialog.selectedSavedName.length > 0 && dialog.mode !== "ssh"
            wrapMode: Text.WordWrap
            text: dialog.mode === "sftp"
                ? KI18n.i18nc("@info", "This SFTP console uses the saved host's identity, certificate, agent, username, port and jump host through OpenSSH-compatible options.")
                : dialog.mode === "mosh"
                    ? KI18n.i18nc("@info", "Mosh uses the saved host's identity, certificate, agent, username, port and jump host for its initial SSH connection.")
                    : KI18n.i18nc("@info", "This SSH tunnel uses the saved host's identity, certificate, agent, username, port and jump host.")
        }

        RowLayout {
            Layout.fillWidth: true
            Controls.ComboBox {
                id: aliasesBox
                Layout.fillWidth: true
                displayText: currentIndex < 0 ? KI18n.i18nc("@info:placeholder", "Aliases from SSH config and static includes…") : currentText
                Accessible.name: KI18n.i18nc("@info:accessibility", "SSH configuration aliases")
                onActivated: {
                    dialog.selectedSavedName = "";
                    destination.text = currentText;
                    nameField.clear();
                    groupPath.clear();
                    tagsField.clear();
                    identityFileField.clear();
                    certificateFileField.clear();
                    identityAgentField.clear();
                    hostPort.value = 0;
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
                    Controls.Button {
                        visible: (modelData.reviewPath ?? "").length > 0
                        enabled: dialog.routeReview.portResolved !== false
                        text: KI18n.i18nc("@action:button", "Inspect resolved trust file: %1", modelData.reviewPath ?? "")
                        onClicked: dialog.inspectRouteTrustFile(modelData.reviewPath)
                    }
                }
            }
            Repeater {
                objectName: "sshInspectDefaultRouteTrust"
                model: dialog.routeReview.valid === true ? dialog.defaultHostStores.filter(store =>
                    (store.scope === "user" && dialog.routeReview.userKnownHostsConfigured !== true)
                    || (store.scope === "global" && dialog.routeReview.globalKnownHostsConfigured !== true)) : []
                delegate: Controls.Button {
                    required property var modelData
                    Layout.fillWidth: true
                    enabled: dialog.routeReview.portResolved !== false
                    text: modelData.scope === "user"
                        ? KI18n.i18nc("@action:button", "Inspect default user store: %1", modelData.path)
                        : KI18n.i18nc("@action:button", "Inspect default system store: %1", modelData.path)
                    onClicked: dialog.inspectRouteTrustFile(modelData.path)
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

        RowLayout {
            Layout.fillWidth: true
            Controls.Label { text: KI18n.i18nc("@label:spinbox", "Known-host port") }
            Controls.SpinBox {
                id: knownHostPort
                objectName: "sshKnownHostPort"
                from: 1
                to: 65535
                value: 22
                editable: true
                Accessible.name: KI18n.i18nc("@info:accessibility", "Port used to look up this host in known_hosts")
                onValueChanged: if (dialog.trustReview.valid === true && dialog.trustReview.port !== value) dialog.trustReview = ({valid: false})
            }
            Controls.Button {
                objectName: "sshInspectKnownHost"
                text: KI18n.i18nc("@action:button", "Inspect host keys")
                enabled: destination.text.trim().length > 0
                onClicked: dialog.inspectKnownHost()
            }
        }
        RowLayout {
            Layout.fillWidth: true
            Controls.TextField {
                id: knownHostsPath
                objectName: "sshKnownHostsPath"
                Layout.fillWidth: true
                placeholderText: KI18n.i18nc("@info:placeholder", "Default user ~/.ssh/known_hosts")
                Accessible.name: KI18n.i18nc("@info:accessibility", "Optional custom OpenSSH known-hosts file")
                onTextChanged: {
                    dialog.trustReview = ({valid: false});
                    dialog.trustRemovalArmed = false;
                }
            }
            Controls.Button {
                objectName: "sshChooseKnownHosts"
                text: KI18n.i18nc("@action:button", "Choose file…")
                onClicked: knownHostsChooser.open()
            }
        }
        Flow {
            Layout.fillWidth: true
            visible: knownHostsPath.text.trim().length === 0 && dialog.routeReview.valid !== true
            spacing: Kirigami.Units.smallSpacing
            Repeater {
                model: dialog.defaultHostStores
                delegate: Controls.Button {
                    required property var modelData
                    text: modelData.scope === "user"
                        ? KI18n.i18nc("@action:button", "User: %1", modelData.path)
                        : KI18n.i18nc("@action:button", "System: %1", modelData.path)
                    onClicked: {
                        knownHostsPath.text = modelData.path;
                        dialog.inspectKnownHost();
                    }
                }
            }
        }
        Controls.TextField {
            id: hostKeyAlias
            objectName: "sshHostKeyAlias"
            Layout.fillWidth: true
            placeholderText: KI18n.i18nc("@info:placeholder", "HostKeyAlias (optional)")
            Accessible.name: KI18n.i18nc("@info:accessibility", "Explicit OpenSSH HostKeyAlias used for known-host lookup")
            onTextChanged: {
                dialog.trustReview = ({valid: false});
                dialog.trustRemovalArmed = false;
            }
        }
        Controls.Label {
            Layout.fillWidth: true
            text: KI18n.i18nc("@info", "Blank file uses the default user known_hosts. Choose another user or system file and enter HostKeyAlias when your SSH configuration uses them. These values are explicit review inputs; kwiNG does not add or accept keys.")
            wrapMode: Text.WordWrap
        }
        ColumnLayout {
            objectName: "sshKnownHostReview"
            Layout.fillWidth: true
            visible: dialog.trustReview.valid === true
            spacing: Kirigami.Units.smallSpacing
            Controls.Label {
                Layout.fillWidth: true
                text: dialog.trustReview.hasEntries
                    ? KI18n.i18nc("@title", "Known-host status: %1", dialog.trustReview.status)
                    : KI18n.i18nc("@title", "No matching known-host entry")
                font.bold: true
            }
            Controls.Label {
                Layout.fillWidth: true
                text: KI18n.i18nc("@info", "File: %1", dialog.trustReview.knownHostsFile ?? "")
                textFormat: Text.PlainText
                wrapMode: Text.WrapAnywhere
            }
            Repeater {
                model: dialog.trustReview.keys ?? []
                delegate: ColumnLayout {
                    Layout.fillWidth: true
                    spacing: 0
                    Controls.Label {
                        Layout.fillWidth: true
                        text: KI18n.i18nc("@info", "%1 · %2", modelData.type, modelData.fingerprint)
                        textFormat: Text.PlainText
                        wrapMode: Text.WrapAnywhere
                    }
                    Controls.Label {
                        Layout.fillWidth: true
                        visible: (modelData.marker ?? "").length > 0 || (modelData.comment ?? "").length > 0
                        text: [modelData.marker ?? "", modelData.comment ?? ""].filter(item => item.length > 0).join(" · ")
                        textFormat: Text.PlainText
                        wrapMode: Text.WrapAnywhere
                    }
                }
            }
            Controls.Button {
                objectName: "sshRemoveKnownHost"
                Layout.alignment: Qt.AlignRight
                visible: dialog.trustReview.hasEntries === true
                text: dialog.trustRemovalArmed ? KI18n.i18nc("@action:button", "Confirm removal")
                                               : KI18n.i18nc("@action:button", "Remove saved host keys")
                onClicked: dialog.removeReviewedHostKeys()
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
            onTextChanged: {
                if (dialog.selectedSavedName.length > 0) {
                    const selected = dialog.records.find(record => record.name === dialog.selectedSavedName);
                    if (!selected || selected.value !== text.trim()) dialog.selectedSavedName = "";
                }
                dialog.trustReview = ({valid: false});
                dialog.trustRemovalArmed = false;
                if (dialog.routeReview.valid && text.trim().toLocaleLowerCase() !== (dialog.routeReview.alias ?? "").toLocaleLowerCase()) dialog.routeReview = ({valid: false});
            }
        }

        Controls.Label { text: KI18n.i18nc("@label:spinbox", "SSH port override (0 inherits group default)") }
        Controls.SpinBox {
            id: hostPort
            objectName: "sshHostPort"
            Layout.fillWidth: true
            from: 0
            to: 65535
            value: 0
            editable: true
            Accessible.name: KI18n.i18nc("@info:accessibility", "Saved SSH host port; zero inherits the nearest group default")
        }

        Controls.Label { text: KI18n.i18nc("@label:textbox", "Host group path") }
        Controls.TextField {
            id: groupPath
            objectName: "sshHostGroupPath"
            Layout.fillWidth: true
            placeholderText: KI18n.i18nc("@info:placeholder", "For example: Production/West")
            maximumLength: 128
            Accessible.name: KI18n.i18nc("@info:accessibility", "Nested SSH host group path")
            onTextChanged: dialog.loadGroupDefaults()
        }
        Controls.Label { text: KI18n.i18nc("@label:textbox", "Tags, separated by commas") }
        Controls.TextField {
            id: tagsField
            objectName: "sshHostTags"
            Layout.fillWidth: true
            placeholderText: KI18n.i18nc("@info:placeholder", "production, database, on-call")
            Accessible.name: KI18n.i18nc("@info:accessibility", "Cross-group SSH host tags")
        }

        Controls.Label {
            Layout.fillWidth: true
            text: KI18n.i18nc("@title", "Authentication for this host")
        }
        RowLayout {
            Layout.fillWidth: true
            Controls.TextField {
                id: identityFileField
                objectName: "sshIdentityFile"
                Layout.fillWidth: true
                placeholderText: KI18n.i18nc("@info:placeholder", "Identity private-key or .pub file (optional)")
                Accessible.name: KI18n.i18nc("@info:accessibility", "OpenSSH identity file; a public key can select a matching agent identity")
            }
            Controls.Button {
                text: KI18n.i18nc("@action:button", "Browse…")
                Accessible.name: KI18n.i18nc("@info:accessibility", "Browse for an SSH identity or public key file")
                onClicked: identityChooser.open()
            }
        }
        RowLayout {
            Layout.fillWidth: true
            Controls.TextField {
                id: certificateFileField
                objectName: "sshCertificateFile"
                Layout.fillWidth: true
                placeholderText: KI18n.i18nc("@info:placeholder", "OpenSSH user certificate file (optional)")
                Accessible.name: KI18n.i18nc("@info:accessibility", "OpenSSH user certificate file")
            }
            Controls.Button {
                text: KI18n.i18nc("@action:button", "Browse…")
                Accessible.name: KI18n.i18nc("@info:accessibility", "Browse for an OpenSSH user certificate file")
                onClicked: certificateChooser.open()
            }
        }
        Controls.TextField {
            id: identityAgentField
            objectName: "sshIdentityAgent"
            Layout.fillWidth: true
            placeholderText: KI18n.i18nc("@info:placeholder", "Agent socket, SSH_AUTH_SOCK, or none (blank uses system agent)")
            Accessible.name: KI18n.i18nc("@info:accessibility", "OpenSSH authentication agent socket")
        }
        Controls.Label {
            Layout.fillWidth: true
            text: KI18n.i18nc("@info", "Only local file or agent references are saved. kwiNG never reads, copies or exports private-key contents. A selected identity is offered alone; use a .pub file to select its matching key from the agent.")
            textFormat: Text.PlainText
            wrapMode: Text.WordWrap
        }

        Controls.Label {
            Layout.fillWidth: true
            visible: groupPath.text.trim().length > 0
            wrapMode: Text.WordWrap
            text: {
                const settings = dialog.effectiveGroupSettings;
                if (!settings.valid) return KI18n.i18nc("@info", "Use up to eight nonempty group names separated by slashes.");
                const user = settings.user.length ? settings.user + (settings.userSource.length ? " (" + settings.userSource + ")" : "") : KI18n.i18nc("@info", "system default");
                const port = settings.port > 0 ? settings.port + (settings.portSource.length ? " (" + settings.portSource + ")" : "") : KI18n.i18nc("@info", "system default");
                const jump = settings.jumpHost.length ? settings.jumpHost + (settings.jumpSource.length ? " (" + settings.jumpSource + ")" : "") : KI18n.i18nc("@info", "none");
                return KI18n.i18nc("@info", "Inherited SSH defaults — user: %1; port: %2; jump host: %3", user, port, jump);
            }
            textFormat: Text.PlainText
        }

        Controls.Label {
            Layout.fillWidth: true
            text: KI18n.i18nc("@title", "Defaults for this group")
            Accessible.description: KI18n.i18nc("@info:accessibility", "Blank username and jump host, or port zero, leave that field inherited from a parent group or OpenSSH configuration.")
        }
        RowLayout {
            Layout.fillWidth: true
            Controls.TextField {
                id: groupUser
                Layout.fillWidth: true
                placeholderText: KI18n.i18nc("@info:placeholder", "Default user")
                Accessible.name: KI18n.i18nc("@info:accessibility", "Group default SSH user")
            }
            Controls.SpinBox {
                id: groupPort
                from: 0
                to: 65535
                value: 0
                editable: true
                Accessible.name: KI18n.i18nc("@info:accessibility", "Group default SSH port, zero means unset")
            }
            Controls.TextField {
                id: groupJump
                Layout.fillWidth: true
                placeholderText: KI18n.i18nc("@info:placeholder", "Jump host alias")
                Accessible.name: KI18n.i18nc("@info:accessibility", "Group default SSH jump host")
            }
        }
        Controls.Button {
            objectName: "sshSaveGroupDefaults"
            Layout.alignment: Qt.AlignRight
            text: KI18n.i18nc("@action:button", "Save group defaults")
            enabled: groupPath.text.trim().length > 0
            onClicked: {
                const ok = dialog.sessionModel.saveSshHostGroup(groupPath.text.trim(), groupUser.text.trim(), groupPort.value, groupJump.text.trim());
                dialog.message = ok ? KI18n.i18nc("@info", "Group defaults saved. Matching descendants inherit the nearest setting for each field.")
                                   : KI18n.i18nc("@info", "Could not save group defaults. Check the group path, user, port and jump host alias.");
                if (ok) dialog.loadGroupDefaults();
            }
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
                    const ok = dialog.sessionModel.saveSshHost(nameField.text.trim(), destination.text.trim(), groupPath.text.trim(), dialog.parsedTags(),
                                                               identityFileField.text.trim(), certificateFileField.text.trim(), identityAgentField.text.trim(), hostPort.value);
                    dialog.message = ok ? KI18n.i18nc("@info", "Connection saved.") : KI18n.i18nc("@info", "Could not save. Enter a name and a valid SSH destination without command-line options.");
                    if (ok) {
                        const savedName = nameField.text.trim();
                        dialog.refresh();
                        dialog.selectedSavedName = savedName;
                        savedBox.currentIndex = dialog.filteredHosts.findIndex(record => record.name === savedName);
                    }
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
                const ok = dialog.selectedSavedName.length > 0 && dialog.mode === "ssh"
                    ? dialog.sessionModel.connectSavedSshHost(dialog.selectedSavedName, reconnectShell.checked)
                    : dialog.selectedSavedName.length > 0
                        ? dialog.sessionModel.connectSavedRemoteHost(dialog.selectedSavedName, dialog.mode,
                            localPort.value, targetHost.text.trim(), targetPort.value)
                    : dialog.mode === "ssh" && reconnectShell.checked
                        ? dialog.sessionModel.connectSshWithReconnect(destination.text.trim())
                        : dialog.sessionModel.connectRemote(dialog.mode, destination.text.trim(), localPort.value, targetHost.text.trim(), targetPort.value);
                if (ok) {
                    dialog.close();
                } else {
                    dialog.message = KI18n.i18nc("@info", "Could not launch the selected provider. Check the destination, port settings, and installed client.");
                }
            }
        }
    }
}
