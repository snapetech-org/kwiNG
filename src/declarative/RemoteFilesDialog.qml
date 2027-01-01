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
    objectName: "remoteFilesDialog"
    required property RemoteFiles browser
    readonly property bool dirty: editDialog.visible && (editDialog.saving || draft.text !== browser.previewText
        || (!replace.checked && newName.text !== browser.previewName + ".edited"))
    function reviewClose(): void {
        editDialog.feedback = KI18n.i18nc("@info", "Finish saving or discard the remote draft before closing this window.");
        draft.forceActiveFocus(Qt.OtherFocusReason);
    }
    readonly property string helpTopic: editDialog.visible ? "remote-edit" : "remoteFilesAction"
    required property TabModel sessionModel
    property var selected: null
    property var selectedConnection: null
    property string downloadName: ""
    property bool downloadTree: false
    property bool confirmDisconnect: false
    property string checkpointId: ""
    property string restoreName: ""
    Timer {
        id: applyFilter
        interval: 350
        onTriggered: if (dialog.connected) dialog.showPage("", false)
    }
    Connections {
        target: dialog.browser
        function onChanged(): void {
            if (dialog.browser.listing || !dialog.restoreName.length) return;
            const rows = dialog.browser.entries;
            const index = rows.findIndex(item => item.name === dialog.restoreName);
            dialog.restoreName = "";
            if (index >= 0) {
                dialog.selected = rows[index];
                remoteList.currentIndex = index;
                remoteList.positionViewAtIndex(index, ListView.Contain);
            }
        }
    }
    function showPage(cursor: string, previous: bool): void {
        applyFilter.stop();
        restoreName = "";
        selected = null;
        browser.listPage(filter.text, hidden.checked, cursor, previous);
    }
    function leaveFolder(): void {
        applyFilter.stop();
        pager.remember();
        filter.clear();
        hidden.checked = false;
        restoreName = "";
    }

    readonly property bool connected: browser.endpoint.length > 0
    modal: true
    anchors.centerIn: parent
    width: Math.min(parent.width - Kirigami.Units.largeSpacing * 2, Kirigami.Units.gridUnit * 49)
    height: Math.min(parent.height - Kirigami.Units.largeSpacing * 2, Kirigami.Units.gridUnit * 36)
    title: KI18n.i18nc("@title:window", "Remote Files (SFTP)")
    standardButtons: Controls.Dialog.Close
    onAboutToShow: {
        selected = null;
        selectedConnection = null;
        filter.text = browser.page.filter;
        hidden.checked = browser.page.hidden;
        connection.currentIndex = -1;
        connection.model = sessionModel.sshHosts();
        confirmDisconnect = false;
        remotePath.text = connected ? browser.path : "/";
        pages.currentIndex = browser.queue.length > 0 ? 1 : 0;
    }
    onClosed: {
        applyFilter.stop();
        restoreName = "";
        pager.clear();
        filter.clear();
        selected = null;
        selectedConnection = null;
        downloadName = "";
        confirmDisconnect = false;
        browser.cancelPreview();
    }
    function navigate(path: string): void {
        if (path !== browser.path) leaveFolder();
        else if (applyFilter.running) { showPage("", false); return; }
        selected = null;
        browser.navigate(path);
        remotePath.text = browser.path;
    }
    function openSelected(): void {
        if (!selected) return;
        if (selected.directory && !selected.link) {
            leaveFolder();
            browser.openFolder(selected.name);
            selected = null;
            remotePath.text = browser.path;
        } else if (selected.file) browser.preview(selected.name);
    }
    function transferState(state: string): string {
        switch (state) {
        case "queued": return KI18n.i18nc("@info:status", "Queued");
        case "checking": return KI18n.i18nc("@info:status", "Checking");
        case "transferring": return KI18n.i18nc("@info:status", "Transferring");
        case "complete": return KI18n.i18nc("@info:status", "Complete");
        case "failed": return KI18n.i18nc("@info:status", "Failed");
        case "cancelled": return KI18n.i18nc("@info:status", "Cancelled");
        }
        return state;
    }
    Dialogs.FileDialog {
        id: saveCheckpoint
        title: KI18n.i18nc("@title:window", "Save private transfer checkpoint (includes paths)")
        fileMode: Dialogs.FileDialog.SaveFile
        nameFilters: ["kwiNG checkpoint (*.kwing-resume.json)"]
        defaultSuffix: "kwing-resume.json"
        onAccepted: { dialog.browser.saveResumeCheckpoint(dialog.checkpointId, selectedFile); dialog.checkpointId = ""; }
        onRejected: dialog.checkpointId = ""
    }
    Dialogs.FileDialog {
        id: restoreCheckpoint
        title: KI18n.i18nc("@title:window", "Restore a checkpoint from this SSH endpoint")
        fileMode: Dialogs.FileDialog.OpenFile
        nameFilters: ["kwiNG checkpoint (*.kwing-resume.json)"]
        onAccepted: { if (dialog.browser.restoreResumeCheckpoint(selectedFile)) pages.currentIndex=1; }
    }
    Dialogs.FileDialog {
        id: uploadFile
        title: KI18n.i18nc("@title:window", "Choose Local File to Queue for Upload")
        fileMode: Dialogs.FileDialog.OpenFile
        onAccepted: { if (dialog.browser.queueUpload(selectedFile)) pages.currentIndex = 1; }
    }
    Dialogs.FolderDialog {
        id: downloadFolder
        title: KI18n.i18nc("@title:window", "Choose Local Download Directory")
        onAccepted: {
            if (dialog.downloadTree ? dialog.browser.queueDownloadTree(dialog.downloadName, selectedFolder)
                                    : dialog.browser.queueDownload(dialog.downloadName, selectedFolder)) pages.currentIndex = 1;
            dialog.downloadName = "";
        }
        onRejected: dialog.downloadName = ""
    }
    Dialogs.FolderDialog {
        id: uploadTree
        title: KI18n.i18nc("@title:window", "Choose a new folder tree to upload")
        onAccepted: { if (dialog.browser.queueUploadTree(selectedFolder)) pages.currentIndex = 1; }
    }
    Controls.Dialog {
        id: discardQueue
        modal: true; anchors.centerIn: parent
        title: KI18n.i18nc("@title:window", "Discard saved queue?")
        standardButtons: Controls.Dialog.Cancel | Controls.Dialog.Discard
        Controls.Label {
            width: Math.min(dialog.width - 48, 420); wrapMode: Text.WordWrap
            text: KI18n.i18nc("@info", "This removes the damaged local queue record, not existing partial files. Recreate the transfer plan manually.")
        }
        onDiscarded: { dialog.browser.discardSavedQueue(true); close(); }
    }

    Controls.Dialog {
        id: editDialog
        objectName: "remoteTextReview"
        property bool saving: false
        property bool discarding: false
        property bool failed: false
        property bool comparing: false
        property bool hasSnapshot: false
        property bool serverChanged: false
        property bool confirmLoad: false
        property string snapshot: ""
        function clearComparison(): void {
            dialog.browser.cancelComparison();
            hasSnapshot = false;
            comparing = false;
            snapshot = "";
            confirmLoad = false;
        }
        function compare(): void {
            cancelDiscard();
            saveApproved.checked = false;
            comparing = true;
            if (!dialog.browser.compareText()) {
                comparing = false;
                feedback = dialog.browser.message;
            }
        }
        function loadSnapshot(): void {
            if (!confirmLoad) {
                confirmLoad = true;
                feedback = KI18n.i18nc("@info", "Loading the reviewed server version discards your draft. Press Escape to keep editing.");
                return;
            }
            if (!dialog.browser.loadComparison()) {
                clearComparison();
                feedback = KI18n.i18nc("@info", "Compare again before reloading. Your draft is unchanged.");
                return;
            }
            draft.text = dialog.browser.previewText;
            clearComparison();
            serverChanged = false;
            replace.checked = false;
            saveApproved.checked = false;
            failed = false;
            feedback = dialog.browser.message;
            draft.forceActiveFocus(Qt.OtherFocusReason);
        }
        property string feedback: ""
        function cancelDiscard(): void {
            if (discarding || confirmLoad) feedback = "";
            discarding = false;
            confirmLoad = false;
        }
        function requestDiscard(): void {
            if (saving) return;
            cancelDiscard();
            clearComparison();
            if (!dialog.dirty) {
                reject();
                return;
            }
            discarding = true;
            saveApproved.checked = false;
            feedback = KI18n.i18nc("@info", "Confirm to discard the unsaved draft. Press Escape to keep editing.");
            discardDraft.forceActiveFocus(Qt.OtherFocusReason);
        }
        Shortcut {
            sequence: "Escape"
            enabled: editDialog.opened && !editDialog.saving
            onActivated: {
                if (editDialog.comparing || editDialog.hasSnapshot) {
                    editDialog.clearComparison();
                    editDialog.feedback = "";
                    draft.forceActiveFocus(Qt.OtherFocusReason);
                } else if (editDialog.discarding) {
                    editDialog.cancelDiscard();
                    draft.forceActiveFocus(Qt.OtherFocusReason);
                } else editDialog.requestDiscard();
            }
        }
        onOpened: draft.forceActiveFocus(Qt.PopupFocusReason)
        onClosed: {
            clearComparison();
            serverChanged = false;
            draft.clear();
            feedback = "";
            discarding = false;
            failed = false;
        }
        Connections {
            target: dialog.browser
            function onComparisonFinished(ok: bool, text: string, different: bool, detail: string): void {
                if (!editDialog.comparing) return;
                editDialog.comparing = false;
                editDialog.feedback = detail;
                if (ok) {
                    editDialog.snapshot = text;
                    editDialog.hasSnapshot = true;
                    editDialog.serverChanged = different;
                    remoteSource.currentIndex = 0;
                    remoteSource.forceActiveFocus(Qt.OtherFocusReason);
                } else draft.forceActiveFocus(Qt.OtherFocusReason);
            }
            function onEditFinished(saved: bool, detail: string): void {
                if (!editDialog.saving) return;
                editDialog.saving = false;
                if (saved) {
                    dialog.selected = null;
                    editDialog.accept();
                    return;
                }
                editDialog.failed = true;
                saveApproved.checked = false;
                editDialog.feedback = detail;
                draft.forceActiveFocus(Qt.OtherFocusReason);
            }
        }
        modal: true
        anchors.centerIn: parent
        width: Math.min(dialog.width - 32, 680)
        height: Math.min(dialog.height - 32, 620)
        title: KI18n.i18nc("@title:window", "Review remote text edit")
        closePolicy: Controls.Popup.NoAutoClose
        onAboutToShow: {
            draft.text = dialog.browser.previewText;
            newName.text = dialog.browser.previewName + ".edited";
            replace.checked = false;
            saveApproved.checked = false;
        }
        contentItem: Controls.ScrollView {
            id: editScroll
            clip: true
            contentWidth: availableWidth
            ColumnLayout {
                width: editScroll.availableWidth
                height: Math.max(implicitHeight, editScroll.availableHeight)
                Controls.Label {
                    Layout.fillWidth: true
                    text: dialog.browser.endpoint + dialog.browser.path + "/" + dialog.browser.previewName
                    textFormat: Text.PlainText; wrapMode: Text.WrapAnywhere
                }
                GridLayout {
                    Layout.fillWidth: true
                    columns: width > Kirigami.Units.gridUnit * 28 ? 3 : 1
                    Controls.Button {
                        objectName: "compareRemote"
                        enabled: !editDialog.saving
                        text: editDialog.comparing ? KI18n.i18nc("@action:button", "Cancel comparison")
                            : editDialog.hasSnapshot ? KI18n.i18nc("@action:button", "Keep editing")
                            : KI18n.i18nc("@action:button", "Compare versions")
                        onClicked: {
                            if (editDialog.comparing || editDialog.hasSnapshot) {
                                editDialog.clearComparison();
                                editDialog.feedback = "";
                                draft.forceActiveFocus(Qt.OtherFocusReason);
                            } else editDialog.compare();
                        }
                    }
                    Controls.ComboBox {
                        id: remoteSource
                        visible: editDialog.hasSnapshot
                        model: [KI18n.i18nc("@item", "Server snapshot"), KI18n.i18nc("@item", "Original")]
                        Accessible.name: KI18n.i18nc("@info:accessibility", "Version to compare")
                        onActivated: editDialog.cancelDiscard()
                    }
                    Controls.Button {
                        visible: editDialog.hasSnapshot && remoteSource.currentIndex === 0
                        text: editDialog.confirmLoad ? KI18n.i18nc("@action:button", "Confirm reload")
                                                     : KI18n.i18nc("@action:button", "Load snapshot")
                        onClicked: editDialog.loadSnapshot()
                    }
                }
                GridLayout {
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    columns: width >= Kirigami.Units.gridUnit * 32 ? 2 : 1
                    Controls.ScrollView {
                        visible: editDialog.hasSnapshot
                        Layout.fillWidth: true; Layout.fillHeight: true; Layout.minimumHeight: Kirigami.Units.gridUnit * 5
                        Layout.preferredWidth: 1
                        contentWidth: availableWidth
                        WorkspaceTextArea {
                            objectName: "remoteSnapshot"
                            readOnly: true
                            textFormat: TextEdit.PlainText
                            wrapMode: TextEdit.WrapAnywhere
                            selectByMouse: true
                            Accessible.name: remoteSource.currentText
                            text: !editDialog.hasSnapshot ? "" : remoteSource.currentIndex === 0 ? editDialog.snapshot : dialog.browser.previewText
                        }
                    }
                    Controls.ScrollView {
                        Layout.fillWidth: true; Layout.fillHeight: true; Layout.minimumHeight: Kirigami.Units.gridUnit * 5
                        Layout.preferredWidth: 1
                        contentWidth: availableWidth
                        WorkspaceTextArea {
                            id: draft
                            readOnly: editDialog.saving
                            objectName: "remoteTextDraft"
                            textFormat: TextEdit.PlainText; wrapMode: TextEdit.WrapAnywhere
                            selectByMouse: true; Accessible.name: KI18n.i18nc("@info:accessibility", "Remote file draft")
                            onTextChanged: { saveApproved.checked = false; editDialog.cancelDiscard(); }
                        }
                    }
                }
                Controls.CheckBox {
                    id: replace
                    enabled: !editDialog.saving
                    text: KI18n.i18nc("@option:check", "Replace the original instead of saving a new copy")
                    onToggled: { saveApproved.checked = false; editDialog.cancelDiscard(); }
                }
                Controls.TextField {
                    id: newName
                    enabled: !editDialog.saving
                    visible: !replace.checked; Layout.fillWidth: true
                    placeholderText: KI18n.i18nc("@info:placeholder", "New sibling filename")
                    Accessible.name: placeholderText; maximumLength: 255
                    onTextChanged: { saveApproved.checked = false; editDialog.cancelDiscard(); }
                }
                Controls.Label {
                    Layout.fillWidth: true; wrapMode: Text.WordWrap
                    text: replace.checked && editDialog.serverChanged
                        ? KI18n.i18nc("@info", "The server file changed. Save a copy or load the reviewed version before replacing it.")
                        : replace.checked ? KI18n.i18nc("@info", "The source is compared byte-for-byte before staging and server rename. Remote changes during the final rename cannot be locked; ownership and special metadata may differ. Use a new copy for shared or sensitive files.")
                        : KI18n.i18nc("@info", "A new sibling is staged and renamed without overwrite. The original stays untouched.")
                }
                Controls.CheckBox {
                    id: saveApproved
                    enabled: !editDialog.saving && !editDialog.comparing && !editDialog.confirmLoad && !(replace.checked && editDialog.serverChanged)
                    text: KI18n.i18nc("@option:check", "I reviewed the draft and destination")
                    onToggled: editDialog.cancelDiscard()
                }
                Controls.Label {
                    Layout.fillWidth: true
                    wrapMode: Text.WrapAnywhere
                    textFormat: Text.PlainText
                    text: editDialog.saving || editDialog.comparing ? dialog.browser.message : editDialog.feedback
                    visible: text.length > 0
                    Accessible.role: Accessible.StatusBar
                    Accessible.name: text
                    onTextChanged: if (editDialog.visible && this.text.length) Accessible.announce(this.text, Accessible.Polite)
                }
                GridLayout {
                    Layout.fillWidth: true
                    columns: width > Kirigami.Units.gridUnit * 32 ? 4 : 2
                    Controls.Button {
                        id: discardDraft
                        text: editDialog.discarding ? KI18n.i18nc("@action:button", "Confirm discard") : KI18n.i18nc("@action:button", "Discard draft")
                        enabled: !editDialog.saving
                        onClicked: {
                            if (editDialog.discarding) editDialog.reject();
                            else editDialog.requestDiscard();
                        }
                    }
                    Controls.Button {
                        text: KI18n.i18nc("@action:button", "Copy draft")
                        onClicked: { draft.selectAll(); draft.copy(); draft.deselect(); }
                    }
                    Controls.Button {
                        visible: replace.checked && !editDialog.saving
                        text: KI18n.i18nc("@action:button", "Save a copy…")
                        onClicked: { editDialog.cancelDiscard(); replace.checked = false; saveApproved.checked = false; newName.forceActiveFocus(); newName.selectAll(); }
                    }
                    Controls.Button {
                        objectName: "saveRemoteDraft"
                        text: editDialog.failed ? KI18n.i18nc("@action:button", "Retry save") : KI18n.i18nc("@action:button", "Save reviewed text")
                        enabled: saveApproved.enabled && saveApproved.checked && !dialog.browser.editing && (replace.checked || newName.text.trim().length > 0)
                        onClicked: {
                            editDialog.discarding = false;
                            editDialog.clearComparison();
                            editDialog.saving = true;
                            if (!dialog.browser.saveText(replace.checked ? dialog.browser.previewName : newName.text, draft.text, replace.checked, true)) {
                                editDialog.saving = false;
                                editDialog.feedback = dialog.browser.message;
                                saveApproved.checked = false;
                            }
                        }
                    }
                }
            }
        }
    }
    contentItem: ColumnLayout {
        Controls.Label {
            Layout.fillWidth: true
            text: KI18n.i18nc("@info", "The KDE SFTP worker handles authentication and host verification. Enter the actual SSH user and host; OpenSSH aliases, jump hosts, proxy routes and custom config may not resolve the same way. No password is stored by kwiNG.")
            wrapMode: Text.WordWrap
        }
        Kirigami.InlineMessage {
            Layout.fillWidth: true
            visible: !dialog.browser.available
            type: Kirigami.MessageType.Warning
            text: KI18n.i18nc("@info", "KDE's SFTP worker is missing. Install the distribution's KIO SFTP provider (usually kio-extras), or use the interactive SFTP console in Connections.")
        }
        GridLayout {
            visible: !dialog.connected
            columns: width < Kirigami.Units.gridUnit * 34 ? 2 : 4
            Layout.fillWidth: true
            Controls.ComboBox {
                id: connection
                Layout.fillWidth: true
                Layout.columnSpan: 2
                textRole: "name"
                displayText: currentIndex < 0 ? KI18n.i18nc("@info:placeholder", "Saved destinations…") : currentText
                Accessible.name: KI18n.i18nc("@info:accessibility", "Saved destinations")
                onActivated: {
                    const record = model[currentIndex];
                    dialog.selectedConnection = record;
                    const destinationValue = record.value;
                    destination.text = destinationValue.includes("@") || !record.connectionUser
                        ? destinationValue : record.connectionUser + "@" + destinationValue;
                    port.value = (record.connectionPort ?? 0) > 0 ? record.connectionPort : 22;
                }
            }
            Controls.TextField {
                id: destination
                Layout.fillWidth: true
                placeholderText: KI18n.i18nc("@info:placeholder", "user@host")
                Accessible.name: KI18n.i18nc("@info:accessibility", "Remote SSH user and host")
                maximumLength: 255
            }
            Controls.SpinBox {
                id: port
                from: 1; to: 65535; value: 22; editable: true
                Accessible.name: KI18n.i18nc("@info:accessibility", "SSH port")
            }
        }
        Kirigami.InlineMessage {
            Layout.fillWidth: true
            visible: !dialog.connected && !!dialog.selectedConnection?.connectionJumpHost
            type: Kirigami.MessageType.Warning
            text: KI18n.i18nc("@info", "This saved host has jump chain %1. The KDE SFTP browser uses libssh and cannot apply this per-host chain; configure a supported route in OpenSSH or use the interactive SFTP console.", dialog.selectedConnection?.connectionJumpHost ?? "")
        }
        Kirigami.InlineMessage {
            Layout.fillWidth: true
            visible: !dialog.connected && (dialog.selectedConnection?.connectionEnvironment?.length ?? 0) > 0
            type: Kirigami.MessageType.Warning
            text: KI18n.i18nc("@info", "This saved host sends SSH environment variables through OpenSSH. The KDE SFTP browser uses libssh and cannot apply these SetEnv values; use the interactive SFTP console to send them.")
        }
        Kirigami.InlineMessage {
            Layout.fillWidth: true
            visible: !dialog.connected && !!dialog.selectedConnection?.connectionIdentityFile
            type: Kirigami.MessageType.Warning
            text: KI18n.i18nc("@info", "This saved host prefers identity file %1. The KDE SFTP browser uses libssh and cannot apply the OpenSSH identity-file selection; use the interactive SFTP console to use this key.", dialog.selectedConnection?.connectionIdentityFile ?? "")
        }
        Kirigami.InlineMessage {
            Layout.fillWidth: true
            visible: !dialog.connected && !!dialog.selectedConnection?.connectionProxyType
            type: Kirigami.MessageType.Warning
            text: KI18n.i18nc("@info", "This saved host uses a %1 proxy route. The KDE SFTP browser uses libssh and cannot apply the OpenSSH proxy route; use the interactive SFTP console.", dialog.selectedConnection?.connectionProxyType ?? "")
        }
        RowLayout {
            Layout.fillWidth: true
            Controls.Label {
                visible: dialog.connected
                text: dialog.browser.endpoint
                textFormat: Text.PlainText
                elide: Text.ElideRight
                Layout.maximumWidth: dialog.width * 0.28
                font.bold: true
            }
            Controls.TextField {
                id: remotePath
                Layout.fillWidth: true
                placeholderText: KI18n.i18nc("@info:placeholder", "Absolute remote path")
                Accessible.name: placeholderText
                maximumLength: 4096
                onAccepted: {
                    if (dialog.connected) dialog.navigate(text);
                    else if (dialog.browser.available) dialog.browser.connectDirectory(destination.text.trim(), port.value, text);
                }
            }
            Controls.Button {
                text: dialog.connected ? KI18n.i18nc("@action:button", "Go / Refresh") : KI18n.i18nc("@action:button", "Connect")
                enabled: dialog.browser.available && !dialog.browser.listing && !dialog.browser.editing && !dialog.browser.planning && remotePath.text.startsWith("/") && (dialog.connected || destination.text.includes("@"))
                onClicked: {
                    if (dialog.connected) dialog.navigate(remotePath.text);
                    else dialog.browser.connectDirectory(destination.text.trim(), port.value, remotePath.text);
                }
            }
            Controls.Button {
                visible: dialog.connected
                enabled: !dialog.browser.editing
                text: dialog.confirmDisconnect ? KI18n.i18nc("@action:button", "Pause & disconnect") : KI18n.i18nc("@action:button", "Disconnect")
                onClicked: {
                    if (dialog.browser.queue.length > 0 && !dialog.confirmDisconnect) { dialog.confirmDisconnect = true; return; }
                    applyFilter.stop();
                    pager.clear();
                    filter.clear();
                    hidden.checked = false;
                    dialog.restoreName = "";
                    dialog.browser.disconnectRemote();
                    dialog.confirmDisconnect = false;
                    dialog.selected = null;
                    remotePath.text = "/";
                }
            }
        }
        Kirigami.InlineMessage {
            Layout.fillWidth: true
            visible: dialog.connected && dialog.browser.recoveryStatus.length > 0
            type: dialog.browser.queueAvailable ? Kirigami.MessageType.Information : Kirigami.MessageType.Warning
            text: dialog.browser.recoveryStatus
            actions: [
                Kirigami.Action {
                    text: KI18n.i18nc("@action:button", "Discard damaged queue…")
                    visible: dialog.browser.recoveryDamaged && dialog.browser.queue.length === 0
                    onTriggered: discardQueue.open()
                }
            ]
        }
        Controls.TabBar {
            id: pages
            Layout.fillWidth: true
            AccentedTabButton { text: KI18n.i18nc("@title:tab", "Browse") }
            AccentedTabButton { text: KI18n.i18nc("@title:tab", "Transfer Queue (%1)", dialog.browser.queue.length) }
        }
        StackLayout {
            currentIndex: pages.currentIndex
            Layout.fillWidth: true
            Layout.fillHeight: true
            ColumnLayout {
                RowLayout {
                    Layout.fillWidth: true
                    Controls.Button {
                        icon.name: "go-up"
                        text: KI18n.i18nc("@action:button", "Up")
                        enabled: dialog.connected && !dialog.browser.listing && dialog.browser.path !== "/"
                        onClicked: {
                            dialog.leaveFolder();
                            dialog.selected = null;
                            dialog.browser.goParent();
                            remotePath.text = dialog.browser.path;
                        }
                    }
                    Controls.TextField {
                        id: filter
                        enabled: dialog.connected && !dialog.browser.planning
                        onTextEdited: { dialog.selected = null; applyFilter.restart(); }
                        onAccepted: dialog.showPage("", false)
                        Layout.fillWidth: true
                        placeholderText: KI18n.i18nc("@info:placeholder", "Filter entire folder")
                        Accessible.name: placeholderText
                    }
                    Controls.CheckBox {
                        text: KI18n.i18nc("@option:check", "Retry reads")
                        checked: dialog.browser.autoReconnect
                        onToggled: dialog.browser.autoReconnect = checked
                        Accessible.description: KI18n.i18nc("@info", "Retry only interrupted directory listings, at most three times. Writes are never replayed.")
                    }
                    Controls.CheckBox { id: hidden; text: KI18n.i18nc("@option:check", "Hidden"); checked: false
                        enabled: dialog.connected && !dialog.browser.planning
                        onToggled: dialog.showPage("", false)
                    }
                }
                DirectoryPager {
                    id: pager
                    visible: dialog.connected
                    Layout.fillWidth: true
                    page: dialog.browser.page
                    busy: dialog.browser.listing
                    enabled: !dialog.browser.planning && !dialog.browser.editing
                    location: ({path: dialog.browser.path, cursor: page.cursor, previous: page.previous,
                                filter: page.filter, hidden: page.hidden, selected: dialog.selected?.name ?? ""})
                    onMove: (cursor, previous) => dialog.showPage(cursor, previous)
                    onCancel: { applyFilter.stop(); dialog.browser.cancelListing(); }
                    onRestore: state => {
                        applyFilter.stop();
                        dialog.selected = null;
                        filter.text = state.filter;
                        hidden.checked = state.hidden;
                        if (dialog.browser.restorePage(state.path, state.filter, state.hidden, state.cursor, state.previous))
                            dialog.restoreName = state.selected;
                        remotePath.text = dialog.browser.path;
                    }
                }
                GridLayout {
                    columns: width < Kirigami.Units.gridUnit * 30 ? 1 : 2
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    Controls.ScrollView {
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                        contentWidth: availableWidth
                        WorkspaceList {
                            listName: KI18n.i18nc("@region", "Remote files")
                            clip: true
                            id: remoteList
                            model: applyFilter.running ? [] : dialog.browser.entries
                            delegate: Controls.ItemDelegate {
                                id: rowDelegate
                                Keys.onReturnPressed: event => { if (!event.isAutoRepeat) { dialog.selected = modelData; dialog.openSelected(); } }
                                Keys.onEnterPressed: event => { if (!event.isAutoRepeat) { dialog.selected = modelData; dialog.openSelected(); } }
                                required property var modelData
                                width: ListView.view.width
                                highlighted: dialog.selected?.name === modelData.name
                                Accessible.selected: highlighted
                                icon.name: modelData.directory ? "folder" : modelData.link ? "emblem-symbolic-link" : "text-x-generic"
                                text: modelData.name
                                Accessible.description: modelData.link ? KI18n.i18nc("@info", "Symbolic link, not followed")
                                    : modelData.directory ? KI18n.i18nc("@info", "Directory") : KI18n.i18nc("@info", "%1 bytes", modelData.size)
                                contentItem: RowLayout {
                                    Kirigami.Icon {
                                        source: rowDelegate.icon.name
                                        Layout.preferredWidth: Kirigami.Units.iconSizes.small
                                        Layout.preferredHeight: Layout.preferredWidth
                                    }
                                    Controls.Label {
                                        Layout.fillWidth: true; text: rowDelegate.modelData.name; textFormat: Text.PlainText; elide: Text.ElideRight
                                    }
                                    Controls.Label {
                                        text: rowDelegate.modelData.directory ? "" : rowDelegate.modelData.link ? KI18n.i18nc("@info", "Link") : KI18n.i18nc("@info", "%1 B", rowDelegate.modelData.size)
                                        opacity: 0.75
                                    }
                                }
                                onClicked: dialog.selected = modelData
                                onDoubleClicked: { dialog.selected = modelData; dialog.openSelected(); }
                            }
                        }
                    }
                    ColumnLayout {
                        Layout.fillWidth: visible
                        Layout.fillHeight: visible
                        visible: dialog.browser.previewing || dialog.browser.previewName.length > 0
                        Controls.Label {
                            Layout.fillWidth: true; font.bold: true; textFormat: Text.PlainText; elide: Text.ElideRight
                            text: dialog.browser.previewName
                        }
                        Controls.Button {
                            text: KI18n.i18nc("@action:button", "Edit text…")
                            enabled: dialog.browser.editable && !dialog.browser.transferring
                            onClicked: editDialog.open()
                        }
                        Controls.Button {
                            text: KI18n.i18nc("@action:button", "Close preview")
                            enabled: !dialog.browser.editing
                            onClicked: dialog.browser.cancelPreview()
                        }
                        Controls.BusyIndicator {
                            running: dialog.browser.previewing
                            visible: running
                            Accessible.name: KI18n.i18nc("@info:accessibility", "Remote file preview loading")
                        }
                        Controls.ScrollView {
                            Layout.fillWidth: true; Layout.fillHeight: true
                            WorkspaceTextArea {
                                text: dialog.browser.previewText
                                textFormat: TextEdit.PlainText; readOnly: true; selectByMouse: true; wrapMode: TextEdit.WrapAnywhere
                                Accessible.name: KI18n.i18nc("@info:accessibility", "Remote file text preview")
                            }
                        }
                    }
                }
                GridLayout {
                    Layout.fillWidth: true
                    columns: width < Kirigami.Units.gridUnit * 25 ? 2 : 4
                    Controls.Button {
                        text: dialog.selected?.directory ? KI18n.i18nc("@action:button", "Open folder") : KI18n.i18nc("@action:button", "Preview text")
                        enabled: !!dialog.selected && !dialog.selected.link && (dialog.selected.directory || (dialog.selected.file && dialog.selected.size >= 0 && dialog.selected.size <= 131072))
                        onClicked: dialog.openSelected()
                    }
                    Controls.Button {
                        text: dialog.selected?.directory ? KI18n.i18nc("@action:button", "Plan folder download…") : KI18n.i18nc("@action:button", "Queue download…")
                        enabled: dialog.browser.queueAvailable && !dialog.browser.transferring && !dialog.browser.planning && !dialog.browser.editing && !!dialog.selected && !dialog.selected.link && (dialog.selected.file || dialog.selected.directory)
                        onClicked: { dialog.downloadName = dialog.selected.name; dialog.downloadTree = dialog.selected.directory; downloadFolder.open(); }
                    }
                    Controls.Button {
                        text: KI18n.i18nc("@action:button", "Queue upload…")
                        enabled: dialog.browser.queueAvailable && !dialog.browser.listing && !dialog.browser.transferring
                        onClicked: uploadFile.open()
                    }
                    Controls.Button {
                        text: KI18n.i18nc("@action:button", "Plan folder upload…")
                        enabled: dialog.browser.queueAvailable && !dialog.browser.listing && !dialog.browser.transferring && !dialog.browser.planning && !dialog.browser.editing
                        onClicked: uploadTree.open()
                    }
                    Controls.Button {
                        visible: dialog.browser.planning
                        text: KI18n.i18nc("@action:button", "Cancel folder review")
                        onClicked: dialog.browser.cancelPlan()
                    }
                }
            }
            ColumnLayout {
                Controls.Label {
                    Layout.fillWidth: true
                    wrapMode: Text.WordWrap
                    text: KI18n.i18nc("@info", "Review source and destination before starting. Transfers use private staging files and never overwrite the final destination. Pause or retry an interrupted file: existing staged bytes are compared to the source before continuing; all bytes are verified before publishing. Unfinished work is saved automatically on this device and restored when you reconnect to the same SSH endpoint. Recovered items never start automatically. Private queue files contain source and destination paths, not passwords. Export a checkpoint only for manual recovery.")
                }
                Controls.ScrollView {
                    id: queueScroll
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    contentWidth: availableWidth
                    ColumnLayout {
                        width: queueScroll.availableWidth
                        Repeater {
                            model: dialog.browser.queue
                            delegate: ColumnLayout {
                                id: transfer
                                readonly property string identity: KI18n.i18nc("@info", "%1 to %2", modelData.source, modelData.destination)
                                required property var modelData
                                Layout.fillWidth: true
                                RowLayout {
                                    Layout.fillWidth: true
                                    Controls.Label {
                                        Layout.fillWidth: true
                                        text: (transfer.modelData.directory ? KI18n.i18nc("@info", "New directory") : transfer.modelData.upload ? KI18n.i18nc("@info:status", "Upload") : KI18n.i18nc("@info:status", "Download")) + " · " + dialog.transferState(transfer.modelData.state)
                                        font.bold: true
                                    }
                                    Controls.Button {
                                        visible: !dialog.browser.transferring && transfer.modelData.retryable
                                        enabled: dialog.browser.queueAvailable
                                        text: KI18n.i18nc("@action:button", "Retry / resume")
                                        Accessible.name: text + " · " + transfer.identity
                                        onClicked: dialog.browser.retryTransfer(transfer.modelData.id)
                                    }
                                    Controls.Button {
                                        visible: !dialog.browser.transferring && transfer.modelData.checkpointable
                                        text: KI18n.i18nc("@action:button", "Save checkpoint…")
                                        Accessible.name: text + " · " + transfer.identity
                                        onClicked: { dialog.checkpointId=transfer.modelData.id; saveCheckpoint.open(); }
                                    }
                                    Controls.Button {
                                        visible: !dialog.browser.transferring
                                        text: KI18n.i18nc("@action:button", "Remove")
                                        Accessible.name: text + " · " + transfer.identity
                                        onClicked: dialog.browser.remove(transfer.modelData.id)
                                    }
                                }
                                Controls.Label { Layout.fillWidth: true; text: KI18n.i18nc("@info", "From: %1", transfer.modelData.source); textFormat: Text.PlainText; wrapMode: Text.WrapAnywhere }
                                Controls.Label { Layout.fillWidth: true; text: KI18n.i18nc("@info", "To: %1", transfer.modelData.destination); textFormat: Text.PlainText; wrapMode: Text.WrapAnywhere }
                                Controls.Label { Layout.fillWidth: true; visible: transfer.modelData.resumed > 0; text: KI18n.i18nc("@info", "Resumed after verifying %1 bytes", transfer.modelData.resumed); wrapMode: Text.WordWrap }
                                Controls.Label { Layout.fillWidth: true; visible: transfer.modelData.stage.length > 0 && transfer.modelData.retryable; text: KI18n.i18nc("@info", "Partial: %1", transfer.modelData.stage); textFormat: Text.PlainText; wrapMode: Text.WrapAnywhere }
                                Controls.ProgressBar { Layout.fillWidth: true; from: 0; to: 100; value: transfer.modelData.progress; Accessible.name: KI18n.i18nc("@info:accessibility", "Transfer progress for %1", transfer.identity) }
                                Controls.Label {
                                    Layout.fillWidth: true
                                    text: transfer.modelData.error
                                    textFormat: Text.PlainText
                                    visible: text.length > 0
                                    wrapMode: Text.WordWrap
                                    Accessible.role: Accessible.StatusBar
                                    Accessible.name: text
                                    onTextChanged: if (visible && this.text.length > 0) Accessible.announce(this.text, Accessible.Polite)
                                }
                                Kirigami.Separator { Layout.fillWidth: true }
                            }
                        }
                        Controls.Label { visible: dialog.browser.queue.length === 0; text: KI18n.i18nc("@info", "Queue is empty.") }
                    }
                }
                RowLayout {
                    Controls.Button {
                        text: KI18n.i18nc("@action:button", "Restore checkpoint…")
                        enabled: dialog.browser.queueAvailable && !dialog.browser.listing && !dialog.browser.transferring && !dialog.browser.planning && !dialog.browser.editing
                        onClicked: restoreCheckpoint.open()
                    }
                    Controls.Button {
                        text: KI18n.i18nc("@action:button", "Start reviewed queue")
                        enabled: dialog.browser.queueAvailable && !dialog.browser.transferring && !dialog.browser.planning && !dialog.browser.editing && dialog.browser.queue.some(row => row.state === "queued")
                        onClicked: dialog.browser.startQueue()
                    }
                    Controls.Button {
                        text: KI18n.i18nc("@action:button", "Pause queue")
                        enabled: dialog.browser.transferring
                        onClicked: dialog.browser.cancelQueue()
                    }
                }
            }
        }
        Controls.Label {
            Layout.fillWidth: true
            text: editDialog.visible ? "" : dialog.browser.message
            textFormat: Text.PlainText
            wrapMode: Text.WordWrap
            Accessible.role: Accessible.StatusBar
            Accessible.name: text
            onTextChanged: if (visible && this.text.length > 0) Accessible.announce(this.text, Accessible.Polite)
        }
    }
}
