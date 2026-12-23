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
    property var review: ({})
    property string preferredName: ""
    property string message: ""
    property bool deleting: false
    readonly property string selectedName: workspaceBox.currentIndex >= 0 ? records[workspaceBox.currentIndex]?.name ?? "" : ""

    objectName: "workspacesDialog"
    modal: true
    anchors.centerIn: parent
    width: Math.min(parent.width - Kirigami.Units.largeSpacing * 2, Kirigami.Units.gridUnit * 40)
    height: Math.min(parent.height - Kirigami.Units.largeSpacing * 2, Kirigami.Units.gridUnit * 30)
    title: KI18n.i18nc("@title:window", "Workspaces")

    function openWorkspace(name: string): void {
        preferredName = name;
        open();
    }

    function refresh(name: string): void {
        records = sessionModel.workspaceEntries();
        workspaceBox.currentIndex = records.findIndex(record => record.name === name);
        if (workspaceBox.currentIndex < 0 && records.length > 0)
            workspaceBox.currentIndex = 0;
        updateReview();
    }

    function exists(name: string): bool {
        return records.some(record => record.name === name);
    }

    function updateReview(): void {
        review = workspaceBox.currentIndex >= 0 ? sessionModel.reviewWorkspace(selectedName) : ({});
        replacement.checked = false;
        deleting = false;
    }

    onAboutToShow: {
        saveName.clear();
        message = "";
        refresh(preferredName);
    }
    onClosed: {
        records = [];
        review = ({});
        saveName.clear();
        replacement.checked = false;
        deleting = false;
    }

    contentItem: ColumnLayout {
        spacing: Kirigami.Units.smallSpacing

        Controls.Label {
            Layout.fillWidth: true
            text: KI18n.i18nc("@info", "Save tab titles, split shapes, directories and presets. Opening a workspace adds fresh local shells; it does not restore running processes, input, output or remote sessions.")
            wrapMode: Text.WordWrap
        }

        RowLayout {
            Layout.fillWidth: true
            Controls.TextField {
                id: saveName
                Layout.fillWidth: true
                maximumLength: 100
                placeholderText: KI18n.i18nc("@info:placeholder", "Name this window's layout")
                Accessible.name: KI18n.i18nc("@info:accessibility", "Workspace name")
            }
            Controls.Button {
                text: dialog.exists(saveName.text.trim()) ? KI18n.i18nc("@action:button", "Replace Workspace") : KI18n.i18nc("@action:button", "Save Workspace")
                enabled: saveName.text.trim().length > 0 && dialog.sessionModel.count > 0
                onClicked: {
                    const name = saveName.text.trim();
                    if (dialog.sessionModel.hasPrivatePanes()) {
                        dialog.message = KI18n.i18nc("@info", "Private panes are not saved in workspaces. Close or unmark them first.");
                        return;
                    }
                    const ok = dialog.sessionModel.saveWorkspace(name);
                    dialog.message = ok ? KI18n.i18nc("@info", "Workspace saved.") : KI18n.i18nc("@info", "Could not save the workspace.");
                    if (ok)
                        dialog.refresh(name);
                }
            }
        }

        RowLayout {
            Layout.fillWidth: true
            Controls.ComboBox {
                id: workspaceBox
                objectName: "workspaceChooser"
                Layout.fillWidth: true
                model: dialog.records
                textRole: "label"
                displayText: currentIndex < 0 ? KI18n.i18nc("@info:placeholder", "No saved workspaces") : currentText
                Accessible.name: KI18n.i18nc("@info:accessibility", "Saved workspace")
                onActivated: {
                    dialog.message = "";
                    dialog.updateReview();
                }
            }
            Controls.Button {
                text: KI18n.i18nc("@action:button", "Refresh")
                onClicked: dialog.refresh(dialog.selectedName)
            }
            Controls.Button {
                text: dialog.deleting ? KI18n.i18nc("@action:button", "Confirm Removal") : KI18n.i18nc("@action:button", "Remove")
                enabled: dialog.selectedName.length > 0 && !!dialog.review.valid
                onClicked: {
                    if (!dialog.deleting) {
                        dialog.deleting = true;
                        return;
                    }
                    const ok = dialog.sessionModel.removeWorkspace(dialog.selectedName, dialog.review.revision);
                    dialog.message = ok ? KI18n.i18nc("@info", "Workspace removed.") : KI18n.i18nc("@info", "The workspace changed or could not be removed.");
                    dialog.refresh("");
                }
            }
        }

        Controls.Label {
            visible: !!dialog.review.valid
            Layout.fillWidth: true
            text: visible ? KI18n.i18nc("@info", "Preview: %1 tabs, %2 panes", dialog.review.tabs, dialog.review.panes.length) : ""
        }

        Controls.ScrollView {
            Layout.fillWidth: true
            Layout.fillHeight: true
            contentWidth: availableWidth

            ListView {
                clip: true
                model: dialog.review.panes ?? []
                delegate: Controls.ItemDelegate {
                    id: row
                    required property var modelData
                    width: ListView.view.width
                    text: modelData.title
                    Accessible.description: modelData.description + " " + modelData.issue
                    contentItem: ColumnLayout {
                        Controls.Label {
                            Layout.fillWidth: true
                            text: row.modelData.title
                            font.bold: true
                            textFormat: Text.PlainText
                        }
                        Controls.Label {
                            Layout.fillWidth: true
                            text: row.modelData.description
                            wrapMode: Text.WrapAnywhere
                            textFormat: Text.PlainText
                        }
                        Controls.Label {
                            Layout.fillWidth: true
                            visible: row.modelData.issue.length > 0
                            text: row.modelData.issue
                            color: Kirigami.Theme.negativeTextColor
                            wrapMode: Text.WordWrap
                            textFormat: Text.PlainText
                        }
                    }
                }
            }
        }

        Controls.Label {
            Layout.fillWidth: true
            visible: workspaceBox.currentIndex >= 0 && !dialog.review.valid
            text: KI18n.i18nc("@info", "This workspace is missing or invalid. No shells will be opened.")
            wrapMode: Text.WordWrap
        }

        Controls.CheckBox {
            id: replacement
            Layout.fillWidth: true
            visible: !!dialog.review.needsReplacement
            text: KI18n.i18nc("@option:check", "Accept listed replacements and local shells")
        }

        Controls.Label {
            Layout.fillWidth: true
            visible: dialog.message.length > 0
            text: dialog.message
            textFormat: Text.PlainText
            wrapMode: Text.WordWrap
        }
    }

    footer: Controls.DialogButtonBox {
        Controls.Button {
            text: KI18n.i18nc("@action:button", "Cancel")
            Controls.DialogButtonBox.buttonRole: Controls.DialogButtonBox.RejectRole
        }
        Controls.Button {
            objectName: "restoreWorkspace"
            text: KI18n.i18nc("@action:button", "Open Fresh Shells")
            Controls.DialogButtonBox.buttonRole: Controls.DialogButtonBox.ActionRole
            enabled: !!dialog.review.valid && (!dialog.review.needsReplacement || replacement.checked)
            onClicked: {
                if (dialog.sessionModel.restoreWorkspace(dialog.selectedName, dialog.review.revision, replacement.checked)) {
                    dialog.close();
                } else {
                    dialog.message = KI18n.i18nc("@info", "The workspace or its launch requirements changed. Review it again before opening.");
                    dialog.refresh(dialog.selectedName);
                }
            }
        }
    }
}
