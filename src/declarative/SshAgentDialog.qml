// SPDX-FileCopyrightText: 2026 SnapeTech contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL
pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls as Controls
import QtQuick.Layouts
import QtQuick.Dialogs as Dialogs
import org.kde.ki18n
import org.kde.kirigami as Kirigami
import io.github.snapetech_org.kwing

Controls.Dialog {
    id: dialog
    objectName: "sshAgentDialog"
    required property TabModel sessionModel
    property url keyFile
    readonly property string operation: mode.currentValue ?? "add"
    readonly property bool needsKey: operation === "add" || operation === "remove"
    property string message: ""
    function refreshReason(): string {
        if (!agent.available) return KI18n.i18nc("@info:accessibility", "The existing SSH agent or ssh-add provider is unavailable.");
        if (agent.busy) return KI18n.i18nc("@info:accessibility", "Wait for the current SSH agent operation to finish.");
        return "";
    }
    function continueReason(): string {
        if (!agent.available) return KI18n.i18nc("@info:accessibility", "The existing SSH agent or ssh-add provider is unavailable.");
        if (!consent.checked) return KI18n.i18nc("@info:accessibility", "Review this shared-agent action and confirm before continuing.");
        if (dialog.needsKey && dialog.keyFile.toString().length === 0) return KI18n.i18nc("@info:accessibility", "Choose an identity file for this action.");
        return "";
    }
    SshAgent { id: agent }
    modal: true
    anchors.centerIn: parent
    width: Math.min(parent.width - Kirigami.Units.largeSpacing * 2, Kirigami.Units.gridUnit * 38)
    height: Math.min(parent.height - Kirigami.Units.largeSpacing * 2, Kirigami.Units.gridUnit * 31)
    title: KI18n.i18nc("@title:window", "SSH Key Agent")
    standardButtons: Controls.Dialog.Close
    onAboutToShow: {
        keyFile = "";
        mode.currentIndex = 0;
        lifetime.currentIndex = 1;
        each.checked = false;
        consent.checked = false;
        message = "";
        agent.refresh();
    }
    onClosed: { agent.cancel(); keyFile = ""; consent.checked = false; message = ""; }
    Dialogs.FileDialog {
        id: chooser
        title: KI18n.i18nc("@title:window", "Choose SSH Identity File")
        fileMode: Dialogs.FileDialog.OpenFile
        onAccepted: { dialog.keyFile = selectedFile; consent.checked = false; }
    }
    contentItem: Controls.ScrollView {
        id: scroll
        contentWidth: availableWidth
        ColumnLayout {
            width: scroll.availableWidth
            Controls.Label {
                Layout.fillWidth: true
                text: KI18n.i18nc("@info", "This is your existing session's OpenSSH agent, not a kwiNG password vault. Other apps may share it. Only public fingerprints and comments are listed; no private key or passphrase is read or stored by kwiNG.")
                wrapMode: Text.WordWrap
            }
            RowLayout {
                Layout.fillWidth: true
                Controls.Label {
                    Layout.fillWidth: true
                    text: agent.message
                    wrapMode: Text.WordWrap
                    Accessible.role: Accessible.StatusBar
                    Accessible.name: text
                    onTextChanged: if (visible && this.text.length > 0) Accessible.announce(this.text, Accessible.Polite)
                }
                Controls.Button {
                    text: KI18n.i18nc("@action:button", "Refresh")
                    icon.name: "view-refresh"
                    enabled: agent.available && !agent.busy
                    Accessible.description: enabled ? "" : dialog.refreshReason()
                    onClicked: agent.refresh()
                }
            }
            Controls.BusyIndicator { visible: agent.busy; running: visible; Accessible.name: KI18n.i18nc("@info:accessibility", "SSH agent operation in progress") }
            Repeater {
                model: agent.identities
                delegate: ColumnLayout {
                    required property var modelData
                    Layout.fillWidth: true
                    Controls.Label {
                        Layout.fillWidth: true; font.bold: true; textFormat: Text.PlainText; elide: Text.ElideRight
                        text: modelData.comment || modelData.type
                    }
                    Controls.Label {
                        Layout.fillWidth: true
                        textFormat: Text.PlainText
                        text: modelData.type + " · " + modelData.bits + " · " + modelData.fingerprint
                        wrapMode: Text.WrapAnywhere
                    }
                    Controls.Button {
                        text: KI18n.i18nc("@action:button", "Copy fingerprint")
                        onClicked: dialog.sessionModel.copyDraft(modelData.fingerprint)
                    }
                    Kirigami.Separator { Layout.fillWidth: true }
                }
            }
            Controls.ComboBox {
                id: mode
                Layout.fillWidth: true
                textRole: "label"
                valueRole: "mode"
                model: [
                    {label: KI18n.i18nc("@item", "Add a key to the agent"), mode: "add"},
                    {label: KI18n.i18nc("@item", "Remove a key from the agent"), mode: "remove"},
                    {label: KI18n.i18nc("@item", "Lock this shared agent"), mode: "lock"},
                    {label: KI18n.i18nc("@item", "Unlock this shared agent"), mode: "unlock"}
                ]
                Accessible.name: KI18n.i18nc("@info:accessibility", "SSH agent action")
                onActivated: { consent.checked = false; dialog.keyFile = ""; }
            }
            RowLayout {
                Layout.fillWidth: true
                visible: dialog.needsKey
                Controls.Label {
                    Layout.fillWidth: true
                    text: dialog.keyFile.toString().length ? dialog.keyFile.toString() : KI18n.i18nc("@info:placeholder", "Choose an identity file")
                    textFormat: Text.PlainText
                    wrapMode: Text.WrapAnywhere
                }
                Controls.Button { text: KI18n.i18nc("@action:button", "Choose key…"); onClicked: chooser.open() }
            }
            RowLayout {
                Layout.fillWidth: true
                visible: dialog.operation === "add"
                Controls.Label { text: KI18n.i18nc("@label:listbox", "Agent lifetime") }
                Controls.ComboBox {
                    id: lifetime
                    Layout.fillWidth: true
                    textRole: "label"
                    valueRole: "seconds"
                    model: [
                        {label: KI18n.i18nc("@item", "15 minutes"), seconds: 900},
                        {label: KI18n.i18nc("@item", "1 hour"), seconds: 3600},
                        {label: KI18n.i18nc("@item", "8 hours"), seconds: 28800},
                        {label: KI18n.i18nc("@item", "Agent default"), seconds: 0}
                    ]
                    Accessible.name: KI18n.i18nc("@info:accessibility", "Requested key lifetime")
                    onActivated: consent.checked = false
                }
            }
            Controls.CheckBox {
                id: each
                visible: dialog.operation === "add"
                text: KI18n.i18nc("@option:check", "Require agent confirmation for each use")
                onToggled: consent.checked = false
            }
            Controls.Label {
                Layout.fillWidth: true
                wrapMode: Text.WordWrap
                text: dialog.operation === "lock" ? KI18n.i18nc("@info", "Locking the shared agent may prevent other apps and automated connections from authenticating until it is unlocked.")
                    : dialog.operation === "unlock" ? KI18n.i18nc("@info", "Unlocking affects the shared agent, not the application window.")
                    : dialog.operation === "remove" ? KI18n.i18nc("@info", "Removes the chosen identity from the shared agent, not the key file. Existing clients may lose future authentication.")
                    : KI18n.i18nc("@info", "The installed ssh-add client prompts for any passphrase in a private terminal pane. Lifetime and confirmation depend on agent support.")
            }
            Controls.CheckBox {
                id: consent
                text: KI18n.i18nc("@option:check", "I reviewed this shared-agent action")
            }
            Controls.Button {
                text: KI18n.i18nc("@action:button", "Continue in private terminal…")
                enabled: agent.available && consent.checked && (!dialog.needsKey || dialog.keyFile.toString().length > 0)
                Accessible.description: enabled ? "" : dialog.continueReason()
                onClicked: {
                    if (dialog.sessionModel.openAgentAction(dialog.operation, dialog.keyFile, lifetime.currentValue, each.checked, consent.checked)) dialog.close();
                    else dialog.message = KI18n.i18nc("@info", "Cannot start ssh-add. Check the identity path and provider.")
                }
            }
            Controls.Label {
                Layout.fillWidth: true
                text: dialog.message
                visible: text.length > 0
                wrapMode: Text.WordWrap
                Accessible.role: Accessible.StatusBar
                Accessible.name: text
                onTextChanged: if (visible && this.text.length > 0) Accessible.announce(this.text, Accessible.Polite)
            }
        }
    }
}
