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
    objectName: "managedTunnelDialog"
    required property ManagedTunnels manager
    required property TabModel sessionModel
    readonly property string type: kind.currentValue ?? "local"
    property string stopTarget: ""
    property string diagnosticsId: ""
    property string recipeRevision: ""
    property url openSshSource: ""
    property string openSshAlias: ""
    property var openSshReview: ({})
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
        destination.clear();
        kind.currentIndex = 0;
        port.value = 8080;
        target.text = "localhost";
        targetPort.value = 80;
        reverseConsent.checked = false;
        reconnect.checked = false;
        recipeName.clear();
        recipeRevision = "";
        openSshSource = "";
        openSshAlias = "";
        openSshReview = {};
        stopTarget = "";
        diagnosticsId = "";
    }
    onOpened: destination.forceActiveFocus()
    onClosed: { destination.clear(); target.clear(); stopTarget = ""; diagnosticsId = ""; reverseConsent.checked = false; recipeRevision = ""; openSshReview = {}; }

    function editRecipe(recipe: var): void {
        recipeName.text = recipe.name;
        recipeRevision = recipe.revision;
        destination.text = recipe.destination;
        for (let index = 0; index < kind.count; ++index) {
            if (kind.model[index].type === recipe.type) { kind.currentIndex = index; break; }
        }
        port.value = recipe.listenPort;
        target.text = recipe.target;
        targetPort.value = recipe.targetPort;
        reconnect.checked = recipe.reconnect;
        reverseConsent.checked = false;
        destination.forceActiveFocus();
    }

    function saveCurrentRecipe(): void {
        if (manager.saveRecipe(recipeName.text.trim(), type, destination.text.trim(), port.value,
                               target.text.trim(), targetPort.value, reconnect.checked, recipeRevision)) {
            const saved = manager.recipes.find(entry => entry.name === recipeName.text.trim());
            recipeRevision = saved ? saved.revision : "";
        }
    }

    function inspectOpenSshConfig(source: url, profileId: string): void {
        openSshSource = source;
        const initial = manager.reviewOpenSshForwards(source, profileId);
        openSshAlias = profileId.length ? profileId : (initial.profiles?.length ? initial.profiles[0].id : "");
        openSshReview = profileId.length ? initial : manager.reviewOpenSshForwards(source, openSshAlias);
    }

    Dialogs.FileDialog {
        id: openSshConfigDialog
        title: KI18n.i18nc("@title:window", "Choose OpenSSH Configuration")
        fileMode: Dialogs.FileDialog.OpenFile
        nameFilters: [KI18n.i18nc("@item:inlistbox", "OpenSSH config files (*)")]
        onAccepted: dialog.inspectOpenSshConfig(selectedFile, "")
    }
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
                    onActivated: destination.text = model[currentIndex].value
                }
                Controls.ComboBox {
                    id: aliases
                    Layout.fillWidth: true
                    displayText: currentIndex < 0 ? KI18n.i18nc("@info:placeholder", "SSH aliases…") : currentText
                    Accessible.name: KI18n.i18nc("@info:accessibility", "SSH configuration aliases")
                    onActivated: destination.text = currentText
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
                        if (dialog.manager.startWithReconnect(dialog.type, destination.text.trim(), port.value, target.text.trim(), targetPort.value, reverseConsent.checked, reconnect.checked)) {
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
                    onTextChanged: if (visible && text.length > 0) Accessible.announce(text, Accessible.Polite)
                }
            }
            Controls.Label {
                Layout.fillWidth: true
                font.bold: true
                text: KI18n.i18nc("@title:group", "Saved tunnel recipe")
            }
            RowLayout {
                Layout.fillWidth: true
                Controls.TextField {
                    id: recipeName
                    Layout.fillWidth: true
                    placeholderText: KI18n.i18nc("@info:placeholder", "Recipe name")
                    maximumLength: 100
                    Accessible.name: KI18n.i18nc("@info:accessibility", "Saved tunnel recipe name")
                }
                Controls.Button {
                    text: dialog.recipeRevision.length ? KI18n.i18nc("@action:button", "Update recipe") : KI18n.i18nc("@action:button", "Save recipe")
                    icon.name: "document-save"
                    enabled: recipeName.text.trim().length > 0 && destination.text.trim().length > 0
                    onClicked: dialog.saveCurrentRecipe()
                }
            }
            Controls.Label {
                Layout.fillWidth: true
                text: KI18n.i18nc("@info", "Recipes keep only the destination, forward and reconnect preference. They never store credentials or run shell commands. Reverse starts still need fresh exposure consent.")
                wrapMode: Text.WordWrap
            }
            Controls.Label {
                Layout.fillWidth: true
                font.bold: true
                text: KI18n.i18nc("@title:group", "Reusable recipes (%1)", dialog.manager.recipes.length)
            }
            Controls.Label {
                Layout.fillWidth: true
                visible: dialog.manager.recipes.length === 0
                text: KI18n.i18nc("@info", "No saved tunnel recipes.")
            }
            Repeater {
                model: dialog.manager.recipes
                delegate: ColumnLayout {
                    id: recipeRow
                    required property var modelData
                    Layout.fillWidth: true
                    RowLayout {
                        Layout.fillWidth: true
                        ColumnLayout {
                            Layout.fillWidth: true
                            Controls.Label {
                                Layout.fillWidth: true
                                text: recipeRow.modelData.name
                                textFormat: Text.PlainText
                                elide: Text.ElideRight
                                font.bold: true
                            }
                            Controls.Label {
                                Layout.fillWidth: true
                                textFormat: Text.PlainText
                                wrapMode: Text.WordWrap
                                text: recipeRow.modelData.type === "socks"
                                    ? KI18n.i18nc("@info", "Local SOCKS on 127.0.0.1:%1 through %2", recipeRow.modelData.listenPort, recipeRow.modelData.destination)
                                    : recipeRow.modelData.type === "reverse"
                                        ? KI18n.i18nc("@info", "Remote listener %1 → %2:%3 via %4", recipeRow.modelData.listenPort,
                                            recipeRow.modelData.target, recipeRow.modelData.targetPort, recipeRow.modelData.destination)
                                        : KI18n.i18nc("@info", "Local 127.0.0.1:%1 → %2:%3 via %4", recipeRow.modelData.listenPort,
                                            recipeRow.modelData.target, recipeRow.modelData.targetPort, recipeRow.modelData.destination)
                            }
                        }
                        Controls.Button {
                            text: KI18n.i18nc("@action:button", "Load")
                            onClicked: dialog.editRecipe(recipeRow.modelData)
                        }
                        Controls.Button {
                            text: KI18n.i18nc("@action:button", "Remove")
                            onClicked: dialog.manager.removeRecipe(recipeRow.modelData.name, recipeRow.modelData.revision)
                        }
                    }
                    Controls.CheckBox {
                        id: recipeReverseConsent
                        Layout.fillWidth: true
                        visible: recipeRow.modelData.type === "reverse"
                        text: KI18n.i18nc("@option:check", "I reviewed remote listener exposure and trust this server for this start.")
                    }
                    Controls.Button {
                        text: KI18n.i18nc("@action:button", "Start saved tunnel")
                        icon.name: "media-playback-start"
                        enabled: dialog.manager.available && (recipeRow.modelData.type !== "reverse" || recipeReverseConsent.checked)
                        onClicked: {
                            const consent = recipeReverseConsent.checked;
                            dialog.manager.startRecipe(recipeRow.modelData.name, consent);
                            recipeReverseConsent.checked = false;
                        }
                    }
                    Kirigami.Separator { Layout.fillWidth: true }
                }
            }
            Controls.Button {
                Layout.fillWidth: true
                text: KI18n.i18nc("@action:button", "Review OpenSSH forwarding rules…")
                icon.name: "document-import"
                onClicked: openSshConfigDialog.open()
            }
            Controls.ComboBox {
                id: openSshAliasSelector
                Layout.fillWidth: true
                visible: dialog.openSshReview.profiles?.length > 0
                model: dialog.openSshReview.profiles ?? []
                textRole: "name"
                valueRole: "id"
                currentIndex: Math.max(0, indexOfValue(dialog.openSshAlias))
                Accessible.name: KI18n.i18nc("@info:accessibility", "OpenSSH host alias for forwarding rule import")
                onActivated: dialog.inspectOpenSshConfig(dialog.openSshSource, currentValue)
            }
            Controls.Label {
                Layout.fillWidth: true
                visible: dialog.openSshSource.toString().length > 0 && !dialog.openSshReview.valid
                text: dialog.openSshReview.profiles?.length > 0
                    ? KI18n.i18nc("@info", "Choose a host alias to review its safe TCP forwarding rules.")
                    : KI18n.i18nc("@info", "No readable OpenSSH host aliases were found in this file.")
                wrapMode: Text.WordWrap
            }
            Controls.Label {
                Layout.fillWidth: true
                visible: dialog.openSshReview.valid && dialog.openSshReview.forwards.length === 0
                text: KI18n.i18nc("@info", "This host has no supported loopback TCP forwarding rules.")
                wrapMode: Text.WordWrap
            }
            Repeater {
                model: dialog.openSshReview.forwards ?? []
                delegate: RowLayout {
                    id: importedForward
                    required property var modelData
                    Layout.fillWidth: true
                    ColumnLayout {
                        Layout.fillWidth: true
                        Controls.Label {
                            Layout.fillWidth: true
                            textFormat: Text.PlainText
                            font.bold: true
                            text: importedForward.modelData.type === "socks"
                                ? KI18n.i18nc("@info", "SOCKS · 127.0.0.1:%1", importedForward.modelData.listenPort)
                                : KI18n.i18nc("@info", "%1 · %2 → %3:%4", importedForward.modelData.type === "reverse"
                                    ? KI18n.i18nc("@info", "Remote") : KI18n.i18nc("@info", "Local"), importedForward.modelData.listenPort,
                                    importedForward.modelData.target, importedForward.modelData.targetPort)
                        }
                        Controls.TextField {
                            id: importedRecipeName
                            Layout.fillWidth: true
                            text: importedForward.modelData.suggestedName
                            maximumLength: 100
                            Accessible.name: KI18n.i18nc("@info:accessibility", "Name for imported tunnel recipe")
                        }
                    }
                    Controls.Button {
                        text: KI18n.i18nc("@action:button", "Save as recipe")
                        enabled: importedRecipeName.text.trim().length > 0
                        onClicked: dialog.manager.saveReviewedOpenSshForward(dialog.openSshSource, dialog.openSshReview.revision,
                            dialog.openSshAlias, importedForward.modelData.id, importedRecipeName.text.trim())
                    }
                }
            }
            Controls.Label {
                Layout.fillWidth: true
                visible: (dialog.openSshReview.omittedFields?.length ?? 0) > 0
                textFormat: Text.PlainText
                wrapMode: Text.WordWrap
                text: KI18n.i18nc("@info", "Skipped or unsupported config settings:\n%1", (dialog.openSshReview.omittedFields ?? []).join("\n"))
            }
            Controls.Label {
                Layout.fillWidth: true
                text: dialog.manager.error
                visible: text.length > 0
                color: Kirigami.Theme.negativeTextColor
                Accessible.role: Accessible.StatusBar
                Accessible.name: text
                onTextChanged: if (visible && text.length > 0) Accessible.announce(text, Accessible.Polite)
                wrapMode: Text.WordWrap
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
                                onTextChanged: if (visible && text.length > 0) Accessible.announce(Accessible.name, Accessible.Polite)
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
                    Controls.TextArea {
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
