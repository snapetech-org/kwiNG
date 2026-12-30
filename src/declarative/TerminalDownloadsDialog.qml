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

Kirigami.PromptDialog {
    id: dialog

    required property WindowManager windowManager
    required property DesktopIntegration desktopIntegration
    property var downloads: []
    property int currentDownloadId: -1
    property string errorString: ""

    signal removeRequested(int index)
    signal saveCompleted(int id, string savedUrl)

    objectName: "terminalDownloadsDialog"
    parent: Controls.Overlay.overlay
    preferredWidth: Math.min(parent.width - Kirigami.Units.largeSpacing * 2, Kirigami.Units.gridUnit * 48)
    contentBottomPadding: Kirigami.Units.smallSpacing
    modal: true
    closePolicy: Controls.Popup.CloseOnEscape
    dialogType: Kirigami.PromptDialog.Information
    title: KI18n.i18nc("@title:window", "Terminal Downloads")

    footer: PromptDialogFooter {
        onRejected: dialog.reject()

        action: Kirigami.Action {
            text: KI18n.i18nc("@action:button", "Close")
            icon.name: "dialog-close"
            onTriggered: dialog.close()
        }
    }

    function saveDownload(index: int): void {
        if (index < 0 || index >= downloads.length)
            return;
        currentDownloadId = downloads[index].id;
        errorString = "";
        destination.currentFile = windowManager.terminalFileTransferDefaultUrl(downloads[index].fileName);
        destination.open();
    }

    function downloadIndex(id: int): int {
        return downloads.findIndex(item => item.id === id);
    }

    function removeDownload(index: int): void {
        if (index >= 0 && index < downloads.length)
            removeRequested(index);
    }

    ColumnLayout {
        Layout.fillWidth: true
        spacing: Kirigami.Units.largeSpacing

        Controls.Label {
            Layout.fillWidth: true
            text: KI18n.i18nc("@info", "Files from terminal sessions stay in memory until you choose where to save them or remove them. No file is written automatically.")
            wrapMode: Text.WordWrap
        }

        Controls.Label {
            Layout.fillWidth: true
            visible: dialog.downloads.length === 0
            text: KI18n.i18nc("@info", "There are no received files.")
        }

        Controls.ScrollView {
            Layout.fillWidth: true
            Layout.preferredHeight: Math.min(Kirigami.Units.gridUnit * 24, dialog.parent.height * 0.55)
            visible: dialog.downloads.length > 0
            contentWidth: availableWidth
            Controls.ScrollBar.horizontal.policy: Controls.ScrollBar.AlwaysOff

            ColumnLayout {
                width: parent.availableWidth
                spacing: Kirigami.Units.smallSpacing

                Repeater {
                    model: dialog.downloads

                    delegate: Controls.Frame {
                        required property int index
                        required property var modelData
                        Layout.fillWidth: true

                        RowLayout {
                            anchors.fill: parent
                            spacing: Kirigami.Units.smallSpacing

                            ColumnLayout {
                                Layout.fillWidth: true
                                spacing: 0

                                Controls.Label {
                                    Layout.fillWidth: true
                                    text: modelData.fileName
                                    elide: Text.ElideMiddle
                                    font.bold: true
                                }

                                Controls.Label {
                                    Layout.fillWidth: true
                                    text: modelData.inProgress
                                        ? (modelData.advertisedSize > 0
                                            ? KI18n.i18nc("@info", "Receiving %1 of %2 bytes · %3", modelData.receivedBytes, modelData.advertisedSize, modelData.sourceTitle)
                                            : KI18n.i18nc("@info", "Receiving %1 bytes · %2", modelData.receivedBytes, modelData.sourceTitle))
                                        : KI18n.i18nc("@info", "%1 · %2 bytes", modelData.sourceTitle, modelData.byteCount)
                                    color: Kirigami.Theme.disabledTextColor
                                    elide: Text.ElideMiddle
                                }
                            }

                            Controls.ProgressBar {
                                objectName: "terminalDownloadProgressBar-" + index
                                visible: Boolean(modelData.inProgress)
                                indeterminate: modelData.advertisedSize <= 0
                                from: 0
                                to: 1
                                value: modelData.advertisedSize > 0
                                    ? Math.min(1, modelData.receivedBytes / modelData.advertisedSize) : 0
                                Layout.preferredWidth: Kirigami.Units.gridUnit * 8
                            }

                            Controls.Button {
                                objectName: "terminalDownloadSaveButton-" + index
                                visible: !modelData.savedUrl && !modelData.inProgress
                                text: KI18n.i18nc("@action:button", "Save…")
                                icon.name: "document-save-as"
                                onClicked: dialog.saveDownload(index)
                            }

                            Controls.Button {
                                objectName: "terminalDownloadOpenButton-" + index
                                visible: Boolean(modelData.savedUrl)
                                enabled: visible && dialog.desktopIntegration.canOpenLocalFile(modelData.savedUrl)
                                text: KI18n.i18nc("@action:button", "Open")
                                icon.name: "document-open"
                                onClicked: {
                                    if (!dialog.desktopIntegration.openLocalFile(modelData.savedUrl))
                                        dialog.errorString = KI18n.i18nc("@info", "The saved file is no longer available.");
                                }
                            }

                            Controls.Button {
                                objectName: "terminalDownloadLocateButton-" + index
                                visible: Boolean(modelData.savedUrl)
                                enabled: visible && dialog.desktopIntegration.canOpenLocalFile(modelData.savedUrl)
                                text: KI18n.i18nc("@action:button", "Locate")
                                icon.name: "folder-open"
                                onClicked: {
                                    if (!dialog.desktopIntegration.locateLocalFile(modelData.savedUrl))
                                        dialog.errorString = KI18n.i18nc("@info", "The saved file is no longer available.");
                                }
                            }

                            Controls.Button {
                                objectName: "terminalDownloadRemoveButton-" + index
                                text: KI18n.i18nc("@action:button", "Remove")
                                icon.name: "edit-delete"
                                enabled: !modelData.inProgress
                                onClicked: dialog.removeDownload(index)
                            }
                        }
                    }
                }
            }
        }

        Kirigami.InlineMessage {
            Layout.fillWidth: true
            visible: dialog.errorString.length > 0
            type: Kirigami.MessageType.Error
            text: dialog.errorString
        }
    }

    Dialogs.FileDialog {
        id: destination
        title: KI18n.i18nc("@title:window", "Save Terminal File")
        fileMode: Dialogs.FileDialog.SaveFile

        onAccepted: {
            const index = dialog.downloadIndex(dialog.currentDownloadId);
            if (index < 0)
                return;
            const item = dialog.downloads[index];
            if (dialog.windowManager.saveTerminalFileTransfer(selectedFile, item.contents)) {
                dialog.saveCompleted(item.id, selectedFile.toString());
                dialog.currentDownloadId = -1;
                dialog.errorString = "";
            } else {
                dialog.errorString = KI18n.i18nc("@info", "The file could not be saved to that location.");
            }
        }

        onRejected: dialog.currentDownloadId = -1
    }
}
