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
    property var savedPrompts: []
    readonly property var commandPreviews: sessionModel.previewWorkgroupReviewCommands(workgroupName, promptField.text, modelField.text, targetSession)
    readonly property string reviewedRevision: commandPreviews.length > 0 ? commandPreviews[0].revision : ""
    readonly property bool validPrompt: promptField.text.trim().length > 0 && promptField.text.length <= 4096
        && sessionModel.validDraft(promptField.text)
    readonly property bool validModel: modelField.text.length === 0
        || (modelField.text.length <= 128 && /^[A-Za-z0-9._:\/-]{1,128}$/.test(modelField.text))

    parent: Controls.Overlay.overlay
    preferredWidth: Math.min(parent.width - Kirigami.Units.largeSpacing * 2, Kirigami.Units.gridUnit * 40)
    closePolicy: Controls.Popup.CloseOnEscape
    title: KI18n.i18nc("@title:window", "Start Workgroup Code Review")
    footer: PromptDialogFooter {
        onRejected: dialog.reject()
        action: Kirigami.Action {
            text: KI18n.i18nc("@action:button", "Start Review")
            icon.name: "system-run"
            enabled: dialog.validPrompt && dialog.validModel && dialog.commandPreviews.length > 0
                && dialog.targetSession && dialog.sessionModel.indexOf(dialog.targetSession) >= 0
            onTriggered: {
                if (dialog.sessionModel.enterWorkgroupWithReviewPrompt(dialog.targetSession, dialog.workgroupName, promptField.text,
                        modelField.text, dialog.reviewedRevision)) {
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
        savedPrompts = sessionModel.workgroupReviewPrompts()
        systemPromptField.text = sessionModel.workgroupReviewSystemPrompt(session)
        modelField.text = sessionModel.workgroupReviewModel()
        promptField.clear()
        savedPrompt.currentIndex = -1
        promptName.clear()
        errorText = ""
        open()
    }

    function savePrompt(): void {
        if (!validPrompt || promptName.text.trim().length === 0) {
            errorText = KI18n.i18nc("@info", "Enter a prompt and a name before saving it.")
            return
        }
        const name = promptName.text.trim()
        if (!sessionModel.saveWorkgroupReviewPrompt(name, promptField.text)) {
            errorText = KI18n.i18nc("@info", "The prompt could not be saved. Check its name, length and privacy state.")
            return
        }
        savedPrompts = sessionModel.workgroupReviewPrompts()
        for (let index = 0; index < savedPrompts.length; ++index) {
            if (savedPrompts[index].name === name) savedPrompt.currentIndex = index
        }
        promptName.clear()
        errorText = KI18n.i18nc("@info", "Review prompt saved.")
    }

    function removePrompt(): void {
        if (savedPrompt.currentIndex < 0 || savedPrompt.currentIndex >= savedPrompts.length) return
        if (!sessionModel.removeWorkgroupReviewPrompt(savedPrompts[savedPrompt.currentIndex].name)) {
            errorText = KI18n.i18nc("@info", "The saved prompt could not be removed.")
            return
        }
        savedPrompts = sessionModel.workgroupReviewPrompts()
        savedPrompt.currentIndex = -1
        errorText = ""
    }

    function saveSystemPrompt(): void {
        if (!sessionModel.saveWorkgroupReviewSystemPrompt(systemPromptField.text, targetSession)) {
            errorText = KI18n.i18nc("@info", "The system prompt could not be saved. Check its size and privacy state.")
            return
        }
        errorText = KI18n.i18nc("@info", "The Code Review system prompt was saved locally.")
    }

    onOpened: promptField.forceActiveFocus(Qt.PopupFocusReason)
    onClosed: {
        promptField.clear()
        systemPromptField.clear()
        savedPrompts = []
        modelField.clear()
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
        RowLayout {
            Layout.fillWidth: true
            Controls.ComboBox {
                id: savedPrompt
                objectName: "savedReviewPromptPicker"
                Layout.fillWidth: true
                model: dialog.savedPrompts
                textRole: "name"
                valueRole: "text"
                Accessible.name: KI18n.i18nc("@label", "Saved review prompts")
                onActivated: promptField.text = currentValue
            }
            Controls.Button {
                text: KI18n.i18nc("@action:button", "Remove Saved Prompt")
                enabled: savedPrompt.currentIndex >= 0
                onClicked: dialog.removePrompt()
            }
        }
        RowLayout {
            Layout.fillWidth: true
            Controls.TextField {
                id: promptName
                objectName: "savedPromptName"
                Layout.fillWidth: true
                maximumLength: 48
                placeholderText: KI18n.i18nc("@info:placeholder", "Name this prompt")
                Accessible.name: KI18n.i18nc("@label:textbox", "Saved prompt name")
            }
            Controls.Button {
                text: KI18n.i18nc("@action:button", "Save Prompt")
                enabled: dialog.validPrompt && promptName.text.trim().length > 0
                onClicked: dialog.savePrompt()
            }
        }
        Controls.Label {
            Layout.fillWidth: true
            text: KI18n.i18nc("@label", "Code Review model (optional)")
        }
        Controls.TextField {
            id: modelField
            objectName: "workgroupReviewModel"
            Layout.fillWidth: true
            maximumLength: 128
            placeholderText: KI18n.i18nc("@info:placeholder", "Leave empty to use the command's default model")
            Accessible.name: KI18n.i18nc("@label:textbox", "Code Review model")
            onTextChanged: dialog.errorText = ""
        }
        Controls.Label {
            Layout.fillWidth: true
            visible: modelField.text.length > 0 && !dialog.validModel
            text: KI18n.i18nc("@info", "Use only letters, numbers, period, underscore, colon, slash or hyphen in a model name.")
            wrapMode: Text.WordWrap
            Accessible.role: Accessible.StatusBar
        }
        RowLayout {
            Layout.fillWidth: true
            Controls.Label {
                Layout.fillWidth: true
                text: KI18n.i18nc("@label", "Code Review system guidance")
            }
            Controls.Button {
                objectName: "saveWorkgroupReviewSystemPrompt"
                text: KI18n.i18nc("@action:button", "Save System Prompt")
                enabled: systemPromptField.text.length <= 16384 && dialog.targetSession
                    && dialog.sessionModel.indexOf(dialog.targetSession) >= 0
                    && !dialog.targetSession.privatePane
                onClicked: dialog.saveSystemPrompt()
            }
        }
        Controls.Label {
            Layout.fillWidth: true
            wrapMode: Text.WordWrap
            text: KI18n.i18nc("@info", "Saved locally. Local review commands can use \\(codeReviewSystemPromptFile) without extra quotes; kwiNG shell-quotes the path. Remote delivery is not available yet.")
        }
        Controls.Label {
            Layout.fillWidth: true
            wrapMode: Text.WordWrap
            text: KI18n.i18nc("@info", "Claude Code can use \\(codeReviewSettingsFile) after --settings. Its local rules allow only this review session's clipping add and delete commands.")
        }
        WorkspaceTextArea {
            id: systemPromptField
            objectName: "workgroupReviewSystemPrompt"
            Layout.fillWidth: true
            Layout.preferredHeight: Kirigami.Units.gridUnit * 6
            maximumLength: 16384
            textFormat: TextEdit.PlainText
            wrapMode: TextEdit.Wrap
            placeholderText: KI18n.i18nc("@info:placeholder", "Optional reusable guidance for every Workgroup code review")
            Accessible.name: KI18n.i18nc("@label:textbox", "Reusable Code Review system guidance")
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
