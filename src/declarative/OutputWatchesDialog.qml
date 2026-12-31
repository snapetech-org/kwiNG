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
    objectName: "outputWatchesDialog"
    required property TerminalSession session
    property TerminalSession target: null
    property var rules: []
    property var recipes: []
    property var reviewedRecipe: null
    property string message: ""
    property string selectedId: ""
    readonly property bool regexMode: watchType.currentIndex === 1
    readonly property var selectedRule: rules.find(rule => rule.id === selectedId)
    readonly property int selectedIndex: rules.findIndex(rule => rule.id === selectedId)
    readonly property var actionOptions: [
        { label: KI18n.i18nc("@item", "Post attention notification"), value: "notify" },
        { label: KI18n.i18nc("@item", "Set pane title"), value: "set-title" },
        { label: KI18n.i18nc("@item", "Set tab status"), value: "set-status" },
        { label: KI18n.i18nc("@item", "Set session variable"), value: "set-variable" },
        { label: KI18n.i18nc("@item", "Capture matching line (regex only)"), value: "capture-output" }
    ]
    modal: true
    anchors.centerIn: parent
    width: Math.min(parent.width - Kirigami.Units.largeSpacing * 2, Kirigami.Units.gridUnit * 39)
    height: Math.min(parent.height - Kirigami.Units.largeSpacing * 2, Kirigami.Units.gridUnit * 35)
    title: KI18n.i18nc("@title:window", "Output Watches")
    standardButtons: Controls.Dialog.Close

    function selectedTerms(): var {
        // Each additional field is a literal phrase; preserve spaces.
        if (regexMode) return [phraseField.text];
        if (conditionMode.currentIndex === 0) return [phraseField.text];
        return [phraseField.text].concat(extraTerms.text.split("\n").filter(term => term.length > 0));
    }
    function condition(): string {
        return ["any", "any", "all", "ordered"][conditionMode.currentIndex];
    }
    function paneActionReason(): string {
        if (!target) return KI18n.i18nc("@info:accessibility", "Open a terminal pane first.");
        if (target.privatePane) return KI18n.i18nc("@info:accessibility", "Output watches are unavailable in a private pane.");
        if (!target.active) return KI18n.i18nc("@info:accessibility", "The target pane must have a running process.");
        return "";
    }
    function addWatchReason(): string {
        const paneReason = paneActionReason();
        if (paneReason.length > 0) return paneReason;
        if (nameField.text.trim().length === 0) return KI18n.i18nc("@info:accessibility", "Enter a name for the watch.");
        if (phraseField.text.length === 0) return KI18n.i18nc("@info:accessibility", "Enter a phrase to watch for.");
        if (regexMode && !target.validRegexOutputPattern(phraseField.text)) return KI18n.i18nc("@info:accessibility", "Enter a valid bounded regular expression pattern.");
        if (actionMode.currentValue === "capture-output" && !regexMode) return KI18n.i18nc("@info:accessibility", "Choose bounded regular expression matching to capture a complete line.");
        if (!target.validOutputWatchAction(actionMode.currentValue, actionValue.text, variableNameField.text))
            return KI18n.i18nc("@info:accessibility", "Check the action template and variable name.");
        if (rules.length >= 8) return KI18n.i18nc("@info:accessibility", "This pane already has the maximum of eight watches.");
        return "";
    }
    function selectedWatchReason(): string {
        if (!selectedRule) return KI18n.i18nc("@info:accessibility", "Select a watch first.");
        return paneActionReason();
    }
    function refresh(): void {
        rules = target ? target.outputRules() : [];
    }
    function refreshRecipes(): void {
        recipes = target ? target.outputWatchRecipes() : [];
        recipeBox.currentIndex = -1;
        reviewedRecipe = null;
    }
    function loadRecipe(index: int): void {
        const recipe = recipes[index];
        if (!recipe || !target || target.privatePane) return;
        reviewedRecipe = recipe;
        nameField.text = recipe.name;
        watchType.currentIndex = recipe.matchType === "regex" ? 1 : 0;
        phraseField.text = recipe.phrase;
        const terms = recipe.terms ?? [recipe.phrase];
        conditionMode.currentIndex = terms.length <= 1 ? 0 : recipe.mode === "all" ? 2 : recipe.mode === "ordered" ? 3 : 1;
        extraTerms.text = terms.slice(1).join("\n");
        repeatWatch.checked = recipe.repeat;
        const action = recipe.action ?? ({ type: "notify", valueTemplate: "", variableName: "", stopProcessing: false });
        const actionIndex = dialog.actionOptions.findIndex(option => option.value === action.type);
        actionMode.currentIndex = actionIndex >= 0 ? actionIndex : 0;
        actionValue.text = action.valueTemplate ?? "";
        variableNameField.text = action.variableName ?? "";
        stopProcessing.checked = action.stopProcessing ?? false;
        testField.clear();
        message = KI18n.i18nc("@info", "Recipe loaded for review. It is not armed.");
    }
    function saveRecipe(): void {
        if (!target || target.privatePane) return;
        const name = nameField.text.trim();
        const revision = reviewedRecipe?.name === name ? reviewedRecipe.revision : "";
        const ok = regexMode
            ? target.saveConfiguredRegexWatchRecipe(name, phraseField.text, repeatWatch.checked, actionMode.currentValue,
                actionValue.text, variableNameField.text, stopProcessing.checked, revision)
            : target.saveConfiguredComposedOutputWatchRecipe(name, selectedTerms(), condition(), repeatWatch.checked,
                actionMode.currentValue, actionValue.text, variableNameField.text, stopProcessing.checked, revision);
        if (ok) refreshRecipes();
        message = ok ? KI18n.i18nc("@info", "Recipe saved locally. No watch was armed.")
            : KI18n.i18nc("@info", "Could not save. Check the phrase and name; refresh and review any existing recipe before updating it.");
    }
    onAboutToShow: {
        target = session;
        selectedId = "";
        message = "";
        nameField.clear();
        watchType.currentIndex = 0;
        phraseField.clear();
        conditionMode.currentIndex = 0;
        extraTerms.clear();
        testField.clear();
        repeatWatch.checked = false;
        actionMode.currentIndex = 0;
        actionValue.clear();
        variableNameField.clear();
        stopProcessing.checked = false;
        refresh();
        refreshRecipes();
    }
    onClosed: {
        target = null;
        rules = [];
        recipes = [];
        reviewedRecipe = null;
        recipeBox.currentIndex = -1;
        selectedId = "";
        nameField.clear();
        watchType.currentIndex = 0;
        phraseField.clear();
        conditionMode.currentIndex = 0;
        extraTerms.clear();
        testField.clear();
        actionMode.currentIndex = 0;
        actionValue.clear();
        variableNameField.clear();
        stopProcessing.checked = false;
        message = "";
    }
    Connections {
        target: dialog.target
        function onOutputRulesChanged(): void { dialog.refresh(); }
        function onPrivatePaneChanged(): void { if (dialog.target.privatePane) dialog.close(); }
    }

    contentItem: ColumnLayout {
        Controls.Label {
            Layout.fillWidth: true
            textFormat: Text.PlainText
            elide: Text.ElideRight
            text: dialog.target ? KI18n.i18nc("@info", "Pane: %1", dialog.target.title) : KI18n.i18nc("@info", "Pane closed")
        }
        Controls.Label {
            Layout.fillWidth: true
            wrapMode: Text.WordWrap
            text: KI18n.i18nc("@info", "Watch literal phrases in new incoming bytes, including echoed input, or use a bounded regular expression matched at line end (maximum 4 KiB per line, bounded engine steps, 64 checked lines per incoming batch). Rules can post an attention notification, set a pane title, set tab status, set a session-local variable, or capture a matching regex line. Templates use {0} for the complete regex match and {1}–{9} for capture groups. Stop Processing suppresses lower-priority actions in the same incoming batch. Variables appear in Session Details, and captured lines appear below; captured lines are bounded to 32 entries and clear on private mode or session end. Recipes store patterns and action text only, never sampled output.")
        }
        Controls.ScrollView {
            Layout.fillWidth: true
            Layout.fillHeight: true
            contentWidth: availableWidth
            WorkspaceList {
                listName: KI18n.i18nc("@region", "Output rules")
                clip: true
                model: dialog.rules
                delegate: Controls.ItemDelegate {
                    id: ruleItem
                    Accessible.name: modelData.name
                    Accessible.description: (modelData.armed ? KI18n.i18nc("@info", "Armed") : KI18n.i18nc("@info", "Disarmed"))
                        + (modelData.stopProcessing ? " · " + KI18n.i18nc("@info", "Stops lower-priority actions in this batch") : "")
                    required property var modelData
                    width: ListView.view.width
                    highlighted: dialog.selectedId === modelData.id
                    Accessible.selected: highlighted
                    contentItem: ColumnLayout {
                        Controls.Label {
                            Layout.fillWidth: true
                            textFormat: Text.PlainText
                            elide: Text.ElideRight
                            text: ruleItem.modelData.name
                        }
                        Controls.Label {
                            Layout.fillWidth: true
                            textFormat: Text.PlainText
                            elide: Text.ElideRight
                            text: ruleItem.modelData.action === "set-title" ? KI18n.i18nc("@info", "Set pane title")
                                : ruleItem.modelData.action === "set-status" ? KI18n.i18nc("@info", "Set tab status")
                                : ruleItem.modelData.action === "set-variable" ? KI18n.i18nc("@info", "Set variable %1", ruleItem.modelData.variableName)
                                : ruleItem.modelData.action === "capture-output" ? KI18n.i18nc("@info", "Capture matching line")
                                : KI18n.i18nc("@info", "Post attention notification")
                        }
                        Controls.Label {
                            Layout.fillWidth: true
                            textFormat: Text.PlainText
                            elide: Text.ElideRight
                            text: (ruleItem.modelData.armed ? KI18n.i18nc("@info", "Armed") : KI18n.i18nc("@info", "Disarmed"))
                                + " · " + KI18n.i18nc("@info", "%1 alert(s)", ruleItem.modelData.alerts)
                                + (ruleItem.modelData.skipped > 0 ? " · " + KI18n.i18nc("@info", "%1 line(s) skipped by bounds", ruleItem.modelData.skipped) : "")
                                + (ruleItem.modelData.lastMatched ? " · " + ruleItem.modelData.lastMatched : "")
                        }
                    }
                    onClicked: dialog.selectedId = modelData.id
                }
            }
        }
        RowLayout {
            Layout.fillWidth: true
            Controls.Button {
                text: dialog.selectedRule?.armed ? KI18n.i18nc("@action:button", "Disarm") : KI18n.i18nc("@action:button", "Arm Again")
                enabled: !!dialog.selectedRule && !!dialog.target && dialog.target.active && !dialog.target.privatePane
                Accessible.description: enabled ? "" : dialog.selectedWatchReason()
                onClicked: dialog.target.armOutputRule(dialog.selectedId, !dialog.selectedRule.armed)
            }
            Controls.Button {
                text: KI18n.i18nc("@action:button", "Remove Watch")
                enabled: !!dialog.selectedRule && !!dialog.target
                Accessible.description: enabled ? "" : (!dialog.selectedRule
                    ? KI18n.i18nc("@info:accessibility", "Select a watch first.")
                    : KI18n.i18nc("@info:accessibility", "The target pane is no longer available."))
                onClicked: {
                    if (dialog.target.removeOutputRule(dialog.selectedId)) dialog.selectedId = "";
                }
            }
            Controls.ToolButton {
                text: KI18n.i18nc("@action:button", "Move watch up")
                icon.name: "go-up"
                display: Controls.AbstractButton.IconOnly
                enabled: !!dialog.selectedRule && dialog.selectedIndex > 0 && !!dialog.target
                Accessible.name: text
                Controls.ToolTip.visible: hovered || activeFocus
                Controls.ToolTip.text: text
                onClicked: dialog.target.moveOutputRule(dialog.selectedId, -1)
            }
            Controls.ToolButton {
                text: KI18n.i18nc("@action:button", "Move watch down")
                icon.name: "go-down"
                display: Controls.AbstractButton.IconOnly
                enabled: !!dialog.selectedRule && dialog.selectedIndex >= 0 && dialog.selectedIndex < dialog.rules.length - 1 && !!dialog.target
                Accessible.name: text
                Controls.ToolTip.visible: hovered || activeFocus
                Controls.ToolTip.text: text
                onClicked: dialog.target.moveOutputRule(dialog.selectedId, 1)
            }
            Controls.Label {
                Layout.fillWidth: true
                textFormat: Text.PlainText
                elide: Text.ElideRight
                text: dialog.selectedRule ? (dialog.selectedRule.terms ?? [dialog.selectedRule.phrase]).join(" · ") : ""
            }
        }
        RowLayout {
            Layout.fillWidth: true
            Controls.Button {
                text: KI18n.i18nc("@action:button", "Clear watch title")
                enabled: !!dialog.target && dialog.target.outputWatchTitle.length > 0
                onClicked: dialog.target.clearOutputWatchTitle()
            }
            Controls.Button {
                text: KI18n.i18nc("@action:button", "Clear tab status")
                enabled: !!dialog.target && dialog.target.outputWatchStatus.length > 0
                onClicked: dialog.target.clearOutputWatchStatus()
            }
            Controls.Button {
                text: KI18n.i18nc("@action:button", "Clear session variables")
                enabled: !!dialog.target && Object.keys(dialog.target.outputWatchUserVariables).length > 0
                onClicked: dialog.target.clearOutputWatchUserVariables()
            }
            Controls.Button {
                text: KI18n.i18nc("@action:button", "Clear captured lines")
                enabled: !!dialog.target && dialog.target.outputWatchCaptures.length > 0
                onClicked: dialog.target.clearOutputWatchCaptures()
            }
        }
        ListView {
            id: capturedOutputList
            objectName: "outputWatchCapturesView"
            visible: !!dialog.target && dialog.target.outputWatchCaptures.length > 0
            Layout.fillWidth: true
            Layout.preferredHeight: visible ? Kirigami.Units.gridUnit * 5 : 0
            clip: true
            model: dialog.target?.outputWatchCaptures ?? []
            Accessible.name: KI18n.i18nc("@label", "Captured output watch lines")
            delegate: Controls.Label {
                required property var modelData
                width: ListView.view.width
                textFormat: Text.PlainText
                wrapMode: Text.Wrap
                text: modelData.ruleName + " · " + modelData.line
                Accessible.description: modelData.capturedAt
            }
        }
        RowLayout {
            Layout.fillWidth: true
            Controls.ComboBox {
                id: recipeBox
                Layout.fillWidth: true
                model: dialog.recipes
                textRole: "name"
                displayText: currentIndex < 0 ? KI18n.i18nc("@info:placeholder", "Load saved recipe…") : currentText
                Accessible.name: KI18n.i18nc("@info:accessibility", "Saved output watch recipe")
                onActivated: dialog.loadRecipe(currentIndex)
            }
            Controls.ToolButton {
                text: KI18n.i18nc("@action:button", "Refresh saved recipes")
                icon.name: "view-refresh"
                display: Controls.AbstractButton.IconOnly
                Accessible.name: text
                Controls.ToolTip.visible: hovered || activeFocus
                Controls.ToolTip.text: text
                onClicked: dialog.refreshRecipes()
            }
            Controls.ToolButton {
                text: KI18n.i18nc("@action:button", "Remove selected recipe")
                icon.name: "edit-delete"
                display: Controls.AbstractButton.IconOnly
                enabled: !!dialog.target && !!dialog.reviewedRecipe
                Accessible.name: text
                Controls.ToolTip.visible: hovered || activeFocus
                Controls.ToolTip.text: text
                onClicked: {
                    const ok = dialog.target.removeOutputWatchRecipe(dialog.reviewedRecipe.name, dialog.reviewedRecipe.revision);
                    dialog.refreshRecipes();
                    dialog.message = ok ? KI18n.i18nc("@info", "Recipe removed. Active watches are unchanged.")
                        : KI18n.i18nc("@info", "Recipe changed or could not be removed. Review the refreshed list.");
                }
            }
        }
        RowLayout {
            Layout.fillWidth: true
            Controls.TextField {
                id: nameField
                objectName: "outputRecipeName"
                Layout.fillWidth: true
                maximumLength: 100
                placeholderText: KI18n.i18nc("@info:placeholder", "Watch name")
                Accessible.name: placeholderText
            }
            Controls.Button {
                text: dialog.reviewedRecipe?.name === nameField.text.trim()
                    ? KI18n.i18nc("@action:button", "Update Recipe") : KI18n.i18nc("@action:button", "Save New Recipe")
                enabled: !!dialog.target && !dialog.target.privatePane && nameField.text.trim().length > 0 && phraseField.text.length > 0
                    && (!dialog.regexMode || dialog.target.validRegexOutputPattern(phraseField.text))
                    && dialog.target.validOutputWatchAction(actionMode.currentValue, actionValue.text, variableNameField.text)
                    && (actionMode.currentValue !== "capture-output" || dialog.regexMode)
                Accessible.description: enabled ? "" : !dialog.target
                    ? KI18n.i18nc("@info:accessibility", "Open a terminal pane first.")
                    : dialog.target.privatePane ? KI18n.i18nc("@info:accessibility", "Recipes cannot be saved from a private pane.")
                    : nameField.text.trim().length === 0 ? KI18n.i18nc("@info:accessibility", "Enter a recipe name.")
                    : phraseField.text.length === 0 ? KI18n.i18nc("@info:accessibility", "Enter a phrase to watch for.")
                    : KI18n.i18nc("@info:accessibility", "Enter a valid bounded regular expression pattern.")
                onClicked: dialog.saveRecipe()
            }
        }
        Controls.ComboBox {
            id: watchType
            objectName: "outputWatchType"
            Layout.fillWidth: true
            model: [KI18n.i18nc("@item", "Literal phrase or composed terms"), KI18n.i18nc("@item", "Bounded regular expression")]
            Accessible.name: KI18n.i18nc("@label", "Output watch match type")
            onActivated: {
                conditionMode.currentIndex = 0;
                extraTerms.clear();
                dialog.reviewedRecipe = null;
            }
        }
        Controls.TextField {
            id: phraseField
            objectName: "outputRecipePhrase"
            Layout.fillWidth: true
            maximumLength: 256
            placeholderText: dialog.regexMode ? KI18n.i18nc("@info:placeholder", "Regular expression matched within one output line")
                : KI18n.i18nc("@info:placeholder", "Literal phrase to find")
            Accessible.name: placeholderText
        }
        Controls.ComboBox {
            id: conditionMode
            objectName: "watchCondition"
            Layout.fillWidth: true
            enabled: !dialog.regexMode
            model: [KI18n.i18nc("@item", "Single phrase"), KI18n.i18nc("@item", "Any term (OR)"),
                KI18n.i18nc("@item", "All terms within 4 KiB (AND)"), KI18n.i18nc("@item", "Terms in order within 4 KiB")]
            Accessible.name: KI18n.i18nc("@label", "Watch condition")
        }
        WorkspaceTextArea {
            id: extraTerms
            visible: conditionMode.currentIndex > 0 && !dialog.regexMode
            Layout.fillWidth: true
            Layout.preferredHeight: Kirigami.Units.gridUnit * 3
            placeholderText: KI18n.i18nc("@info:placeholder", "Up to three additional literal terms, one per line")
            Accessible.name: placeholderText
            onTextChanged: if (text.length > 768) text = text.slice(0, 768)
        }
        Controls.ComboBox {
            id: actionMode
            objectName: "outputWatchAction"
            Layout.fillWidth: true
            model: dialog.actionOptions
            textRole: "label"
            valueRole: "value"
            Accessible.name: KI18n.i18nc("@label", "Action for a matching watch")
            onActivated: {
                if (currentValue === "notify" || currentValue === "capture-output") {
                    actionValue.clear();
                    variableNameField.clear();
                } else if (currentValue !== "set-variable") {
                    variableNameField.clear();
                }
            }
        }
        Controls.TextField {
            id: variableNameField
            objectName: "outputWatchVariableName"
            visible: actionMode.currentValue === "set-variable"
            Layout.fillWidth: true
            maximumLength: 64
            placeholderText: KI18n.i18nc("@info:placeholder", "Session variable name")
            Accessible.name: placeholderText
        }
        Controls.TextField {
            id: actionValue
            objectName: "outputWatchActionTemplate"
            visible: actionMode.currentValue !== "notify" && actionMode.currentValue !== "capture-output"
            Layout.fillWidth: true
            maximumLength: 1024
            placeholderText: actionMode.currentValue === "set-title" ? KI18n.i18nc("@info:placeholder", "Title template, such as Build {1}")
                : actionMode.currentValue === "set-status" ? KI18n.i18nc("@info:placeholder", "Tab status template")
                : KI18n.i18nc("@info:placeholder", "Variable value template")
            Accessible.name: placeholderText
        }
        Controls.CheckBox {
            id: stopProcessing
            objectName: "outputWatchStopProcessing"
            text: KI18n.i18nc("@option:check", "Stop lower-priority actions in this incoming batch")
        }
        RowLayout {
            Layout.fillWidth: true
            Controls.TextField {
                id: testField
                Layout.fillWidth: true
                maximumLength: 4096
                placeholderText: KI18n.i18nc("@info:placeholder", "Optional sample for a dry run")
                Accessible.name: placeholderText
            }
            Controls.Button {
                text: KI18n.i18nc("@action:button", "Test Match")
                enabled: !!dialog.target && phraseField.text.length > 0 && testField.text.length > 0
                Accessible.description: enabled ? "" : !dialog.target
                    ? KI18n.i18nc("@info:accessibility", "Open a terminal pane first.")
                    : phraseField.text.length === 0 ? KI18n.i18nc("@info:accessibility", "Enter a phrase to watch for.")
                    : KI18n.i18nc("@info:accessibility", "Enter sample text for a dry run.")
                onClicked: dialog.message = (dialog.regexMode
                    ? dialog.target.testRegexOutputRule(phraseField.text, testField.text)
                    : dialog.target.testComposedOutputRule(dialog.selectedTerms(), dialog.condition(), testField.text))
                    ? KI18n.i18nc("@info", "The sample matches. No watch was fired.") : KI18n.i18nc("@info", "No valid match in the sample.")
            }
        }
        RowLayout {
            Layout.fillWidth: true
            Controls.CheckBox {
                id: repeatWatch
                Layout.fillWidth: true
                text: KI18n.i18nc("@option:check", "Repeat (at most once every 5 seconds)")
            }
            Controls.Button {
                text: KI18n.i18nc("@action:button", "Add and Arm Watch")
                enabled: !!dialog.target && dialog.target.active && !dialog.target.privatePane
                    && nameField.text.trim().length > 0 && phraseField.text.length > 0 && dialog.rules.length < 8
                    && (!dialog.regexMode || dialog.target.validRegexOutputPattern(phraseField.text))
                    && dialog.target.validOutputWatchAction(actionMode.currentValue, actionValue.text, variableNameField.text)
                    && (actionMode.currentValue !== "capture-output" || dialog.regexMode)
                Accessible.description: enabled ? "" : dialog.addWatchReason()
                onClicked: {
                    const ok = dialog.regexMode
                        ? dialog.target.addConfiguredRegexOutputRule(nameField.text.trim(), phraseField.text, repeatWatch.checked,
                            actionMode.currentValue, actionValue.text, variableNameField.text, stopProcessing.checked)
                        : dialog.target.addConfiguredComposedOutputRule(nameField.text.trim(), dialog.selectedTerms(), dialog.condition(), repeatWatch.checked,
                            actionMode.currentValue, actionValue.text, variableNameField.text, stopProcessing.checked);
                    dialog.message = ok ? KI18n.i18nc("@info", "Waiting for new output.") : KI18n.i18nc("@info", "Unable to arm watch. Check the pane, watch limit and phrase length (256 UTF-8 bytes).");
                    if (ok) {
                        nameField.clear();
                        phraseField.clear();
                        conditionMode.currentIndex = 0;
                        watchType.currentIndex = 0;
                        extraTerms.clear();
                        testField.clear();
                        repeatWatch.checked = false;
                        actionMode.currentIndex = 0;
                        actionValue.clear();
                        variableNameField.clear();
                        stopProcessing.checked = false;
                        dialog.reviewedRecipe = null;
                        recipeBox.currentIndex = -1;
                    }
                }
            }
        }
        Controls.Label {
            Layout.fillWidth: true
            wrapMode: Text.WordWrap
            textFormat: Text.PlainText
            visible: text.length > 0
            text: dialog.message
            Accessible.role: Accessible.StatusBar
            Accessible.name: text
            onTextChanged: if (visible && this.text.length > 0) Accessible.announce(this.text, Accessible.Polite)
        }
    }
}
