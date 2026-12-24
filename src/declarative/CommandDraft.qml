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
    property bool filling: false
    property bool literalBraces: false
    property var parameterValues: []
    property bool rawAccepted: false
    property bool revealSecret: false
    readonly property bool validDraft: sessionModel.validDraft(editor.text)
    readonly property var templateInfo: sessionModel.templateInfo(editor.text)
    readonly property bool unresolved: !literalBraces && (!templateInfo.valid || templateInfo.parameters.length > 0)
    readonly property var expansion: filling ? sessionModel.expandTemplate(editor.text, parameterValues, rawAccepted) : ({valid: false, text: ""})
    readonly property bool reviewed: filling && expansion.valid && (!templateInfo.hasSecret || revealSecret)
    readonly property string finalText: filling ? (reviewed ? expansion.text : "") : editor.text
    readonly property bool canPaste: validDraft && (filling ? reviewed : !unresolved) && finalText.length > 0
        && targetId.length > 0 && sessionModel.currentPaneId() === targetId

    function resetParameters(): void {
        filling = false;
        parameterValues = [];
        rawAccepted = false;
        revealSecret = false;
    }

    function beginParameters(): void {
        parameterValues = templateInfo.parameters.map(() => "");
        rawAccepted = false;
        revealSecret = false;
        filling = true;
        message = "";
    }

    function setParameter(index: int, value: string): void {
        const next = parameterValues.slice();
        next[index] = value;
        parameterValues = next;
    }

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
        literalBraces = false;
        resetParameters();
    }
    onOpened: editor.forceActiveFocus()
    onClosed: {
        troubleshoot.close();
        editor.text = "";
        snippetName.text = "";
        targetId = "";
        targetLabel = "";
        records = [];
        deleting = false;
        literalBraces = false;
        resetParameters();
    }

    Controls.Dialog {
        id:troubleshoot
        parent:Controls.Overlay.overlay; anchors.centerIn:parent; modal:true
        width:Math.min(parent.width-32,Kirigami.Units.gridUnit*39)
        height:Math.min(parent.height-32,Kirigami.Units.gridUnit*31)
        title:KI18n.i18nc("@title:window","Offline troubleshooting")
        standardButtons:Controls.Dialog.Close
        property var advice:[]
        property bool analyzed:false
        property string selectedDraft:""
        property string status:""
        onAboutToShow:{excerpt.clear();advice=[];analyzed=false;selectedDraft="";replaceDraft.checked=false;status="";shellType.currentIndex=0;}
        onClosed:{excerpt.clear();advice=[];analyzed=false;selectedDraft="";replaceDraft.checked=false;status="";}
        contentItem:ColumnLayout {
            Controls.Label { Layout.fillWidth:true; wrapMode:Text.WordWrap
                text:KI18n.i18nc("@info","Match common error signatures locally. This is not an inferred root cause or an AI response. Nothing is sent, stored or executed. Review or redact the excerpt first.") }
            RowLayout {
                Layout.fillWidth:true
                Controls.Button {
                    text:KI18n.i18nc("@action:button","Preview recent pane output")
                    enabled:dialog.sessionModel.currentPaneId()===dialog.targetId&&!!dialog.sessionModel.currentSession&&!dialog.sessionModel.currentSession.privatePane
                    onClicked:{
                        const text=dialog.sessionModel.previewPaneOutput(dialog.targetId,true)
                        if(text.length){excerpt.text=text;troubleshoot.status=""}
                        else troubleshoot.status=KI18n.i18nc("@info","No safe complete recent output is available in the original normal-screen pane.")
                    }
                }
                Controls.ComboBox {
                    id:shellType
                    Layout.fillWidth:true
                    textRole:"label";valueRole:"value"
                    model:[{label:KI18n.i18nc("@item","Shell unknown"),value:"unknown"},{label:KI18n.i18nc("@item","POSIX shell"),value:"posix"},{label:"PowerShell",value:"powershell"}]
                    Accessible.name:KI18n.i18nc("@info:accessibility","Shell used by diagnostic drafts")
                    onActivated:{troubleshoot.advice=[];troubleshoot.analyzed=false;troubleshoot.selectedDraft="";replaceDraft.checked=false}
                }
            }
            Controls.ScrollView {
                Layout.fillWidth:true; Layout.preferredHeight:Kirigami.Units.gridUnit*6
                Controls.TextArea {
                    id:excerpt; textFormat:TextEdit.PlainText; wrapMode:TextEdit.WrapAnywhere
                    placeholderText:KI18n.i18nc("@info:placeholder","Paste or preview up to 8,192 characters of error output")
                    Accessible.name:placeholderText
                    onTextChanged:{troubleshoot.advice=[];troubleshoot.analyzed=false;troubleshoot.selectedDraft="";replaceDraft.checked=false;}
                }
            }
            Controls.Button {
                text:KI18n.i18nc("@action:button","Analyze reviewed text")
                enabled:excerpt.length>0&&excerpt.length<=8192&&dialog.sessionModel.validDraft(excerpt.text)
                onClicked:{troubleshoot.advice=dialog.sessionModel.terminalAdvice(excerpt.text,shellType.currentValue);troubleshoot.analyzed=true;troubleshoot.selectedDraft="";troubleshoot.status="";}
            }
            Controls.Label { Layout.fillWidth:true; visible:troubleshoot.analyzed&&!troubleshoot.advice.length; wrapMode:Text.WordWrap
                text:KI18n.i18nc("@info","No known error signature matched. Check the exact command, operating system and provider documentation; no diagnostic is guessed.") }
            Controls.ScrollView {
                id:resultsScroll; Layout.fillWidth:true; Layout.fillHeight:true
                ColumnLayout {
                    width:resultsScroll.availableWidth
                    Repeater {
                        model:troubleshoot.advice
                        delegate:ColumnLayout {
                            id:adviceRow
                            required property var modelData
                            Layout.fillWidth:true
                            Controls.Label { Layout.fillWidth:true; text:adviceRow.modelData.title; font.bold:true; wrapMode:Text.WordWrap; textFormat:Text.PlainText }
                            Controls.Label { Layout.fillWidth:true; text:adviceRow.modelData.detail; wrapMode:Text.WordWrap; textFormat:Text.PlainText }
                            Controls.RadioButton {
                                visible:adviceRow.modelData.draft.length>0
                                text:adviceRow.modelData.draft; font.family:"monospace"
                                checked:troubleshoot.selectedDraft===adviceRow.modelData.draft
                                onClicked:{troubleshoot.selectedDraft=adviceRow.modelData.draft;replaceDraft.checked=false}
                            }
                        }
                    }
                }
            }
            Controls.CheckBox { id:replaceDraft; visible:editor.length>0&&troubleshoot.selectedDraft.length>0
                text:KI18n.i18nc("@option:check","Replace the current unsubmitted draft") }
            Controls.Button {
                text:KI18n.i18nc("@action:button","Review selected diagnostic draft")
                enabled:troubleshoot.selectedDraft.length>0&&(!editor.length||replaceDraft.checked)
                onClicked:{editor.text=troubleshoot.selectedDraft;dialog.literalBraces=false;troubleshoot.close();editor.forceActiveFocus()}
            }
            Controls.Label { Layout.fillWidth:true; text:troubleshoot.status; wrapMode:Text.WordWrap; textFormat:Text.PlainText }
        }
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
            visible: !dialog.filling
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
                text:KI18n.i18nc("@action:button","Troubleshoot…")
                onClicked:troubleshoot.open()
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
            visible: !dialog.filling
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
                onTextChanged: {
                    dialog.deleting = false;
                    dialog.resetParameters();
                }
            }
        }

        Controls.Label {
            visible: !dialog.filling
            Layout.fillWidth: true
            wrapMode: Text.WordWrap
            text: !dialog.validDraft
                ? KI18n.i18nc("@info", "The draft is too long or contains hidden control characters. Remove them before copying or pasting.")
                : dialog.unresolved
                    ? (dialog.templateInfo.valid
                        ? KI18n.i18nc("@info", "Fill parameters before pasting. Use {{name}} or {{name:arg}} for a POSIX argument, :int for digits, :secret for a masked field, :raw for literal shell text.")
                        : KI18n.i18nc("@info", "Invalid or conflicting placeholder types, or too many parameters (maximum 16). If braces are literal, choose that option."))
                    : KI18n.i18nc("@info", "Nothing is run automatically. Pasting text with newlines may execute commands in some programs. Use Copy Only for password prompts or full-screen applications.")
            textFormat: Text.PlainText
        }

        RowLayout {
            visible: !dialog.filling && (dialog.unresolved || dialog.literalBraces)
            Layout.fillWidth: true
            Controls.CheckBox {
                text: KI18n.i18nc("@option:check", "Treat braces literally")
                checked: dialog.literalBraces
                onToggled: dialog.literalBraces = checked
            }
            Item { Layout.fillWidth: true }
            Controls.Button {
                text: KI18n.i18nc("@action:button", "Fill Parameters…")
                enabled: !dialog.literalBraces && dialog.templateInfo.valid && dialog.templateInfo.parameters.length > 0
                onClicked: dialog.beginParameters()
            }
        }

        Controls.ScrollView {
            visible: dialog.filling
            Layout.fillWidth: true
            Layout.fillHeight: true
            contentWidth: availableWidth
            ColumnLayout {
                width: parent.width
                Controls.Label {
                    Layout.fillWidth: true
                    wrapMode: Text.WordWrap
                    text: KI18n.i18nc("@info", "Place quoted arguments in unquoted argument positions in POSIX shells. Quoting is not validation of the command, its options, or another shell. Values are never saved to snippets.")
                }
                Repeater {
                    model: dialog.filling ? dialog.templateInfo.parameters : []
                    delegate: ColumnLayout {
                        id: parameter
                        required property var modelData
                        required property int index
                        Layout.fillWidth: true
                        Controls.Label {
                            text: parameter.modelData.name + " · " + parameter.modelData.type
                            textFormat: Text.PlainText
                            Layout.fillWidth: true
                        }
                        Controls.TextField {
                            Layout.fillWidth: true
                            maximumLength: 4096
                            Accessible.name: parameter.modelData.name
                            echoMode: parameter.modelData.type === "secret" ? TextInput.Password : TextInput.Normal
                            text: dialog.parameterValues[parameter.index] ?? ""
                            inputMethodHints: parameter.modelData.type === "secret" ? Qt.ImhHiddenText | Qt.ImhSensitiveData | Qt.ImhNoPredictiveText : Qt.ImhNone
                            onTextEdited: dialog.setParameter(parameter.index, text)
                        }
                    }
                }
                Controls.CheckBox {
                    visible: dialog.templateInfo.hasRaw
                    Layout.fillWidth: true
                    text: KI18n.i18nc("@option:check", "Accept raw shell syntax (not quoted)")
                    checked: dialog.rawAccepted
                    onToggled: dialog.rawAccepted = checked
                }
                Controls.CheckBox {
                    visible: dialog.templateInfo.hasSecret
                    Layout.fillWidth: true
                    text: KI18n.i18nc("@option:check", "Reveal complete draft for review")
                    checked: dialog.revealSecret
                    onToggled: dialog.revealSecret = checked
                }
                Controls.Label {
                    visible: dialog.templateInfo.hasSecret
                    Layout.fillWidth: true
                    wrapMode: Text.WordWrap
                    text: KI18n.i18nc("@info", "The shell may echo or save secrets in history. Use the program's password prompt instead when possible.")
                }
                Controls.Label {
                    Layout.fillWidth: true
                    wrapMode: Text.WordWrap
                    text: dialog.reviewed ? KI18n.i18nc("@label", "Review exact text to paste (no Enter appended)")
                        : KI18n.i18nc("@info", "Complete all fields with valid values and acknowledge any raw or secret values.")
                }
                Controls.TextArea {
                    Layout.fillWidth: true
                    visible: dialog.reviewed
                    readOnly: true
                    text: dialog.finalText
                    textFormat: TextEdit.PlainText
                    wrapMode: TextEdit.Wrap
                    font.family: "monospace"
                    Accessible.name: KI18n.i18nc("@info:accessibility", "Expanded command, read only")
                }
                Controls.Button {
                    text: KI18n.i18nc("@action:button", "Back to Template")
                    onClicked: dialog.resetParameters()
                }
            }
        }

        RowLayout {
            visible: !dialog.filling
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
            text: dialog.unresolved && !dialog.filling ? KI18n.i18nc("@action:button", "Copy Template") : KI18n.i18nc("@action:button", "Copy Only")
            Controls.DialogButtonBox.buttonRole: Controls.DialogButtonBox.ActionRole
            enabled: dialog.validDraft && dialog.finalText.length > 0 && (!dialog.filling || (dialog.reviewed && !dialog.templateInfo.hasSecret))
            onClicked: {
                dialog.message = dialog.sessionModel.copyDraft(dialog.finalText) ? KI18n.i18nc("@info", "Copied to clipboard.") : KI18n.i18nc("@info", "Clipboard unavailable.");
            }
        }
        Controls.Button {
            objectName: "pasteReviewedDraft"
            text: KI18n.i18nc("@action:button", "Paste Reviewed Text")
            Controls.DialogButtonBox.buttonRole: Controls.DialogButtonBox.ActionRole
            enabled: dialog.canPaste
            onClicked: {
                if (dialog.sessionModel.pasteDraft(dialog.targetId, dialog.finalText)) {
                    dialog.close();
                } else {
                    dialog.message = KI18n.i18nc("@info", "The target changed, is read-only, or is not ready for input. Nothing was pasted.");
                }
            }
        }
    }
}
