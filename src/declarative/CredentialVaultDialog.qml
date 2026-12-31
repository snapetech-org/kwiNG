// SPDX-FileCopyrightText: 2026 SnapeTech contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL
pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls as Controls
import QtQuick.Layouts
import org.kde.ki18n
import org.kde.kirigami as Kirigami
import io.github.snapetech_org.kwing
import io.github.snapetech_org.kwing.terminal as Terminal

Controls.Dialog {
    id: dialog
    objectName: "credentialVaultDialog"
    required property TabModel sessionModel
    property string targetPane: ""
    property TerminalSession targetSession: null
    property string requestedWatchLabel: ""
    property bool openedByWatch: false
    readonly property bool targetIsCurrent: !!targetSession && sessionModel.currentSession === targetSession
        && sessionModel.currentPaneId() === targetPane
    readonly property string pasteBlocker: {
        const pane = sessionModel.currentSession;
        if (!targetIsCurrent)
            return KI18n.i18nc("@info", "The target changed. Close the vault and reopen it on the intended pane.");
        if (!pane.privatePane) return KI18n.i18nc("@info", "Make this pane private to continue with the reviewed paste.");
        if (pane.state !== Terminal.Session.Running) return KI18n.i18nc("@info", "Start a running terminal process first.");
        if (pane.readOnly) return KI18n.i18nc("@info", "Turn off read-only mode on the target pane.");
        if (pane.alternateScreen) return KI18n.i18nc("@info", "Exit the full-screen program first.");
        return "";
    }
    onPasteBlockerChanged: if (visible && action.currentIndex === 1) review.checked = false
    property string message: ""
    function actionUnavailableReason(): string {
        if (!vault.available) return KI18n.i18nc("@info:accessibility", "The native credential provider is unavailable.");
        if (vault.busy) return KI18n.i18nc("@info:accessibility", "Wait for the current credential operation to finish.");
        if (action.currentIndex === 1 && pasteBlocker) return pasteBlocker;
        if (!review.checked) return KI18n.i18nc("@info:accessibility", "Review the label and action, then confirm before continuing.");
        if (labelField.text.trim().length === 0) return KI18n.i18nc("@info:accessibility", "Enter a credential label.");
        if (action.currentIndex === 0 && secret.text.length === 0) return KI18n.i18nc("@info:accessibility", "Enter a single-line secret to save.");
        return "";
    }
    function openForWatch(label: string): void {
        if (visible) {
            message = KI18n.i18nc("@info", "The credential vault is already open. Review its current target before continuing.");
            return;
        }
        requestedWatchLabel = label;
        openedByWatch = true;
        open();
    }
    CredentialVault { id: vault }
    modal: true
    anchors.centerIn: parent
    width: Math.min(parent.width - Kirigami.Units.largeSpacing * 2, Kirigami.Units.gridUnit * 34)
    title: KI18n.i18nc("@title:window", "Credential Vault")
    standardButtons: Controls.Dialog.Close
    onAboutToShow: {
        const watchLabel = requestedWatchLabel;
        const fromWatch = openedByWatch;
        targetPane = sessionModel.currentPaneId();
        targetSession = sessionModel.currentSession;
        labelField.clear(); secret.clear(); selection.currentIndex = -1;
        action.currentIndex = fromWatch ? 1 : 0; review.checked = false; message = "";
        if (fromWatch && watchLabel.length > 0) {
            const labelIndex = vault.labels.indexOf(watchLabel);
            if (labelIndex >= 0) {
                selection.currentIndex = labelIndex;
                labelField.text = watchLabel;
            } else {
                message = KI18n.i18nc("@info", "No saved credential matches this watch label. Choose a saved credential to continue.");
            }
        }
        openedByWatch = false;
        requestedWatchLabel = "";
    }
    onClosed: {
        vault.discardPaste();
        targetSession = null;
        secret.clear(); labelField.clear(); targetPane = ""; review.checked = false;
        requestedWatchLabel = ""; openedByWatch = false;
    }
    contentItem: ColumnLayout {
        Controls.Label {
            Layout.fillWidth: true
            font.bold: true
            text: vault.provider
        }
        Controls.Label {
            Layout.fillWidth: true
            wrapMode: Text.WordWrap
            text: KI18n.i18nc("@info", "Your desktop's credential store protects saved values and may ask you to unlock it. kwiNG keeps only a local label index; credentials are never included in exports or synchronized. Values are not copied to the clipboard.")
        }
        Kirigami.InlineMessage {
            Layout.fillWidth: true
            visible: !vault.available
            type: Kirigami.MessageType.Warning
            text: KI18n.i18nc("@info", "The native provider is unavailable. On Linux install secret-tool and a running Secret Service provider. No plaintext fallback is used.")
        }
        Controls.ComboBox {
            id: selection
            Layout.fillWidth: true
            model: vault.labels
            enabled: !vault.busy
            displayText: currentIndex < 0 ? KI18n.i18nc("@info:placeholder", "Saved credential labels…") : currentText
            Accessible.name: displayText
            onActivated: { labelField.text = currentText; review.checked = false; message = ""; }
        }
        Controls.TextField {
            id: labelField
            Layout.fillWidth: true
            placeholderText: KI18n.i18nc("@info:placeholder", "Credential label (not a secret)")
            Accessible.name: placeholderText
            maximumLength: 80
            enabled: !vault.busy
            onTextEdited: review.checked = false
        }
        Controls.ComboBox {
            id: action
            Layout.fillWidth: true
            model: [KI18n.i18nc("@item", "Save or replace credential"), KI18n.i18nc("@item", "Paste into private pane"), KI18n.i18nc("@item", "Remove stored credential")]
            Accessible.name: KI18n.i18nc("@info:accessibility", "Credential action")
            enabled: !vault.busy
            onActivated: { review.checked = false; secret.clear(); }
        }
        Controls.TextField {
            id: secret
            Layout.fillWidth: true
            visible: action.currentIndex === 0
            enabled: !vault.busy
            echoMode: TextInput.Password
            inputMethodHints: Qt.ImhSensitiveData | Qt.ImhNoPredictiveText | Qt.ImhHiddenText
            placeholderText: KI18n.i18nc("@info:placeholder", "Secret (single line)")
            Accessible.name: placeholderText
            maximumLength: 1024
            onTextEdited: review.checked = false
        }
        Controls.Label {
            Layout.fillWidth: true
            wrapMode: Text.WordWrap
            text: action.currentIndex === 0 ? KI18n.i18nc("@info", "Saving under an existing label replaces that credential in the OS vault.")
                : action.currentIndex === 1 ? KI18n.i18nc("@info", "Pasting requires a private target pane. The target is fixed at open and rechecked after authentication. The receiving program can still echo or log the value. No Enter is sent.")
                : KI18n.i18nc("@info", "Remove this credential from the OS vault. This does not change any remote account password.")
        }
        Controls.Button {
            visible: action.currentIndex === 1 && !!dialog.targetSession && !dialog.targetSession.privatePane
            enabled: visible && dialog.targetIsCurrent && dialog.targetSession.state === Terminal.Session.Running
                && !dialog.targetSession.readOnly && !dialog.targetSession.alternateScreen
            text: KI18n.i18nc("@action:button", "Make this pane private")
            Accessible.description: enabled ? KI18n.i18nc("@info:accessibility", "Turn on private mode for the fixed target pane so the reviewed vault paste can continue.")
                : dialog.pasteBlocker
            onClicked: {
                dialog.targetSession.privatePane = true;
                review.checked = false;
            }
        }
        Controls.Label {
            Layout.fillWidth: true
            visible: action.currentIndex === 1
            wrapMode: Text.Wrap
            textFormat: Text.PlainText
            text: KI18n.i18nc("@info", "Target pane %1", TextFormatting.escapeBidiControls(dialog.targetSession?.title ?? "")) + " " + dialog.pasteBlocker
            Accessible.role: Accessible.StatusBar
            onTextChanged: if (visible && dialog.opened) Accessible.announce(this.text, Accessible.Polite)
        }
        Controls.CheckBox {
            id: review
            text: KI18n.i18nc("@option:check", "I reviewed the label and action")
            enabled: !vault.busy
        }
        Controls.Button {
            text: action.currentIndex === 0 ? KI18n.i18nc("@action:button", "Save to vault") : action.currentIndex === 1
                ? KI18n.i18nc("@action:button", "Authenticate and paste") : KI18n.i18nc("@action:button", "Remove credential")
            enabled: !dialog.actionUnavailableReason()
            Accessible.description: enabled ? "" : dialog.actionUnavailableReason()
            onClicked: {
                let accepted = false;
                if (action.currentIndex === 0) accepted = vault.store(labelField.text.trim(), secret.text, review.checked);
                else if (action.currentIndex === 1) accepted = vault.paste(labelField.text.trim(), dialog.sessionModel, dialog.targetPane, review.checked);
                else accepted = vault.remove(labelField.text.trim(), review.checked);
                if (accepted) { secret.clear(); review.checked = false; dialog.message = ""; }
                else dialog.message = KI18n.i18nc("@info", "Cannot start the selected action. Check the label, credential, provider, and private target.")
            }
        }
        Controls.BusyIndicator {
            running: vault.busy
            visible: running
            Accessible.name: KI18n.i18nc("@info:accessibility", "Credential vault operation in progress")
        }
        Controls.Label {
            Layout.fillWidth: true
            wrapMode: Text.WordWrap
            text: dialog.message || vault.message
            visible: text.length > 0
            Accessible.role: Accessible.StatusBar
            Accessible.name: text
            onTextChanged: if (visible && this.text.length > 0) Accessible.announce(this.text, Accessible.Polite)
        }
    }
}
