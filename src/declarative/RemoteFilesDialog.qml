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
    property bool confirmDisconnect: false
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
        pages.currentIndex = browser.transferring ? 1 : 0;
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
        id: uploadFile
        title: KI18n.i18nc("@title:window", "Choose Local File to Queue for Upload")
        fileMode: Dialogs.FileDialog.OpenFile
        onAccepted: { if (dialog.browser.queueUpload(selectedFile)) pages.currentIndex = 1; }
    }
    Dialogs.FolderDialog {
        id: downloadFolder
        title: KI18n.i18nc("@title:window", "Choose Local Download Directory")
        onAccepted: {
            if (dialog.browser.queueDownload(dialog.downloadName, selectedFolder)) pages.currentIndex = 1;
            dialog.downloadName = "";
        }
        onRejected: dialog.downloadName = ""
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
                enabled: dialog.browser.available && !dialog.browser.listing && remotePath.text.startsWith("/") && (dialog.connected || destination.text.includes("@"))
                onClicked: {
                    if (dialog.connected) dialog.navigate(remotePath.text);
                    else dialog.browser.connectDirectory(destination.text.trim(), port.value, remotePath.text);
                }
            }
            Controls.Button {
                visible: dialog.connected
                text: dialog.confirmDisconnect ? KI18n.i18nc("@action:button", "Disconnect & clear") : KI18n.i18nc("@action:button", "Disconnect")
                onClicked: {
                    if (dialog.browser.queue.length > 0 && !dialog.confirmDisconnect) { dialog.confirmDisconnect = true; return; }
                    dialog.browser.disconnectRemote();
                    dialog.confirmDisconnect = false;
                    dialog.selected = null;
                    remotePath.text = "/";
                }
            }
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
                            text: KI18n.i18nc("@action:button", "Close preview")
                            onClicked: dialog.browser.cancelPreview()
                        }
                        Controls.BusyIndicator { running: dialog.browser.previewing; visible: running }
                        Controls.ScrollView {
                            Layout.fillWidth: true; Layout.fillHeight: true
                            Controls.TextArea {
                                text: dialog.browser.previewText
                                textFormat: TextEdit.PlainText; readOnly: true; selectByMouse: true; wrapMode: TextEdit.WrapAnywhere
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
                        text: KI18n.i18nc("@action:button", "Queue download…")
                        enabled: !dialog.browser.transferring && !!dialog.selected?.file
                        onClicked: { dialog.downloadName = dialog.selected.name; downloadFolder.open(); }
                    }
                    Controls.Button {
                        text: KI18n.i18nc("@action:button", "Queue upload…")
                        enabled: dialog.connected && !dialog.browser.listing && !dialog.browser.transferring
                        onClicked: uploadFile.open()
                    }
                }
            }
            ColumnLayout {
                Controls.Label {
                    Layout.fillWidth: true
                    wrapMode: Text.WordWrap
                    text: KI18n.i18nc("@info", "Review source and destination before starting. Transfers are sequential, never request overwrite or resume, and pause on failure. Changed sources are rejected at preflight; check for partial files after cancellation.")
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
                                        text: (transfer.modelData.upload ? KI18n.i18nc("@info:status", "Upload") : KI18n.i18nc("@info:status", "Download")) + " · " + dialog.transferState(transfer.modelData.state)
                                        font.bold: true
                                    }
                                    Controls.Button {
                                        visible: !dialog.browser.transferring
                                        text: KI18n.i18nc("@action:button", "Remove")
                                        onClicked: dialog.browser.remove(transfer.modelData.id)
                                    }
                                }
                                Controls.Label { Layout.fillWidth: true; text: KI18n.i18nc("@info", "From: %1", transfer.modelData.source); textFormat: Text.PlainText; wrapMode: Text.WrapAnywhere }
                                Controls.Label { Layout.fillWidth: true; text: KI18n.i18nc("@info", "To: %1", transfer.modelData.destination); textFormat: Text.PlainText; wrapMode: Text.WrapAnywhere }
                                Controls.ProgressBar { Layout.fillWidth: true; from: 0; to: 100; value: transfer.modelData.progress }
                                Controls.Label { Layout.fillWidth: true; text: transfer.modelData.error; textFormat: Text.PlainText; visible: text.length > 0; wrapMode: Text.WordWrap }
                                Kirigami.Separator { Layout.fillWidth: true }
                            }
                        }
                        Controls.Label { visible: dialog.browser.queue.length === 0; text: KI18n.i18nc("@info", "Queue is empty.") }
                    }
                }
                RowLayout {
                    Controls.Button {
                        text: KI18n.i18nc("@action:button", "Start reviewed queue")
                        enabled: !dialog.browser.transferring && dialog.browser.queue.some(row => row.state === "queued")
                        onClicked: dialog.browser.startQueue()
                    }
                    Controls.Button {
                        text: KI18n.i18nc("@action:button", "Stop queue")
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
        }
    }
}
