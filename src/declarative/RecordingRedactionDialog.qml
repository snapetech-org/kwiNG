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

    required property RecordingPlayback playback
    property string recordingId: ""
    property int version: 3
    property var previewResult: null
    property string message: ""
    readonly property var terms: termsField.text.split(/\r?\n/).filter(term => term.length > 0)
    readonly property bool validTerms: terms.length > 0 && terms.length <= 16
        && terms.every(term => term.length <= 256 && term.trim().length > 0
            && !/[\u0000-\u001f\u007f-\u009f\u061c\u200e\u200f\u202a-\u202e\u2066-\u2069]/.test(term))
        && new Set(terms).size === terms.length

    signal exported(bool success)

    objectName: "recordingRedactionDialog"
    title: KI18n.i18nc("@title:window", "Review Redacted Recording Export")
    modal: true
    anchors.centerIn: parent
    width: Math.min(parent.width - Kirigami.Units.largeSpacing * 2, Kirigami.Units.gridUnit * 42)
    height: Math.min(parent.height - Kirigami.Units.largeSpacing * 2, Kirigami.Units.gridUnit * 40)

    function review(): void {
        if (!playback || recordingId.length === 0 || !validTerms) {
            message = KI18n.i18nc("@info", "Enter one to 16 unique literal terms, each at most 256 characters.");
            previewResult = null;
            return;
        }
        const result = playback.previewRedactedPortableRecording(recordingId, terms);
        previewResult = result.valid ? result : null;
        message = result.valid ? "" : result.error;
    }

    function save(): void {
        if (!previewResult || !validTerms) return;
        destination.reviewedId = recordingId;
        destination.reviewedVersion = version;
        destination.reviewedTerms = terms.slice();
        destination.reviewRevision = previewResult.revision;
        destination.open();
    }

    onAboutToShow: {
        termsField.clear();
        previewResult = null;
        message = "";
    }
    onClosed: {
        destination.close();
        destination.reviewedId = "";
        destination.reviewedTerms = [];
        destination.reviewRevision = "";
        recordingId = "";
        previewResult = null;
        message = "";
        termsField.clear();
    }

    contentItem: ColumnLayout {
        spacing: Kirigami.Units.smallSpacing
        Controls.Label {
            Layout.fillWidth: true
            wrapMode: Text.WordWrap
            text: KI18n.i18nc("@info", "Enter exact, case-sensitive literal text to replace with [REDACTED] in output events. Terms are temporary and are not saved. This does not find unknown secrets. Redacting bytes inside terminal graphics or control sequences can change their behavior.")
        }
        Controls.Label {
            Layout.fillWidth: true
            text: KI18n.i18nc("@label:textbox", "Literal terms, one per line")
        }
        Controls.TextArea {
            id: termsField
            objectName: "recordingRedactionTerms"
            Layout.fillWidth: true
            Layout.preferredHeight: Kirigami.Units.gridUnit * 5
            placeholderText: KI18n.i18nc("@info:placeholder", "token-value\nprivate.example")
            selectByMouse: true
            wrapMode: TextEdit.NoWrap
            textFormat: TextEdit.PlainText
            Accessible.name: KI18n.i18nc("@info:accessibility", "Temporary literal recording redaction terms")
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
                objectName: "recordingRedactionPreviewButton"
                text: KI18n.i18nc("@action:button", "Preview redaction")
                enabled: dialog.validTerms && dialog.recordingId.length > 0
                onClicked: dialog.review()
            }
            Controls.Label {
                Layout.fillWidth: true
                visible: !!dialog.previewResult
                wrapMode: Text.WordWrap
                text: dialog.previewResult
                    ? KI18n.i18ncp("@info", "%1 replacement in recording", "%1 replacements in recording", dialog.previewResult.replacements)
                      + (dialog.previewResult.truncated ? KI18n.i18nc("@info", " · Preview sample truncated") : "")
                    : ""
            }
        }
        Controls.ScrollView {
            Layout.fillWidth: true
            Layout.fillHeight: true
            visible: !!dialog.previewResult
            contentWidth: availableWidth
            Controls.TextArea {
                objectName: "recordingRedactionPreviewText"
                readOnly: true
                selectByMouse: true
                wrapMode: TextEdit.WrapAnywhere
                textFormat: TextEdit.PlainText
                text: dialog.previewResult?.preview ?? ""
                Accessible.name: KI18n.i18nc("@info:accessibility", "Redacted recording output sample")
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
            objectName: "recordingRedactionSaveButton"
            text: KI18n.i18nc("@action:button", "Save redacted copy…")
            icon.name: "document-save-as"
            Controls.DialogButtonBox.buttonRole: Controls.DialogButtonBox.ActionRole
            enabled: !!dialog.previewResult && dialog.validTerms
            onClicked: dialog.save()
        }
    }

    Dialogs.FileDialog {
        id: destination
        property string reviewedId: ""
        property int reviewedVersion: 3
        property var reviewedTerms: []
        property string reviewRevision: ""
        title: KI18n.i18nc("@title:window", "Save Redacted Portable Recording")
        fileMode: Dialogs.FileDialog.SaveFile
        defaultSuffix: "cast"
        nameFilters: [KI18n.i18nc("@item:inlistbox", "asciicast v2 or v3 (*.cast)")]
        onAccepted: {
            const ok = dialog.playback.exportRedactedPortableRecording(reviewedId, selectedFile, true, reviewedVersion,
                                                                        reviewedTerms, reviewRevision);
            dialog.exported(ok);
            reviewedId = "";
            reviewedTerms = [];
            reviewRevision = "";
            dialog.close();
        }
        onRejected: {
            reviewedId = "";
            reviewedTerms = [];
            reviewRevision = "";
        }
    }
}
