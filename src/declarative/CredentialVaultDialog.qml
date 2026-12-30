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
    objectName: "credentialVaultDialog"
    required property TabModel sessionModel
    property string targetPane: ""
    property string message: ""
    property bool appActive: Qt.application.state === Qt.ApplicationActive
    function actionUnavailableReason(): string {
        if (!vault.available) return KI18n.i18nc("@info:accessibility", "The native credential provider is unavailable.");
        if (vault.busy) return KI18n.i18nc("@info:accessibility", "Wait for the current credential operation to finish.");
        if (!review.checked) return KI18n.i18nc("@info:accessibility", "Review the label and action, then confirm before continuing.");
        if (labelField.text.trim().length === 0) return KI18n.i18nc("@info:accessibility", "Enter a credential label.");
        if (action.currentIndex === 0 && secret.text.length === 0) return KI18n.i18nc("@info:accessibility", "Enter a single-line secret to save.");
        return "";
    }
    function lockSensitiveEntry(): void {
        const hadUnsavedSecret = secret.text.length > 0;
        secret.clear();
        review.checked = false;
        vault.discardPaste();
        if (hadUnsavedSecret) message = KI18n.i18nc("@info", "Unsaved credential input was cleared because kwiNG became inactive.");
    }
    CredentialVault { id: vault }
    modal: true
    onAppActiveChanged: if (!appActive) lockSensitiveEntry()
    anchors.centerIn: parent
    width: Math.min(parent.width - Kirigami.Units.largeSpacing * 2, Kirigami.Units.gridUnit * 34)
    title: KI18n.i18nc("@title:window", "Credential Vault")
    standardButtons: Controls.Dialog.Close
    onAboutToShow: {
        targetPane = sessionModel.currentPaneId();
        labelField.clear(); secret.clear(); selection.currentIndex = -1;
        action.currentIndex = 0; review.checked = false; message = "";
    }
    onClosed: {
        vault.discardPaste();
        secret.clear(); labelField.clear(); targetPane = ""; review.checked = false;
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
            onActivated: { labelField.text = currentText; review.checked = false; }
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
            objectName: "credentialSecretInput"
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
                : action.currentIndex === 1 ? KI18n.i18nc("@info", "Make the target pane private before opening this dialog. The target is fixed at open and rechecked after authentication. The receiving program can still echo or log the value. No Enter is sent.")
                : KI18n.i18nc("@info", "Remove this credential from the OS vault. This does not change any remote account password.")
        }
        Controls.CheckBox {
            id: review
            objectName: "credentialVaultReview"
            text: KI18n.i18nc("@option:check", "I reviewed the label and action")
            enabled: !vault.busy
        }
        Controls.Button {
            text: action.currentIndex === 0 ? KI18n.i18nc("@action:button", "Save to vault") : action.currentIndex === 1
                ? KI18n.i18nc("@action:button", "Authenticate and paste") : KI18n.i18nc("@action:button", "Remove credential")
            enabled: vault.available && !vault.busy && review.checked && labelField.text.trim().length > 0
                && (action.currentIndex !== 0 || secret.text.length > 0)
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
            onTextChanged: if (visible && text.length > 0) Accessible.announce(text, Accessible.Polite)
        }
    }
}
