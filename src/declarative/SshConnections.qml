// SPDX-FileCopyrightText: 2026 SnapeTech contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL

pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Dialogs as Dialogs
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
    property int settingsRevision: 0
    readonly property string mode: modeBox.currentValue ?? "ssh"
    readonly property bool providerAvailable: sessionModel.remoteProviderAvailable(mode)
    readonly property bool tunnel: mode === "forward" || mode === "socks"
    readonly property var filteredRecords: sessionModel.filterSshHosts(selectedGroupPath, tagFilter.text)
    readonly property var resolvedSettings: {
        dialog.settingsRevision;
        return sessionModel.resolveSshSettings(groupPathField.text.trim(), hostUserOverride.text.trim(),
            hostPortOverride.value, hostJumpOverride.text.trim(), destination.text.trim(), hostEnvironmentOverride.text,
            hostIdentityFile.text.trim(), hostUseDefaultIdentity.checked, hostProxyType.currentValue ?? "",
            hostProxyHost.text.trim(), hostProxyPort.value, hostUseDefaultProxy.checked);
    }

    objectName: "sshConnections"
    modal: true
    anchors.centerIn: parent
    width: Math.min(parent.width - Kirigami.Units.largeSpacing * 2, Kirigami.Units.gridUnit * 33)
    title: KI18n.i18nc("@title:window", "Connections and Tunnels")
    height: Math.min(parent.height - Kirigami.Units.largeSpacing * 2, Kirigami.Units.gridUnit * 33)

    function refresh(): void {
        records = sessionModel.sshHosts();
        const options = [{label: KI18n.i18nc("@item:inlistbox", "All groups"), value: ""}];
        sessionModel.sshGroupPaths().forEach(path => options.push({label: path, value: path}));
        groupFilter.model = options;
        groupFilter.currentIndex = 0;
        dialog.selectedGroupPath = "";
        groupUser.clear();
        groupPort.value = 0;
        groupJumpHost.clear();
        groupIdentityFile.clear();
        groupUseDefaultIdentity.checked = false;
        groupProxyType.currentIndex = 0;
        groupProxyHost.clear();
        groupProxyPort.value = 0;
        groupUseDefaultProxy.checked = false;
        groupEnvironmentRules.clear();
        savedBox.currentIndex = -1;
        aliasesBox.model = sessionModel.sshAliases();
        aliasesBox.currentIndex = -1;
    }

    function exists(name: string): bool {
        return records.some(record => record.name === name);
    }

    function applyGroupSettings(path: string): void {
        const settings = path.length > 0 ? sessionModel.sshGroupSettings(path) : {};
        groupUser.text = settings.user ?? "";
        groupPort.value = settings.port ?? 0;
        groupJumpHost.text = settings.jumpHost ?? "";
        groupIdentityFile.text = settings.identityFile ?? "";
        groupUseDefaultIdentity.checked = settings.useDefaultIdentity ?? false;
        groupProxyType.currentIndex = Math.max(0, groupProxyType.indexOfValue(settings.proxyType ?? ""));
        groupProxyHost.text = settings.proxyHost ?? "";
        groupProxyPort.value = settings.proxyPort ?? 0;
        groupUseDefaultProxy.checked = settings.useDefaultProxy ?? false;
        groupEnvironmentRules.text = settings.environmentRules ?? "";
    }

    function chooseGroup(path: string): void {
        dialog.selectedGroupPath = path;
        groupPathField.text = path;
        hostUserOverride.clear();
        hostPortOverride.value = 0;
        hostJumpOverride.clear();
        hostEnvironmentOverride.clear();
        hostIdentityFile.clear();
        hostUseDefaultIdentity.checked = false;
        hostProxyType.currentIndex = 0;
        hostProxyHost.clear();
        hostProxyPort.value = 0;
        hostUseDefaultProxy.checked = false;
        applyGroupSettings(path);
    }

    function describeResolvedSettings(): string {
        const parts = [];
        if (resolvedSettings.user) parts.push(KI18n.i18nc("@info", "user %1 from %2", resolvedSettings.user, resolvedSettings.userSource));
        if (resolvedSettings.port > 0) parts.push(KI18n.i18nc("@info", "port %1 from %2", resolvedSettings.port, resolvedSettings.portSource));
        if (resolvedSettings.jumpHost) parts.push(KI18n.i18nc("@info", "jump chain %1 from %2", resolvedSettings.jumpHost, resolvedSettings.jumpHostSource));
        if (resolvedSettings.identityFile) parts.push(KI18n.i18nc("@info", "identity file %1 from %2", resolvedSettings.identityFile, resolvedSettings.identityFileSource));
        else if (resolvedSettings.identityFileSource) parts.push(KI18n.i18nc("@info", "OpenSSH default identity from %1", resolvedSettings.identityFileSource));
        if (resolvedSettings.proxyType) parts.push(KI18n.i18nc("@info", "%1 proxy %2:%3 from %4",
            resolvedSettings.proxyType === "http" ? KI18n.i18nc("@item", "HTTP CONNECT") : KI18n.i18nc("@item", "SOCKS5"),
            resolvedSettings.proxyHost, resolvedSettings.proxyPort, resolvedSettings.proxySource));
        else if (resolvedSettings.proxySource) parts.push(KI18n.i18nc("@info", "Direct connection from %1", resolvedSettings.proxySource));
        (resolvedSettings.environment ?? []).forEach(assignment => {
            const equals = assignment.indexOf("=");
            if (equals > 0) {
                const name = assignment.slice(0, equals);
                parts.push(KI18n.i18nc("@info", "environment %1=%2 from %3", name, assignment.slice(equals + 1),
                    resolvedSettings.environmentSources?.[name] ?? KI18n.i18nc("@info", "group profile")));
            }
        });
        return parts.length > 0
            ? KI18n.i18nc("@info", "Saved connection overrides: %1. Other SSH options and host-key checks use OpenSSH.", parts.join("; "))
            : KI18n.i18nc("@info", "No saved connection overrides. SSH options and host-key checks use OpenSSH.");
    }

    function browseIdentityFile(groupTarget: bool): void {
        identityFileDialog.groupTarget = groupTarget;
        identityFileDialog.open();
    }

    function validIdentityField(path: string, reset: bool): bool {
        return !(reset && path.length > 0) && (path.length === 0 || sessionModel.canonicalSshIdentityFilePath(path) === path);
    }

    function validProxyField(type: string, host: string, port: int, reset: bool): bool {
        if (reset) return type.length === 0 && host.length === 0 && port === 0;
        if (type.length === 0) return host.length === 0 && port === 0;
        return (type === "http" || type === "socks5") && host.length > 0
            && sessionModel.canonicalSshProxyHost(host) === host && port >= 1 && port <= 65535;
    }

    Dialogs.FileDialog {
        id: identityFileDialog
        property bool groupTarget: false
        title: KI18n.i18nc("@title:window", "Choose SSH identity file")
        fileMode: Dialogs.FileDialog.OpenFile
        nameFilters: [KI18n.i18nc("@option:filter", "SSH identity files (*)"), KI18n.i18nc("@option:filter", "All files (*)")]
        onAccepted: {
            const path = dialog.sessionModel.canonicalSshIdentityFilePath(selectedFile.toLocalFile());
            if (!path) {
                dialog.message = KI18n.i18nc("@info", "Choose a readable, regular local identity file without a symbolic link.");
            } else if (groupTarget) {
                groupIdentityFile.text = path;
                groupUseDefaultIdentity.checked = false;
            } else {
                hostIdentityFile.text = path;
                hostUseDefaultIdentity.checked = false;
            }
        }
    }

    onAboutToShow: {
        refresh();
        nameField.clear();
        destination.clear();
        groupPathField.clear();
        tagField.clear();
        tagFilter.clear();
        hostUserOverride.clear();
        hostPortOverride.value = 0;
        hostJumpOverride.clear();
        hostEnvironmentOverride.clear();
        hostIdentityFile.clear();
        hostUseDefaultIdentity.checked = false;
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
        identityFileDialog.close();
        nameField.clear();
        destination.clear();
        groupPathField.clear();
        tagField.clear();
        tagFilter.clear();
        hostUserOverride.clear();
        hostPortOverride.value = 0;
        hostJumpOverride.clear();
        hostEnvironmentOverride.clear();
        hostIdentityFile.clear();
        hostUseDefaultIdentity.checked = false;
        groupUser.clear();
        groupPort.value = 0;
        groupJumpHost.clear();
        groupEnvironmentRules.clear();
        groupIdentityFile.clear();
        groupUseDefaultIdentity.checked = false;
        groupProxyType.currentIndex = 0;
        groupProxyHost.clear();
        groupProxyPort.value = 0;
        groupUseDefaultProxy.checked = false;
        hostProxyType.currentIndex = 0;
        hostProxyHost.clear();
        hostProxyPort.value = 0;
        hostUseDefaultProxy.checked = false;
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
            text: KI18n.i18nc("@info", "Open a new tab with the system's SSH client. Nested groups can inherit a login user, port, jump-host chain, local identity path, HTTP or SOCKS5 proxy, and remote environment variables. Identity and proxy settings store local route references only; kwiNG does not save key or proxy-password bytes. Environment values are portable host metadata; the server must allow each variable through AcceptEnv.")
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
        Kirigami.InlineMessage {
            Layout.fillWidth: true
            visible: dialog.tunnel && ((dialog.resolvedSettings.environment?.length ?? 0) > 0 || !!dialog.resolvedSettings.identityFile)
            type: Kirigami.MessageType.Information
            text: (dialog.resolvedSettings.environment?.length ?? 0) > 0
                ? KI18n.i18nc("@info", "SSH forwarding opens no remote session, so the saved environment profile is not sent by this tunnel. The selected SSH identity still applies.")
                : KI18n.i18nc("@info", "The selected SSH identity applies to this forwarding tunnel.")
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
                onActivated: dialog.chooseGroup(currentValue ?? "")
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
                    hostUserOverride.text = record.userOverride ?? "";
                    hostPortOverride.value = record.portOverride ?? 0;
                    hostJumpOverride.text = record.jumpHostOverride ?? "";
                    hostEnvironmentOverride.text = record.environmentOverride ?? "";
                    hostIdentityFile.text = record.identityFileOverride ?? "";
                    hostUseDefaultIdentity.checked = record.useDefaultIdentity ?? false;
                    hostProxyType.currentIndex = Math.max(0, hostProxyType.indexOfValue(record.proxyTypeOverride ?? ""));
                    hostProxyHost.text = record.proxyHostOverride ?? "";
                    hostProxyPort.value = record.proxyPortOverride ?? 0;
                    hostUseDefaultProxy.checked = record.useDefaultProxy ?? false;
                    const groupIndex = groupFilter.model.findIndex(option => option.value === (record.groupPath ?? ""));
                    if (groupIndex >= 0) {
                        dialog.selectedGroupPath = record.groupPath ?? "";
                        groupFilter.currentIndex = groupIndex;
                        dialog.applyGroupSettings(dialog.selectedGroupPath);
                    }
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

        Controls.GroupBox {
            Layout.fillWidth: true
            title: KI18n.i18nc("@title:group", "Inherited settings for selected group")
            ColumnLayout {
                anchors.fill: parent
                Controls.Label {
                    Layout.fillWidth: true
                    wrapMode: Text.WordWrap
                    text: KI18n.i18nc("@info", "Child groups inherit parent values. Blank user, jump-chain, identity and proxy fields and port 0 leave that value inherited. Direct connection and OpenSSH-default identity resets stop inheritance. Proxy profiles support unauthenticated HTTP CONNECT and SOCKS5. Enter comma-separated hops in route order. Environment rules use NAME=value; -NAME removes a parent value.")
                }
                RowLayout {
                    Layout.fillWidth: true
                    Controls.TextField {
                        id: groupUser
                        Layout.fillWidth: true
                        maximumLength: 64
                        placeholderText: KI18n.i18nc("@info:placeholder", "Default SSH user")
                        Accessible.name: KI18n.i18nc("@info:accessibility", "Group default SSH user")
                    }
                    Controls.SpinBox {
                        id: groupPort
                        from: 0
                        to: 65535
                        value: 0
                        editable: true
                        Accessible.name: KI18n.i18nc("@info:accessibility", "Group default SSH port; zero inherits the parent")
                    }
                    Controls.TextField {
                        id: groupJumpHost
                        Layout.fillWidth: true
                        maximumLength: 255
                        placeholderText: KI18n.i18nc("@info:placeholder", "Default jump-host chain")
                        Accessible.name: KI18n.i18nc("@info:accessibility", "Group default SSH jump-host chain")
                    }
                }
                RowLayout {
                    Layout.fillWidth: true
                    Controls.TextField {
                        id: groupIdentityFile
                        Layout.fillWidth: true
                        maximumLength: 4096
                        placeholderText: KI18n.i18nc("@info:placeholder", "Inherited SSH identity file")
                        Accessible.name: KI18n.i18nc("@info:accessibility", "Group SSH identity file; blank inherits the parent group")
                    }
                    Controls.Button {
                        text: KI18n.i18nc("@action:button", "Browse…")
                        onClicked: dialog.browseIdentityFile(true)
                    }
                }
                Controls.CheckBox {
                    id: groupUseDefaultIdentity
                    Layout.fillWidth: true
                    text: KI18n.i18nc("@option:check", "Reset inherited identity to OpenSSH defaults")
                    Accessible.name: text
                }
                RowLayout {
                    Layout.fillWidth: true
                    Controls.ComboBox {
                        id: groupProxyType
                        Layout.fillWidth: true
                        textRole: "label"
                        valueRole: "value"
                        model: [
                            {label: KI18n.i18nc("@item", "Inherit parent proxy"), value: ""},
                            {label: KI18n.i18nc("@item", "HTTP CONNECT"), value: "http"},
                            {label: KI18n.i18nc("@item", "SOCKS5"), value: "socks5"}
                        ]
                        Accessible.name: KI18n.i18nc("@info:accessibility", "SSH group proxy type")
                        onActivated: if (currentValue) groupUseDefaultProxy.checked = false
                        enabled: !groupUseDefaultProxy.checked
                    }
                    Controls.TextField {
                        id: groupProxyHost
                        Layout.fillWidth: true
                        enabled: !groupUseDefaultProxy.checked && groupProxyType.currentValue !== ""
                        placeholderText: KI18n.i18nc("@info:placeholder", "Proxy host")
                        Accessible.name: KI18n.i18nc("@info:accessibility", "SSH group proxy host")
                    }
                    Controls.SpinBox {
                        id: groupProxyPort
                        from: 0
                        to: 65535
                        value: 0
                        editable: true
                        enabled: !groupUseDefaultProxy.checked && groupProxyType.currentValue !== ""
                        Accessible.name: KI18n.i18nc("@info:accessibility", "SSH group proxy port")
                    }
                }
                Controls.CheckBox {
                    id: groupUseDefaultProxy
                    Layout.fillWidth: true
                    text: KI18n.i18nc("@option:check", "Use a direct connection for this group")
                    Accessible.name: text
                    onToggled: if (checked) {
                        groupProxyType.currentIndex = 0;
                        groupProxyHost.clear();
                        groupProxyPort.value = 0;
                    }
                }
                Controls.Label {
                    Layout.fillWidth: true
                    visible: !dialog.validProxyField(groupProxyType.currentValue ?? "", groupProxyHost.text.trim(),
                        groupProxyPort.value, groupUseDefaultProxy.checked)
                    color: Kirigami.Theme.negativeTextColor
                    wrapMode: Text.WordWrap
                    text: KI18n.i18nc("@info", "Choose HTTP CONNECT or SOCKS5 with a valid proxy host and port, or clear the proxy fields before selecting a direct connection.")
                }
                Controls.TextArea {
                    id: groupEnvironmentRules
                    Layout.fillWidth: true
                    Layout.preferredHeight: Kirigami.Units.gridUnit * 3
                    placeholderText: KI18n.i18nc("@info:placeholder", "Environment rules, one per line (for example LANG=en_US.UTF-8)")
                    wrapMode: TextEdit.Wrap
                    Accessible.name: KI18n.i18nc("@info:accessibility", "SSH group environment rules; NAME=value sets a value and -NAME removes a parent value")
                }
                Controls.Label {
                    Layout.fillWidth: true
                    visible: !dialog.sessionModel.validSshEnvironmentRules(groupEnvironmentRules.text)
                    color: Kirigami.Theme.negativeTextColor
                    wrapMode: Text.WordWrap
                    text: KI18n.i18nc("@info", "Use up to 16 unique NAME=value or -NAME rules. Values are limited to 1024 UTF-8 bytes and cannot contain control characters.")
                }
                Controls.Label {
                    Layout.fillWidth: true
                    visible: !dialog.validIdentityField(groupIdentityFile.text.trim(), groupUseDefaultIdentity.checked)
                    color: Kirigami.Theme.negativeTextColor
                    wrapMode: Text.WordWrap
                    text: KI18n.i18nc("@info", "Choose a readable, regular local identity file without a symbolic link, or clear the path before resetting to OpenSSH defaults.")
                }
                Controls.Button {
                    Layout.alignment: Qt.AlignRight
                    text: KI18n.i18nc("@action:button", "Save Group Defaults")
                    enabled: dialog.selectedGroupPath.length > 0
                        && dialog.sessionModel.validSshEnvironmentRules(groupEnvironmentRules.text)
                        && dialog.validIdentityField(groupIdentityFile.text.trim(), groupUseDefaultIdentity.checked)
                        && dialog.validProxyField(groupProxyType.currentValue ?? "", groupProxyHost.text.trim(),
                            groupProxyPort.value, groupUseDefaultProxy.checked)
                    onClicked: {
                        const ok = dialog.sessionModel.saveSshGroupSettings(dialog.selectedGroupPath,
                            groupUser.text.trim(), groupPort.value, groupJumpHost.text.trim(), groupEnvironmentRules.text,
                            groupIdentityFile.text.trim(), groupUseDefaultIdentity.checked, groupProxyType.currentValue ?? "",
                            groupProxyHost.text.trim(), groupProxyPort.value, groupUseDefaultProxy.checked);
                        dialog.settingsRevision++;
                        dialog.message = ok ? KI18n.i18nc("@info", "Group defaults saved for %1.", dialog.selectedGroupPath)
                            : KI18n.i18nc("@info", "Could not save. Check the SSH user, port, jump-host chain, proxy, environment rules and local identity file.");
                    }
                }
            }
        }
        Controls.Label {
            Layout.fillWidth: true
            wrapMode: Text.WordWrap
            text: KI18n.i18nc("@info", "Discovered names are a static index, not verified routes. Conditional configuration, dynamic tokens and Match commands are evaluated only by SSH when you connect.")
        }

        Controls.Label {
            Layout.fillWidth: true
            wrapMode: Text.WordWrap
            text: KI18n.i18nc("@info", "The selected IdentityFile is preferred and unrelated agent keys are suppressed. OpenSSH may still try additional IdentityFile entries from your SSH configuration.")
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
        Controls.GroupBox {
            Layout.fillWidth: true
            title: KI18n.i18nc("@title:group", "Host-specific overrides")
            ColumnLayout {
                anchors.fill: parent
                Controls.Label {
                    Layout.fillWidth: true
                    wrapMode: Text.WordWrap
                    text: KI18n.i18nc("@info", "Host overrides take precedence over group defaults. A user written in user@destination takes precedence over saved user fields. An identity path overrides the group, or can reset to OpenSSH defaults. Environment rules use NAME=value; -NAME removes an inherited value.")
                }
                RowLayout {
                    Layout.fillWidth: true
                Controls.TextField {
                    id: hostUserOverride
                    Layout.fillWidth: true
                    maximumLength: 64
                    placeholderText: KI18n.i18nc("@info:placeholder", "User override")
                    Accessible.name: KI18n.i18nc("@info:accessibility", "Host-specific SSH user override")
                }
                Controls.SpinBox {
                    id: hostPortOverride
                    from: 0
                    to: 65535
                    value: 0
                    editable: true
                    Accessible.name: KI18n.i18nc("@info:accessibility", "Host-specific SSH port override; zero inherits the group")
                }
                Controls.TextField {
                    id: hostJumpOverride
                    Layout.fillWidth: true
                    maximumLength: 255
                    placeholderText: KI18n.i18nc("@info:placeholder", "Jump-host chain override")
                    Accessible.name: KI18n.i18nc("@info:accessibility", "Host-specific SSH jump-host chain override")
                }
                }
                Controls.TextArea {
                    id: hostEnvironmentOverride
                    Layout.fillWidth: true
                    Layout.preferredHeight: Kirigami.Units.gridUnit * 3
                    placeholderText: KI18n.i18nc("@info:placeholder", "Host environment overrides, one per line")
                    wrapMode: TextEdit.Wrap
                    Accessible.name: KI18n.i18nc("@info:accessibility", "Host-specific SSH environment overrides")
                }
                RowLayout {
                    Layout.fillWidth: true
                    Controls.TextField {
                        id: hostIdentityFile
                        Layout.fillWidth: true
                        maximumLength: 4096
                        placeholderText: KI18n.i18nc("@info:placeholder", "Identity file override; blank inherits group")
                        Accessible.name: KI18n.i18nc("@info:accessibility", "Host-specific SSH identity file override")
                    }
                    Controls.Button {
                        text: KI18n.i18nc("@action:button", "Browse…")
                        onClicked: dialog.browseIdentityFile(false)
                    }
                }
                Controls.CheckBox {
                    id: hostUseDefaultIdentity
                    Layout.fillWidth: true
                    text: KI18n.i18nc("@option:check", "Use OpenSSH default identity for this host")
                    Accessible.name: text
                }
                RowLayout {
                    Layout.fillWidth: true
                    Controls.ComboBox {
                        id: hostProxyType
                        Layout.fillWidth: true
                        textRole: "label"
                        valueRole: "value"
                        model: [
                            {label: KI18n.i18nc("@item", "Inherit group proxy"), value: ""},
                            {label: KI18n.i18nc("@item", "HTTP CONNECT"), value: "http"},
                            {label: KI18n.i18nc("@item", "SOCKS5"), value: "socks5"}
                        ]
                        Accessible.name: KI18n.i18nc("@info:accessibility", "Host proxy type")
                        onActivated: if (currentValue) hostUseDefaultProxy.checked = false
                        enabled: !hostUseDefaultProxy.checked
                    }
                    Controls.TextField {
                        id: hostProxyHost
                        Layout.fillWidth: true
                        enabled: !hostUseDefaultProxy.checked && hostProxyType.currentValue !== ""
                        placeholderText: KI18n.i18nc("@info:placeholder", "Proxy host override")
                        Accessible.name: KI18n.i18nc("@info:accessibility", "Host proxy server override")
                    }
                    Controls.SpinBox {
                        id: hostProxyPort
                        from: 0
                        to: 65535
                        value: 0
                        editable: true
                        enabled: !hostUseDefaultProxy.checked && hostProxyType.currentValue !== ""
                        Accessible.name: KI18n.i18nc("@info:accessibility", "Host proxy port override")
                    }
                }
                Controls.CheckBox {
                    id: hostUseDefaultProxy
                    Layout.fillWidth: true
                    text: KI18n.i18nc("@option:check", "Use a direct connection for this host")
                    Accessible.name: text
                    onToggled: if (checked) {
                        hostProxyType.currentIndex = 0;
                        hostProxyHost.clear();
                        hostProxyPort.value = 0;
                    }
                }
                Controls.Label {
                    Layout.fillWidth: true
                    visible: !dialog.validProxyField(hostProxyType.currentValue ?? "", hostProxyHost.text.trim(),
                        hostProxyPort.value, hostUseDefaultProxy.checked)
                    color: Kirigami.Theme.negativeTextColor
                    wrapMode: Text.WordWrap
                    text: KI18n.i18nc("@info", "A proxy override needs HTTP CONNECT or SOCKS5, a valid host and a port from 1 to 65535. Leave all fields blank to inherit.")
                }
                Controls.Label {
                    Layout.fillWidth: true
                    visible: !dialog.sessionModel.validSshEnvironmentRules(hostEnvironmentOverride.text)
                    color: Kirigami.Theme.negativeTextColor
                    wrapMode: Text.WordWrap
                    text: KI18n.i18nc("@info", "Use up to 16 unique NAME=value or -NAME rules. Values are limited to 1024 UTF-8 bytes and cannot contain control characters.")
                }
                Controls.Label {
                    Layout.fillWidth: true
                    visible: !dialog.validIdentityField(hostIdentityFile.text.trim(), hostUseDefaultIdentity.checked)
                    color: Kirigami.Theme.negativeTextColor
                    wrapMode: Text.WordWrap
                    text: KI18n.i18nc("@info", "Choose a readable, regular local identity file without a symbolic link, or clear the path before selecting OpenSSH defaults.")
                }
            }
        }
        Controls.Label {
            Layout.fillWidth: true
            wrapMode: Text.WordWrap
            text: dialog.describeResolvedSettings()
            Accessible.name: text
        }
        Kirigami.InlineMessage {
            Layout.fillWidth: true
            visible: !!dialog.resolvedSettings.proxyType && !dialog.sessionModel.sshProxyHelperAvailable()
            type: Kirigami.MessageType.Warning
            text: KI18n.i18nc("@info", "This platform cannot run kwiNG's HTTP or SOCKS5 SSH proxy helper. The saved route remains portable and can be used on a supported Unix host.")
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
                    && dialog.sessionModel.validSshEnvironmentRules(hostEnvironmentOverride.text)
                    && dialog.validIdentityField(hostIdentityFile.text.trim(), hostUseDefaultIdentity.checked)
                    && dialog.validProxyField(hostProxyType.currentValue ?? "", hostProxyHost.text.trim(),
                        hostProxyPort.value, hostUseDefaultProxy.checked)
                onClicked: {
                    const tags = tagField.text.split(",").map(tag => tag.trim()).filter(tag => tag.length > 0);
                    const ok = dialog.sessionModel.saveSshHost(nameField.text.trim(), destination.text.trim(), groupPathField.text.trim(), tags,
                        hostUserOverride.text.trim(), hostPortOverride.value, hostJumpOverride.text.trim(), hostEnvironmentOverride.text,
                        hostIdentityFile.text.trim(), hostUseDefaultIdentity.checked, hostProxyType.currentValue ?? "",
                        hostProxyHost.text.trim(), hostProxyPort.value, hostUseDefaultProxy.checked);
                    dialog.message = ok ? KI18n.i18nc("@info", "Connection saved.") : KI18n.i18nc("@info", "Could not save. Check the destination, nested group path, tags, connection overrides, proxy and local identity file.");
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
                && dialog.sessionModel.validSshEnvironmentRules(hostEnvironmentOverride.text)
                && dialog.validIdentityField(hostIdentityFile.text.trim(), hostUseDefaultIdentity.checked)
                && dialog.validProxyField(hostProxyType.currentValue ?? "", hostProxyHost.text.trim(),
                    hostProxyPort.value, hostUseDefaultProxy.checked)
                && (!dialog.resolvedSettings.proxyType || dialog.sessionModel.sshProxyHelperAvailable())
                && dialog.validIdentityField(dialog.resolvedSettings.identityFile ?? "", false)
            onClicked: {
                const settings = dialog.resolvedSettings;
                const started = dialog.mode === "ssh" && reconnectShell.checked
                    ? dialog.sessionModel.connectSshWithReconnectProfile(destination.text.trim(), settings.user ?? "", settings.port ?? 0,
                        settings.jumpHost ?? "", settings.environment ?? [], settings.identityFile ?? "", settings.proxyType ?? "",
                        settings.proxyHost ?? "", settings.proxyPort ?? 0)
                    : dialog.sessionModel.connectRemoteWithSshProfile(dialog.mode, destination.text.trim(), localPort.value,
                        targetHost.text.trim(), targetPort.value, settings.user ?? "", settings.port ?? 0, settings.jumpHost ?? "",
                        settings.environment ?? [], settings.identityFile ?? "", settings.proxyType ?? "",
                        settings.proxyHost ?? "", settings.proxyPort ?? 0);
                if (started) {
                    dialog.close();
                } else {
                    dialog.message = KI18n.i18nc("@info", "Could not launch the selected provider. Check the destination, port settings, and installed client.");
                }
            }
        }
    }
}
