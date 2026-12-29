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
    property var selectedIds: []
    property string message: ""
    property bool remoteBroadcastOptIn: false
    readonly property bool hasSelectedRemote: records.some(record => selectedIds.includes(record.id) && record.remote)
    readonly property bool validInput: inputField.text.length > 0 && inputField.text.length <= 1024 && sessionModel.validDraft(inputField.text)
        && !/[\n\r\t]/.test(inputField.text)

    objectName: "groupInputDialog"
    modal: true
    anchors.centerIn: parent
    width: Math.min(parent.width - Kirigami.Units.largeSpacing * 2, Kirigami.Units.gridUnit * 40)
    height: Math.min(parent.height - Kirigami.Units.largeSpacing * 2, Kirigami.Units.gridUnit * 31)
    title: KI18n.i18nc("@title:window", "Send Text to Selected Panes")

    function refresh(): void {
        selectedIds = [];
        records = sessionModel.inputRecipients();
    }

    onAboutToShow: {
        inputField.clear();
        message = "";
        remoteBroadcastOptIn = false;
        refresh();
    }
    onClosed: {
        sessionModel.stopKeyboardBroadcast();
        submitReview.close();
        broadcastReview.close();
        inputField.clear();
        records = [];
        selectedIds = [];
        remoteBroadcastOptIn = false;
        message = "";
    }

    contentItem: ColumnLayout {
        spacing: Kirigami.Units.smallSpacing
        Controls.Label {
            Layout.fillWidth: true
            wrapMode: Text.WordWrap
            text: KI18n.i18nc("@info", "Select up to 16 local idle shells. No panes are selected automatically. Paste queues text without Enter; Submit opens a second review before sending a command and Enter. Live broadcast is a separate, explicit mode that sends each key immediately to the reviewed recipients. SSH sessions stay unavailable until you opt in and review their exact destinations.")
        }
        Controls.CheckBox {
            objectName: "enableRemoteKeyboardBroadcast"
            Layout.fillWidth: true
            text: KI18n.i18nc("@option:check", "Allow reviewed SSH sessions in live broadcast")
            checked: dialog.remoteBroadcastOptIn
            enabled: !dialog.sessionModel.keyboardBroadcastActive && dialog.records.some(record => record.remoteEligible)
            Accessible.description: KI18n.i18nc("@info:accessibility", "Lets you select SSH destinations for live keyboard broadcast only. Each destination receives a second review before any keys are sent.")
            onToggled: {
                dialog.remoteBroadcastOptIn = checked;
                if (!checked)
                    dialog.selectedIds = dialog.selectedIds.filter(id => !dialog.records.some(record => record.id === id && record.remote));
            }
        }

        RowLayout {
            Layout.fillWidth: true
            Controls.Label {
                Layout.fillWidth: true
                text: KI18n.i18ncp("@info", "%1 pane selected", "%1 panes selected", dialog.selectedIds.length)
            }
            Controls.Button {
                objectName: "startKeyboardBroadcastReviewButton"
                visible: !dialog.sessionModel.keyboardBroadcastActive
                text: KI18n.i18nc("@action:button", "Start Live Broadcast…")
                icon.name: "network-transmit-receive"
                enabled: dialog.selectedIds.length > 0
                onClicked: broadcastReview.open()
            }
            Controls.Button {
                text: KI18n.i18nc("@action:button", "Refresh and Clear Selection")
                enabled: !dialog.sessionModel.keyboardBroadcastActive
                onClicked: dialog.refresh()
            }
        }

        Controls.Frame {
            Layout.fillWidth: true
            visible: dialog.sessionModel.keyboardBroadcastActive

            RowLayout {
                anchors.fill: parent
                Controls.Label {
                    Layout.fillWidth: true
                    wrapMode: Text.WordWrap
                    text: dialog.sessionModel.keyboardBroadcastPaused
                        ? KI18n.i18nc("@info", "Broadcast paused. You can exclude checked recipients before resuming.")
                        : KI18n.i18nc("@info", "Broadcast active. Every key is sent immediately to the checked recipients.")
                    Accessible.role: Accessible.AlertMessage
                }
                Controls.Button {
                    objectName: "pauseKeyboardBroadcastButton"
                    visible: !dialog.sessionModel.keyboardBroadcastPaused
                    text: KI18n.i18nc("@action:button", "Pause")
                    icon.name: "media-playback-pause"
                    onClicked: dialog.sessionModel.pauseKeyboardBroadcast()
                }
                Controls.Button {
                    objectName: "resumeKeyboardBroadcastButton"
                    visible: dialog.sessionModel.keyboardBroadcastPaused
                    text: KI18n.i18nc("@action:button", "Resume")
                    icon.name: "media-playback-start"
                    onClicked: {
                        if (dialog.sessionModel.resumeKeyboardBroadcast()) {
                            dialog.message = KI18n.i18nc("@info", "Broadcast resumed to the remaining reviewed recipients.");
                            inputField.forceActiveFocus();
                        } else {
                            dialog.message = KI18n.i18nc("@info", "A recipient changed. Broadcast stopped; review the recipients again before restarting.");
                        }
                    }
                }
                Controls.Button {
                    objectName: "stopKeyboardBroadcastButton"
                    text: KI18n.i18nc("@action:button", "Stop Broadcast Now")
                    icon.name: "process-stop"
                    highlighted: true
                    onClicked: {
                        dialog.sessionModel.stopKeyboardBroadcast();
                        dialog.message = KI18n.i18nc("@info", "Live keyboard broadcast stopped.");
                        inputField.clear();
                    }
                }
            }
        }

        Controls.ScrollView {
            Layout.fillWidth: true
            Layout.fillHeight: true
            contentWidth: availableWidth
            ListView {
                clip: true
                model: dialog.records
                delegate: Controls.CheckDelegate {
                    id: recipient
                    required property var modelData
                    width: ListView.view.width
                    checked: dialog.selectedIds.includes(modelData.id)
                    enabled: (modelData.eligible || (dialog.remoteBroadcastOptIn && modelData.remoteEligible)) && (!dialog.sessionModel.keyboardBroadcastActive
                             ? (checked || dialog.selectedIds.length < 16)
                             : (dialog.sessionModel.keyboardBroadcastPaused && checked))
                    text: TextFormatting.escapeBidiControls(modelData.label)
                    Accessible.description: modelData.eligible ? modelData.context
                        : modelData.remoteEligible ? KI18n.i18nc("@info:accessibility", "Configured SSH destination. Select only after enabling remote broadcast review.")
                        : KI18n.i18nc("@info", "Not an eligible local idle shell or configured SSH destination")
                    contentItem: ColumnLayout {
                        Controls.Label {
                            Layout.fillWidth: true
                            text: recipient.text
                            textFormat: Text.PlainText
                            elide: Text.ElideRight
                        }
                        Controls.Label {
                            Layout.fillWidth: true
                            text: recipient.modelData.eligible || recipient.modelData.remoteEligible
                                ? TextFormatting.escapeBidiControls(recipient.modelData.context)
                                : KI18n.i18nc("@info", "Not an eligible local idle shell or configured SSH destination")
                            textFormat: Text.PlainText
                            elide: Text.ElideRight
                        }
                    }
                    onToggled: {
                        if (dialog.sessionModel.keyboardBroadcastActive) {
                            if (!checked && dialog.sessionModel.excludeKeyboardBroadcastPane(modelData.id)) {
                                dialog.selectedIds = dialog.selectedIds.filter(id => id !== modelData.id);
                                dialog.message = KI18n.i18nc("@info", "%1 was excluded from this broadcast.", recipient.text);
                            }
                        } else if (checked) {
                            dialog.selectedIds = dialog.selectedIds.concat([modelData.id]);
                        } else {
                            dialog.selectedIds = dialog.selectedIds.filter(id => id !== modelData.id);
                        }
                    }
                }
            }
        }

        Controls.Label {
            Layout.fillWidth: true
            text: KI18n.i18nc("@label:textbox", "Text to paste or command to submit to every selected pane")
            wrapMode: Text.WordWrap
        }
        Controls.TextField {
            id: inputField
            objectName: "groupInputText"
            Layout.fillWidth: true
            maximumLength: 1024
            readOnly: dialog.sessionModel.keyboardBroadcastActive
            placeholderText: dialog.sessionModel.keyboardBroadcastActive
                ? KI18n.i18nc("@info:placeholder", "Type here to broadcast keys immediately")
                : KI18n.i18nc("@info:placeholder", "Single line; Submit sends Enter after review")
            Accessible.name: KI18n.i18nc("@info:accessibility", "Reviewed group input")

            Keys.priority: Keys.BeforeItem
            Keys.onPressed: event => {
                if (!dialog.sessionModel.keyboardBroadcastActive)
                    return;
                if (event.key === Qt.Key_Escape) {
                    dialog.sessionModel.stopKeyboardBroadcast();
                    dialog.message = KI18n.i18nc("@info", "Live keyboard broadcast stopped.");
                    event.accepted = true;
                    return;
                }
                if (dialog.sessionModel.keyboardBroadcastPaused) {
                    event.accepted = true;
                    return;
                }
                const result = dialog.sessionModel.sendKeyboardBroadcastKey(event.key, event.modifiers, event.text);
                if (!result.ok) {
                    dialog.message = result.error;
                    if (result.delivered > 0)
                        dialog.message += KI18n.i18nc("@info", " Some recipients may already have received this key; inspect each pane.");
                } else if (result.stoppedAfterKey) {
                    dialog.message = KI18n.i18nc("@info", "Broadcast stopped after sending this command or shortcut key to all reviewed recipients.");
                    inputField.clear();
                }
                event.accepted = true;
            }
        }
        Controls.Label {
            Layout.fillWidth: true
            wrapMode: Text.WordWrap
            text: KI18n.i18nc("@info", "Review the receiving shells and text. Never use group input for passwords. Foreground process information is best-effort; the receiving shell decides how to handle the paste.")
        }
        Controls.Label {
            Layout.fillWidth: true
            wrapMode: Text.WordWrap
            textFormat: Text.PlainText
            text: dialog.message
            visible: text.length > 0
            Accessible.role: Accessible.StatusBar
            Accessible.name: text
            onTextChanged: function() {
                if (visible && text.length > 0)
                    Accessible.announce(text, Accessible.Polite);
            }
        }
    }

    Controls.Dialog {
        id: submitReview
        objectName: "groupSubmitReview"
        modal: true
        anchors.centerIn: parent
        width: Math.min(parent.width - Kirigami.Units.largeSpacing * 2, Kirigami.Units.gridUnit * 36)
        title: KI18n.i18nc("@title:window", "Review Command Submission")

        contentItem: ColumnLayout {
            spacing: Kirigami.Units.smallSpacing
            Controls.Label {
                Layout.fillWidth: true
                wrapMode: Text.WordWrap
                text: KI18n.i18nc("@info", "This sends the command and then Enter to every listed local shell. It may run immediately. Check the exact text and recipients. A failed or changed target can leave partial results; commands cannot be recalled.")
            }
            Controls.Label {
                Layout.fillWidth: true
                text: KI18n.i18nc("@label", "Command")
            }
            Controls.TextArea {
                objectName: "groupSubmitCommandPreview"
                Layout.fillWidth: true
                readOnly: true
                selectByMouse: true
                wrapMode: TextEdit.Wrap
                text: inputField.text
                textFormat: TextEdit.PlainText
                Accessible.name: KI18n.i18nc("@info:accessibility", "Command to submit")
            }
            Controls.Label {
                Layout.fillWidth: true
                text: KI18n.i18nc("@label", "Recipients")
            }
            Controls.Label {
                objectName: "groupSubmitRecipientsPreview"
                Layout.fillWidth: true
                wrapMode: Text.WordWrap
                textFormat: Text.PlainText
                text: dialog.records.filter(record => dialog.selectedIds.includes(record.id))
                    .map(record => TextFormatting.escapeBidiControls(record.label) + " — "
                         + TextFormatting.escapeBidiControls(record.context) + " [" + record.id.slice(0, 8) + "]").join("\n")
            }
        }

        footer: RowLayout {
            Controls.Button {
                text: KI18n.i18nc("@action:button", "Cancel")
                onClicked: submitReview.close()
            }
            Controls.Button {
                objectName: "groupSubmitConfirmButton"
                text: KI18n.i18ncp("@action:button", "Submit to %1 Pane", "Submit to %1 Panes", dialog.selectedIds.length)
                enabled: dialog.validInput && dialog.selectedIds.length > 0
                onClicked: {
                    const selected = dialog.records.filter(record => dialog.selectedIds.includes(record.id));
                    const result = dialog.sessionModel.submitToPanes(selected, inputField.text);
                    if (result.error.length > 0) {
                        dialog.message = result.error;
                        if (result.accepted > 0 || result.partial > 0)
                            dialog.message += KI18n.i18nc("@info", " Earlier commands may already have been submitted. Inspect every selected shell before retrying.");
                    } else if (result.partial > 0) {
                        dialog.message = KI18n.i18nc("@info", "%1 command(s) submitted; %2 rejected. Text was pasted without Enter into %3 pane(s). Inspect every selected shell before retrying.")
                            .arg(result.accepted).arg(result.failed).arg(result.partial);
                    } else {
                        dialog.message = KI18n.i18nc("@info", "Command submitted to %1 pane(s); %2 rejected.")
                            .arg(result.accepted).arg(result.failed);
                    }
                    if (result.error.length === 0 || result.accepted > 0 || result.partial > 0)
                        inputField.clear();
                    submitReview.close();
                    dialog.refresh();
                }
            }
        }
    }

    footer: Controls.DialogButtonBox {
        Controls.Button {
            text: KI18n.i18nc("@action:button", "Close")
            Controls.DialogButtonBox.buttonRole: Controls.DialogButtonBox.RejectRole
        }
        Controls.Button {
            objectName: "groupPasteButton"
            text: KI18n.i18ncp("@action:button", "Paste to %1 Pane", "Paste to %1 Panes", dialog.selectedIds.length)
            Controls.DialogButtonBox.buttonRole: Controls.DialogButtonBox.ActionRole
            enabled: !dialog.sessionModel.keyboardBroadcastActive && dialog.validInput && dialog.selectedIds.length > 0 && !dialog.hasSelectedRemote
            onClicked: {
                const selected = dialog.records.filter(record => dialog.selectedIds.includes(record.id));
                const result = dialog.sessionModel.pasteToPanes(selected, inputField.text);
                if (result.error.length > 0) {
                    dialog.message = result.error;
                } else {
                    dialog.message = KI18n.i18nc("@info", "Text accepted by %1 pane(s); %2 rejected. No automatic retry or Enter.", result.accepted, result.failed);
                    inputField.clear();
                }
                dialog.refresh();
            }
        }
        Controls.Button {
            objectName: "groupSubmitButton"
            text: KI18n.i18ncp("@action:button", "Review and Submit to %1 Pane…", "Review and Submit to %1 Panes…", dialog.selectedIds.length)
            Controls.DialogButtonBox.buttonRole: Controls.DialogButtonBox.ActionRole
            enabled: !dialog.sessionModel.keyboardBroadcastActive && dialog.validInput && dialog.selectedIds.length > 0 && !dialog.hasSelectedRemote
            onClicked: submitReview.open()
        }
    }

    Controls.Dialog {
        id: broadcastReview
        objectName: "keyboardBroadcastReview"
        modal: true
        anchors.centerIn: parent
        width: Math.min(parent.width - Kirigami.Units.largeSpacing * 2, Kirigami.Units.gridUnit * 36)
        title: KI18n.i18nc("@title:window", "Review Live Keyboard Broadcast")

        contentItem: ColumnLayout {
            spacing: Kirigami.Units.smallSpacing
            Controls.Label {
                Layout.fillWidth: true
                wrapMode: Text.WordWrap
                text: dialog.hasSelectedRemote
                    ? KI18n.i18nc("@info", "Every key will be sent to the configured SSH destinations listed below. This preview does not verify the remote server identity, and remote foreground commands cannot be inspected; a key may answer a password prompt or control a remote program. Enter and control/alt/meta shortcuts are sent once to every listed destination, then stop broadcast. Confirm only destinations you trust, and never broadcast secrets.")
                    : KI18n.i18nc("@info", "Every key, including Enter and control shortcuts, will be sent immediately to each listed local idle shell. A command may run on all recipients. Pause before changing the recipient set; any target drift stops the next key. Never broadcast passwords or secrets.")
            }
            Controls.Label {
                Layout.fillWidth: true
                text: KI18n.i18nc("@label", "Recipients")
            }
            Controls.Label {
                objectName: "keyboardBroadcastRecipientsPreview"
                Layout.fillWidth: true
                wrapMode: Text.WordWrap
                textFormat: Text.PlainText
                text: dialog.records.filter(record => dialog.selectedIds.includes(record.id))
                    .map(record => TextFormatting.escapeBidiControls(record.label) + " — "
                         + TextFormatting.escapeBidiControls(record.context) + " [" + record.id.slice(0, 8) + "]").join("\n")
            }
        }

        footer: RowLayout {
            Controls.Button {
                text: KI18n.i18nc("@action:button", "Cancel")
                onClicked: broadcastReview.close()
            }
            Controls.Button {
                objectName: "confirmKeyboardBroadcastButton"
                text: KI18n.i18ncp("@action:button", "Start to %1 Pane", "Start to %1 Panes", dialog.selectedIds.length)
                highlighted: true
                enabled: dialog.selectedIds.length > 0
                onClicked: {
                    const selected = dialog.records.filter(record => dialog.selectedIds.includes(record.id));
                    const result = dialog.sessionModel.beginKeyboardBroadcast(selected, dialog.hasSelectedRemote);
                    if (result.ok) {
                        dialog.message = KI18n.i18nc("@info", "Live keyboard broadcast started. Press Escape or Stop Broadcast Now to stop.");
                        inputField.clear();
                        inputField.forceActiveFocus();
                        broadcastReview.close();
                    } else {
                        dialog.message = result.error;
                    }
                }
            }
        }
    }
}
