// SPDX-License-Identifier: GPL-2.0-or-later
pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls as Controls
import QtQuick.Layouts
import org.kde.ki18n
import org.kde.kirigami as Kirigami
import io.github.snapetech_org.kwing

Kirigami.PromptDialog {
    id: dialog
    objectName: "workgroupReviewPromptDialog"
    required property TabModel sessionModel
    property TerminalSession targetSession: null
    property string workgroupName: ""
    property string errorText: ""
    readonly property var commandPreviews: sessionModel.previewWorkgroupReviewCommands(workgroupName, promptField.text)
    readonly property bool validPrompt: promptField.text.trim().length > 0 && promptField.text.length <= 4096
        && sessionModel.validDraft(promptField.text)

    parent: Controls.Overlay.overlay
    preferredWidth: Math.min(parent.width - Kirigami.Units.largeSpacing * 2, Kirigami.Units.gridUnit * 40)
    closePolicy: Controls.Popup.CloseOnEscape
    title: KI18n.i18nc("@title:window", "Start Workgroup Code Review")
    footer: PromptDialogFooter {
        onRejected: dialog.reject()
        action: Kirigami.Action {
            text: KI18n.i18nc("@action:button", "Start Review")
            icon.name: "system-run"
            enabled: dialog.validPrompt && dialog.commandPreviews.length > 0
                && dialog.targetSession && dialog.sessionModel.indexOf(dialog.targetSession) >= 0
            onTriggered: {
                if (dialog.sessionModel.enterWorkgroupWithReviewPrompt(dialog.targetSession, dialog.workgroupName, promptField.text)) {
                    dialog.accept()
                } else {
                    dialog.errorText = KI18n.i18nc("@info", "The Workgroup changed or the review command is no longer valid. Review the definition and try again.")
                }
            }
        }
    }

    function openForWorkgroup(session: TerminalSession, name: string): void {
        targetSession = session
        workgroupName = name
        promptField.clear()
        errorText = ""
        open()
    }

    onOpened: promptField.forceActiveFocus(Qt.PopupFocusReason)
    onClosed: {
        promptField.clear()
        targetSession = null
        workgroupName = ""
        errorText = ""
    }

    ColumnLayout {
        Layout.fillWidth: true
        spacing: Kirigami.Units.smallSpacing

        Controls.Label {
            Layout.fillWidth: true
            wrapMode: Text.WordWrap
            text: KI18n.i18nc("@info", "Enter the review request. The prompt placeholder is shell-quoted as one argument in each configured Code Review command.")
        }
        WorkspaceTextArea {
            id: promptField
            objectName: "workgroupReviewPrompt"
            Layout.fillWidth: true
            Layout.preferredHeight: Kirigami.Units.gridUnit * 8
            maximumLength: 4096
            textFormat: TextEdit.PlainText
            wrapMode: TextEdit.Wrap
            placeholderText: KI18n.i18nc("@info:placeholder", "Review the changes for correctness, regressions, and missing tests")
            Accessible.name: KI18n.i18nc("@label:textbox", "Code review prompt")
            onTextChanged: dialog.errorText = ""
        }
        Controls.Label {
            Layout.fillWidth: true
            text: KI18n.i18nc("@label", "Commands that will run")
        }
        WorkspaceTextArea {
            objectName: "workgroupReviewCommandPreview"
            Layout.fillWidth: true
            Layout.preferredHeight: Kirigami.Units.gridUnit * 8
            readOnly: true
            selectByMouse: true
            textFormat: TextEdit.PlainText
            wrapMode: TextEdit.WrapAnywhere
            text: dialog.commandPreviews.map(item => item.name + "\n" + item.command).join("\n\n")
            placeholderText: KI18n.i18nc("@info:placeholder", "Enter a valid prompt to preview the command")
            Accessible.name: KI18n.i18nc("@info:accessibility", "Exact Code Review commands")
        }
        Controls.Label {
            Layout.fillWidth: true
            visible: dialog.errorText.length > 0
            text: dialog.errorText
            wrapMode: Text.WordWrap
            Accessible.role: Accessible.StatusBar
        }
    }
}
