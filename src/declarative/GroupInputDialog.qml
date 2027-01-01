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
    property bool remoteBroadcastAcknowledged: false
    readonly property int oneShotRecipientLimit: 16
    readonly property bool validInput: inputField.text.length > 0 && inputField.text.length <= 1024 && sessionModel.validDraft(inputField.text)
        && !/[\n\r\t]/.test(inputField.text)
    readonly property var selectedRecords: records.filter(record => selectedIds.includes(record.id))
    readonly property bool hasRemoteBroadcastRecipients: selectedRecords.some(record => record.remote)
    readonly property bool validOneShotSelection: selectedIds.length > 0 && selectedIds.length <= oneShotRecipientLimit
        && selectedRecords.length === selectedIds.length && selectedRecords.every(record => record.oneShotEligible)
        && (!hasRemoteBroadcastRecipients || remoteBroadcastAcknowledged)
    readonly property bool validBroadcastSelection: selectedIds.length >= 2 && selectedIds.length <= sessionModel.inputBroadcastRecipientLimit
        && selectedIds.includes(sessionModel.currentPaneId())
        && selectedRecords.length === selectedIds.length && selectedRecords.every(record => record.broadcastEligible)
        && (!hasRemoteBroadcastRecipients || remoteBroadcastAcknowledged)

    objectName: "groupInputDialog"
    modal: true
    anchors.centerIn: parent
    width: Math.min(parent.width - Kirigami.Units.largeSpacing * 2, Kirigami.Units.gridUnit * 40)
    height: Math.min(parent.height - Kirigami.Units.largeSpacing * 2, Kirigami.Units.gridUnit * 31)
    title: KI18n.i18nc("@title:window", "Send Text to Selected Panes")

    function refresh(): void {
        refreshRecipients();
        selectedIds = sessionModel.inputBroadcastActive ? sessionModel.inputBroadcastRecipientIds : [];
        remoteBroadcastAcknowledged = false;
        tabGroupSelector.currentIndex = -1;
    }

    function refreshRecipients(): void {
        records = sessionModel.inputRecipients();
    }

    function selectAllEligibleRecipients(): void {
        refreshRecipients();
        const eligible = records.filter(record => record.broadcastEligible);
        if (eligible.length > sessionModel.inputBroadcastRecipientLimit) {
            message = KI18n.i18nc("@info", "This window has more eligible panes than the live broadcast limit of %1.")
                .arg(sessionModel.inputBroadcastRecipientLimit);
            return;
        }
        selectedIds = eligible.map(record => record.id);
        remoteBroadcastAcknowledged = false;
        message = "";
        tabGroupSelector.currentIndex = -1;
    }

    function selectCurrentTabRecipients(): void {
        refreshRecipients();
        const eligible = records.filter(record => record.broadcastEligible && record.activeInTab
            && record.tabIndex === sessionModel.currentIndex);
        if (eligible.length > sessionModel.inputBroadcastRecipientLimit) {
            message = KI18n.i18nc("@info", "The current tab has more eligible panes than the live broadcast limit of %1.")
                .arg(sessionModel.inputBroadcastRecipientLimit);
            return;
        }
        selectedIds = eligible.map(record => record.id);
        remoteBroadcastAcknowledged = false;
        message = "";
        tabGroupSelector.currentIndex = -1;
    }

    function selectVisibleRecipients(): void {
        refreshRecipients();
        const eligible = records.filter(record => record.broadcastEligible && record.visible);
        if (eligible.length > sessionModel.inputBroadcastRecipientLimit) {
            message = KI18n.i18nc("@info", "There are more visible eligible panes than the live broadcast limit of %1.")
                .arg(sessionModel.inputBroadcastRecipientLimit);
            return;
        }
        selectedIds = eligible.map(record => record.id);
        remoteBroadcastAcknowledged = false;
        message = "";
        tabGroupSelector.currentIndex = -1;
    }

    function selectTabGroup(group: string): void {
        refreshRecipients();
        const sourceId = sessionModel.currentPaneId();
        const eligible = records.filter(record => record.broadcastEligible && (record.tabGroup === group || record.id === sourceId));
        if (eligible.length > sessionModel.inputBroadcastRecipientLimit) {
            message = KI18n.i18nc("@info", "This group and focused pane exceed the live broadcast limit of %1.")
                .arg(sessionModel.inputBroadcastRecipientLimit);
            return;
        }
        selectedIds = eligible.map(record => record.id);
        remoteBroadcastAcknowledged = false;
        message = "";
        tabGroupSelector.currentIndex = -1;
    }

    function loadGroupCommand(command: string): void {
        if (sessionModel.groupCommandHistory.includes(command)) inputField.text = command;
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
            text: KI18n.i18nc("@info", "Select recipients explicitly. Paste queues one line without Enter; Submit opens a second review before sending a command and Enter. Local shells must be idle. Connected interactive SSH shells can receive one-shot or live input after the endpoint and remote-state acknowledgement. Private, read-only, buffered and full-screen panes cannot receive input.")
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

        RowLayout {
            Layout.fillWidth: true
            Controls.Button {
                objectName: "groupInputSelectAllEligible"
                text: KI18n.i18nc("@action:button", "All in Window")
                Accessible.name: KI18n.i18nc("@action:button", "Select All Eligible in This Window")
                onClicked: dialog.selectAllEligibleRecipients()
            }
            Controls.Button {
                objectName: "groupInputSelectCurrentTab"
                text: KI18n.i18nc("@action:button", "Current Tab")
                Accessible.description: KI18n.i18nc("@info", "Select eligible active panes in the current tab, including panes hidden by maximize mode.")
                onClicked: dialog.selectCurrentTabRecipients()
            }
            Controls.Button {
                objectName: "groupInputSelectVisible"
                text: KI18n.i18nc("@action:button", "Visible Panes")
                Accessible.description: KI18n.i18nc("@info", "Select eligible panes currently visible in the active tab layout.")
                onClicked: dialog.selectVisibleRecipients()
            }
        }
        RowLayout {
            Layout.fillWidth: true
            Controls.ComboBox {
                id: tabGroupSelector
                objectName: "groupInputTabGroupSelector"
                Layout.fillWidth: true
                visible: count > 0
                model: dialog.sessionModel.tabGroups()
                currentIndex: -1
                displayText: currentIndex < 0 ? KI18n.i18nc("@info:placeholder", "Select a tab group…") : currentText
                Accessible.name: KI18n.i18nc("@info:accessibility", "Select all eligible members of a tab group and include the focused pane")
                onActivated: index => dialog.selectTabGroup(model[index])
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
                    readonly property string recipientContext: TextFormatting.escapeBidiControls(modelData.remote
                        ? modelData.broadcastContext : modelData.context)
                    readonly property string reason: !modelData.broadcastEligible && !modelData.oneShotEligible
                            ? (modelData.broadcastReason || modelData.oneShotReason || modelData.reason || KI18n.i18nc("@info", "Not an eligible recipient"))
                        : !checked && dialog.selectedIds.length >= dialog.sessionModel.inputBroadcastRecipientLimit
                            ? KI18n.i18nc("@info", "The live broadcast recipient limit is reached. Uncheck another pane first.") : ""
                    required property var modelData
                    width: ListView.view.width
                    checked: dialog.selectedIds.includes(modelData.id)
                    enabled: (modelData.oneShotEligible || modelData.broadcastEligible || checked)
                        && (checked || dialog.selectedIds.length < dialog.sessionModel.inputBroadcastRecipientLimit)
                    text: TextFormatting.escapeBidiControls(modelData.label)
                    Accessible.description: recipientContext + (reason.length > 0 ? " — " + reason : "")
                    contentItem: ColumnLayout {
                        Controls.Label {
                            Layout.fillWidth: true
                            text: recipient.text
                            textFormat: Text.PlainText
                            elide: Text.ElideRight
                        }
                        Controls.Label {
                            Layout.fillWidth: true
                            text: recipient.recipientContext + (recipient.reason.length > 0 ? " — " + recipient.reason : "")
                            textFormat: Text.PlainText
                            elide: Text.ElideRight
                        }
                    }
                    onToggled: {
                        if (checked)
                            dialog.selectedIds = dialog.selectedIds.concat([modelData.id]);
                        else
                            dialog.selectedIds = dialog.selectedIds.filter(id => id !== modelData.id);
                        dialog.remoteBroadcastAcknowledged = false;
                    }
                }
            }
        }

        Controls.Label {
            Layout.fillWidth: true
            wrapMode: Text.WordWrap
            text: KI18n.i18nc("@info", "Live Broadcast requires the focused pane among at least two selected recipients. Keystrokes are copied as terminal input and can run commands immediately. Local recipients pause while a command runs. Remote SSH programs are not visible to kwiNG, so inspect their exact endpoints and foreground state yourself.")
        }
        Controls.CheckBox {
            objectName: "groupRemoteBroadcastAcknowledgement"
            Layout.fillWidth: true
            visible: dialog.hasRemoteBroadcastRecipients
            checked: dialog.remoteBroadcastAcknowledged
            text: KI18n.i18nc("@option:check", "I reviewed every SSH user, resolved host, port and alias. OpenSSH checks host keys by my settings. Remote foreground programs are unknown; pasted text, submitted commands and every live key including Enter will be sent.")
            onToggled: dialog.remoteBroadcastAcknowledged = checked
            Accessible.name: text
        }
        Controls.Label {
            Layout.fillWidth: true
            text: KI18n.i18nc("@label:textbox", "Text to paste or command to submit to every selected shell")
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
        RowLayout {
            Layout.fillWidth: true
            Controls.ComboBox {
                id: commandHistory
                objectName: "groupCommandHistory"
                Layout.fillWidth: true
                visible: count > 0
                model: dialog.sessionModel.groupCommandHistory
                currentIndex: -1
                displayText: currentIndex < 0 ? KI18n.i18nc("@info:placeholder", "Recent group commands…") : currentText
                Accessible.name: KI18n.i18nc("@info:accessibility", "Choose a previously remembered group command")
                onActivated: index => {
                    dialog.loadGroupCommand(model[index]);
                    inputField.forceActiveFocus(Qt.PopupFocusReason);
                }
            }
            Controls.Button {
                objectName: "clearGroupCommandHistory"
                visible: dialog.sessionModel.groupCommandHistory.length > 0
                text: KI18n.i18nc("@action:button", "Clear Recent")
                onClicked: dialog.sessionModel.clearGroupCommandHistory()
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
                : dialog.selectedIds.length > dialog.sessionModel.inputBroadcastRecipientLimit
                    ? KI18n.i18nc("@info", "Select no more than %1 eligible panes.").arg(dialog.sessionModel.inputBroadcastRecipientLimit)
                : dialog.selectedRecords.length !== dialog.selectedIds.length || !dialog.selectedRecords.every(record => record.broadcastEligible)
                    ? KI18n.i18nc("@info", "Refresh or remove every pane that is no longer eligible.")
                : dialog.hasRemoteBroadcastRecipients && !dialog.remoteBroadcastAcknowledged
                    ? KI18n.i18nc("@info", "Review the SSH endpoints and acknowledge that remote foreground programs cannot be inspected.") : ""
            onClicked: {
                if (dialog.sessionModel.startInputBroadcast(dialog.selectedRecords, dialog.remoteBroadcastAcknowledged)) {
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
        onOpened: rememberGroupCommand.checked = false

        contentItem: ColumnLayout {
            spacing: Kirigami.Units.smallSpacing
            Controls.Label {
                Layout.fillWidth: true
                wrapMode: Text.WordWrap
                text: KI18n.i18nc("@info", "This sends the exact command and then Enter to every listed local or SSH shell. It may run immediately. Check the text and endpoints. Remote foreground programs are unknown. A failed or changed target can leave partial results; commands cannot be recalled.")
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
                         + TextFormatting.escapeBidiControls(record.remote ? record.broadcastContext : record.context)
                         + " [" + record.id.slice(0, 8) + "]").join("\n")
            }
            Controls.CheckBox {
                id: rememberGroupCommand
                objectName: "rememberGroupCommand"
                Layout.fillWidth: true
                text: KI18n.i18nc("@option:check", "Remember this command in this window until it exits")
                Accessible.description: KI18n.i18nc("@info", "Off by default. This stores only confirmed group submissions in memory for this window. Clear Recent removes them.")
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
                enabled: dialog.validInput && dialog.validOneShotSelection
                Accessible.description: dialog.selectedIds.length > dialog.oneShotRecipientLimit
                    ? KI18n.i18nc("@info", "One-shot command submission supports up to 16 shells. Remove recipients first.")
                : dialog.hasRemoteBroadcastRecipients && !dialog.remoteBroadcastAcknowledged
                    ? KI18n.i18nc("@info", "Review the SSH endpoints and acknowledge that remote foreground programs cannot be inspected.") : ""
                onClicked: {
                    const selected = dialog.records.filter(record => dialog.selectedIds.includes(record.id));
                    const command = inputField.text;
                    const result = dialog.sessionModel.submitToPanes(selected, command, dialog.remoteBroadcastAcknowledged);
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
                    if (rememberGroupCommand.checked && result.accepted > 0)
                        dialog.sessionModel.addGroupCommandToHistory(command);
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
            enabled: dialog.validInput && dialog.validOneShotSelection
            Accessible.description: !dialog.selectedIds.length ? KI18n.i18nc("@info", "Select at least one eligible pane.")
                : dialog.selectedIds.length > dialog.oneShotRecipientLimit
                    ? KI18n.i18nc("@info", "One-shot paste supports up to 16 shells. Remove recipients first.")
                : dialog.hasRemoteBroadcastRecipients && !dialog.remoteBroadcastAcknowledged
                    ? KI18n.i18nc("@info", "Review the SSH endpoints and acknowledge that remote foreground programs cannot be inspected.")
                : !dialog.validInput ? KI18n.i18nc("@info", "Enter one line of text without tabs.") : ""
            onClicked: {
                const selected = dialog.records.filter(record => dialog.selectedIds.includes(record.id));
                const result = dialog.sessionModel.pasteToPanes(selected, inputField.text, dialog.remoteBroadcastAcknowledged);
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
            enabled: dialog.validInput && dialog.validOneShotSelection
            Accessible.description: dialog.selectedIds.length > dialog.oneShotRecipientLimit
                ? KI18n.i18nc("@info", "One-shot command submission supports up to 16 shells. Remove recipients first.")
            : dialog.hasRemoteBroadcastRecipients && !dialog.remoteBroadcastAcknowledged
                ? KI18n.i18nc("@info", "Review the SSH endpoints and acknowledge that remote foreground programs cannot be inspected.") : ""
            onClicked: submitReview.open()
        }
    }
}
