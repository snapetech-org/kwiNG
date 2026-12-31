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
    property string snippetQuery: ""
    property var selectedSnippetGroup: null
    property string targetId: ""
    property string reviewedContext: ""
    property string targetLabel: ""
    property string message: ""
    property bool deleting: false
    property bool filling: false
    property bool literalBraces: false
    property var parameterValues: []
    property bool rawAccepted: false
    property bool revealSecret: false
    property bool confirmSavedCredentials: false
    readonly property bool validDraft: sessionModel.validDraft(editor.text)
    readonly property var templateInfo: sessionModel.templateInfo(editor.text)
    readonly property bool unresolved: !literalBraces && (!templateInfo.valid || templateInfo.parameters.length > 0)
    readonly property var expansion: filling && (!templateInfo.hasSecret || revealSecret)
        ? sessionModel.expandTemplate(editor.text, parameterValues, rawAccepted) : ({valid: false, text: ""})
    readonly property bool reviewed: filling && expansion.valid && (!templateInfo.hasSecret || revealSecret)
    readonly property string finalText: filling ? (reviewed ? expansion.text : "") : editor.text
    readonly property bool canPaste: validDraft && (filling ? reviewed : !unresolved) && finalText.length > 0
        && sessionModel.currentSession?.contextRevision === reviewedContext
        && !sessionModel.currentSession?.privilegeBoundary
        && targetId.length > 0 && sessionModel.currentPaneId() === targetId
    readonly property var snippetGroups: {
        const groups = Array.from(new Set(records.map(record => (record.group || "").trim()))).sort((a, b) => a.localeCompare(b));
        return [{ label: KI18n.i18nc("@item:inlistbox", "All groups"), value: null },
            { label: KI18n.i18nc("@item:inlistbox", "Ungrouped"), value: "" },
            ...groups.filter(group => group.length > 0).map(group => ({ label: group, value: group }))];
    }
    readonly property var filteredSnippets: records.filter(record => {
        const query = snippetQuery.trim().toLocaleLowerCase();
        const textMatches = query.length === 0 || [record.name, record.group || "", ...(record.tags || [])]
            .some(value => value.toLocaleLowerCase().includes(query));
        return textMatches && (selectedSnippetGroup === null || (record.group || "") === selectedSnippetGroup);
    })

    CredentialVault {
        id: templateVault
        onDraftSecretReady: function(parameterName, secretValue) {
            const index = dialog.templateInfo.parameters.findIndex(parameter => parameter.name === parameterName && parameter.type === "secret");
            if (dialog.visible && dialog.filling && dialog.targetId === dialog.sessionModel.currentPaneId() && index >= 0) {
                dialog.setParameter(index, secretValue);
                dialog.revealSecret = false;
                dialog.message = KI18n.i18nc("@info", "Loaded into the masked field. Reveal the exact command when you are ready to review it.");
            }
        }
    }

    // The buffer is window-local. Never persist unsaved input or expanded secrets.
    readonly property bool draftDirty: (editor.length > 0 || snippetName.text.length > 0)
        && !records.some(record => record.name === snippetName.text.trim() && record.value === editor.text)
        || parameterValues.some(value => value.length > 0)
    readonly property bool dirty: draftDirty || runbook.dirty
    closePolicy: dirty ? Controls.Popup.NoAutoClose : Controls.Popup.CloseOnEscape

    function reviewClose(): void {
        if (runbook.visible) {
            if (advancedStep.visible) advancedStep.close();
            runbook.requestClose();
        } else if (execution.visible || troubleshoot.visible) {
            dialog.message = KI18n.i18nc("@info", "Finish reviewing the draft before closing the window.");
        } else {
            review.before(draftDirty, () => dialog.close());
        }
    }

    function editText(text: string): void {
        open();
        editor.text = text;
    }

    Controls.Dialog {
        id: review
        objectName: "discardDraftReview"
        parent: Controls.Overlay.overlay
        anchors.centerIn: parent
        modal: true
        closePolicy: Controls.Popup.CloseOnEscape
        width: Math.min(parent.width - 24, Kirigami.Units.gridUnit * 26)
        title: KI18n.i18nc("@title:window", "Discard unsaved changes?")
        property var pending: null
        function before(modified: bool, perform: var): void {
            if (visible) return;
            if (!modified) { perform(); return; }
            pending = perform;
            open();
        }
        contentItem: ColumnLayout {
            Controls.Label {
                Layout.fillWidth: true
                wrapMode: Text.WordWrap
                text: runbook.visible
                    ? KI18n.i18nc("@info", "Keep editing to apply the step or save the runbook.")
                    : KI18n.i18nc("@info", "Discarding clears the draft and any filled parameters.")
            }
        }
        footer: Controls.DialogButtonBox {
            Controls.Button {
                id: keepEditing
                text: KI18n.i18nc("@action:button", "Keep Editing")
                Controls.DialogButtonBox.buttonRole: Controls.DialogButtonBox.RejectRole
            }
            Controls.Button {
                visible: !runbook.visible && !dialog.filling && editor.length > 0 && dialog.validDraft
                text: KI18n.i18nc("@action:button", "Copy Draft")
                Controls.DialogButtonBox.buttonRole: Controls.DialogButtonBox.ActionRole
                onClicked: if (dialog.sessionModel.copyDraft(editor.text)) review.reject()
            }
            Controls.Button {
                text: KI18n.i18nc("@action:button", "Discard")
                Controls.DialogButtonBox.buttonRole: Controls.DialogButtonBox.DestructiveRole
                onClicked: review.accept()
            }
        }
        onOpened: keepEditing.forceActiveFocus()
        onRejected: pending = null
        onAccepted: {
            const perform = pending;
            pending = null;
            if (perform) perform();
        }
    }

    function resetParameters(): void {
        filling = false;
        parameterValues = [];
        rawAccepted = false;
        revealSecret = false;
        confirmSavedCredentials = false;
        templateVault.discardPaste();
    }

    function beginParameters(): void {
        parameterValues = templateInfo.parameters.map(parameter => parameter.type === "choice" ? parameter.default : "");
        rawAccepted = false;
        revealSecret = false;
        confirmSavedCredentials = false;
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

    function openExecution(): void {
        if (!visible) open()
        execution.open()
    }

    function openNamedExecution(name: string, revision: string): bool {
        if (!visible) open()
        return execution.openNamed(name, revision)
    }
    function refresh(): void {
        records = sessionModel.snippets();
        snippetBox.currentIndex = -1;
        groupFilter.currentIndex = 0;
        selectedSnippetGroup = null;
    }

    function exists(name: string): bool {
        return records.some(record => record.name === name);
    }

    onAboutToShow: {
        targetId = sessionModel.currentPaneId();
        reviewedContext = sessionModel.currentSession?.contextRevision ?? "";
        const target = sessionModel.paneEntries().find(entry => entry.id === targetId);
        targetLabel = target ? target.label + " · " + target.context : "";
        refresh();
        snippetQuery = "";
        snippetSearch.text = "";
        editor.text = "";
        snippetName.text = "";
        snippetGroup.text = "";
        snippetTags.text = "";
        message = "";
        deleting = false;
        literalBraces = false;
        resetParameters();
    }
    onOpened: if (!execution.visible) editor.forceActiveFocus()
    onClosed: {
        templateVault.discardPaste();
        troubleshoot.close();
        runbook.close();
        execution.close();
        editor.text = "";
        snippetName.text = "";
        snippetGroup.text = "";
        snippetTags.text = "";
        targetId = "";
        targetLabel = "";
        records = [];
        snippetQuery = "";
        snippetSearch.text = "";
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
                WorkspaceTextArea {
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
            Controls.Label {
                Layout.fillWidth: true
                text: troubleshoot.status
                wrapMode: Text.WordWrap
                textFormat: Text.PlainText
                Accessible.role: Accessible.StatusBar
                Accessible.name: text
                onTextChanged: if (visible && this.text.length > 0) Accessible.announce(this.text, Accessible.Polite)
            }
        }
    }

    RunbookExecutionDialog {
        id: execution
        parent: Controls.Overlay.overlay
        sessionModel: dialog.sessionModel
        onDraftRequested: text => review.before(dialog.draftDirty, () => {
            dialog.targetId = dialog.sessionModel.currentPaneId()
            dialog.reviewedContext = dialog.sessionModel.currentSession?.contextRevision ?? ""
            const target = dialog.sessionModel.paneEntries().find(entry => entry.id === dialog.targetId)
            dialog.targetLabel = target ? target.label + " · " + target.context : ""
            dialog.literalBraces = false
            dialog.resetParameters()
            editor.text = text
            editor.forceActiveFocus()
        })
        onInspectRequested: dialog.reviewClose()
    }

    Controls.Dialog {
        id: runbook
        objectName: "reviewedMacroDialog"
        parent: Controls.Overlay.overlay
        anchors.centerIn: parent
        modal: true
        width: Math.min(parent.width - 32, Kirigami.Units.gridUnit * 44)
        height: Math.min(parent.height - 32, Kirigami.Units.gridUnit * 34)
        title: KI18n.i18nc("@title:window", "Reviewed Macros and Runbooks")
        closePolicy: dirty ? Controls.Popup.NoAutoClose : Controls.Popup.CloseOnEscape
        readonly property string currentStep: JSON.stringify([stepLabel.text, stepText.text, stepKind.currentIndex,
            prerequisites, compensation, commandTimeout, compensationTimeout, inputDeclarations, acceptedExitCodes])
        property string appliedStep: ""
        readonly property bool stepDirty: visible && currentStep !== appliedStep
        readonly property bool dirty: visible && (stepDirty || advancedStep.visible
            || macroName.text !== (reviewed?.name ?? "") || JSON.stringify(steps) !== JSON.stringify(reviewed?.steps ?? []))
        function requestClose(): void { review.before(dirty, () => close()); }
        footer: Controls.DialogButtonBox {
            Controls.Button {
                text: KI18n.i18nc("@action:button", "Close")
                Controls.DialogButtonBox.buttonRole: Controls.DialogButtonBox.ActionRole
                onClicked: runbook.requestClose()
            }
        }
        property var recipes: []
        property var steps: []
        property var reviewed: null
        property int selected: -1
        property var prerequisites: []
        property string compensation: ""
        property int commandTimeout: 0
        property int compensationTimeout: 0
        property string inputDeclarations: ""
        property string acceptedExitCodes: "0"
        readonly property bool graphEnabled: steps.length > 0 && !!steps[0].id
        property string status: ""
        readonly property bool eligible: dialog.sessionModel.currentPaneId() === dialog.targetId
            && dialog.sessionModel.currentSession?.contextRevision === dialog.reviewedContext
            && !dialog.sessionModel.currentSession?.privilegeBoundary
            && !!dialog.sessionModel.currentSession && !dialog.sessionModel.currentSession.privatePane
        function refresh(): void {
            recipes = eligible ? dialog.sessionModel.macroRecipes() : [];
            macroBox.currentIndex = -1;
        }
        function loadMacro(index: int): void {
            const recipe = recipes[index];
            if (!recipe || !eligible) return;
            reviewed = recipe;
            deleteMacro.checked = false;
            macroName.text = recipe.name;
            steps = recipe.steps.slice();
            newStep();
            status = KI18n.i18nc("@info", "Runbook loaded. No step has been performed.");
        }
        function newStep(): void {
            selected = -1; stepLabel.clear(); stepKind.currentIndex = 0; stepText.clear(); replaceExisting.checked = false;
            prerequisites = graphEnabled ? [steps[steps.length - 1].id] : [];
            compensation = ""; commandTimeout = 0; compensationTimeout = 0; inputDeclarations = ""; acceptedExitCodes = "0";
            appliedStep = currentStep;
        }
        function selectStep(index: int): void {
            const step = steps[index];
            if (!step) return;
            selected = index; stepLabel.text = step.label; stepText.text = step.text;
            stepKind.currentIndex = ["draft","copy","note","command","wait"].indexOf(step.kind);
            prerequisites = (step.requires ?? []).slice();
            compensation = step.rollback ?? "";
            commandTimeout = step.timeoutSeconds ?? 0; compensationTimeout = step.rollbackTimeoutSeconds ?? 0;
            inputDeclarations = Object.keys(step.inputs ?? {}).map(key => key + ":" + step.inputs[key]).join(", ");
            acceptedExitCodes = (step.successExitCodes ?? [0]).join(", ");
            replaceExisting.checked = false;
            appliedStep = currentStep;
        }
        function enableGraph(): void {
            if (graphEnabled || !steps.length) return;
            steps = steps.map((step, index) => Object.assign({}, step, {
                id: "step-" + (index + 1), requires: index ? ["step-" + index] : []
            }));
            prerequisites = selected >= 0 ? steps[selected].requires.slice() : [steps[steps.length - 1].id];
        }
        function togglePrerequisite(id: string, checked: bool): void {
            prerequisites = checked ? prerequisites.concat([id]) : prerequisites.filter(value => value !== id);
        }
        function updateStep(): void {
            if (stepKind.currentIndex === 4 && (!/^[1-9][0-9]*$/.test(stepText.text) || Number(stepText.text) > 3600)) return;
            if (!eligible || !stepLabel.text.trim().length || !stepText.text.trim().length || stepText.length > 4096) return;
            const list = steps.slice();
            const step = {label: stepLabel.text.trim(), kind: ["draft","copy","note","command","wait"][stepKind.currentIndex], text: stepText.text};
            if (graphEnabled) {
                let id = selected >= 0 ? list[selected].id : "";
                if (!id) {
                    let number = 1;
                    while (list.some(row => row.id === "step-" + number)) ++number;
                    id = "step-" + number;
                }
                step.id = id;
                step.requires = prerequisites.slice();
            }
            if (step.kind === "command") {
                const inputs = {};
                for (const entry of inputDeclarations.split(",")) {
                    if (!entry.trim().length) continue;
                    const match = /^([A-Z][A-Z0-9_]{0,31}):(text|integer|boolean|path)$/.exec(entry.trim());
                    if (!match || inputs[match[1]] || Object.keys(inputs).length >= 8) {
                        status = KI18n.i18nc("@info","Invalid input declaration. Use up to eight distinct NAME:type entries.");
                        return;
                    }
                    inputs[match[1]] = match[2];
                }
                if (Object.keys(inputs).length) step.inputs = inputs;
                const accepted = acceptedExitCodes.split(",").map(value => value.trim());
                if (accepted.length > 8 || accepted.some(value => !/^(0|[1-9][0-9]{0,2})$/.test(value) || Number(value) > 255)
                    || accepted.some((value,index) => accepted.indexOf(value) !== index)) {
                    status = KI18n.i18nc("@info","Enter one to eight distinct exit codes from 0 to 255.");
                    return;
                }
                if (accepted.length !== 1 || accepted[0] !== "0") step.successExitCodes = accepted.map(Number);
                if (commandTimeout) step.timeoutSeconds = commandTimeout;
                if (compensation.trim().length) {
                    step.rollback = compensation;
                    if (compensationTimeout) step.rollbackTimeoutSeconds = compensationTimeout;
                }
            }
            if (selected < 0) { if (list.length >= 16) return; list.push(step); selected = list.length - 1; }
            else list[selected] = step;
            steps = list;
            appliedStep = currentStep;
        }
        function moveStep(delta: int): void {
            const next = selected + delta;
            if (selected < 0 || next < 0 || next >= steps.length) return;
            const list = steps.slice();
            const step = list.splice(selected, 1)[0];
            list.splice(next, 0, step);
            steps = list; selected = next;
        }
        onAboutToShow: {
            reviewed = null; steps = []; macroName.clear(); newStep(); deleteMacro.checked = false; status = ""; refresh();
        }
        onClosed: {
            reviewed = null; recipes = []; steps = []; macroName.clear(); newStep(); deleteMacro.checked = false; status = "";
        }
        onEligibleChanged: if (visible && !eligible) {
            advancedStep.close();
            if (!dirty) close();
            else status = KI18n.i18nc("@info", "The original pane is unavailable. Copy any unfinished changes before closing.");
        }
        Controls.Dialog {
            id: advancedStep
            objectName: "macroAdvancedStep"
            parent: Controls.Overlay.overlay
            anchors.centerIn: parent
            modal: true
            width: Math.min(parent.width - 32, Kirigami.Units.gridUnit * 36)
            height: Math.min(parent.height - 32, Kirigami.Units.gridUnit * 35)
            title: KI18n.i18nc("@title:window","Step execution options")
            standardButtons: Controls.Dialog.Close
            onAboutToShow: {
                rollbackText.text = runbook.compensation
                forwardTimeout.value = runbook.commandTimeout
                undoTimeout.value = runbook.compensationTimeout
                inputSpec.text = runbook.inputDeclarations
                acceptedCodes.text = runbook.acceptedExitCodes
            }
            onAboutToHide: if (runbook.eligible) {
                runbook.compensation = rollbackText.text
                runbook.commandTimeout = forwardTimeout.value
                runbook.compensationTimeout = undoTimeout.value
                runbook.inputDeclarations = inputSpec.text
                runbook.acceptedExitCodes = acceptedCodes.text
            }
            onClosed: { rollbackText.clear(); inputSpec.clear(); acceptedCodes.clear() }
            contentItem: Controls.ScrollView {
                id: advancedScroll
                contentWidth: availableWidth
                ColumnLayout {
                    width: advancedScroll.availableWidth
                    Controls.Label {
                        Layout.fillWidth: true; wrapMode: Text.WordWrap
                        text: KI18n.i18nc("@info","Dependencies determine execution order. Skipped prerequisites block dependent steps. Independent command or delay steps may run in reviewed parallel batches.")
                    }
                    Controls.Button {
                        visible: !runbook.graphEnabled
                        enabled: runbook.steps.length > 0
                        text: KI18n.i18nc("@action:button","Enable explicit prerequisites")
                        onClicked: runbook.enableGraph()
                    }
                    Controls.ScrollView {
                        id: prerequisiteScroll
                        visible: runbook.graphEnabled
                        Layout.fillWidth: true; Layout.preferredHeight: Kirigami.Units.gridUnit * 7
                        contentWidth: availableWidth
                        ColumnLayout {
                            width: prerequisiteScroll.availableWidth
                            Repeater {
                                model: runbook.steps
                                delegate: Controls.CheckBox {
                                    required property var modelData
                                    required property int index
                                    visible: index !== runbook.selected
                                    Layout.fillWidth: true
                                    text: modelData.label
                                    checked: (runbook.prerequisites ?? []).includes(modelData.id)
                                    onToggled: runbook.togglePrerequisite(modelData.id, checked)
                                }
                            }
                        }
                    }
                    Controls.Label {
                        Layout.fillWidth: true; wrapMode: Text.WordWrap
                        visible: stepKind.currentIndex === 3
                        text: KI18n.i18nc("@info","Optional command timeout in seconds (0 means no automatic stop). A timeout requires inspection, not automatic retry.")
                    }
                    RowLayout {
                        visible: stepKind.currentIndex === 3
                        Controls.Label { text: KI18n.i18nc("@label","Forward timeout") }
                        Controls.SpinBox {
                            id: forwardTimeout
                            from: 0; to: 3600; editable: true
                            Accessible.name: KI18n.i18nc("@label","Forward command timeout in seconds")
                        }
                        Controls.Label { text: KI18n.i18nc("@label","Compensation timeout") }
                        Controls.SpinBox {
                            id: undoTimeout
                            from: 0; to: 3600; editable: true
                            enabled: rollbackText.text.trim().length > 0
                            Accessible.name: KI18n.i18nc("@label","Compensation command timeout in seconds")
                        }
                    }
                    Controls.Label {
                        visible: stepKind.currentIndex === 3
                        Layout.fillWidth: true; wrapMode: Text.WordWrap
                        text: KI18n.i18nc("@info","Non-secret runtime inputs: comma-separated NAME:type (text, integer, boolean, path). Read them as quoted environment variables, e.g. \"$KWI_INPUT_TARGET\" in sh or $env:KWI_INPUT_TARGET in PowerShell. Never evaluate an input as code.")
                    }
                    Controls.TextField {
                        id: inputSpec
                        visible: stepKind.currentIndex === 3
                        Layout.fillWidth: true
                        placeholderText: "TARGET:path, COUNT:integer"
                        Accessible.name: KI18n.i18nc("@label","Runtime input declarations")
                    }
                    RowLayout {
                        visible: stepKind.currentIndex === 3
                        Controls.Label {
                            Layout.fillWidth: true; wrapMode: Text.WordWrap
                            text: KI18n.i18nc("@label","Accepted exit codes (0 normally means success; some tools use other results). Only exit 0 qualifies for compensation.")
                        }
                        Controls.TextField {
                            id: acceptedCodes
                            Layout.preferredWidth: Kirigami.Units.gridUnit * 8
                            Accessible.name: KI18n.i18nc("@label","Comma-separated accepted exit codes")
                            placeholderText: "0"
                        }
                    }
                    Controls.Label {
                        Layout.fillWidth: true; wrapMode: Text.WordWrap
                        visible: stepKind.currentIndex === 3
                        text: KI18n.i18nc("@info","Optional exact local shell command to compensate for this successful step. Rollback requires a separate review; it cannot guarantee undoing every effect.")
                    }
                    Controls.ScrollView {
                        visible: stepKind.currentIndex === 3
                        Layout.fillWidth: true; Layout.preferredHeight: Kirigami.Units.gridUnit * 7
                        contentWidth: availableWidth
                        WorkspaceTextArea {
                            id: rollbackText
                            placeholderText: KI18n.i18nc("@info:placeholder","Optional compensating shell command")
                            Accessible.name: placeholderText
                            textFormat: TextEdit.PlainText; wrapMode: TextEdit.WrapAnywhere
                        }
                    }
                    Controls.Label {
                        visible: stepKind.currentIndex === 3
                        text: KI18n.i18nc("@info","%1 / 4,096 characters",rollbackText.length)
                    }
                    Controls.Label {
                        Layout.fillWidth: true; wrapMode: Text.WordWrap
                        text: KI18n.i18nc("@info","Use Insert or Update step, then Save runbook to persist changes.")
                    }
                }
            }
        }
        contentItem: ColumnLayout {
            Controls.Label {
                Layout.fillWidth: true; wrapMode: Text.WordWrap
                text: KI18n.i18nc("@info", "Compose drafts, clipboard steps, notes, local shell commands and delays. Nothing runs on load. Save only reusable text, never credentials. Executable steps use exact shell text; parameters remain available for reviewed drafts.")
            }
            RowLayout {
                Layout.fillWidth: true
                Controls.ComboBox {
                    id: macroBox
                    Layout.fillWidth: true
                    model: runbook.recipes; textRole: "name"
                    displayText: currentIndex < 0 ? KI18n.i18nc("@info:placeholder","Choose a saved runbook…") : currentText
                    Accessible.name: KI18n.i18nc("@label","Saved macro")
                    onActivated: index => {
                        currentIndex = runbook.recipes.indexOf(runbook.reviewed);
                        review.before(runbook.dirty, () => { currentIndex = index; runbook.loadMacro(index); });
                    }
                }
                Controls.Button {
                    text: KI18n.i18nc("@action:button","New")
                    onClicked: review.before(runbook.dirty, () => { runbook.reviewed = null; runbook.steps = []; macroName.clear(); runbook.newStep(); deleteMacro.checked = false; macroBox.currentIndex = -1; })
                }
                Controls.Button {
                    text: KI18n.i18nc("@action:button","Delete saved")
                    enabled: !!runbook.reviewed && runbook.eligible
                    onClicked: {
                        if (!deleteMacro.checked) { deleteMacro.checked = true; return; }
                        const ok = dialog.sessionModel.removeMacroRecipe(runbook.reviewed.name, runbook.reviewed.revision);
                        runbook.status = ok ? KI18n.i18nc("@info","Saved runbook removed.") : KI18n.i18nc("@info","Runbook changed; refresh and review it again.");
                        runbook.reviewed = null; runbook.refresh(); deleteMacro.checked = false;
                    }
                }
                Controls.CheckBox { id: deleteMacro; text: KI18n.i18nc("@option:check","Confirm delete"); visible: checked; onVisibleChanged: if (!visible) checked = false }
            }
            RowLayout {
                Layout.fillWidth: true
                Controls.TextField {
                    id: macroName
                    Layout.fillWidth: true
                    maximumLength: 100
                    placeholderText: KI18n.i18nc("@info:placeholder","Runbook name")
                    Accessible.name: placeholderText
                }
                Controls.Button {
                    text: KI18n.i18nc("@action:button","Save runbook")
                    enabled: runbook.eligible && !runbook.stepDirty && macroName.text.trim().length > 0 && runbook.steps.length > 0
                    onClicked: {
                        const name = macroName.text.trim();
                        const ok = dialog.sessionModel.saveMacroRecipe(name,runbook.steps,runbook.reviewed?.name === name ? runbook.reviewed.revision : "");
                        if (ok) { runbook.refresh(); const i=runbook.recipes.findIndex(r => r.name === name); if (i >= 0) {runbook.reviewed=runbook.recipes[i]; runbook.steps=runbook.reviewed.steps.slice(); macroName.text=name; macroBox.currentIndex=i;} }
                        runbook.status = ok ? KI18n.i18nc("@info","Saved. No step was performed.") : KI18n.i18nc("@info","Could not save; review an existing revision or check step limits and dependency cycles.");
                    }
                }
            }
            RowLayout {
                Layout.fillWidth: true
                Controls.ComboBox {
                    id: stepBox
                    Layout.fillWidth: true
                    model: runbook.steps.map((step, index) => (index + 1) + ". " + step.label + " · " + step.kind)
                    currentIndex: runbook.selected
                    displayText: currentIndex < 0 ? KI18n.i18nc("@info:placeholder","Choose a step to review…") : currentText
                    Accessible.name: KI18n.i18nc("@label","Macro step")
                    onActivated: index => {
                        currentIndex = runbook.selected;
                        review.before(runbook.stepDirty, () => runbook.selectStep(index));
                    }
                }
                Controls.Button { text: KI18n.i18nc("@action:button","Add step"); enabled: runbook.steps.length < 16; onClicked: review.before(runbook.stepDirty, () => runbook.newStep()) }
                Controls.ToolButton { text: KI18n.i18nc("@action:button","Move earlier"); icon.name: "go-up"; enabled: runbook.selected > 0; onClicked: runbook.moveStep(-1) }
                Controls.ToolButton { text: KI18n.i18nc("@action:button","Move later"); icon.name: "go-down"; enabled: runbook.selected >= 0 && runbook.selected + 1 < runbook.steps.length; onClicked: runbook.moveStep(1) }
                Controls.ToolButton {
                    text: KI18n.i18nc("@action:button","Remove step"); icon.name: "edit-delete"; enabled: runbook.selected >= 0 && !runbook.stepDirty
                    onClicked: {
                        const list=runbook.steps.slice();
                        const id=list[runbook.selected].id;
                        if (id && list.some(row => (row.requires ?? []).includes(id))) {
                            runbook.status=KI18n.i18nc("@info","Other steps depend on this step. Remove their prerequisites before deleting it.");
                            return;
                        }
                        list.splice(runbook.selected,1); runbook.steps=list;runbook.newStep();
                    }
                }
            }
            RowLayout {
                Layout.fillWidth: true
                Controls.TextField { id: stepLabel; Layout.fillWidth: true; maximumLength: 100; placeholderText: KI18n.i18nc("@info:placeholder","Step label"); Accessible.name: placeholderText }
                Controls.ComboBox {
                    id: stepKind
                    model: [KI18n.i18nc("@item","Review a command draft"), KI18n.i18nc("@item","Copy literal text"), KI18n.i18nc("@item","Read a note"), KI18n.i18nc("@item","Run local shell command"), KI18n.i18nc("@item","Wait (seconds)")]
                    Accessible.name: KI18n.i18nc("@label","Step capability")
                }
                Controls.Button {
                    text: runbook.selected < 0 ? KI18n.i18nc("@action:button","Insert step") : KI18n.i18nc("@action:button","Update step")
                    enabled: runbook.eligible && stepLabel.text.trim().length > 0 && stepText.text.trim().length > 0 && stepText.length <= 4096 && (stepKind.currentIndex !== 3 || runbook.compensation.length <= 4096) && (stepKind.currentIndex !== 4 || (/^[1-9][0-9]*$/.test(stepText.text) && Number(stepText.text) <= 3600))
                    onClicked: runbook.updateStep()
                }
            }
            Controls.ScrollView {
                Layout.fillWidth: true
                Layout.fillHeight: true
                contentWidth: availableWidth
                WorkspaceTextArea {
                    id: stepText
                    objectName: "runbookStepEditor"
                    Keys.onEscapePressed: runbook.requestClose()
                    textFormat: TextEdit.PlainText; wrapMode: TextEdit.WrapAnywhere
                    placeholderText: stepKind.currentIndex === 4 ? KI18n.i18nc("@info:placeholder","Whole seconds (1–3600)") : stepKind.currentIndex === 3 ? KI18n.i18nc("@info:placeholder","Exact local shell script (no parameter expansion)") : KI18n.i18nc("@info:placeholder","Reviewed step text (up to 4,096 characters)")
                    Accessible.name: placeholderText
                    onTextChanged: replaceExisting.checked = false
                }
            }
            RowLayout {
                Layout.fillWidth: true
                Controls.Button {
                    text: KI18n.i18nc("@action:button","Step execution options…")
                    enabled: runbook.eligible
                    onClicked: advancedStep.open()
                }
                Controls.Label {
                    Layout.fillWidth: true
                    wrapMode: Text.WordWrap
                    text: runbook.graphEnabled
                        ? KI18n.i18nc("@info","%1 prerequisites · %2",runbook.prerequisites.length,runbook.compensation.trim().length && stepKind.currentIndex === 3 ? KI18n.i18nc("@info","Compensation set") : KI18n.i18nc("@info","No compensation"))
                        : KI18n.i18nc("@info","Linear order")
                }
            }
            Controls.CheckBox { id: replaceExisting; visible: stepKind.currentIndex === 0 && editor.length > 0; text: KI18n.i18nc("@option:check","Replace the current unsubmitted draft") }
            Controls.Button {
                visible: stepKind.currentIndex === 0 || stepKind.currentIndex === 1
                text: stepKind.currentIndex === 0 ? KI18n.i18nc("@action:button","Load as draft for review") : KI18n.i18nc("@action:button","Copy reviewed literal text")
                enabled: runbook.eligible && stepText.length > 0 && dialog.sessionModel.validDraft(stepText.text)
                    && (stepKind.currentIndex !== 0 || !editor.length || replaceExisting.checked)
                onClicked: {
                    if(stepKind.currentIndex === 0) {
                        dialog.resetParameters(); dialog.literalBraces=false;
                        editor.text=stepText.text; runbook.requestClose(); editor.forceActiveFocus();
                    } else {
                        runbook.status=dialog.sessionModel.copyDraft(stepText.text)?KI18n.i18nc("@info","Copied the reviewed text. No terminal input was sent."):KI18n.i18nc("@info","Clipboard unavailable.");
                    }
                }
            }
            Controls.Label {
                Layout.fillWidth: true
                text: runbook.stepDirty ? KI18n.i18nc("@info", "Unsaved step. Insert or update this step before saving the runbook.") + " " + runbook.status : runbook.status
                textFormat: Text.PlainText
                wrapMode: Text.WordWrap
                Accessible.role: Accessible.StatusBar
                Accessible.name: text
                onTextChanged: if (visible && this.text.length > 0) Accessible.announce(this.text, Accessible.Polite)
            }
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
        Controls.Label {
            Layout.fillWidth: true
            visible: !!dialog.sessionModel.currentSession?.privilegeBoundary
                || dialog.sessionModel.currentSession?.contextRevision !== dialog.reviewedContext
            wrapMode: Text.Wrap
            text: KI18n.i18nc("@info", "Draft insertion is paused. Reopen the draft in a pane with an unchanged, unprivileged context.")
        }

        RowLayout {
            Layout.fillWidth: true
            visible: !dialog.filling
            Controls.TextField {
                id: snippetSearch
                objectName: "snippetSearch"
                Layout.fillWidth: true
                placeholderText: KI18n.i18nc("@info:placeholder", "Search saved snippets")
                Accessible.name: KI18n.i18nc("@info:accessibility", "Search saved snippets by name, group, or tag")
                onTextChanged: {
                    dialog.snippetQuery = text;
                    snippetBox.currentIndex = -1;
                }
            }
            Controls.ComboBox {
                id: groupFilter
                objectName: "snippetGroupFilter"
                Layout.preferredWidth: Kirigami.Units.gridUnit * 9
                model: dialog.snippetGroups
                textRole: "label"
                currentIndex: 0
                Accessible.name: KI18n.i18nc("@info:accessibility", "Filter saved snippets by group")
                onActivated: dialog.selectedSnippetGroup = dialog.snippetGroups[currentIndex].value
            }
            Controls.ComboBox {
                id: snippetBox
                Layout.fillWidth: true
                model: dialog.filteredSnippets
                textRole: "name"
                displayText: currentIndex < 0 ? KI18n.i18nc("@info:placeholder", "Choose a saved snippet…") : currentText
                Accessible.name: KI18n.i18nc("@info:accessibility", "Saved snippets")
                onActivated: index => {
                    const record = dialog.filteredSnippets[index];
                    if (record) review.before(dialog.draftDirty, () => {
                        currentIndex = index;
                        editor.text = record.value;
                        snippetName.text = record.name;
                        snippetGroup.text = record.group || "";
                        snippetTags.text = (record.tags || []).join(", ");
                        dialog.deleting = false;
                        dialog.message = "";
                    });
                }
            }
            Controls.Button {
                text: KI18n.i18nc("@action:button", "New Draft")
                onClicked: review.before(dialog.draftDirty, () => {
                    editor.clear();
                    snippetName.clear();
                    snippetGroup.clear();
                    snippetTags.clear();
                    snippetBox.currentIndex = -1;
                    dialog.deleting = false;
                    dialog.message = "";
                    editor.forceActiveFocus();
                })
            }
        }

        Flow {
            Layout.fillWidth: true
            visible: !dialog.filling
            spacing: Kirigami.Units.smallSpacing
            Controls.Button {
                text: KI18n.i18nc("@action:button","Edit macros…")
                enabled: runbook.eligible
                onClicked: runbook.open()
            }
            Controls.Button {
                text: KI18n.i18nc("@action:button","Run macros…")
                enabled: !!dialog.sessionModel.currentSession && !dialog.sessionModel.currentSession.privatePane && !dialog.sessionModel.currentSession.alternateScreen && !dialog.sessionModel.currentSession.privilegeBoundary
                onClicked: execution.open()
            }
            Controls.Button {
                text:KI18n.i18nc("@action:button","Troubleshoot…")
                onClicked:troubleshoot.open()
            }
        }

        Controls.ScrollView {
            visible: !dialog.filling
            Layout.fillWidth: true
            Layout.fillHeight: true
            contentWidth: availableWidth
            WorkspaceTextArea {
                id: editor
                objectName: "draftEditor"
                Keys.onEscapePressed: dialog.reviewClose()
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
                        ? KI18n.i18nc("@info", "Fill parameters before pasting. Use {{name}} or {{name:arg}} for a POSIX argument, :host for a host, :path for a path, :powershell for a PowerShell string, :port or :int for a number, :secret for a masked value, :raw for literal shell text, or :choice:first|second|third for a bounded list (the first choice is the default).")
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
                    text: KI18n.i18nc("@info", "Put each typed value in an unquoted argument position for its target shell. :arg, :host, and :path use POSIX quoting; :powershell creates a PowerShell single-quoted literal. This does not validate surrounding command syntax. Values are never saved to snippets.")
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
                                + (parameter.modelData.type === "choice" ? " · default: " + parameter.modelData.default : "")
                            textFormat: Text.PlainText
                            Layout.fillWidth: true
                        }
                        Controls.TextField {
                            objectName: parameter.modelData.type === "secret" ? "secretTemplateParameter" : "templateParameter"
                            visible: parameter.modelData.type !== "choice"
                            Layout.fillWidth: true
                            maximumLength: 4096
                            Accessible.name: parameter.modelData.name
                            echoMode: parameter.modelData.type === "secret" ? TextInput.Password : TextInput.Normal
                            text: dialog.parameterValues[parameter.index] ?? ""
                            inputMethodHints: parameter.modelData.type === "secret" ? Qt.ImhHiddenText | Qt.ImhSensitiveData | Qt.ImhNoPredictiveText
                                : parameter.modelData.type === "port" ? Qt.ImhDigitsOnly : Qt.ImhNone
                            onTextEdited: dialog.setParameter(parameter.index, text)
                        }
                        Controls.ComboBox {
                            objectName: "templateChoiceParameter_" + parameter.index
                            visible: parameter.modelData.type === "choice"
                            Layout.fillWidth: true
                            model: parameter.modelData.choices || []
                            currentIndex: {
                                const choices = parameter.modelData.choices || [];
                                const value = dialog.parameterValues[parameter.index] ?? parameter.modelData.default;
                                const selected = choices.indexOf(value);
                                return selected < 0 ? 0 : selected;
                            }
                            Accessible.name: parameter.modelData.name
                            onActivated: dialog.setParameter(parameter.index, currentText)
                        }
                        Controls.ComboBox {
                            id: savedCredential
                            objectName: parameter.modelData.type === "secret" ? "savedTemplateCredential" : ""
                            visible: parameter.modelData.type === "secret"
                            Layout.fillWidth: true
                            model: templateVault.labels
                            displayText: currentIndex < 0 ? KI18n.i18nc("@info:placeholder", "Saved credential labels…") : currentText
                            Accessible.name: KI18n.i18nc("@info:accessibility", "Credential for %1", parameter.modelData.name)
                            enabled: !templateVault.busy && templateVault.available
                            onActivated: dialog.confirmSavedCredentials = false
                        }
                        Controls.Button {
                            visible: parameter.modelData.type === "secret"
                            Layout.fillWidth: true
                            text: KI18n.i18nc("@action:button", "Load selected credential into masked field")
                            enabled: savedCredential.currentIndex >= 0 && dialog.confirmSavedCredentials && !templateVault.busy
                                && !!dialog.sessionModel.currentSession && dialog.sessionModel.currentSession.privatePane
                                && dialog.sessionModel.currentPaneId() === dialog.targetId
                            onClicked: {
                                if (!templateVault.loadForDraft(savedCredential.currentText, parameter.modelData.name,
                                        dialog.sessionModel, dialog.targetId, dialog.confirmSavedCredentials)) {
                                    dialog.message = KI18n.i18nc("@info", "Cannot load the saved value. Keep the target on a running private pane and review the selected label.");
                                }
                            }
                        }
                    }
                }
                Controls.CheckBox {
                    objectName: "confirmSavedTemplateCredential"
                    visible: dialog.templateInfo.hasSecret
                    Layout.fillWidth: true
                    text: KI18n.i18nc("@option:check", "I reviewed the selected vault label and allow it to fill a masked field")
                    checked: dialog.confirmSavedCredentials
                    onToggled: dialog.confirmSavedCredentials = checked
                }
                Controls.Label {
                    visible: dialog.templateInfo.hasSecret
                    Layout.fillWidth: true
                    wrapMode: Text.WordWrap
                    text: KI18n.i18nc("@info", "Vault values load only while the target is a running private pane. Loading does not paste or execute anything. The value stays out of snippets and clipboard; reveal the exact command separately before pasting.")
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
                WorkspaceTextArea {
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
                id: snippetGroup
                objectName: "snippetGroup"
                Layout.fillWidth: true
                placeholderText: KI18n.i18nc("@info:placeholder", "Group (optional)")
                Accessible.name: KI18n.i18nc("@info:accessibility", "Snippet group")
                maximumLength: 64
            }
            Controls.TextField {
                id: snippetTags
                objectName: "snippetTags"
                Layout.fillWidth: true
                placeholderText: KI18n.i18nc("@info:placeholder", "Tags, separated by commas")
                Accessible.name: KI18n.i18nc("@info:accessibility", "Snippet tags, up to eight")
                maximumLength: 280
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
                    const tags = snippetTags.text.split(",").map(tag => tag.trim()).filter(tag => tag.length > 0);
                    const ok = dialog.sessionModel.saveSnippet(snippetName.text.trim(), editor.text, snippetGroup.text.trim(), tags);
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
            Accessible.role: Accessible.StatusBar
            Accessible.name: text
            onTextChanged: if (visible && this.text.length > 0) Accessible.announce(this.text, Accessible.Polite)
        }
    }

    footer: Controls.DialogButtonBox {
        Controls.Button {
            text: KI18n.i18nc("@action:button", "Cancel")
            Controls.DialogButtonBox.buttonRole: Controls.DialogButtonBox.ActionRole
            onClicked: dialog.reviewClose()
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
