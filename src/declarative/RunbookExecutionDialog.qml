// SPDX-FileCopyrightText: 2026 SnapeTech contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL
pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls as Controls
import QtQuick.Layouts
import QtQuick.Dialogs as Dialogs
import org.kde.ki18n
import org.kde.kirigami as Kirigami
import io.github.snapetech_org.kwing

Controls.Dialog {
    id: dialog
    objectName: "runbookExecutionDialog"
    required property TabModel sessionModel
    signal draftRequested(string text)
    signal inspectRequested()
    property var recipes: []
    property string requestedName: ""
    property string requestedRevision: ""
    property var checkpoint: ({})
    property var inputSchema: ({})
    property var inputValues: ({})
    readonly property bool inputsComplete: Object.keys(inputSchema).every(key => {
        const value = inputValues[key] ?? "";
        switch (inputSchema[key]) {
        case "integer": return /^(0|-?[1-9][0-9]{0,15})$/.test(value);
        case "boolean": return value === "true" || value === "false";
        default: return value.length > 0;
        }
    })
    function setInput(key: string, value: string): void {
        const values = Object.assign({}, inputValues)
        values[key] = value
        inputValues = values
        consent.checked = false
    }
    readonly property var selected: recipes[recipeBox.currentIndex] ?? null
    readonly property var rows: runner.opened ? runner.steps : (selected?.executionSteps ?? selected?.steps ?? [])
    readonly property var next: runner.nextIndex >= 0 ? rows[runner.nextIndex] : null
    readonly property bool pending: next?.state === "pending"
    readonly property bool canSequence: pending && (next.kind === "command" || next.kind === "wait")
    readonly property bool canResolve: next && ["failed","uncertain","awaiting","blocked"].includes(next.state)

    function kindLabel(kind: string): string {
        switch (kind) {
        case "command": return KI18n.i18nc("@item", "Local command")
        case "wait": return KI18n.i18nc("@item", "Delay")
        case "draft": return KI18n.i18nc("@item", "Review draft")
        case "copy": return KI18n.i18nc("@item", "Copy text")
        case "note": return KI18n.i18nc("@item", "Read note")
        default: return kind
        }
    }
    function stateLabel(state: string): string {
        switch (state) {
        case "pending": return KI18n.i18nc("@item:status", "Pending")
        case "running": return KI18n.i18nc("@item:status", "Running")
        case "awaiting": return KI18n.i18nc("@item:status", "Awaiting manual review")
        case "done": return KI18n.i18nc("@item:status", "Complete")
        case "failed": return KI18n.i18nc("@item:status", "Failed")
        case "uncertain": return KI18n.i18nc("@item:status", "Interrupted — inspect effects")
        case "blocked": return KI18n.i18nc("@item:status", "Blocked by prerequisite")
        case "skipped": return KI18n.i18nc("@item:status", "Skipped")
        default: return state
        }
    }
    function refreshCheckpoint(): void {
        inputValues = ({})
        inputSchema = selected && runner.eligible ? runner.inputs(selected.name, selected.revision) : ({})
        checkpoint = selected && runner.eligible ? runner.checkpoint(selected.name) : ({})
        if (checkpoint.valid) directory.text = checkpoint.directory
        consent.checked = false
        discardConsent.checked = false
    }
    function openNamed(name: string, revision: string): bool {
        if (!runner.eligible || runner.opened) return false
        requestedName = name
        requestedRevision = revision
        open()
        return true
    }
    function reload(): void {
        recipes = runner.eligible ? sessionModel.macroRecipes() : []
        if (requestedName.length) {
            recipeBox.currentIndex = recipes.findIndex(row => row.name === requestedName && row.revision === requestedRevision)
            requestedName = ""; requestedRevision = ""
        } else recipeBox.currentIndex = recipes.length ? 0 : -1
        directory.text = sessionModel.localBrowserStart()
        refreshCheckpoint()
    }
    modal: true
    anchors.centerIn: parent
    width: Math.min(parent.width - 24, Kirigami.Units.gridUnit * 47)
    height: Math.min(parent.height - 24, Kirigami.Units.gridUnit * 36)
    title: KI18n.i18nc("@title:window", "Run and recover a macro")
    standardButtons: Controls.Dialog.Close
    onAboutToShow: {
        consent.checked = false
        if (!runner.opened) reload()
    }
    onClosed: {
        rollbackReview.close()
        runner.pauseSequence()
        folderPicker.close()
        consent.checked = false
        discardConsent.checked = false
        recipes = []
        checkpoint = ({})
        inputValues = ({}); inputSchema = ({})
        directory.clear()
    }
    RunbookRunner {
        id: runner
        model: dialog.sessionModel
        onDraftRequested: text => {
            dialog.close()
            dialog.draftRequested(text)
        }
        onChanged: {
            if (consent) consent.checked = false
            if (!eligible) {
                dialog.recipes = []
                dialog.checkpoint = ({})
                dialog.inputValues = ({}); dialog.inputSchema = ({})
                if (directory) directory.clear()
                if (dialog.visible && !runner.running) dialog.close()
            }
        }
    }
    contentItem: ColumnLayout {
        Controls.Label {
            Layout.fillWidth: true
            wrapMode: Text.WordWrap
            text: KI18n.i18nc("@info", "Commands run in separate local terminal tabs and use their real exit status. Delays and commands can run consecutively or in reviewed independent batches. Other steps stop for confirmation. Closing this dialog pauses new work, not active commands.")
        }
        RowLayout {
            visible: !runner.opened
            Layout.fillWidth: true
            Controls.ComboBox {
                id: recipeBox
                Layout.fillWidth: true
                model: dialog.recipes
                textRole: "name"
                Accessible.name: KI18n.i18nc("@label", "Saved macro or runbook")
                onActivated: dialog.refreshCheckpoint()
            }
            Controls.Button {
                text: KI18n.i18nc("@action:button", "Refresh")
                onClicked: dialog.reload()
            }
        }
        Controls.Label {
            visible: runner.opened
            Layout.fillWidth: true
            text: runner.rollingBack ? KI18n.i18nc("@info", "%1 · Compensation", runner.name) : runner.name
            font.bold: true
            textFormat: Text.PlainText
        }
        RowLayout {
            visible: !runner.opened
            Layout.fillWidth: true
            Controls.TextField {
                id: directory
                Layout.fillWidth: true
                placeholderText: KI18n.i18nc("@info:placeholder", "Existing absolute local working directory")
                Accessible.name: placeholderText
                onTextEdited: consent.checked = false
            }
            Controls.Button {
                text: KI18n.i18nc("@action:button", "Browse…")
                enabled: runner.eligible
                onClicked: {
                    folderPicker.currentFolder = runner.directoryUrl(directory.text)
                    folderPicker.open()
                }
            }
        }
        Controls.Label {
            Layout.fillWidth: true
            wrapMode: Text.WrapAnywhere
            textFormat: Text.PlainText
            text: KI18n.i18nc("@info", "Shell: %1 · Directory: %2", runner.shell, runner.opened ? runner.directory : directory.text)
        }
        Controls.Label {
            Layout.fillWidth: true
            visible: !runner.opened && !!dialog.checkpoint.exists
            wrapMode: Text.WordWrap
            textFormat: Text.PlainText
            text: !dialog.checkpoint.valid
                ? KI18n.i18nc("@info", "Checkpoint is unreadable. Archive it before opening a different run, and inspect any prior effects. Oversized or unsafe files need manual local inspection.")
                : (dialog.checkpoint.version === 2 || (dialog.checkpoint.forwardStates ?? []).length > 0) ? KI18n.i18nc("@info","Saved compensation checkpoint · %1 · Forward execution cannot resume.",dialog.checkpoint.updated)
                : KI18n.i18nc("@info", "Saved checkpoint · %1 · %2 steps completed or skipped. A mismatched recipe, shell or directory cannot resume.", dialog.checkpoint.updated, (dialog.checkpoint.states ?? []).filter(row => ["done","skipped"].includes(row.state)).length)
        }
        RowLayout {
            visible: !runner.opened && !!dialog.checkpoint.token
            Controls.CheckBox {
                id: discardConsent
                text: dialog.checkpoint.valid ? KI18n.i18nc("@option:check", "Discard saved progress (does not undo effects)") : KI18n.i18nc("@option:check", "Archive unreadable progress (does not undo effects)")
            }
            Controls.Button {
                enabled: discardConsent.checked
                text: dialog.checkpoint.valid ? KI18n.i18nc("@action:button", "Discard checkpoint") : KI18n.i18nc("@action:button", "Archive checkpoint")
                onClicked: {
                    if (runner.discard(dialog.selected.name, dialog.checkpoint.token, true)) dialog.refreshCheckpoint()
                }
            }
        }
        Controls.ScrollView {
            id: stepScroll
            Layout.fillWidth: true
            Layout.fillHeight: true
            contentWidth: availableWidth
            ColumnLayout {
                width: stepScroll.availableWidth
                Controls.Label {
                    Layout.fillWidth: true
                    visible: !runner.opened && Object.keys(dialog.inputSchema).length > 0
                    wrapMode: Text.WordWrap
                    text: KI18n.i18nc("@info","Enter non-secret runtime inputs. Values are supplied as environment variables, not inserted into command text. They are not saved in the checkpoint; re-enter original values to resume. Child processes and output may expose them.")
                }
                Repeater {
                    model: runner.opened ? [] : Object.keys(dialog.inputSchema)
                    delegate: RowLayout {
                        id: inputRow
                        required property string modelData
                        readonly property string inputKind: dialog.inputSchema[modelData] ?? ""
                        Layout.fillWidth: true
                        Controls.Label {
                            Layout.preferredWidth: Kirigami.Units.gridUnit * 12
                            Layout.maximumWidth: stepScroll.availableWidth / 2
                            wrapMode: Text.WrapAnywhere
                            text: inputRow.modelData + " (" + inputRow.inputKind + ")"
                            textFormat: Text.PlainText
                        }
                        Controls.TextField {
                            visible: inputRow.inputKind !== "boolean"
                            Layout.fillWidth: true
                            Accessible.name: inputRow.modelData
                            maximumLength: 1024
                            text: dialog.inputValues[inputRow.modelData] ?? ""
                            placeholderText: inputRow.inputKind === "integer" ? KI18n.i18nc("@info:placeholder","Whole number, up to 16 digits")
                                : inputRow.inputKind === "path" ? KI18n.i18nc("@info:placeholder","Absolute local path") : KI18n.i18nc("@info:placeholder","Non-secret text")
                            onTextEdited: dialog.setInput(inputRow.modelData, text)
                        }
                        Controls.ComboBox {
                            id: choice
                            visible: inputRow.inputKind === "boolean"
                            Layout.fillWidth: true
                            Accessible.name: inputRow.modelData
                            model: [KI18n.i18nc("@item","Choose…"), KI18n.i18nc("@item","True"), KI18n.i18nc("@item","False")]
                            currentIndex: dialog.inputValues[inputRow.modelData] === "true" ? 1
                                : dialog.inputValues[inputRow.modelData] === "false" ? 2 : 0
                            onActivated: dialog.setInput(inputRow.modelData, currentIndex === 1 ? "true" : currentIndex === 2 ? "false" : "")
                        }
                    }
                }
                Controls.Label {
                    Layout.fillWidth: true
                    visible: runner.opened && Object.keys(runner.bindingValues).length > 0
                    wrapMode: Text.WrapAnywhere
                    textFormat: Text.PlainText
                    text: Object.keys(runner.bindingValues).map(key => "KWI_INPUT_" + key + " = " + runner.bindingValues[key]).join("\n")
                }
                Repeater {
                    model: dialog.rows
                    delegate: ColumnLayout {
                        id: stepRow
                        required property var modelData
                        required property int index
                        Layout.fillWidth: true
                        Controls.Label {
                            Layout.fillWidth: true
                            wrapMode: Text.WordWrap
                            textFormat: Text.PlainText
                            font.bold: true
                            text: (stepRow.index + 1) + ". " + stepRow.modelData.label + " · " + dialog.kindLabel(stepRow.modelData.kind)
                                + (stepRow.modelData.state ? " · " + dialog.stateLabel(stepRow.modelData.state) : "")
                        }
                        Controls.Label {
                            visible: !!stepRow.modelData.timeoutSeconds
                            text: KI18n.i18nc("@info","Reviewed timeout: %1 seconds",stepRow.modelData.timeoutSeconds ?? 0)
                        }
                        Controls.Label {
                            visible: (stepRow.modelData.successExitCodes ?? []).length > 0
                            text: KI18n.i18nc("@info","Accepted exit codes: %1",(stepRow.modelData.successExitCodes ?? []).join(", "))
                        }
                        Controls.Label {
                            visible: !!stepRow.modelData.attempts
                            text: KI18n.i18nc("@info", "Attempts: %1 · Exit: %2", stepRow.modelData.attempts ?? 0, (stepRow.modelData.exitCode ?? -1) >= 0 ? String(stepRow.modelData.exitCode) : "—")
                        }
                        Controls.Label {
                            Layout.fillWidth: true
                            visible: (stepRow.modelData.requires ?? []).length > 0
                            wrapMode: Text.WordWrap
                            textFormat: Text.PlainText
                            text: KI18n.i18nc("@info","Requires: %1", (stepRow.modelData.dependencies ?? (stepRow.modelData.requires ?? []).map(id => dialog.rows.find(row => row.id === id)?.label ?? id)).join(", "))
                        }
                        Controls.Label {
                            Layout.fillWidth: true
                            visible: (stepRow.modelData.blockedBy ?? []).length > 0 && stepRow.modelData.state === "blocked"
                            wrapMode: Text.WordWrap
                            textFormat: Text.PlainText
                            text: KI18n.i18nc("@info","Blocked by: %1. Skip this step to continue reviewing independent work.",(stepRow.modelData.blockedBy ?? []).join(", "))
                        }
                        WorkspaceTextArea {
                            Layout.fillWidth: true
                            readOnly: true
                            selectByMouse: true
                            wrapMode: TextEdit.WrapAnywhere
                            textFormat: TextEdit.PlainText
                            font.family: "monospace"
                            text: stepRow.modelData.text
                            Accessible.name: stepRow.modelData.label
                        }
                        Controls.Button {
                            visible: !!stepRow.modelData.hasTerminal
                            enabled: runner.eligible
                            text: KI18n.i18nc("@action:button","Inspect this step’s terminal")
                            onClicked: if (runner.showStepTerminal(stepRow.index)) { dialog.close(); dialog.inspectRequested() }
                        }
                        Controls.Label {
                            visible: !!stepRow.modelData.rollback
                            text: stepRow.modelData.rollbackTimeoutSeconds ? KI18n.i18nc("@info","Compensating command available · %1 sec timeout",stepRow.modelData.rollbackTimeoutSeconds) : KI18n.i18nc("@info","Compensating command available")
                        }
                    }
                }
            }
        }
        Controls.Label {
            Layout.fillWidth: true
            textFormat: Text.PlainText
            wrapMode: Text.WordWrap
            visible: runner.status.length > 0
            text: runner.status
            Accessible.role: Accessible.StatusBar
            Accessible.name: text
            onTextChanged: if (visible && this.text.length > 0) Accessible.announce(this.text, Accessible.Polite)
        }
        Controls.CheckBox {
            id: consent
            Layout.fillWidth: true
            visible: runner.eligible && !runner.running && (!runner.opened || dialog.pending || dialog.canResolve)
            text: !runner.opened
                ? KI18n.i18nc("@option:check", "Review recipe, local shell, directory and input values")
                : dialog.canResolve
                    ? KI18n.i18nc("@option:check", "I inspected effects and confirm the selected recovery decision")
                    : dialog.canSequence
                        ? KI18n.i18nc("@option:check", "I reviewed exact commands, directory and possible side effects")
                        : KI18n.i18nc("@option:check", "I reviewed this step; a draft replaces the unsubmitted draft")
        }
        RowLayout {
            visible: !runner.opened
            Controls.Button {
                objectName: "openRunbook"
                enabled: runner.eligible && !!dialog.selected && consent.checked && directory.length > 0
                    && dialog.inputsComplete && (!dialog.checkpoint.exists || !!dialog.checkpoint.valid)
                text: dialog.checkpoint.exists ? KI18n.i18nc("@action:button", "Resume checkpoint") : KI18n.i18nc("@action:button", "Open runbook")
                onClicked: {
                    if (runner.openWithInputs(dialog.selected.name, dialog.selected.revision, directory.text, dialog.inputValues, true)) {
                        dialog.inputValues = ({}); dialog.inputSchema = ({})
                    }
                }
            }
        }
        RowLayout {
            Layout.fillWidth: true
            visible: runner.parallelAvailable && dialog.canSequence && !runner.running
            Controls.Label {
                Layout.fillWidth: true
                wrapMode: Text.WordWrap
                text: KI18n.i18nc("@info","Independent steps per batch. Only use concurrent execution when commands do not interfere with each other.")
            }
            Controls.SpinBox {
                id: concurrency
                from: 2; to: 4; value: 2
                Accessible.name: KI18n.i18nc("@label","Maximum concurrent commands and delays")
                onValueModified: consent.checked = false
            }
            Controls.Button {
                enabled: runner.healthy && runner.eligible && consent.checked && !runner.running
                text: KI18n.i18nc("@action:button","Run parallel batches")
                onClicked: runner.runParallel(concurrency.value, true)
            }
        }
        Flow {
            visible: runner.opened
            Layout.fillWidth: true
            spacing: Kirigami.Units.smallSpacing
            Controls.Button {
                visible: dialog.pending
                enabled: runner.healthy && runner.eligible && consent.checked && !runner.running
                text: KI18n.i18nc("@action:button", "Perform next step")
                onClicked: runner.perform(true)
            }
            Controls.Button {
                visible: dialog.canSequence
                enabled: runner.healthy && runner.eligible && consent.checked && !runner.running
                text: runner.rollingBack ? KI18n.i18nc("@action:button","Run reviewed compensation sequence") : KI18n.i18nc("@action:button", "Run consecutive commands and delays")
                onClicked: runner.runSequence(true)
            }
            Controls.Button {
                visible: runner.sequence
                text: KI18n.i18nc("@action:button", "Pause new steps")
                onClicked: runner.pauseSequence()
            }
            Controls.Button {
                visible: runner.running
                text: KI18n.i18nc("@action:button", "Stop %1 active steps…",runner.activeCount)
                onClicked: stopDialog.open()
            }
            Controls.Button {
                visible: runner.paneId.length > 0
                text: KI18n.i18nc("@action:button", "Inspect command terminal")
                onClicked: {
                    if (runner.showTerminal()) { dialog.close(); dialog.inspectRequested() }
                }
            }
            Controls.Button {
                visible: runner.rollbackPreview.length > 0
                enabled: !runner.running && !runner.sequence
                text: KI18n.i18nc("@action:button","Review rollback…")
                onClicked: rollbackReview.open()
            }
            Controls.Button {
                enabled: !runner.running
                text: KI18n.i18nc("@action:button", "Close checkpoint")
                onClicked: { if (runner.release()) dialog.reload() }
            }
        }
        Flow {
            visible: runner.opened && dialog.canResolve
            Layout.fillWidth: true
            spacing: Kirigami.Units.smallSpacing
            Repeater {
                model: [{id:"retry",label:KI18n.i18nc("@action:button","Allow retry")},{id:"done",label:KI18n.i18nc("@action:button","Mark complete")},{id:"skip",label:KI18n.i18nc("@action:button","Skip step")}]
                delegate: Controls.Button {
                    required property var modelData
                    visible: dialog.next?.state !== "blocked" || modelData.id === "skip"
                    enabled: runner.eligible && runner.healthy && consent.checked && !runner.running
                    text: modelData.label
                    onClicked: runner.resolve(modelData.id, true)
                }
            }
        }
        Controls.Label {
            visible: runner.opened && runner.nextIndex < 0
            text: runner.rollingBack ? KI18n.i18nc("@info","Compensation steps completed or skipped. Inspect actual effects; this is not proof that all changes were undone.") : KI18n.i18nc("@info", "All steps completed or explicitly skipped. Close the checkpoint to keep the record, or discard it to run again.")
            Layout.fillWidth: true
            wrapMode: Text.WordWrap
        }
    }
    Controls.Dialog {
        id: rollbackReview
        objectName: "rollbackReviewDialog"
        parent: Controls.Overlay.overlay
        anchors.centerIn: parent
        modal: true
        width: Math.min(parent.width - 32, Kirigami.Units.gridUnit * 40)
        height: Math.min(parent.height - 32, Kirigami.Units.gridUnit * 30)
        title: KI18n.i18nc("@title:window","Review compensating commands")
        standardButtons: Controls.Dialog.Close
        onAboutToShow: rollbackConsent.checked = false
        onClosed: rollbackConsent.checked = false
        contentItem: ColumnLayout {
            Controls.Label {
                Layout.fillWidth: true; wrapMode: Text.WordWrap
                text: KI18n.i18nc("@info","Only commands with recorded successful exits and authored compensation are included, in reverse dependency order (independent commands use reverse planned order). Other effects, including failed or manually resolved steps, may remain. Starting rollback closes forward execution for this checkpoint.")
            }
            Controls.ScrollView {
                id: rollbackScroll
                Layout.fillWidth: true; Layout.fillHeight: true
                contentWidth: availableWidth
                ColumnLayout {
                    width: rollbackScroll.availableWidth
                    Repeater {
                        model: runner.rollbackPreview
                        delegate: ColumnLayout {
                            required property var modelData
                            Layout.fillWidth: true
                            Controls.Label {
                                Layout.fillWidth: true; font.bold: true
                                textFormat: Text.PlainText
                                text: modelData.label
                            }
                            Controls.Label {
                                visible: !!modelData.timeoutSeconds
                                text: KI18n.i18nc("@info","Reviewed timeout: %1 seconds",modelData.timeoutSeconds ?? 0)
                            }
                            WorkspaceTextArea {
                                Layout.fillWidth: true
                                readOnly: true; selectByMouse: true
                                textFormat: TextEdit.PlainText; wrapMode: TextEdit.WrapAnywhere
                                text: modelData.text
                                Accessible.name: modelData.label
                            }
                        }
                    }
                }
            }
            Controls.CheckBox {
                id: rollbackConsent
                Layout.fillWidth: true
                text: KI18n.i18nc("@option:check","I reviewed these exact local compensating commands")
            }
            Controls.Button {
                enabled: rollbackConsent.checked && runner.rollbackPreview.length > 0 && runner.eligible && !runner.running
                text: KI18n.i18nc("@action:button","Create rollback checkpoint")
                onClicked: { if (runner.beginRollback(true)) rollbackReview.close() }
            }
        }
    }
    Dialogs.FolderDialog {
        id: folderPicker
        title: KI18n.i18nc("@title:window", "Choose a local runbook directory")
        onAccepted: {
            const path = runner.directoryFromUrl(selectedFolder)
            if (path.length) directory.text = path
            consent.checked = false
        }
    }
    Controls.Dialog {
        id: stopDialog
        parent: Controls.Overlay.overlay
        anchors.centerIn: parent
        modal: true
        title: KI18n.i18nc("@title:window", "Stop active runbook steps?")
        implicitWidth: Kirigami.Units.gridUnit * 24
        width: Math.min(parent.width - Kirigami.Units.largeSpacing * 2, implicitWidth)
        standardButtons: Controls.Dialog.Yes | Controls.Dialog.No
        onOpened: standardButton(Controls.Dialog.No)?.forceActiveFocus(Qt.PopupFocusReason)
        onAccepted: runner.stop(true)
        implicitHeight: Kirigami.Units.gridUnit * 13
        height: Math.min(parent.height - Kirigami.Units.largeSpacing * 2, implicitHeight)
        contentItem: Controls.ScrollView {
            contentWidth: availableWidth
            Controls.Label {
                width: parent.width
                wrapMode: Text.WordWrap
                text: KI18n.i18nc("@info", "Stop only the active runner-owned processes and delays. Effects may already have occurred. Review each result before retrying.")
            }
        }
    }
}
