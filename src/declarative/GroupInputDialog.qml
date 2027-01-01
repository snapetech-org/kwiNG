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
    onOpened: inputField.forceActiveFocus(Qt.PopupFocusReason)

    required property TabModel sessionModel
    property var records: []
    property var selectedIds: []
    property var recipientSetImportPreview: ({})
    property string recipientSetExportName: ""
    property string message: ""
    property bool remoteBroadcastAcknowledged: false
    readonly property int oneShotRecipientLimit: 16
    readonly property bool validInput: inputField.text.length > 0 && inputField.text.length <= 1024 && sessionModel.validDraft(inputField.text)
        && !/[\n\r\t]/.test(inputField.text)
    readonly property var selectedRecords: records.filter(record => selectedIds.includes(record.id))
    readonly property bool hasRemoteBroadcastRecipients: selectedRecords.some(record => record.remote)
    readonly property bool validSavedRecipientSelection: selectedIds.length > 0
        && selectedIds.length <= sessionModel.inputBroadcastRecipientLimit
        && selectedRecords.length === selectedIds.length && selectedRecords.every(record => record.broadcastEligible)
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

    function loadRecipientSet(name: string): bool {
        refreshRecipients();
        const saved = sessionModel.savedInputRecipientSets.find(set => set.name === name);
        if (!saved) return false;
        let resolvedIds = saved.recipientIds ? saved.recipientIds.slice() : [];
        let unavailable = resolvedIds.filter(id => !records.some(record => record.id === id && record.broadcastEligible));
        if (saved.persistent || resolvedIds.length === 0) {
            resolvedIds = [];
            unavailable = [];
            for (const targetKey of (saved.targetKeys || [])) {
                const matches = records.filter(record => record.targetKey === targetKey && record.broadcastEligible);
                if (matches.length !== 1) {
                    unavailable.push(targetKey);
                    continue;
                }
                resolvedIds.push(matches[0].id);
            }
        }
        if (unavailable.length > 0) {
            selectedIds = [];
            remoteBroadcastAcknowledged = false;
            message = KI18n.i18nc("@info", "This saved set has %1 pane(s) with a changed or ambiguous identity. Choose current recipients and replace the set, or forget it.")
                .arg(unavailable.length);
            return false;
        }
        selectedIds = resolvedIds;
        remoteBroadcastAcknowledged = false;
        message = "";
        tabGroupSelector.currentIndex = -1;
        return true;
    }

    function importRecipientSet(name: string, targetKeys: var, persistAcrossRestarts: bool): bool {
        if (!sessionModel.importInputRecipientSet(name, targetKeys, persistAcrossRestarts)) {
            message = KI18n.i18nc("@info", "The recipient set could not be imported. Check the name, capacity and saved target identities.");
            return false;
        }
        recipientSetSelector.currentIndex = -1;
        message = persistAcrossRestarts
            ? KI18n.i18nc("@info", "Imported the set on this device. Load it and review the resolved recipients before sending input.")
            : KI18n.i18nc("@info", "Imported the set into this window. Load it and review the resolved recipients before sending input.");
        return true;
    }

    function forgetSelectedRecipientSet(): void {
        if (recipientSetSelector.currentIndex < 0) return;
        const saved = sessionModel.savedInputRecipientSets[recipientSetSelector.currentIndex];
        if (!saved) return;
        if (sessionModel.removeInputRecipientSet(saved.name)) {
            recipientSetSelector.currentIndex = -1;
            message = KI18n.i18nc("@info", "Forgot the saved recipient set.");
        }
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
        saveRecipientSetReview.close();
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
        RowLayout {
            Layout.fillWidth: true
            Controls.ComboBox {
                id: recipientSetSelector
                objectName: "groupInputRecipientSetSelector"
                Layout.fillWidth: true
                visible: count > 0
                textRole: "name"
                model: dialog.sessionModel.savedInputRecipientSets
                currentIndex: -1
                displayText: currentIndex < 0 ? KI18n.i18nc("@info:placeholder", "Saved recipient sets…") : currentText
                Accessible.name: KI18n.i18nc("@info:accessibility", "Load a saved recipient set for review")
                onActivated: index => dialog.loadRecipientSet(model[index].name)
            }
            Controls.Button {
                objectName: "saveInputRecipientSet"
                text: KI18n.i18nc("@action:button", "Save Set…")
                enabled: dialog.validSavedRecipientSelection
                onClicked: saveRecipientSetReview.open()
            }
            Controls.Button {
                objectName: "forgetInputRecipientSet"
                text: KI18n.i18nc("@action:button", "Forget Set")
                enabled: recipientSetSelector.currentIndex >= 0
                onClicked: dialog.forgetSelectedRecipientSet()
            }
        }
        RowLayout {
            Layout.fillWidth: true
            Controls.Label {
                Layout.fillWidth: true
                text: KI18n.i18nc("@label", "Move a recipient set between installs")
            }
            Controls.Button {
                objectName: "exportInputRecipientSet"
                text: KI18n.i18nc("@action:button", "Export…")
                Accessible.description: KI18n.i18nc("@info", "Export files can contain SSH host names, aliases and pane placement.")
                enabled: recipientSetSelector.currentIndex >= 0
                onClicked: {
                    const saved = dialog.sessionModel.savedInputRecipientSets[recipientSetSelector.currentIndex];
                    if (!saved) return;
                    dialog.recipientSetExportName = saved.name;
                    exportRecipientSetFile.open();
                }
            }
            Controls.Button {
                objectName: "importInputRecipientSet"
                text: KI18n.i18nc("@action:button", "Import…")
                onClicked: importRecipientSetFile.open()
            }
        }
        Controls.Label {
            Layout.fillWidth: true
            wrapMode: Text.WordWrap
            text: KI18n.i18nc("@info", "Imported and exported files can contain SSH host names, aliases and pane placement.")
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
                onClicked: {
                    if (!dialog.sessionModel.clearGroupCommandHistory())
                        dialog.message = KI18n.i18nc("@info", "Couldn't clear saved group commands on this device.");
                    else
                        dialog.message = "";
                }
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
        onOpened: {
            rememberGroupCommand.checked = false;
            rememberGroupCommandAcrossRestarts.checked = false;
        }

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
            Controls.CheckBox {
                id: rememberGroupCommandAcrossRestarts
                objectName: "rememberGroupCommandAcrossRestarts"
                Layout.fillWidth: true
                text: KI18n.i18nc("@option:check", "Keep this command on this device after restart")
                Accessible.description: KI18n.i18nc("@info", "Off by default. Saves the exact command locally in a separate history of up to 20 entries. Command text may contain secrets. Clear Recent removes saved entries.")
            }
            Controls.Label {
                Layout.fillWidth: true
                wrapMode: Text.WordWrap
                text: KI18n.i18nc("@info", "Saved command text stays on this device. Leave this off for commands containing secrets.")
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
                    if ((rememberGroupCommand.checked || rememberGroupCommandAcrossRestarts.checked) && result.accepted > 0) {
                        const stored = dialog.sessionModel.addGroupCommandToHistory(command, rememberGroupCommandAcrossRestarts.checked);
                        if (!stored && rememberGroupCommandAcrossRestarts.checked)
                            dialog.message = KI18n.i18nc("@info", "The command was submitted, but couldn't be saved on this device.");
                    }
                    if (result.error.length === 0 || result.accepted > 0 || result.partial > 0)
                        inputField.clear();
                    submitReview.close();
                    dialog.refresh();
                }
            }
        }
    }

    Dialogs.FileDialog {
        id: exportRecipientSetFile
        objectName: "exportInputRecipientSetFileDialog"
        title: KI18n.i18nc("@title:window", "Export Recipient Set")
        fileMode: Dialogs.FileDialog.SaveFile
        nameFilters: [KI18n.i18nc("@item:inlistbox", "kwiNG recipient set (*.json)")]
        defaultSuffix: "json"
        onAccepted: {
            if (dialog.sessionModel.exportInputRecipientSet(dialog.recipientSetExportName, selectedFile)) {
                dialog.message = KI18n.i18nc("@info", "Exported the recipient identities. Review targets again before sending input.");
            } else {
                dialog.message = KI18n.i18nc("@info", "The recipient set could not be exported to that file.");
            }
            dialog.recipientSetExportName = "";
        }
        onRejected: dialog.recipientSetExportName = ""
    }

    Dialogs.FileDialog {
        id: importRecipientSetFile
        objectName: "importInputRecipientSetFileDialog"
        title: KI18n.i18nc("@title:window", "Choose Recipient Set to Import")
        fileMode: Dialogs.FileDialog.OpenFile
        nameFilters: [KI18n.i18nc("@item:inlistbox", "kwiNG recipient set (*.json)")]
        onAccepted: {
            const preview = dialog.sessionModel.previewInputRecipientSetImport(selectedFile);
            if (!preview.valid) {
                dialog.message = KI18n.i18nc("@info", "This file is not a valid kwiNG recipient set.");
                return;
            }
            dialog.recipientSetImportPreview = preview;
            importedRecipientSetName.text = preview.name;
            rememberImportedRecipientSetAcrossRestarts.checked = false;
            importRecipientSetReview.open();
        }
    }

    Controls.Dialog {
        id: importRecipientSetReview
        objectName: "importInputRecipientSetReview"
        modal: true
        anchors.centerIn: parent
        width: Math.min(parent.width - Kirigami.Units.largeSpacing * 2, Kirigami.Units.gridUnit * 36)
        title: KI18n.i18nc("@title:window", "Review Recipient Set Import")
        onClosed: dialog.recipientSetImportPreview = ({})

        contentItem: ColumnLayout {
            spacing: Kirigami.Units.smallSpacing
            Controls.Label {
                Layout.fillWidth: true
                wrapMode: Text.WordWrap
                text: KI18n.i18nc("@info", "Import adds pane identities only. It never sends input. Review each position and SSH route, then review the resolved recipients again before use.")
            }
            Controls.TextField {
                id: importedRecipientSetName
                objectName: "importedRecipientSetName"
                Layout.fillWidth: true
                maximumLength: 40
                Accessible.name: KI18n.i18nc("@info:accessibility", "Imported recipient set name")
            }
            Controls.ScrollView {
                id: recipientSetImportPreviewScroll
                objectName: "importedRecipientSetTargetPreviewScroll"
                Layout.fillWidth: true
                Layout.fillHeight: true
                Layout.preferredHeight: Kirigami.Units.gridUnit * 12
                contentWidth: availableWidth
                Controls.Label {
                    objectName: "importedRecipientSetTargetPreview"
                    width: recipientSetImportPreviewScroll.availableWidth
                    wrapMode: Text.WordWrap
                    textFormat: Text.PlainText
                    text: (dialog.recipientSetImportPreview.targetSummaries || [])
                        .map(summary => TextFormatting.escapeBidiControls(summary)).join("\n")
                }
            }
            Controls.Label {
                Layout.fillWidth: true
                wrapMode: Text.WordWrap
                text: KI18n.i18nc("@info", "The file can contain SSH host names, aliases and pane placement. Import stores no commands or session output.")
            }
            Controls.CheckBox {
                id: rememberImportedRecipientSetAcrossRestarts
                objectName: "rememberImportedRecipientSetAcrossRestarts"
                Layout.fillWidth: true
                text: KI18n.i18nc("@option:check", "Keep this set on this device after restart")
                Accessible.description: KI18n.i18nc("@info", "Off by default. Saves the imported target identities in local app settings.")
            }
        }

        footer: RowLayout {
            Controls.Button {
                text: KI18n.i18nc("@action:button", "Cancel")
                onClicked: importRecipientSetReview.close()
            }
            Controls.Button {
                objectName: "acceptInputRecipientSetImport"
                text: KI18n.i18nc("@action:button", "Import Set")
                enabled: importedRecipientSetName.text.trim().length > 0 && dialog.recipientSetImportPreview.valid
                onClicked: {
                    if (dialog.importRecipientSet(importedRecipientSetName.text.trim(),
                                                  dialog.recipientSetImportPreview.targetKeys,
                                                  rememberImportedRecipientSetAcrossRestarts.checked)) {
                        importRecipientSetReview.close();
                    }
                }
            }
        }
    }

    Controls.Dialog {
        id: saveRecipientSetReview
        objectName: "saveInputRecipientSetReview"
        modal: true
        anchors.centerIn: parent
        width: Math.min(parent.width - Kirigami.Units.largeSpacing * 2, Kirigami.Units.gridUnit * 36)
        title: KI18n.i18nc("@title:window", "Save Recipient Set")
        onOpened: {
            recipientSetName.clear();
            rememberRecipientSetAcrossRestarts.checked = false;
        }

        contentItem: ColumnLayout {
            spacing: Kirigami.Units.smallSpacing
            Controls.Label {
                Layout.fillWidth: true
                wrapMode: Text.WordWrap
                text: KI18n.i18nc("@info", "Save up to 20 named pane sets for reuse. Saving never sends input. Reuse checks each current pane against its saved workspace position and route, then requires a fresh review and SSH acknowledgement.")
            }
            Controls.Label {
                Layout.fillWidth: true
                text: KI18n.i18nc("@label:textbox", "Recipient set name")
            }
            Controls.TextField {
                id: recipientSetName
                objectName: "inputRecipientSetName"
                Layout.fillWidth: true
                maximumLength: 40
                Accessible.name: KI18n.i18nc("@info:accessibility", "Name for this saved recipient set")
            }
            Controls.Label {
                Layout.fillWidth: true
                text: KI18n.i18ncp("@label", "%1 selected pane", "%1 selected panes", dialog.selectedIds.length)
            }
            Controls.Label {
                objectName: "inputRecipientSetPreview"
                Layout.fillWidth: true
                wrapMode: Text.WordWrap
                textFormat: Text.PlainText
                text: dialog.selectedRecords.map(record => TextFormatting.escapeBidiControls(record.label) + " — "
                    + TextFormatting.escapeBidiControls(record.remote ? record.broadcastContext : record.context)
                    + " [" + record.id.slice(0, 8) + "]").join("\n")
            }
            Controls.CheckBox {
                id: rememberRecipientSetAcrossRestarts
                objectName: "rememberRecipientSetAcrossRestarts"
                Layout.fillWidth: true
                text: KI18n.i18nc("@option:check", "Keep this set on this device after restart")
                Accessible.description: KI18n.i18nc("@info", "Off by default. Saves the exact pane positions and route identities locally. It only preselects panes that still match and never sends input.")
            }
            Controls.Label {
                Layout.fillWidth: true
                wrapMode: Text.WordWrap
                text: KI18n.i18nc("@info", "Saved sets can contain SSH host names and pane placement. Leave this off if you do not want those details stored locally.")
            }
        }

        footer: RowLayout {
            Controls.Button {
                text: KI18n.i18nc("@action:button", "Cancel")
                onClicked: saveRecipientSetReview.close()
            }
            Controls.Button {
                objectName: "saveInputRecipientSetConfirm"
                text: KI18n.i18nc("@action:button", "Save or Replace Set")
                enabled: recipientSetName.text.trim().length > 0 && dialog.validSavedRecipientSelection
                onClicked: {
                    const ids = dialog.selectedRecords.map(record => record.id);
                    if (dialog.sessionModel.saveInputRecipientSet(recipientSetName.text, ids, rememberRecipientSetAcrossRestarts.checked)) {
                        recipientSetSelector.currentIndex = -1;
                        dialog.message = rememberRecipientSetAcrossRestarts.checked
                            ? KI18n.i18nc("@info", "Saved the set on this device. Review the resolved recipients again before sending input.")
                            : KI18n.i18nc("@info", "Saved the recipient set in this window. Review it again before sending input.");
                        saveRecipientSetReview.close();
                    } else {
                        dialog.message = KI18n.i18nc("@info", "The recipient set could not be saved. Check the name and selected panes; keep the device option checked when replacing a saved device set.");
                    }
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
