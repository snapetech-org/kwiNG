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
    required property TabModel sessionModel
    property var selected: null
    property string downloadName: ""
    property bool downloadTree: false
    property bool confirmDisconnect: false
    property string checkpointId: ""

    readonly property bool connected: browser.endpoint.length > 0
    modal: true
    anchors.centerIn: parent
    width: Math.min(parent.width - Kirigami.Units.largeSpacing * 2, Kirigami.Units.gridUnit * 49)
    height: Math.min(parent.height - Kirigami.Units.largeSpacing * 2, Kirigami.Units.gridUnit * 36)
    title: KI18n.i18nc("@title:window", "Remote Files (SFTP)")
    standardButtons: Controls.Dialog.Close
    onAboutToShow: {
        selected = null;
        filter.clear();
        connection.currentIndex = -1;
        connection.model = sessionModel.sshHosts();
        confirmDisconnect = false;
        remotePath.text = connected ? browser.path : "/";
        pages.currentIndex = browser.queue.length > 0 ? 1 : 0;
    }
    onClosed: {
        filter.clear();
        selected = null;
        downloadName = "";
        confirmDisconnect = false;
        browser.cancelPreview();
    }
    function navigate(path: string): void {
        selected = null;
        browser.navigate(path);
        remotePath.text = browser.path;
    }
    function openSelected(): void {
        if (!selected) return;
        if (selected.directory && !selected.link) {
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
        id: editDialog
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
        contentItem: ColumnLayout {
            Controls.Label {
                Layout.fillWidth: true
                text: dialog.browser.endpoint + dialog.browser.path + "/" + dialog.browser.previewName
                textFormat: Text.PlainText; wrapMode: Text.WrapAnywhere
            }
            Controls.ScrollView {
                Layout.fillWidth: true; Layout.fillHeight: true
                Controls.TextArea {
                    id: draft
                    textFormat: TextEdit.PlainText; wrapMode: TextEdit.WrapAnywhere
                    selectByMouse: true; Accessible.name: KI18n.i18nc("@info:accessibility", "Remote file draft")
                    onTextChanged: saveApproved.checked = false
                }
            }
            Controls.CheckBox {
                id: replace
                text: KI18n.i18nc("@option:check", "Replace the original instead of saving a new copy")
                onToggled: saveApproved.checked = false
            }
            Controls.TextField {
                id: newName
                visible: !replace.checked; Layout.fillWidth: true
                placeholderText: KI18n.i18nc("@info:placeholder", "New sibling filename")
                Accessible.name: placeholderText; maximumLength: 255
                onTextChanged: saveApproved.checked = false
            }
            Controls.Label {
                Layout.fillWidth: true; wrapMode: Text.WordWrap
                text: replace.checked
                    ? KI18n.i18nc("@info", "The source is compared byte-for-byte before staging and server rename. Remote changes during the final rename cannot be locked; ownership and special metadata may differ. Use a new copy for shared or sensitive files.")
                    : KI18n.i18nc("@info", "A new sibling is staged and renamed without overwrite. The original stays untouched.")
            }
            Controls.CheckBox { id: saveApproved; text: KI18n.i18nc("@option:check", "I reviewed the draft and destination") }
            RowLayout {
                Controls.Button {
                    text: KI18n.i18nc("@action:button", "Discard draft")
                    onClicked: editDialog.close()
                }
                Item { Layout.fillWidth: true }
                Controls.Button {
                    text: KI18n.i18nc("@action:button", "Save reviewed text")
                    enabled: saveApproved.checked && !dialog.browser.editing && (replace.checked || newName.text.length > 0)
                    onClicked: {
                        if (dialog.browser.saveText(replace.checked ? dialog.browser.previewName : newName.text,
                                                    draft.text, replace.checked, true)) editDialog.close();
                    }
                }
            }
        }
    }
    contentItem: ColumnLayout {
        Controls.Label {
            Layout.fillWidth: true
            text: KI18n.i18nc("@info", "The KDE SFTP worker handles authentication and host verification. Enter the actual SSH user and host; OpenSSH aliases, jump hosts and custom config may not resolve the same way. No password is stored by kwiNG.")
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
                onActivated: destination.text = model[currentIndex].value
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
        Controls.TabBar {
            id: pages
            Layout.fillWidth: true
            Controls.TabButton { text: KI18n.i18nc("@title:tab", "Browse") }
            Controls.TabButton { text: KI18n.i18nc("@title:tab", "Transfer Queue (%1)", dialog.browser.queue.length) }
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
                            dialog.selected = null;
                            dialog.browser.goParent();
                            remotePath.text = dialog.browser.path;
                        }
                    }
                    Controls.TextField {
                        id: filter
                        Layout.fillWidth: true
                        placeholderText: KI18n.i18nc("@info:placeholder", "Filter names")
                        Accessible.name: placeholderText
                    }
                    Controls.CheckBox {
                        text: KI18n.i18nc("@option:check", "Retry reads")
                        checked: dialog.browser.autoReconnect
                        onToggled: dialog.browser.autoReconnect = checked
                        Accessible.description: KI18n.i18nc("@info", "Retry only interrupted directory listings, at most three times. Writes are never replayed.")
                    }
                    Controls.CheckBox { id: hidden; text: KI18n.i18nc("@option:check", "Hidden"); checked: false }
                    Controls.Button {
                        visible: dialog.browser.listing
                        text: KI18n.i18nc("@action:button", "Cancel")
                        onClicked: dialog.browser.cancelListing()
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
                        ListView {
                            clip: true
                            model: dialog.browser.entries.filter(row => (hidden.checked || !row.name.startsWith(".")) && row.name.toLocaleLowerCase().includes(filter.text.toLocaleLowerCase()))
                            delegate: Controls.ItemDelegate {
                                id: rowDelegate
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
                            Controls.TextArea {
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
                                        onClicked: dialog.browser.retryTransfer(transfer.modelData.id)
                                    }
                                    Controls.Button {
                                        visible: !dialog.browser.transferring && transfer.modelData.checkpointable
                                        text: KI18n.i18nc("@action:button", "Save checkpoint…")
                                        onClicked: { dialog.checkpointId=transfer.modelData.id; saveCheckpoint.open(); }
                                    }
                                    Controls.Button {
                                        visible: !dialog.browser.transferring
                                        text: KI18n.i18nc("@action:button", "Remove")
                                        onClicked: dialog.browser.remove(transfer.modelData.id)
                                    }
                                }
                                Controls.Label { Layout.fillWidth: true; text: KI18n.i18nc("@info", "From: %1", transfer.modelData.source); textFormat: Text.PlainText; wrapMode: Text.WrapAnywhere }
                                Controls.Label { Layout.fillWidth: true; text: KI18n.i18nc("@info", "To: %1", transfer.modelData.destination); textFormat: Text.PlainText; wrapMode: Text.WrapAnywhere }
                                Controls.Label { Layout.fillWidth: true; visible: transfer.modelData.resumed > 0; text: KI18n.i18nc("@info", "Resumed after verifying %1 bytes", transfer.modelData.resumed); wrapMode: Text.WordWrap }
                                Controls.Label { Layout.fillWidth: true; visible: transfer.modelData.stage.length > 0 && transfer.modelData.retryable; text: KI18n.i18nc("@info", "Partial: %1", transfer.modelData.stage); textFormat: Text.PlainText; wrapMode: Text.WrapAnywhere }
                                Controls.ProgressBar { Layout.fillWidth: true; from: 0; to: 100; value: transfer.modelData.progress; Accessible.name: KI18n.i18nc("@info:accessibility", "Transfer progress") }
                                Controls.Label {
                                    Layout.fillWidth: true
                                    text: transfer.modelData.error
                                    textFormat: Text.PlainText
                                    visible: text.length > 0
                                    wrapMode: Text.WordWrap
                                    Accessible.role: Accessible.StatusBar
                                    Accessible.name: text
                                    onTextChanged: if (visible && text.length > 0) Accessible.announce(text, Accessible.Polite)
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
            text: dialog.browser.message
            textFormat: Text.PlainText
            wrapMode: Text.WordWrap
            Accessible.role: Accessible.StatusBar
            Accessible.name: text
            onTextChanged: if (visible && text.length > 0) Accessible.announce(text, Accessible.Polite)
        }
    }
}
