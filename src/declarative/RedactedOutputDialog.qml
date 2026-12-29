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

    objectName: "redactedOutputDialog"
    required property var desktopIntegration
    required property TerminalSession session
    property string selectionRevision: ""
    property var previewResult: null
    property string message: ""
    readonly property bool hasSelectionReview: selectionRevision.length > 0
    readonly property bool selectedScope: hasSelectionReview && scopeBox.currentIndex === 1
    readonly property var terms: termsField.text.split(/\r?\n/).filter(term => term.length > 0)
    readonly property bool validTerms: terms.length > 0 && terms.length <= 16
        && terms.every(term => term.length <= 256 && term.trim().length > 0
            && !/[\u0000-\u001f\u007f-\u009f\u061c\u200e\u200f\u202a-\u202e\u2066-\u2069]/.test(term))
        && new Set(terms).size === terms.length
    modal: true
    anchors.centerIn: parent
    width: Math.min(parent.width - Kirigami.Units.largeSpacing * 2, Kirigami.Units.gridUnit * 42)
    height: Math.min(parent.height - Kirigami.Units.largeSpacing * 2, Kirigami.Units.gridUnit * 40)
    title: KI18n.i18nc("@title:window", "Review Redacted Output")

    function review(): void {
        if (!session || !validTerms) {
            message = KI18n.i18nc("@info", "Enter one to 16 unique literal terms, each at most 256 characters.");
            previewResult = null;
            return;
        }
        const result = desktopIntegration.previewRedactedOutput(session, selectedScope ? selectionRevision : "", terms);
        previewResult = result.valid ? result : null;
        message = result.valid ? "" : result.error;
    }

    function save(): void {
        if (!session || !previewResult || !validTerms) return;
        fileDialog.targetSession = session;
        fileDialog.exportSelectionRevision = selectedScope ? selectionRevision : "";
        fileDialog.exportTerms = terms.slice();
        fileDialog.open();
    }

    onAboutToShow: {
        termsField.clear();
        previewResult = null;
        message = "";
        scopeBox.currentIndex = hasSelectionReview ? 1 : 0;
    }
    onClosed: {
        fileDialog.close();
        session = null;
        selectionRevision = "";
        termsField.clear();
        previewResult = null;
        message = "";
    }
    Connections {
        target: dialog.session
        function onPrivatePaneChanged(): void { if (dialog.session?.privatePane) dialog.close(); }
    }

    contentItem: ColumnLayout {
        spacing: Kirigami.Units.smallSpacing
        Controls.Label {
            Layout.fillWidth: true
            wrapMode: Text.WordWrap
            text: KI18n.i18nc("@info", "Enter exact, case-sensitive literal text to replace with [REDACTED]. Rules are temporary and are not saved in the export. This does not detect unknown passwords automatically.")
        }
        Controls.ComboBox {
            id: scopeBox
            objectName: "redactedOutputScope"
            Layout.fillWidth: true
            model: dialog.hasSelectionReview
                ? [KI18n.i18nc("@item:inlistbox", "Retained history"), KI18n.i18nc("@item:inlistbox", "Reviewed selection")]
                : [KI18n.i18nc("@item:inlistbox", "Retained history")]
            onCurrentIndexChanged: {
                dialog.previewResult = null;
                dialog.message = "";
            }
            Accessible.name: KI18n.i18nc("@info:accessibility", "Output to review")
        }
        Controls.Label {
            Layout.fillWidth: true
            text: KI18n.i18nc("@label:textbox", "Literal terms, one per line")
        }
        Controls.TextArea {
            id: termsField
            objectName: "redactedOutputTerms"
            Layout.fillWidth: true
            Layout.preferredHeight: Kirigami.Units.gridUnit * 5
            placeholderText: KI18n.i18nc("@info:placeholder", "token-value\nprivate.example")
            selectByMouse: true
            wrapMode: TextEdit.NoWrap
            textFormat: TextEdit.PlainText
            Accessible.name: KI18n.i18nc("@info:accessibility", "Temporary literal redaction terms")
            onTextChanged: {
                if (text.length > 4096) {
                    const cursor = cursorPosition;
                    text = text.slice(0, 4096);
                    cursorPosition = Math.min(cursor, text.length);
                }
                dialog.previewResult = null;
                dialog.message = "";
            }
        }
        RowLayout {
            Layout.fillWidth: true
            Controls.Button {
                objectName: "redactedOutputPreviewButton"
                text: KI18n.i18nc("@action:button", "Preview redaction")
                enabled: dialog.validTerms && !!dialog.session && !dialog.session.privatePane
                onClicked: dialog.review()
            }
            Controls.Label {
                Layout.fillWidth: true
                visible: !!dialog.previewResult
                wrapMode: Text.WordWrap
                text: dialog.previewResult
                    ? KI18n.i18ncp("@info", "%1 replacement in this sample", "%1 replacements in this sample", dialog.previewResult.replacements)
                      + (dialog.previewResult.truncated ? KI18n.i18nc("@info", " · Sample truncated") : "")
                    : ""
            }
        }
        Controls.ScrollView {
            Layout.fillWidth: true
            Layout.fillHeight: true
            visible: !!dialog.previewResult
            contentWidth: availableWidth
            Controls.TextArea {
                objectName: "redactedOutputPreviewText"
                readOnly: true
                selectByMouse: true
                wrapMode: TextEdit.WrapAnywhere
                textFormat: TextEdit.PlainText
                text: dialog.previewResult?.preview ?? ""
                Accessible.name: KI18n.i18nc("@info:accessibility", "Redacted preview sample")
            }
        }
        Controls.Label {
            Layout.fillWidth: true
            visible: dialog.message.length > 0
            wrapMode: Text.WordWrap
            textFormat: Text.PlainText
            text: dialog.message
            Accessible.role: Accessible.StatusBar
        }
    }

    footer: Controls.DialogButtonBox {
        Controls.Button {
            text: KI18n.i18nc("@action:button", "Close")
            Controls.DialogButtonBox.buttonRole: Controls.DialogButtonBox.RejectRole
        }
        Controls.Button {
            objectName: "redactedOutputSaveButton"
            text: KI18n.i18nc("@action:button", "Save redacted copy…")
            icon.name: "document-save-as"
            Controls.DialogButtonBox.buttonRole: Controls.DialogButtonBox.ActionRole
            enabled: !!dialog.previewResult && dialog.validTerms && !!dialog.session && !dialog.session.privatePane
            onClicked: dialog.save()
        }
    }

    Dialogs.FileDialog {
        id: fileDialog
        objectName: "redactedOutputFileDialog"
        property var targetSession: null
        property string exportSelectionRevision: ""
        property var exportTerms: []
        title: KI18n.i18nc("@title:window", "Save Redacted Terminal Output")
        fileMode: Dialogs.FileDialog.SaveFile
        defaultSuffix: selectedNameFilter.index === 1 ? "jsonl" : "txt"
        nameFilters: [KI18n.i18nc("@item:inlistbox", "Plain text (*.txt)"),
            KI18n.i18nc("@item:inlistbox", "Structured text, export timestamp (*.jsonl)"),
            KI18n.i18nc("@item:inlistbox", "All files (*)")]
        onAccepted: {
            dialog.desktopIntegration.exportRedactedOutput(selectedFile, targetSession, selectedNameFilter.index === 1,
                                                            exportSelectionRevision, exportTerms);
            targetSession = null;
            exportSelectionRevision = "";
            exportTerms = [];
            dialog.close();
        }
        onRejected: {
            targetSession = null;
            exportSelectionRevision = "";
            exportTerms = [];
        }
    }
}
