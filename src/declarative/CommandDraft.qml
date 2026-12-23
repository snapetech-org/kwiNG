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
    property string targetId: ""
    property string targetLabel: ""
    property string message: ""
    property bool deleting: false
    readonly property bool validDraft: sessionModel.validDraft(editor.text)
    readonly property bool unresolved: /\{\{[a-zA-Z_][a-zA-Z0-9_]*\}\}/.test(editor.text)
    readonly property bool canPaste: validDraft && !unresolved && editor.text.length > 0
        && targetId.length > 0 && sessionModel.currentPaneId() === targetId

    objectName: "commandDraft"
    modal: true
    anchors.centerIn: parent
    width: Math.min(parent.width - Kirigami.Units.largeSpacing * 2, Kirigami.Units.gridUnit * 40)
    height: Math.min(parent.height - Kirigami.Units.largeSpacing * 2, Kirigami.Units.gridUnit * 32)
    title: KI18n.i18nc("@title:window", "Draft Command")

    function refresh(): void {
        records = sessionModel.snippets();
        snippetBox.currentIndex = -1;
    }

    function exists(name: string): bool {
        return records.some(record => record.name === name);
    }

    onAboutToShow: {
        targetId = sessionModel.currentPaneId();
        const target = sessionModel.paneEntries().find(entry => entry.id === targetId);
        targetLabel = target ? target.label + " · " + target.context : "";
        refresh();
        editor.text = "";
        snippetName.text = "";
        message = "";
        deleting = false;
    }
    onOpened: editor.forceActiveFocus()
    onClosed: {
        editor.text = "";
        snippetName.text = "";
        targetId = "";
        targetLabel = "";
        records = [];
        deleting = false;
    }

    contentItem: ColumnLayout {
        spacing: Kirigami.Units.smallSpacing

        Controls.Label {
            Layout.fillWidth: true
            text: KI18n.i18nc("@info", "Target: %1", dialog.targetLabel)
            textFormat: Text.PlainText
            elide: Text.ElideRight
            Accessible.description: dialog.targetLabel
        }

        RowLayout {
            Layout.fillWidth: true
            Controls.ComboBox {
                id: snippetBox
                Layout.fillWidth: true
                model: dialog.records
                textRole: "name"
                displayText: currentIndex < 0 ? KI18n.i18nc("@info:placeholder", "Choose a saved snippet…") : currentText
                Accessible.name: KI18n.i18nc("@info:accessibility", "Saved snippets")
                onActivated: {
                    const record = dialog.records[currentIndex];
                    if (record) {
                        editor.text = record.value;
                        snippetName.text = record.name;
                        dialog.deleting = false;
                        dialog.message = "";
                    }
                }
            }
            Controls.Button {
                text: KI18n.i18nc("@action:button", "New Draft")
                onClicked: {
                    editor.clear();
                    snippetName.clear();
                    snippetBox.currentIndex = -1;
                    dialog.deleting = false;
                    dialog.message = "";
                    editor.forceActiveFocus();
                }
            }
        }

        Controls.ScrollView {
            Layout.fillWidth: true
            Layout.fillHeight: true
            contentWidth: availableWidth
            Controls.TextArea {
                id: editor
                objectName: "draftEditor"
                placeholderText: KI18n.i18nc("@info:placeholder", "Write or review text before pasting")
                textFormat: TextEdit.PlainText
                wrapMode: TextEdit.Wrap
                selectByMouse: true
                font.family: "monospace"
                Accessible.name: KI18n.i18nc("@info:accessibility", "Command draft")
                onTextChanged: dialog.deleting = false
            }
        }

        Controls.Label {
            Layout.fillWidth: true
            wrapMode: Text.WordWrap
            text: !dialog.validDraft
                ? KI18n.i18nc("@info", "The draft is too long or contains hidden control characters. Remove them before copying or pasting.")
                : dialog.unresolved
                    ? KI18n.i18nc("@info", "Replace the {{name}} placeholders before pasting. You can save the template with placeholders.")
                    : KI18n.i18nc("@info", "Nothing is run automatically. Pasting text with newlines may execute commands in some programs. Use Copy Only for password prompts or full-screen applications.")
            textFormat: Text.PlainText
        }

        RowLayout {
            Layout.fillWidth: true
            Controls.TextField {
                id: snippetName
                Layout.fillWidth: true
                placeholderText: KI18n.i18nc("@info:placeholder", "Snippet name")
                Accessible.name: KI18n.i18nc("@info:accessibility", "Snippet name")
                maximumLength: 100
                onTextChanged: dialog.deleting = false
            }
            Controls.Button {
                text: dialog.exists(snippetName.text.trim()) ? KI18n.i18nc("@action:button", "Replace Saved") : KI18n.i18nc("@action:button", "Save Snippet")
                enabled: dialog.validDraft && editor.text.trim().length > 0 && snippetName.text.trim().length > 0
                onClicked: {
                    const ok = dialog.sessionModel.saveSnippet(snippetName.text.trim(), editor.text);
                    dialog.message = ok ? KI18n.i18nc("@info", "Saved locally. Avoid storing passwords or tokens in snippets.") : KI18n.i18nc("@info", "The snippet could not be saved.");
                    if (ok)
                        dialog.refresh();
                }
            }
            Controls.Button {
                text: dialog.deleting ? KI18n.i18nc("@action:button", "Confirm Removal") : KI18n.i18nc("@action:button", "Remove")
                enabled: dialog.exists(snippetName.text.trim())
                onClicked: {
                    if (!dialog.deleting) {
                        dialog.deleting = true;
                        return;
                    }
                    const ok = dialog.sessionModel.removeSnippet(snippetName.text.trim());
                    dialog.message = ok ? KI18n.i18nc("@info", "Snippet removed.") : KI18n.i18nc("@info", "The snippet could not be removed.");
                    dialog.deleting = false;
                    dialog.refresh();
                }
            }
        }

        Controls.Label {
            Layout.fillWidth: true
            visible: dialog.message.length > 0
            text: dialog.message
            wrapMode: Text.WordWrap
            textFormat: Text.PlainText
        }
    }

    footer: Controls.DialogButtonBox {
        Controls.Button {
            text: KI18n.i18nc("@action:button", "Cancel")
            Controls.DialogButtonBox.buttonRole: Controls.DialogButtonBox.RejectRole
        }
        Controls.Button {
            text: KI18n.i18nc("@action:button", "Copy Only")
            Controls.DialogButtonBox.buttonRole: Controls.DialogButtonBox.ActionRole
            enabled: dialog.validDraft && editor.text.length > 0
            onClicked: {
                dialog.message = dialog.sessionModel.copyDraft(editor.text) ? KI18n.i18nc("@info", "Copied to clipboard.") : KI18n.i18nc("@info", "Clipboard unavailable.");
            }
        }
        Controls.Button {
            objectName: "pasteReviewedDraft"
            text: KI18n.i18nc("@action:button", "Paste Reviewed Text")
            Controls.DialogButtonBox.buttonRole: Controls.DialogButtonBox.ActionRole
            enabled: dialog.canPaste
            onClicked: {
                if (dialog.sessionModel.pasteDraft(dialog.targetId, editor.text)) {
                    dialog.close();
                } else {
                    dialog.message = KI18n.i18nc("@info", "The target changed, is read-only, or is not ready for input. Nothing was pasted.");
                }
            }
        }
    }
}
