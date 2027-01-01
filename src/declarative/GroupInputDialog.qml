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
    onOpened: inputField.forceActiveFocus(Qt.PopupFocusReason)

    required property TabModel sessionModel
    property var records: []
    property var selectedIds: []
    property string message: ""
    readonly property bool validInput: inputField.text.length > 0 && inputField.text.length <= 1024 && sessionModel.validDraft(inputField.text)
        && !/[\n\r\t]/.test(inputField.text)
    readonly property var selectedRecords: records.filter(record => selectedIds.includes(record.id))
    readonly property bool validBroadcastSelection: selectedIds.length >= 2 && selectedIds.length <= 16
        && selectedIds.includes(sessionModel.currentPaneId())
        && selectedRecords.length === selectedIds.length && selectedRecords.every(record => record.eligible)

    objectName: "groupInputDialog"
    modal: true
    anchors.centerIn: parent
    width: Math.min(parent.width - Kirigami.Units.largeSpacing * 2, Kirigami.Units.gridUnit * 40)
    height: Math.min(parent.height - Kirigami.Units.largeSpacing * 2, Kirigami.Units.gridUnit * 31)
    title: KI18n.i18nc("@title:window", "Send Text to Selected Panes")

    function refresh(): void {
        records = sessionModel.inputRecipients();
        selectedIds = sessionModel.inputBroadcastActive ? sessionModel.inputBroadcastRecipientIds : [];
    }

    onAboutToShow: {
        if (sessionModel.inputBroadcastActive)
            sessionModel.pauseInputBroadcast();
        inputField.clear();
        message = "";
        refresh();
    }
    onClosed: {
        submitReview.close();
        inputField.clear();
        records = [];
        selectedIds = [];
        message = "";
    }

    contentItem: ColumnLayout {
        spacing: Kirigami.Units.smallSpacing
        Controls.Label {
            Layout.fillWidth: true
            wrapMode: Text.WordWrap
            text: KI18n.i18nc("@info", "Select local idle shells explicitly. Paste queues one line without Enter; Submit opens a second review before sending a command and Enter. Live Broadcast forwards each focused-pane keystroke, including Enter, to every selected pane immediately. Review every recipient first. Private, remote, read-only, buffered, busy and full-screen panes cannot receive group input.")
        }

        RowLayout {
            Layout.fillWidth: true
            Controls.Label {
                Layout.fillWidth: true
                text: KI18n.i18ncp("@info", "%1 pane selected", "%1 panes selected", dialog.selectedIds.length)
                Accessible.role: Accessible.StatusBar
                onTextChanged: if (dialog.opened) Accessible.announce(this.text, Accessible.Polite)
            }
            Controls.Button {
                text: KI18n.i18nc("@action:button", "Refresh and Clear Selection")
                onClicked: dialog.refresh()
            }
        }

        Controls.ScrollView {
            Layout.fillWidth: true
            Layout.fillHeight: true
            contentWidth: availableWidth
            WorkspaceList {
                listName: KI18n.i18nc("@region", "Recipient panes")
                clip: true
                model: dialog.records
                delegate: Controls.CheckDelegate {
                    id: recipient
                    readonly property string reason: !modelData.eligible ? (modelData.reason || KI18n.i18nc("@info", "Not an eligible local idle shell"))
                        : !checked && dialog.selectedIds.length >= 16 ? KI18n.i18nc("@info", "Limit reached. Uncheck another pane first.") : ""
                    required property var modelData
                    width: ListView.view.width
                    checked: dialog.selectedIds.includes(modelData.id)
                    enabled: (modelData.eligible || checked) && (checked || dialog.selectedIds.length < 16)
                    text: TextFormatting.escapeBidiControls(modelData.label)
                    Accessible.description: reason || TextFormatting.escapeBidiControls(modelData.context)
                    contentItem: ColumnLayout {
                        Controls.Label {
                            Layout.fillWidth: true
                            text: recipient.text
                            textFormat: Text.PlainText
                            elide: Text.ElideRight
                        }
                        Controls.Label {
                            Layout.fillWidth: true
                            text: recipient.reason || TextFormatting.escapeBidiControls(recipient.modelData.context)
                            textFormat: Text.PlainText
                            elide: Text.ElideRight
                        }
                    }
                    onToggled: {
                        if (checked)
                            dialog.selectedIds = dialog.selectedIds.concat([modelData.id]);
                        else
                            dialog.selectedIds = dialog.selectedIds.filter(id => id !== modelData.id);
                    }
                }
            }
        }

        Controls.Label {
            Layout.fillWidth: true
            wrapMode: Text.WordWrap
            text: KI18n.i18nc("@info", "Live Broadcast requires the focused pane among at least two selected recipients. Keystrokes are copied as terminal input and can run commands immediately. Pause to edit the list; resume requires every recipient to be idle again.")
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
            placeholderText: KI18n.i18nc("@info:placeholder", "Single line; Submit sends Enter after review")
            Accessible.name: KI18n.i18nc("@info:accessibility", "Reviewed group input")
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
            onTextChanged: if (visible && this.text.length > 0) Accessible.announce(this.text, Accessible.Polite)
        }
        Controls.Button {
            objectName: "groupLiveBroadcastButton"
            text: KI18n.i18nc("@action:button", "Start Live Input Broadcast")
            Layout.fillWidth: true
            enabled: dialog.validBroadcastSelection
            Accessible.description: !dialog.selectedIds.includes(dialog.sessionModel.currentPaneId())
                ? KI18n.i18nc("@info", "Include the focused pane and at least one other eligible pane.")
                : dialog.selectedIds.length < 2 ? KI18n.i18nc("@info", "Select at least two eligible panes.")
                : dialog.selectedRecords.length !== dialog.selectedIds.length || !dialog.selectedRecords.every(record => record.eligible)
                    ? KI18n.i18nc("@info", "Refresh or remove every pane that is no longer eligible.") : ""
            onClicked: {
                if (dialog.sessionModel.startInputBroadcast(dialog.selectedRecords)) {
                    dialog.message = "";
                    dialog.close();
                } else {
                    dialog.message = dialog.sessionModel.inputBroadcastStatus;
                }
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
            enabled: dialog.validInput && dialog.selectedIds.length > 0
            Accessible.description: !dialog.selectedIds.length ? KI18n.i18nc("@info", "Select at least one eligible pane.")
                : !dialog.validInput ? KI18n.i18nc("@info", "Enter one line of text without tabs.") : ""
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
            enabled: dialog.validInput && dialog.selectedIds.length > 0
            onClicked: submitReview.open()
        }
    }
}
