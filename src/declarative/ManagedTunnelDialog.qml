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
    objectName: "managedTunnelDialog"
    required property ManagedTunnels manager
    required property TabModel sessionModel
    readonly property string type: kind.currentValue ?? "local"
    property string stopTarget: ""
    property string diagnosticsId: ""
    property var selectedConnection: null
    function routeDescription(): string {
        if (!selectedConnection) return "";
        const parts = [];
        if (selectedConnection.connectionUser) parts.push(KI18n.i18nc("@info", "user %1 from %2", selectedConnection.connectionUser, selectedConnection.connectionUserSource));
        if ((selectedConnection.connectionPort ?? 0) > 0) parts.push(KI18n.i18nc("@info", "SSH port %1 from %2", selectedConnection.connectionPort, selectedConnection.connectionPortSource));
        if (selectedConnection.connectionJumpHost) parts.push(KI18n.i18nc("@info", "jump chain %1 from %2", selectedConnection.connectionJumpHost, selectedConnection.connectionJumpHostSource));
        if (selectedConnection.connectionIdentityFile) parts.push(KI18n.i18nc("@info", "identity file %1 from %2", selectedConnection.connectionIdentityFile, selectedConnection.connectionIdentityFileSource));
        else if (selectedConnection.connectionIdentityFileSource) parts.push(KI18n.i18nc("@info", "OpenSSH default identity from %1", selectedConnection.connectionIdentityFileSource));
        return parts.join(" · ");
    }
    modal: true
    anchors.centerIn: parent
    width: Math.min(parent.width - Kirigami.Units.largeSpacing * 2, Kirigami.Units.gridUnit * 40)
    height: Math.min(parent.height - Kirigami.Units.largeSpacing * 2, Kirigami.Units.gridUnit * 32)
    title: KI18n.i18nc("@title:window", "Managed SSH Tunnels")
    standardButtons: Controls.Dialog.Close
    onAboutToShow: {
        hosts.model = sessionModel.sshHosts();
        aliases.model = sessionModel.sshAliases();
        hosts.currentIndex = -1;
        aliases.currentIndex = -1;
        selectedConnection = null;
        destination.clear();
        kind.currentIndex = 0;
        port.value = 8080;
        target.text = "localhost";
        targetPort.value = 80;
        reverseConsent.checked = false;
        reconnect.checked = false;
        stopTarget = "";
        diagnosticsId = "";
    }
    onOpened: destination.forceActiveFocus()
    onClosed: { destination.clear(); target.clear(); stopTarget = ""; diagnosticsId = ""; reverseConsent.checked = false; selectedConnection = null; }
    contentItem: Controls.ScrollView {
        id: scroll
        contentWidth: availableWidth
        ColumnLayout {
            width: scroll.availableWidth
            spacing: Kirigami.Units.smallSpacing
            Controls.Label {
                Layout.fillWidth: true
                wrapMode: Text.WordWrap
                text: KI18n.i18nc("@info", "Managed tunnels run without terminal tabs. They remain active while this window is open, and stop when it closes. Host keys must already be trusted; authentication must work without prompting (for example SSH agent or key). Use Connections for interactive authentication.")
            }
            Controls.Label {
                Layout.fillWidth: true
                visible: !dialog.manager.available
                text: KI18n.i18nc("@info", "OpenSSH is not installed.")
                color: Kirigami.Theme.negativeTextColor
                wrapMode: Text.WordWrap
            }
            GridLayout {
                columns: width < Kirigami.Units.gridUnit * 25 ? 1 : 2
                Layout.fillWidth: true
                Controls.ComboBox {
                    id: hosts
                    Layout.fillWidth: true
                    textRole: "name"
                    displayText: currentIndex < 0 ? KI18n.i18nc("@info:placeholder", "Saved connections…") : currentText
                    Accessible.name: KI18n.i18nc("@info:accessibility", "Saved SSH connections")
                    onActivated: {
                        dialog.selectedConnection = model[currentIndex];
                        destination.text = model[currentIndex].value;
                    }
                }
                Controls.ComboBox {
                    id: aliases
                    Layout.fillWidth: true
                    displayText: currentIndex < 0 ? KI18n.i18nc("@info:placeholder", "SSH aliases…") : currentText
                    Accessible.name: KI18n.i18nc("@info:accessibility", "SSH configuration aliases")
                    onActivated: { dialog.selectedConnection = null; destination.text = currentText; }
                }
                Controls.Label { text: KI18n.i18nc("@label:textbox", "SSH destination") }
                Controls.TextField {
                    id: destination
                    Layout.fillWidth: true
                    placeholderText: KI18n.i18nc("@info:placeholder", "alias or user@host")
                    maximumLength: 255
                    Accessible.name: KI18n.i18nc("@info:accessibility", "SSH destination")
                }
                Controls.Label { text: KI18n.i18nc("@label:listbox", "Direction") }
                Controls.ComboBox {
                    id: kind
                    Layout.fillWidth: true
                    textRole: "label"
                    valueRole: "type"
                    model: [
                        {label: KI18n.i18nc("@item", "Local → remote service"), type: "local"},
                        {label: KI18n.i18nc("@item", "Local SOCKS proxy"), type: "socks"},
                        {label: KI18n.i18nc("@item", "Remote → local service"), type: "reverse"}
                    ]
                    Accessible.name: KI18n.i18nc("@info:accessibility", "Forwarding direction")
                    onActivated: reverseConsent.checked = false
                }
                Controls.Label { text: dialog.type === "reverse" ? KI18n.i18nc("@label:spinbox", "Remote listen port") : KI18n.i18nc("@label:spinbox", "Local listen port") }
                Controls.SpinBox {
                    id: port
                    Layout.fillWidth: true
                    from: 1; to: 65535; editable: true
                    Accessible.name: dialog.type === "reverse" ? KI18n.i18nc("@info:accessibility", "Remote listen port") : KI18n.i18nc("@info:accessibility", "Local listen port")
                }
                Controls.Label { visible: dialog.type !== "socks"; text: dialog.type === "reverse" ? KI18n.i18nc("@label:textbox", "Local target host") : KI18n.i18nc("@label:textbox", "Remote target host") }
                Controls.TextField {
                    id: target
                    visible: dialog.type !== "socks"
                    Layout.fillWidth: true
                    maximumLength: 255
                    Accessible.name: KI18n.i18nc("@info:accessibility", "Target host")
                }
                Controls.Label { visible: dialog.type !== "socks"; text: KI18n.i18nc("@label:spinbox", "Target port") }
                Controls.SpinBox {
                    id: targetPort
                    visible: dialog.type !== "socks"
                    Layout.fillWidth: true
                    from: 1; to: 65535; editable: true
                    Accessible.name: KI18n.i18nc("@info:accessibility", "Target port")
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
                visible: (dialog.selectedConnection?.connectionEnvironment?.length ?? 0) > 0 || !!dialog.selectedConnection?.connectionIdentityFile
                type: Kirigami.MessageType.Information
                text: (dialog.selectedConnection?.connectionEnvironment?.length ?? 0) > 0
                    ? KI18n.i18nc("@info", "The saved environment profile is not sent by managed forwarding because SSH opens no remote session for a tunnel. The selected identity still applies.")
                    : KI18n.i18nc("@info", "The selected SSH identity applies to this managed tunnel.")
            }
            Controls.Label {
                Layout.fillWidth: true
                textFormat: Text.PlainText
                wrapMode: Text.WordWrap
                text: dialog.type === "reverse"
                    ? KI18n.i18nc("@info", "%1 remote loopback:%2 → %3:%4 from this computer. Server GatewayPorts policy may expose the listener beyond loopback.", destination.text, port.value, target.text, targetPort.value)
                    : dialog.type === "socks"
                        ? KI18n.i18nc("@info", "127.0.0.1:%1 → SOCKS via %2", port.value, destination.text)
                        : KI18n.i18nc("@info", "127.0.0.1:%1 → %2:%3 via %4", port.value, target.text, targetPort.value, destination.text)
            }
            Controls.CheckBox {
                id: reverseConsent
                visible: dialog.type === "reverse"
                text: KI18n.i18nc("@option:check", "I reviewed remote listener exposure and trust this server.")
                Layout.fillWidth: true
            }
            Controls.CheckBox {
                id: reconnect
                Layout.fillWidth: true
                text: KI18n.i18nc("@option:check", "Reconnect this established tunnel after interruption")
                Accessible.description: KI18n.i18nc("@info", "Up to three attempts using the same trusted host and reviewed ports. No commands are replayed.")
            }
            RowLayout {
                Layout.fillWidth: true
                Controls.Button {
                    text: KI18n.i18nc("@action:button", "Start tunnel")
                    icon.name: "media-playback-start"
                    enabled: dialog.manager.available && destination.text.trim().length > 0 && (dialog.type !== "reverse" || reverseConsent.checked)
                    onClicked: {
                        const route = dialog.selectedConnection ?? {};
                        if (dialog.manager.startWithReconnect(dialog.type, destination.text.trim(), port.value, target.text.trim(), targetPort.value,
                            reverseConsent.checked, reconnect.checked, route.connectionUser ?? "", route.connectionPort ?? 0,
                            route.connectionJumpHost ?? "", route.connectionIdentityFile ?? "", route.connectionProxyType ?? "",
                            route.connectionProxyHost ?? "", route.connectionProxyPort ?? 0)) {
                            reverseConsent.checked = false;
                        }
                    }
                }
                Controls.Label {
                    Layout.fillWidth: true
                    wrapMode: Text.WordWrap
                    text: dialog.manager.error
                    Accessible.role: Accessible.StatusBar
                    Accessible.name: text
                    onTextChanged: if (visible && this.text.length > 0) Accessible.announce(this.text, Accessible.Polite)
                }
            }
            Kirigami.Separator { Layout.fillWidth: true }
            Controls.Label {
                Layout.fillWidth: true
                font.bold: true
                text: KI18n.i18nc("@title:group", "Tunnel activity (%1 active)", dialog.manager.activeCount)
            }
            Controls.Label {
                Layout.fillWidth: true
                text: KI18n.i18nc("@info", "Established means OpenSSH accepted the forwarding request; it does not prove the target application is reachable.")
                wrapMode: Text.WordWrap
            }
            Controls.Label { visible: dialog.manager.entries.length === 0; text: KI18n.i18nc("@info", "No managed tunnels.") }
            Repeater {
                model: dialog.manager.entries
                delegate: ColumnLayout {
                    id: item
                    required property var modelData
                    Layout.fillWidth: true
                    RowLayout {
                        Layout.fillWidth: true
                        Kirigami.Icon {
                            source: item.modelData.established ? "network-connect" : item.modelData.busy ? "network-transmit-receive" : "network-disconnect"
                            Layout.preferredWidth: Kirigami.Units.iconSizes.small
                            Layout.preferredHeight: Layout.preferredWidth
                        }
                        ColumnLayout {
                            Layout.fillWidth: true
                            Controls.Label {
                                Layout.fillWidth: true
                                text: item.modelData.destination + " · " + item.modelData.port
                                textFormat: Text.PlainText
                                elide: Text.ElideRight
                                font.bold: true
                            }
                            Controls.Label {
                                Layout.fillWidth: true
                                textFormat: Text.PlainText
                                wrapMode: Text.WordWrap
                                text: item.modelData.state + (item.modelData.reason.length ? " · " + item.modelData.reason : "")
                                Accessible.role: Accessible.StatusBar
                                Accessible.name: item.modelData.destination + " · " + item.modelData.port + " · " + text
                                onTextChanged: if (visible && this.text.length > 0) Accessible.announce(Accessible.name, Accessible.Polite)
                            }
                            Controls.Label {
                                Layout.fillWidth: true
                                textFormat: Text.PlainText
                                wrapMode: Text.WordWrap
                                text: item.modelData.type === "socks" ? KI18n.i18nc("@info", "Local SOCKS")
                                    : (item.modelData.type === "reverse" ? KI18n.i18nc("@info", "Remote → local") : KI18n.i18nc("@info", "Local → remote"))
                                        + " · " + item.modelData.target + ":" + item.modelData.targetPort
                            }
                        }
                        Controls.Button {
                            visible: item.modelData.busy
                            enabled: !item.modelData.stopping
                            text: dialog.stopTarget === item.modelData.id ? KI18n.i18nc("@action:button", "Confirm stop") : KI18n.i18nc("@action:button", "Stop")
                            onClicked: {
                                if (dialog.stopTarget === item.modelData.id) { dialog.manager.stop(item.modelData.id); dialog.stopTarget = ""; }
                                else dialog.stopTarget = item.modelData.id;
                            }
                        }
                        Controls.Button {
                            visible: !item.modelData.busy
                            text: KI18n.i18nc("@action:button", "Remove")
                            onClicked: dialog.manager.forget(item.modelData.id)
                        }
                    }
                    Controls.Button {
                        visible: item.modelData.diagnostic.length > 0
                        text: dialog.diagnosticsId === item.modelData.id ? KI18n.i18nc("@action:button", "Hide diagnostics") : KI18n.i18nc("@action:button", "Show diagnostics")
                        onClicked: dialog.diagnosticsId = dialog.diagnosticsId === item.modelData.id ? "" : item.modelData.id
                    }
                    WorkspaceTextArea {
                        Layout.fillWidth: true
                        visible: dialog.diagnosticsId === item.modelData.id
                        text: item.modelData.diagnostic
                        textFormat: TextEdit.PlainText
                        readOnly: true
                        selectByMouse: true
                        wrapMode: TextEdit.WrapAnywhere
                        Accessible.name: KI18n.i18nc("@info:accessibility", "Connection diagnostics for %1 on port %2", item.modelData.destination, item.modelData.port)
                    }
                    Kirigami.Separator { Layout.fillWidth: true }
                }
            }
        }
    }
}
