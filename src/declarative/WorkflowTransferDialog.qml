// SPDX-FileCopyrightText: 2026 SnapeTech contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL
pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls as Controls
import QtQuick.Dialogs as Dialogs
import QtQuick.Layouts
import org.kde.kirigami as Kirigami
import org.kde.ki18n
import io.github.snapetech_org.kwing

Controls.Dialog {
    id: dialog
    objectName: "workflowTransferDialog"
    required property TabModel sessionModel
    readonly property bool hosts: kindBox.currentIndex === 1
    property var localEntries: []
    property var incoming: []
    property var selectedNames: []
    property var detail: null
    property string revision: ""
    property url sourceFile: ""
    property string message: ""

    modal: true
    anchors.centerIn: parent
    width: Math.min(parent.width - Kirigami.Units.largeSpacing * 2, Kirigami.Units.gridUnit * 44)
    height: Math.min(parent.height - Kirigami.Units.largeSpacing * 2, Kirigami.Units.gridUnit * 31)
    title: KI18n.i18nc("@title:window", "Import and Export Workflows")
    standardButtons: Controls.Dialog.Close

    function resetReview(): void {
        incoming = [];
        selectedNames = [];
        detail = null;
        sourceFile = "";
        revision = "";
        replaceCheck.checked = false;
    }
    function refreshLocal(): void {
        localEntries = hosts ? sessionModel.sshHosts() : sessionModel.snippets();
    }
    function review(url: url): void {
        resetReview();
        const result = sessionModel.reviewWorkflowImport(hosts, url);
        if (!result.valid) {
            message = result.error;
            return;
        }
        sourceFile = url;
        incoming = result.entries;
        revision = result.revision;
        message = KI18n.i18nc("@info", "Review entries and select those to import. Nothing is selected automatically.");
    }
    onAboutToShow: {
        kindBox.currentIndex = 0;
        message = "";
        resetReview();
        refreshLocal();
    }
    onClosed: {
        resetReview();
        localEntries = [];
        message = "";
    }

    Dialogs.FileDialog {
        id: openFile
        title: KI18n.i18nc("@title:window", "Choose Workflow Document")
        fileMode: Dialogs.FileDialog.OpenFile
        nameFilters: [KI18n.i18nc("@item:inlistbox", "JSON documents (*.json)")]
        onAccepted: dialog.review(selectedFile)
    }
    Dialogs.FileDialog {
        id: saveFile
        title: KI18n.i18nc("@title:window", "Export Workflow Document")
        fileMode: Dialogs.FileDialog.SaveFile
        nameFilters: [KI18n.i18nc("@item:inlistbox", "JSON documents (*.json)")]
        defaultSuffix: "json"
        onAccepted: dialog.message = dialog.sessionModel.exportWorkflow(dialog.hosts, selectedFile)
            ? KI18n.i18nc("@info", "Local workflow document exported.") : KI18n.i18nc("@info", "Export failed. Check the destination and local store.")
    }
    contentItem: ColumnLayout {
        Controls.Label {
            Layout.fillWidth: true
            wrapMode: Text.WordWrap
            text: KI18n.i18nc("@info", "Portable local JSON documents contain user-authored snippets or SSH destinations. They do not include terminal history, private keys, or passwords from a credential store. Check your own entries for sensitive text before exporting.")
        }
        RowLayout {
            Layout.fillWidth: true
            Controls.ComboBox {
                id: kindBox
                Layout.fillWidth: true
                model: [KI18n.i18nc("@item:inlistbox", "Command snippets"), KI18n.i18nc("@item:inlistbox", "Saved SSH hosts")]
                Accessible.name: KI18n.i18nc("@info:accessibility", "Workflow type")
                onActivated: {
                    dialog.resetReview();
                    dialog.refreshLocal();
                    dialog.message = "";
                }
            }
            Controls.Button {
                text: KI18n.i18nc("@action:button", "Export %1 Entry(s)…", dialog.localEntries.length)
                enabled: dialog.localEntries.length > 0
                onClicked: saveFile.open()
            }
            Controls.Button {
                text: KI18n.i18nc("@action:button", "Review Import…")
                onClicked: openFile.open()
            }
        }
        Controls.Label {
            Layout.fillWidth: true
            text: dialog.revision.length ? KI18n.i18nc("@info", "%1 incoming entry(s)", dialog.incoming.length)
                : KI18n.i18nc("@info", "%1 local entry(s). Choose a document to review imported values.", dialog.localEntries.length)
            wrapMode: Text.WordWrap
        }
        GridLayout {
            Layout.fillWidth: true
            Layout.fillHeight: true
            columns: dialog.width >= Kirigami.Units.gridUnit * 34 ? 2 : 1
            Controls.ScrollView {
                Layout.fillWidth: true
                Layout.fillHeight: true
                contentWidth: availableWidth
                ListView {
                    clip: true
                    model: dialog.revision.length ? dialog.incoming : dialog.localEntries
                    delegate: Controls.CheckDelegate {
                        id: row
                        required property var modelData
                        width: ListView.view.width
                        checkable: !!dialog.revision.length && modelData.status !== "same"
                            && (modelData.status !== "conflict" || replaceCheck.checked)
                        checked: dialog.selectedNames.includes(modelData.name)
                        highlighted: dialog.detail?.name === modelData.name
                        contentItem: ColumnLayout {
                            Controls.Label {
                                Layout.fillWidth: true
                                text: row.modelData.name
                                textFormat: Text.PlainText
                                elide: Text.ElideRight
                            }
                            Controls.Label {
                                visible: !!dialog.revision.length
                                Layout.fillWidth: true
                                text: row.modelData.status === "same" ? KI18n.i18nc("@info", "Already identical")
                                    : row.modelData.status === "conflict" ? KI18n.i18nc("@info", "Name conflict") : KI18n.i18nc("@info", "New")
                            }
                        }
                        onClicked: dialog.detail = modelData
                        onToggled: {
                            dialog.selectedNames = checked ? dialog.selectedNames.concat([modelData.name])
                                : dialog.selectedNames.filter(name => name !== modelData.name);
                        }
                    }
                }
            }
            Controls.ScrollView {
                visible: dialog.detail !== null
                Layout.preferredWidth: dialog.width >= Kirigami.Units.gridUnit * 34 ? dialog.width * 0.50 : -1
                Layout.fillWidth: true
                Layout.fillHeight: true
                contentWidth: availableWidth
                ColumnLayout {
                    width: parent.width
                    Controls.Label {
                        Layout.fillWidth: true
                        text: dialog.revision.length ? KI18n.i18nc("@label", "Incoming value") : KI18n.i18nc("@label", "Local value")
                    }
                    Controls.TextArea {
                        Layout.fillWidth: true
                        text: dialog.detail ? (dialog.revision.length ? dialog.detail.incoming : dialog.detail.value) : ""
                        readOnly: true
                        textFormat: TextEdit.PlainText
                        wrapMode: TextEdit.Wrap
                        selectByMouse: true
                    }
                    Controls.Label {
                        visible: dialog.detail?.status === "conflict"
                        Layout.fillWidth: true
                        text: KI18n.i18nc("@label", "Existing value (would be replaced)")
                    }
                    Controls.TextArea {
                        visible: dialog.detail?.status === "conflict"
                        Layout.fillWidth: true
                        text: dialog.detail?.existing ?? ""
                        readOnly: true
                        textFormat: TextEdit.PlainText
                        wrapMode: TextEdit.Wrap
                        selectByMouse: true
                    }
                }
            }
        }
        GridLayout {
            visible: !!dialog.revision.length
            Layout.fillWidth: true
            columns: dialog.width >= Kirigami.Units.gridUnit * 36 ? 3 : 1
            Controls.Button {
                text: KI18n.i18nc("@action:button", "Select New Only")
                onClicked: dialog.selectedNames = dialog.incoming.filter(entry => entry.status === "new").map(entry => entry.name)
            }
            Controls.CheckBox {
                id: replaceCheck
                Layout.fillWidth: true
                text: KI18n.i18nc("@option:check", "Allow selected replacements")
                onToggled: {
                    if (!checked) dialog.selectedNames = dialog.selectedNames.filter(name => dialog.incoming.some(entry => entry.name === name && entry.status === "new"));
                }
            }
            Controls.Button {
                text: KI18n.i18nc("@action:button", "Import %1 Selected", dialog.selectedNames.length)
                enabled: dialog.selectedNames.length > 0
                onClicked: {
                    const ok = dialog.sessionModel.importWorkflow(dialog.hosts, dialog.sourceFile, dialog.revision, dialog.selectedNames, replaceCheck.checked);
                    dialog.resetReview();
                    dialog.refreshLocal();
                    dialog.message = ok ? KI18n.i18nc("@info", "Selected entries imported. No commands or connections were started.")
                        : KI18n.i18nc("@info", "Import rejected. The document or local store may have changed. Review it again.");
                }
            }
        }
        Controls.Label {
            Layout.fillWidth: true
            textFormat: Text.PlainText
            wrapMode: Text.WordWrap
            visible: text.length > 0
            text: dialog.message
        }
    }
}
