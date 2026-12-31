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
    objectName: "outputWatchesDialog"
    required property TerminalSession session
    property TerminalSession target: null
    property var rules: []
    property var recipes: []
    property var capturedItems: []
    property var reviewedRecipe: null
    property string message: ""
    property string selectedId: ""
    property string selectedHighlightForegroundColor: ""
    property string selectedHighlightBackgroundColor: ""
    property string selectedStatusIndicatorColor: ""
    property string selectedStatusTextColor: ""
    property string highlightColorTarget: ""
    readonly property bool regexMode: watchType.currentIndex === 1
    readonly property bool eventMode: watchType.currentIndex === 2
    readonly property var selectedRule: rules.find(rule => rule.id === selectedId)
    readonly property int selectedRuleIndex: rules.findIndex(rule => rule.id === selectedId)
    onSelectedIdChanged: refreshCapturedOutput()
    modal: true
    anchors.centerIn: parent
    width: Math.min(parent.width - Kirigami.Units.largeSpacing * 2, Kirigami.Units.gridUnit * 39)
    height: Math.min(parent.height - Kirigami.Units.largeSpacing * 2, Kirigami.Units.gridUnit * 35)
    title: KI18n.i18nc("@title:window", "Terminal Watches")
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
    function jobFilter(): string {
        return jobGateField.text.trim();
    }
    function notificationTemplate(): string {
        return eventMode ? notificationTemplateField.text.trim() : "";
    }
    function titleTemplate(): string {
        return regexMode || eventMode ? titleTemplateField.text.trim() : "";
    }
    function statusTemplate(): string {
        return regexMode || eventMode ? statusTemplateField.text.trim() : "";
    }
    function highlightMode(): string {
        return !regexMode ? "" : highlightModeField.currentIndex === 1 ? "text" : highlightModeField.currentIndex === 2 ? "line" : "";
    }
    function highlightForegroundColorValue(): string {
        return highlightMode().length > 0 ? selectedHighlightForegroundColor : "";
    }
    function highlightBackgroundColorValue(): string {
        return highlightMode().length > 0 ? selectedHighlightBackgroundColor : "";
    }
    function statusIndicatorColorValue(): string {
        return statusTemplate().length > 0 ? selectedStatusIndicatorColor : "";
    }
    function statusTextColorValue(): string {
        return statusTemplate().length > 0 ? selectedStatusTextColor : "";
    }
    function stopProcessing(): bool {
        return (regexMode || eventMode) && stopProcessingField.checked;
    }
    function userVariableName(): string {
        return regexMode || eventMode ? userVariableNameField.text.trim() : "";
    }
    function userVariableTemplate(): string {
        return userVariableName().length > 0 ? userVariableTemplateField.text : "";
    }
    function validUserVariableAction(): bool {
        if (userVariableName().length === 0) return userVariableTemplateField.text.length === 0;
        return !!target && target.validOutputWatchUserVariableName(userVariableName())
            && target.validOutputWatchSendTextTemplate(userVariableTemplate());
    }
    function openHighlightColorPicker(targetColor: string): void {
        highlightColorTarget = targetColor;
        const currentColor = targetColor === "foreground" ? selectedHighlightForegroundColor
            : targetColor === "background" ? selectedHighlightBackgroundColor
            : targetColor === "status-indicator" ? selectedStatusIndicatorColor : selectedStatusTextColor;
        highlightColorPicker.selectedColor = currentColor.length > 0 ? currentColor
            : targetColor === "foreground" || targetColor === "status-text" ? Kirigami.Theme.textColor : Kirigami.Theme.linkColor;
        highlightColorPicker.open();
    }
    function eventType(): string {
        return ["bell", "command-finished", "directory-changed", "prompt-detected", "command-started", "long-running-command", "session-ended", "idle", "activity-after-idle", "progress-changed", "notification-posted", "custom-osc-sequence", "job-started", "job-ended", "variable-changed", "host-changed", "user-changed", "custom-escape-sequence"][eventTypeMode.currentIndex];
    }
    function paneActionReason(): string {
        if (!target) return KI18n.i18nc("@info:accessibility", "Open a terminal pane first.");
        if (target.privatePane) return KI18n.i18nc("@info:accessibility", "Output watches are unavailable in a private pane.");
        if (!target.active) return KI18n.i18nc("@info:accessibility", "The target pane must have a running process.");
        if (eventMode && ["command-finished", "prompt-detected", "command-started", "long-running-command"].includes(eventType()) && !target.commandTracking)
            return KI18n.i18nc("@info:accessibility", "Start Command Timeline shell integration to watch shell events.");
        return "";
    }
    function addWatchReason(): string {
        const paneReason = paneActionReason();
        if (paneReason.length > 0) return paneReason;
        if (nameField.text.trim().length === 0) return KI18n.i18nc("@info:accessibility", "Enter a name for the watch.");
        if (eventMode && !target.validEventOutputFilter(eventType(), phraseField.text))
            return KI18n.i18nc("@info:accessibility", "Enter a valid event filter for the selected event.");
        if (!target.validOutputWatchJobFilter(jobFilter()))
            return KI18n.i18nc("@info:accessibility", "Enter a valid local foreground job name, or leave the gate empty.");
        if (!target.validOutputWatchNotificationTemplate(notificationTemplate()))
            return KI18n.i18nc("@info:accessibility", "Keep the notification template within 256 characters and free of control characters.");
        if (!target.validOutputWatchSendTextTemplate(sendTextTemplateField.text))
            return KI18n.i18nc("@info:accessibility", "Keep the text action template within 256 characters and free of control characters.");
        if (titleTemplate().length > 0 && !target.validOutputWatchTitleTemplate(titleTemplate()))
            return KI18n.i18nc("@info:accessibility", "Keep the title template within 128 characters and free of control characters.");
        if (statusTemplate().length > 0 && !target.validOutputWatchTitleTemplate(statusTemplate()))
            return KI18n.i18nc("@info:accessibility", "Keep the tab status template within 128 characters and free of control characters.");
        if (!validUserVariableAction())
            return KI18n.i18nc("@info:accessibility", "Choose a valid user variable name and keep its value template within 256 characters.");
        if (!target.validOutputWatchStatusColor(statusIndicatorColorValue())
                || !target.validOutputWatchStatusColor(statusTextColorValue()))
            return KI18n.i18nc("@info:accessibility", "Choose a valid six-digit tab status color.");
        if (!target.validOutputWatchHighlightMode(highlightMode()))
            return KI18n.i18nc("@info:accessibility", "Choose a supported screen highlight mode.");
        if (!target.validOutputWatchHighlightColor(highlightForegroundColorValue())
                || !target.validOutputWatchHighlightColor(highlightBackgroundColorValue()))
            return KI18n.i18nc("@info:accessibility", "Choose a valid six-digit highlight color.");
        if (!eventMode && phraseField.text.length === 0) return KI18n.i18nc("@info:accessibility", "Enter a phrase to watch for.");
        if (regexMode && !target.validRegexOutputPattern(phraseField.text)) return KI18n.i18nc("@info:accessibility", "Enter a valid bounded regular expression pattern.");
        if (rules.length >= 8) return KI18n.i18nc("@info:accessibility", "This pane already has the maximum of eight watches.");
        return "";
    }
    function selectedWatchReason(): string {
        if (!selectedRule) return KI18n.i18nc("@info:accessibility", "Select a watch first.");
        return paneActionReason();
    }
    function refresh(): void {
        rules = target ? target.outputRules() : [];
        refreshCapturedOutput();
    }
    function refreshCapturedOutput(): void {
        capturedItems = target ? target.capturedOutput : [];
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
        watchType.currentIndex = recipe.matchType === "regex" ? 1 : recipe.matchType === "event" ? 2 : 0;
        eventTypeMode.currentIndex = recipe.eventType === "command-finished" ? 1 : recipe.eventType === "directory-changed" ? 2 : recipe.eventType === "prompt-detected" ? 3 : recipe.eventType === "command-started" ? 4 : recipe.eventType === "long-running-command" ? 5 : recipe.eventType === "session-ended" ? 6 : recipe.eventType === "idle" ? 7 : recipe.eventType === "activity-after-idle" ? 8 : recipe.eventType === "progress-changed" ? 9 : recipe.eventType === "notification-posted" ? 10 : recipe.eventType === "custom-osc-sequence" ? 11 : recipe.eventType === "job-started" ? 12 : recipe.eventType === "job-ended" ? 13 : recipe.eventType === "variable-changed" ? 14 : recipe.eventType === "host-changed" ? 15 : recipe.eventType === "user-changed" ? 16 : recipe.eventType === "custom-escape-sequence" ? 17 : 0;
        phraseField.text = recipe.matchType === "event" ? recipe.filter : recipe.phrase;
        const terms = recipe.terms ?? [recipe.phrase];
        conditionMode.currentIndex = terms.length <= 1 ? 0 : recipe.mode === "all" ? 2 : recipe.mode === "ordered" ? 3 : 1;
        extraTerms.text = terms.slice(1).join("\n");
        repeatWatch.checked = recipe.repeat;
        instantWatch.checked = recipe.instant ?? false;
        jobGateField.text = recipe.jobFilter ?? "";
        notificationTemplateField.text = recipe.notificationTemplate ?? "";
        markOnMatchOption.checked = recipe.markOnMatch ?? false;
        captureOutputOption.checked = recipe.captureOutput ?? false;
        sendTextTemplateField.text = recipe.sendTextTemplate ?? "";
        titleTemplateField.text = recipe.titleTemplate ?? "";
        statusTemplateField.text = recipe.statusTemplate ?? "";
        userVariableNameField.text = recipe.userVariableName ?? "";
        userVariableTemplateField.text = recipe.userVariableTemplate ?? "";
        selectedStatusIndicatorColor = recipe.statusIndicatorColor ?? "";
        selectedStatusTextColor = recipe.statusTextColor ?? "";
        stopProcessingField.checked = recipe.stopProcessing ?? false;
        highlightModeField.currentIndex = recipe.highlightMode === "text" ? 1 : recipe.highlightMode === "line" ? 2 : 0;
        selectedHighlightForegroundColor = recipe.highlightForegroundColor ?? "";
        selectedHighlightBackgroundColor = recipe.highlightBackgroundColor ?? "";
        testField.clear();
        message = KI18n.i18nc("@info", "Recipe loaded for review. It is not armed.");
    }
    function saveRecipe(): void {
        if (!target || target.privatePane || !validUserVariableAction()) return;
        const name = nameField.text.trim();
        const revision = reviewedRecipe?.name === name ? reviewedRecipe.revision : "";
        const ok = eventMode
            ? target.saveEventWatchRecipeWithJobFilter(name, eventType(), phraseField.text, repeatWatch.checked,
                revision, jobFilter(), notificationTemplate(), markOnMatchOption.checked, sendTextTemplateField.text,
                titleTemplate(), statusTemplate(), statusIndicatorColorValue(), statusTextColorValue(), stopProcessing(),
                userVariableName(), userVariableTemplate())
            : regexMode
                ? target.saveRegexWatchRecipeWithJobFilter(name, phraseField.text, repeatWatch.checked, instantWatch.checked,
                    revision, jobFilter(), captureOutputOption.checked, markOnMatchOption.checked,
                    sendTextTemplateField.text, highlightMode(), highlightForegroundColorValue(), highlightBackgroundColorValue(),
                    titleTemplate(), statusTemplate(), statusIndicatorColorValue(), statusTextColorValue(), stopProcessing(),
                    userVariableName(), userVariableTemplate())
                : target.saveComposedOutputWatchRecipeWithJobFilter(name, selectedTerms(), condition(), repeatWatch.checked, revision, jobFilter());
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
        eventTypeMode.currentIndex = 0;
        phraseField.clear();
        conditionMode.currentIndex = 0;
        extraTerms.clear();
        testField.clear();
        jobGateField.clear();
        notificationTemplateField.clear();
        markOnMatchOption.checked = false;
        captureOutputOption.checked = false;
        sendTextTemplateField.clear();
        titleTemplateField.clear();
        statusTemplateField.clear();
        userVariableNameField.clear();
        userVariableTemplateField.clear();
        selectedStatusIndicatorColor = "";
        selectedStatusTextColor = "";
        stopProcessingField.checked = false;
        highlightModeField.currentIndex = 0;
        selectedHighlightForegroundColor = "";
        selectedHighlightBackgroundColor = "";
        repeatWatch.checked = false;
        instantWatch.checked = false;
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
        eventTypeMode.currentIndex = 0;
        phraseField.clear();
        conditionMode.currentIndex = 0;
        extraTerms.clear();
        testField.clear();
        jobGateField.clear();
        notificationTemplateField.clear();
        markOnMatchOption.checked = false;
        captureOutputOption.checked = false;
        sendTextTemplateField.clear();
        titleTemplateField.clear();
        statusTemplateField.clear();
        userVariableNameField.clear();
        userVariableTemplateField.clear();
        selectedStatusIndicatorColor = "";
        selectedStatusTextColor = "";
        stopProcessingField.checked = false;
        highlightModeField.currentIndex = 0;
        selectedHighlightForegroundColor = "";
        selectedHighlightBackgroundColor = "";
        repeatWatch.checked = false;
        instantWatch.checked = false;
        message = "";
    }
    Connections {
        target: dialog.target
        function onOutputRulesChanged(): void { dialog.refresh(); }
        function onCapturedOutputChanged(): void { dialog.refreshCapturedOutput(); }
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
            text: KI18n.i18nc("@info", "Watch literal phrases and bounded regular expressions in incoming bytes, or watch shell prompts, command starts and completion, long-running commands, idle and activity-after-idle periods, working-directory changes, terminal bells, posted notifications, progress indicator changes, custom OSC sequence identifiers, local foreground-job changes, user-defined OSC variable changes, and shell-reported host or user changes. Shell prompt and command events require Command Timeline shell integration; local job events use process tracking and report the SSH client rather than jobs inside a remote shell; user-variable events match OSC 1337 variable keys and discard their encoded values; host and user events use OSC 1337 RemoteHost or OSC 7 file URLs and describe shell-reported identity only; directory changes use OSC 7. Regex watches can optionally fire once per physical line before newline. Text matching is limited to 4 KiB lines and 64 checked lines per incoming batch. Every watch can be gated by an exact case-insensitive local foreground process name; process polling runs only while a gated watch or job event is armed, and SSH gates see the local client. Watches can request a desktop notification and an optional labeled scrollback mark; they never execute a command. Saved recipes stay inert until explicitly added and armed. Keep saved custom-control identities private; custom escape recipes store that shared identity filter locally. Private mode removes active rules.")
        }
        Controls.ScrollView {
            Layout.fillWidth: true
            Layout.fillHeight: true
            contentWidth: availableWidth
            ListView {
                clip: true
                model: dialog.rules
                delegate: Controls.ItemDelegate {
                    id: ruleItem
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
                            text: (ruleItem.modelData.armed ? KI18n.i18nc("@info", "Armed") : KI18n.i18nc("@info", "Disarmed"))
                                + " · " + KI18n.i18nc("@info", "%1 alert(s)", ruleItem.modelData.alerts)
                + (ruleItem.modelData.matchType === "event" ? " · " + ruleItem.modelData.eventType : "")
                                + (ruleItem.modelData.jobFilter ? " · " + KI18n.i18nc("@info", "Job: %1", ruleItem.modelData.jobFilter) : "")
                                + (ruleItem.modelData.instant ? " · " + KI18n.i18nc("@info", "Instant per-line") : "")
                                + (ruleItem.modelData.captureOutput ? " · " + KI18n.i18nc("@info", "Captured output") : "")
                                + (ruleItem.modelData.sendTextTemplate ? " · " + KI18n.i18nc("@info", "Reviewable text action") : "")
                                + (ruleItem.modelData.titleTemplate ? " · " + KI18n.i18nc("@info", "Set title action") : "")
                                + (ruleItem.modelData.statusTemplate ? " · " + KI18n.i18nc("@info", "Set tab status action") : "")
                                + (ruleItem.modelData.userVariableName ? " · " + KI18n.i18nc("@info", "Set user variable action") : "")
                                + (ruleItem.modelData.stopProcessing ? " · " + KI18n.i18nc("@info", "Stops lower-priority watches") : "")
                                + (ruleItem.modelData.highlightMode === "text" ? " · " + KI18n.i18nc("@info", "Screen text highlight") : "")
                                + (ruleItem.modelData.highlightMode === "line" ? " · " + KI18n.i18nc("@info", "Screen line highlight") : "")
                                + (ruleItem.modelData.highlightForegroundColor ? " · " + ruleItem.modelData.highlightForegroundColor : "")
                                + (ruleItem.modelData.highlightBackgroundColor ? " · " + ruleItem.modelData.highlightBackgroundColor : "")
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
                text: KI18n.i18nc("@action:button", "Move Earlier")
                enabled: !!dialog.target && dialog.selectedRuleIndex > 0
                onClicked: {
                    if (dialog.target.moveOutputRule(dialog.selectedId, -1)) dialog.refresh();
                }
            }
            Controls.Button {
                text: KI18n.i18nc("@action:button", "Move Later")
                enabled: !!dialog.target && dialog.selectedRuleIndex >= 0
                    && dialog.selectedRuleIndex < dialog.rules.length - 1
                onClicked: {
                    if (dialog.target.moveOutputRule(dialog.selectedId, 1)) dialog.refresh();
                }
            }
            Controls.Button {
                text: dialog.selectedRule?.armed ? KI18n.i18nc("@action:button", "Disarm") : KI18n.i18nc("@action:button", "Arm Again")
                enabled: !!dialog.selectedRule && !!dialog.target && dialog.target.active && !dialog.target.privatePane
                    && !(dialog.selectedRule.matchType === "event" && ["command-finished", "prompt-detected", "command-started", "long-running-command"].includes(dialog.selectedRule.eventType) && !dialog.target.commandTracking)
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
            Controls.Label {
                Layout.fillWidth: true
                textFormat: Text.PlainText
                elide: Text.ElideRight
                text: dialog.selectedRule ? (dialog.selectedRule.terms ?? [dialog.selectedRule.phrase]).join(" · ") : ""
            }
        }
        Controls.Label {
            Layout.fillWidth: true
            visible: dialog.selectedRule?.lastCaptures?.length > 0
            wrapMode: Text.Wrap
            textFormat: Text.PlainText
            text: visible
                ? KI18n.i18nc("@info", "Last event captures (in memory): %1",
                    dialog.selectedRule.lastCaptures.join(" · "))
                : ""
        }
        Controls.Label {
            Layout.fillWidth: true
            visible: !!dialog.selectedRule?.notificationTemplate
            wrapMode: Text.Wrap
            textFormat: Text.PlainText
            text: visible
                ? KI18n.i18nc("@info", "Desktop notification template: %1", dialog.selectedRule.notificationTemplate)
                : ""
        }
        Controls.Label {
            Layout.fillWidth: true
            visible: !!dialog.selectedRule?.markOnMatch
            text: visible ? KI18n.i18nc("@info", "This watch creates a labeled scrollback mark when it matches.") : ""
        }
        Controls.Label {
            Layout.fillWidth: true
            visible: !!dialog.selectedRule?.titleTemplate
            wrapMode: Text.Wrap
            textFormat: Text.PlainText
            text: visible
                ? KI18n.i18nc("@info", "Set Title template: %1", dialog.selectedRule.titleTemplate)
                : ""
        }
        Controls.Label {
            Layout.fillWidth: true
            visible: !!dialog.selectedRule?.statusTemplate
            wrapMode: Text.Wrap
            textFormat: Text.PlainText
            text: visible
                ? KI18n.i18nc("@info", "Set Tab Status template: %1", dialog.selectedRule.statusTemplate)
                : ""
        }
        Controls.Label {
            Layout.fillWidth: true
            visible: !!dialog.selectedRule?.userVariableName
            wrapMode: Text.Wrap
            textFormat: Text.PlainText
            text: visible
                ? KI18n.i18nc("@info", "Set user variable %1 from a bounded match template.", dialog.selectedRule.userVariableName)
                : ""
        }
        Controls.Label {
            Layout.fillWidth: true
            visible: dialog.capturedItems.length > 0
            wrapMode: Text.Wrap
            text: visible
                ? KI18n.i18nc("@info", "Captured stream lines and event values stay in memory for this pane and may contain commands or secrets. Control sequences are removed. Select a captured line to return to its scrollback position when that mark is still available. Any proposed text is shown exactly and is sent only after review and an explicit click, without Enter.")
                : ""
        }
        ListView {
            id: capturedOutputList
            objectName: "capturedOutputList"
            Layout.fillWidth: true
            Layout.preferredHeight: visible ? Math.min(contentHeight, Kirigami.Units.gridUnit * 6) : 0
            clip: true
            visible: dialog.capturedItems.length > 0
            model: dialog.capturedItems
            delegate: Controls.ItemDelegate {
                id: capturedLine
                required property var modelData
                width: ListView.view.width
                highlighted: false
                Accessible.name: KI18n.i18nc("@info:accessibility", "Capture from %1, %2", modelData.ruleName, modelData.created)
                Accessible.description: modelData.eventType
                    ? KI18n.i18nc("@info:accessibility", "Event capture. It has no scrollback position.")
                    : modelData.available
                        ? KI18n.i18nc("@info:accessibility", "Select to return to this line in scrollback.")
                        : KI18n.i18nc("@info:accessibility", "The captured text is retained, but its scrollback position has expired.")
                contentItem: ColumnLayout {
                    RowLayout {
                        Controls.Label {
                            Layout.fillWidth: true
                            textFormat: Text.PlainText
                            elide: Text.ElideRight
                            text: KI18n.i18nc("@info", "%1 · %2", capturedLine.modelData.ruleName, capturedLine.modelData.created)
                        }
                        Controls.CheckBox {
                            objectName: "capturedOutputReviewed"
                            checked: capturedLine.modelData.reviewed
                            text: checked ? KI18n.i18nc("@option:check", "Reviewed") : KI18n.i18nc("@option:check", "Review")
                            Accessible.name: text
                            onToggled: if (dialog.target) dialog.target.setCapturedOutputReviewed(capturedLine.modelData.id, checked)
                        }
                    }
                    Controls.Label {
                        Layout.fillWidth: true
                        textFormat: Text.PlainText
                        wrapMode: Text.Wrap
                        maximumLineCount: 3
                        elide: Text.ElideRight
                        text: capturedLine.modelData.eventType
                            ? KI18n.i18nc("@info", "Event: %1 · values: %2", capturedLine.modelData.eventType,
                                (capturedLine.modelData.values ?? []).join(" · "))
                            : capturedLine.modelData.text
                    }
                    Controls.Label {
                        Layout.fillWidth: true
                        visible: !!capturedLine.modelData.proposedText
                        textFormat: Text.PlainText
                        wrapMode: Text.Wrap
                        text: visible
                            ? KI18n.i18nc("@info", "Proposed text to send (no Enter): %1", capturedLine.modelData.proposedText)
                            : ""
                    }
                    Controls.Button {
                        visible: !!capturedLine.modelData.proposedText
                        enabled: capturedLine.modelData.reviewed && !!dialog.target && dialog.target.active
                            && !dialog.target.readOnly && !dialog.target.privatePane
                        text: KI18n.i18nc("@action:button", "Send reviewed text to this pane (no Enter)")
                        Accessible.description: KI18n.i18nc("@info:accessibility", "Sends the exact text shown above to this pane without appending Enter. Review must be checked first.")
                        onClicked: if (dialog.target) dialog.target.sendCapturedOutputText(capturedLine.modelData.id)
                    }
                    Controls.Label {
                        visible: capturedLine.modelData.textSent
                        text: KI18n.i18nc("@info", "Text sent to this pane without Enter.")
                    }
                }
                onClicked: {
                    if (modelData.eventType) return;
                    if (dialog.target && dialog.target.jumpToCapturedOutput(modelData.id)) dialog.close();
                    else dialog.message = KI18n.i18nc("@info", "The captured text is retained, but its scrollback position is no longer available.");
                }
            }
        }
        Controls.Button {
            visible: dialog.capturedItems.length > 0
            text: KI18n.i18nc("@action:button", "Clear captured output for this pane")
            onClicked: {
                if (dialog.target && dialog.target.clearCapturedOutput()) dialog.refreshCapturedOutput();
            }
        }
        Controls.Button {
            visible: !!dialog.target?.outputWatchStatusText
            text: KI18n.i18nc("@action:button", "Clear watch-set tab status")
            Accessible.description: KI18n.i18nc("@info:accessibility", "Clears the status set by an output watch. Program-reported status can still appear.")
            onClicked: if (dialog.target) dialog.target.clearOutputWatchStatus()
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
                enabled: !!dialog.target && !dialog.target.privatePane && nameField.text.trim().length > 0
                    && (dialog.eventMode ? dialog.target.validEventOutputFilter(dialog.eventType(), phraseField.text)
                        : phraseField.text.length > 0 && (!dialog.regexMode || dialog.target.validRegexOutputPattern(phraseField.text)))
                    && dialog.target.validOutputWatchJobFilter(dialog.jobFilter())
                    && dialog.target.validOutputWatchNotificationTemplate(dialog.notificationTemplate())
                    && dialog.target.validOutputWatchSendTextTemplate(sendTextTemplateField.text)
                    && (titleTemplateField.text.trim().length === 0
                        || dialog.target.validOutputWatchTitleTemplate(titleTemplateField.text.trim()))
                    && (statusTemplateField.text.trim().length === 0
                        || dialog.target.validOutputWatchTitleTemplate(statusTemplateField.text.trim()))
                    && dialog.validUserVariableAction()
                    && dialog.target.validOutputWatchStatusColor(dialog.statusIndicatorColorValue())
                    && dialog.target.validOutputWatchStatusColor(dialog.statusTextColorValue())
                    && dialog.target.validOutputWatchHighlightMode(dialog.highlightMode())
                    && dialog.target.validOutputWatchHighlightColor(dialog.highlightForegroundColorValue())
                    && dialog.target.validOutputWatchHighlightColor(dialog.highlightBackgroundColorValue())
                Accessible.description: enabled ? "" : !dialog.target
                    ? KI18n.i18nc("@info:accessibility", "Open a terminal pane first.")
                    : dialog.target.privatePane ? KI18n.i18nc("@info:accessibility", "Recipes cannot be saved from a private pane.")
                    : nameField.text.trim().length === 0 ? KI18n.i18nc("@info:accessibility", "Enter a recipe name.")
                    : titleTemplateField.text.trim().length > 0
                        && !dialog.target.validOutputWatchTitleTemplate(titleTemplateField.text.trim())
                        ? KI18n.i18nc("@info:accessibility", "Keep the title template within 128 characters and free of control characters.")
                    : dialog.eventMode ? KI18n.i18nc("@info:accessibility", "Enter a valid event filter for the selected event.")
                    : phraseField.text.length === 0 ? KI18n.i18nc("@info:accessibility", "Enter a phrase to watch for.")
                    : KI18n.i18nc("@info:accessibility", "Enter a valid bounded regular expression pattern.")
                onClicked: dialog.saveRecipe()
            }
        }
        Controls.ComboBox {
            id: watchType
            objectName: "outputWatchType"
            Layout.fillWidth: true
            model: [KI18n.i18nc("@item", "Literal phrase or composed terms"), KI18n.i18nc("@item", "Bounded regular expression"), KI18n.i18nc("@item", "Terminal event")]
            Accessible.name: KI18n.i18nc("@label", "Terminal watch match type")
            onActivated: function(index) {
                conditionMode.currentIndex = 0;
                extraTerms.clear();
                dialog.reviewedRecipe = null;
                eventTypeMode.currentIndex = 0;
                phraseField.clear();
                testField.clear();
                captureOutputOption.checked = false;
                sendTextTemplateField.clear();
            }
        }
        Controls.ComboBox {
            id: eventTypeMode
            objectName: "eventWatchType"
            visible: dialog.eventMode
            Layout.fillWidth: true
                model: [KI18n.i18nc("@item", "Terminal bell"), KI18n.i18nc("@item", "Shell command finished"), KI18n.i18nc("@item", "Working directory changed"), KI18n.i18nc("@item", "Shell prompt detected"), KI18n.i18nc("@item", "Shell command started"), KI18n.i18nc("@item", "Long-running command"), KI18n.i18nc("@item", "Terminal session ended"), KI18n.i18nc("@item", "No terminal output"), KI18n.i18nc("@item", "Activity after idle"), KI18n.i18nc("@item", "Progress indicator changed"), KI18n.i18nc("@item", "Terminal notification posted"), KI18n.i18nc("@item", "Custom OSC sequence received"), KI18n.i18nc("@item", "Local foreground job started"), KI18n.i18nc("@item", "Local foreground job ended"), KI18n.i18nc("@item", "User variable changed"), KI18n.i18nc("@item", "Remote host changed"), KI18n.i18nc("@item", "Remote user changed"), KI18n.i18nc("@item", "Custom escape sequence received")]
            Accessible.name: KI18n.i18nc("@label", "Terminal event")
            onActivated: {
                phraseField.text = currentIndex === 1 ? "any" : "";
                testField.clear();
                dialog.reviewedRecipe = null;
                sendTextTemplateField.clear();
            }
        }
        Controls.TextField {
            id: phraseField
            objectName: "outputRecipePhrase"
            visible: !dialog.eventMode || eventTypeMode.currentIndex === 1 || eventTypeMode.currentIndex === 2 || eventTypeMode.currentIndex === 5 || eventTypeMode.currentIndex === 7 || eventTypeMode.currentIndex === 8 || eventTypeMode.currentIndex === 9 || eventTypeMode.currentIndex === 10 || eventTypeMode.currentIndex === 11 || eventTypeMode.currentIndex === 12 || eventTypeMode.currentIndex === 13 || eventTypeMode.currentIndex === 14 || eventTypeMode.currentIndex === 15 || eventTypeMode.currentIndex === 16 || eventTypeMode.currentIndex === 17
            Layout.fillWidth: true
            maximumLength: 256
            placeholderText: dialog.eventMode && eventTypeMode.currentIndex === 1
                ? KI18n.i18nc("@info:placeholder", "Exit filter: any, success, failure or status 0–255")
                : dialog.eventMode && eventTypeMode.currentIndex === 2
                    ? KI18n.i18nc("@info:placeholder", "Optional bounded regular expression for the new directory")
                : dialog.eventMode && [5, 7, 8].includes(eventTypeMode.currentIndex)
                    ? KI18n.i18nc("@info:placeholder", "Threshold in seconds (1–86,400)")
                : dialog.eventMode && eventTypeMode.currentIndex === 9
                    ? KI18n.i18nc("@info:placeholder", "Progress transition: appeared, disappeared or either")
                : dialog.eventMode && eventTypeMode.currentIndex === 10
                    ? KI18n.i18nc("@info:placeholder", "Optional bounded regular expression for notification title or body")
                : dialog.eventMode && eventTypeMode.currentIndex === 11
                    ? KI18n.i18nc("@info:placeholder", "Optional bounded regular expression for the OSC identifier")
                : dialog.eventMode && eventTypeMode.currentIndex === 17
                    ? KI18n.i18nc("@info:placeholder", "Optional bounded regular expression for the custom sequence identity")
                : dialog.eventMode && [12, 13].includes(eventTypeMode.currentIndex)
                    ? KI18n.i18nc("@info:placeholder", "Exact process name (case-insensitive)")
                : dialog.eventMode && eventTypeMode.currentIndex === 14
                    ? KI18n.i18nc("@info:placeholder", "Exact OSC user variable key")
                : dialog.eventMode && [15, 16].includes(eventTypeMode.currentIndex)
                    ? KI18n.i18nc("@info:placeholder", "Optional bounded regex for reported identity")
                : dialog.regexMode ? KI18n.i18nc("@info:placeholder", "Regular expression matched within one output line")
                : KI18n.i18nc("@info:placeholder", "Literal phrase to find")
            Accessible.name: placeholderText
        }
        Controls.TextField {
            id: jobGateField
            objectName: "outputWatchJobGate"
            Layout.fillWidth: true
            maximumLength: 256
            placeholderText: KI18n.i18nc("@info:placeholder", "Optional local foreground job name; blank runs for every job")
            Accessible.name: KI18n.i18nc("@label", "Foreground job gate")
            Accessible.description: KI18n.i18nc("@info:accessibility", "Case-insensitive exact local process name. Over SSH this matches the local SSH client, not a remote process.")
        }
        Controls.Label {
            Layout.fillWidth: true
            visible: dialog.eventMode && eventTypeMode.currentIndex === 17
            wrapMode: Text.Wrap
            text: KI18n.i18nc("@info", "The identity is a shared secret. Saving this recipe stores it locally; keep the recipe private.")
        }
        Controls.TextField {
            id: notificationTemplateField
            objectName: "outputWatchNotificationTemplate"
            visible: dialog.eventMode
            Layout.fillWidth: true
            maximumLength: 256
            placeholderText: KI18n.i18nc("@info:placeholder", "Optional desktop notification body; use {1}, {2}, etc. for event values")
            Accessible.name: KI18n.i18nc("@label", "Desktop notification template")
            Accessible.description: KI18n.i18nc("@info:accessibility", "Optional event capture substitutions in a desktop notification. Captured values can appear in operating system notification history.")
        }
        Controls.Label {
            Layout.fillWidth: true
            visible: dialog.eventMode && notificationTemplate().length > 0
            wrapMode: Text.Wrap
            text: KI18n.i18nc("@info", "Opting in can surface captured terminal values in system notifications. Leave blank to keep the generic notice.")
        }
        Controls.CheckBox {
            id: markOnMatchOption
            objectName: "outputWatchMarkOnMatch"
            visible: dialog.eventMode || dialog.regexMode
            text: KI18n.i18nc("@option:check", "Place a scrollback mark when this watch matches")
            Accessible.description: KI18n.i18nc("@info:accessibility", "Adds a labeled mark at the current terminal location. It does not include captured event values.")
        }
        Controls.CheckBox {
            id: captureOutputOption
            objectName: "outputWatchCaptureOutput"
            visible: dialog.regexMode
            text: KI18n.i18nc("@option:check", "Capture each matching output line")
            Accessible.description: KI18n.i18nc("@info:accessibility", "Keeps up to 64 sanitized matching stream lines in memory and adds a local scrollback mark when the terminal permits it. Captured text may contain commands or secrets and is cleared in private mode.")
        }
        Controls.ComboBox {
            id: highlightModeField
            objectName: "outputWatchHighlightMode"
            visible: dialog.regexMode
            Layout.fillWidth: true
            model: [KI18n.i18nc("@item", "No screen highlight"), KI18n.i18nc("@item", "Highlight matching text"),
                KI18n.i18nc("@item", "Highlight the whole logical line")]
            Accessible.name: KI18n.i18nc("@label", "Screen highlight action")
            Accessible.description: KI18n.i18nc("@info:accessibility", "After this regex watch matches, highlight matching text in the visible terminal grid. Highlights follow scrolling and reflow. Whole-line mode includes the visible wrapped rows of a logical line.")
        }
        ColumnLayout {
            visible: dialog.regexMode && highlightModeField.currentIndex > 0
            Layout.fillWidth: true
            RowLayout {
                Layout.fillWidth: true
                Controls.Button {
                    objectName: "outputWatchHighlightForegroundColor"
                    Layout.fillWidth: true
                    text: dialog.selectedHighlightForegroundColor.length > 0
                        ? KI18n.i18nc("@action", "Text color: %1", dialog.selectedHighlightForegroundColor)
                        : KI18n.i18nc("@action", "Set text color")
                    Accessible.name: KI18n.i18nc("@label", "Highlight text color")
                    Accessible.description: KI18n.i18nc("@info:accessibility", "Choose a foreground color for this watch. Leave it unset to keep the theme text color.")
                    onClicked: dialog.openHighlightColorPicker("foreground")
                }
                Controls.Button {
                    objectName: "outputWatchResetHighlightForegroundColor"
                    text: KI18n.i18nc("@action", "Use theme")
                    enabled: dialog.selectedHighlightForegroundColor.length > 0
                    onClicked: dialog.selectedHighlightForegroundColor = ""
                }
            }
            RowLayout {
                Layout.fillWidth: true
                Controls.Button {
                    objectName: "outputWatchHighlightBackgroundColor"
                    Layout.fillWidth: true
                    text: dialog.selectedHighlightBackgroundColor.length > 0
                        ? KI18n.i18nc("@action", "Background color: %1", dialog.selectedHighlightBackgroundColor)
                        : KI18n.i18nc("@action", "Set background color")
                    Accessible.name: KI18n.i18nc("@label", "Highlight background color")
                    Accessible.description: KI18n.i18nc("@info:accessibility", "Choose a background color for this watch. Leave it unset to keep the theme accent.")
                    onClicked: dialog.openHighlightColorPicker("background")
                }
                Controls.Button {
                    objectName: "outputWatchResetHighlightBackgroundColor"
                    text: KI18n.i18nc("@action", "Use theme")
                    enabled: dialog.selectedHighlightBackgroundColor.length > 0
                    onClicked: dialog.selectedHighlightBackgroundColor = ""
                }
            }
        }
        Dialogs.ColorDialog {
            id: highlightColorPicker
            title: KI18n.i18nc("@title:window", "Output watch action color")
            onAccepted: {
                if (dialog.highlightColorTarget === "foreground")
                    dialog.selectedHighlightForegroundColor = selectedColor.toString().toLowerCase();
                else if (dialog.highlightColorTarget === "background")
                    dialog.selectedHighlightBackgroundColor = selectedColor.toString().toLowerCase();
                else if (dialog.highlightColorTarget === "status-indicator")
                    dialog.selectedStatusIndicatorColor = selectedColor.toString().toLowerCase();
                else
                    dialog.selectedStatusTextColor = selectedColor.toString().toLowerCase();
            }
        }
        Controls.Label {
            Layout.fillWidth: true
            visible: dialog.regexMode && highlightModeField.currentIndex > 0
            wrapMode: Text.Wrap
            text: KI18n.i18nc("@info", "Highlighting is calculated from the live visible screen. It follows edits, scrolling and reflow, and clears when you disarm or remove the watch.")
        }
        Controls.TextField {
            id: sendTextTemplateField
            objectName: "outputWatchSendTextTemplate"
            visible: dialog.regexMode || dialog.eventMode
            Layout.fillWidth: true
            maximumLength: 256
            placeholderText: KI18n.i18nc("@info:placeholder", "Optional text proposal; regex: {0} full match, {1}–{9} groups; events: {1}–{9} values")
            Accessible.name: KI18n.i18nc("@label", "Reviewed text action template")
            Accessible.description: KI18n.i18nc("@info:accessibility", "A regex or event match creates an in-memory proposal. Nothing is sent until you review the exact text and click its send button. The action never appends Enter.")
        }
        Controls.TextField {
            id: titleTemplateField
            objectName: "outputWatchSetTitleTemplate"
            visible: dialog.regexMode || dialog.eventMode
            Layout.fillWidth: true
            maximumLength: 128
            placeholderText: KI18n.i18nc("@info:placeholder", "Optional title; regex: {0} full match, {1}–{9} groups; events: {1}–{9} values")
            Accessible.name: KI18n.i18nc("@label", "Set Title action template")
            Accessible.description: KI18n.i18nc("@info:accessibility", "A regex or event match sets this pane and tab title using bounded match substitutions. Editing the title manually replaces the watch title. Private mode clears it.")
        }
        Controls.TextField {
            id: statusTemplateField
            objectName: "outputWatchSetTabStatusTemplate"
            visible: dialog.regexMode || dialog.eventMode
            Layout.fillWidth: true
            maximumLength: 128
            placeholderText: KI18n.i18nc("@info:placeholder", "Optional tab status; regex: {0} full match, {1}–{9} groups; events: {1}–{9} values")
            Accessible.name: KI18n.i18nc("@label", "Set Tab Status action template")
            Accessible.description: KI18n.i18nc("@info:accessibility", "A regex or event match sets a visible status subtitle and colored dot on this tab. Status stays until another status is set or cleared and is removed in private mode.")
        }
        Controls.TextField {
            id: userVariableNameField
            objectName: "outputWatchSetUserVariableName"
            visible: dialog.regexMode || dialog.eventMode
            Layout.fillWidth: true
            maximumLength: 128
            placeholderText: KI18n.i18nc("@info:placeholder", "Optional user variable name (for example build.state)")
            Accessible.name: KI18n.i18nc("@label", "Set user variable name")
            Accessible.description: KI18n.i18nc("@info:accessibility", "A matching watch stores a bounded value in this pane's in-memory session variables. Names use ASCII letters, digits, period, underscore, or hyphen. Values clear in private mode and when the session ends.")
        }
        Controls.TextField {
            id: userVariableTemplateField
            objectName: "outputWatchSetUserVariableTemplate"
            visible: dialog.regexMode || dialog.eventMode
            Layout.fillWidth: true
            maximumLength: 256
            placeholderText: KI18n.i18nc("@info:placeholder", "Value template; regex: {0} full match, {1}–{9} groups; events: {1}–{9} values")
            Accessible.name: KI18n.i18nc("@label", "Set user variable value template")
            Accessible.description: KI18n.i18nc("@info:accessibility", "The expanded value is stored in memory for this pane and appears in Session Details. Incoming OSC values are not stored unless this action is configured. Private mode and session end clear all values.")
        }
        Controls.CheckBox {
            id: stopProcessingField
            objectName: "outputWatchStopProcessing"
            visible: dialog.regexMode || dialog.eventMode
            text: KI18n.i18nc("@option:check", "Stop lower-priority watches after this match")
            Accessible.description: KI18n.i18nc("@info:accessibility", "When this regex matches a line or this event matches, later regex or event watches in the active order do not run for that line or event.")
        }
        RowLayout {
            Layout.fillWidth: true
            visible: dialog.statusTemplate().length > 0
            Controls.Button {
                objectName: "outputWatchStatusIndicatorColor"
                Layout.fillWidth: true
                text: dialog.selectedStatusIndicatorColor.length > 0
                    ? KI18n.i18nc("@action", "Status dot: %1", dialog.selectedStatusIndicatorColor)
                    : KI18n.i18nc("@action", "Set status dot color")
                Accessible.name: KI18n.i18nc("@label", "Tab status dot color")
                onClicked: dialog.openHighlightColorPicker("status-indicator")
            }
            Controls.Button {
                objectName: "outputWatchStatusTextColor"
                Layout.fillWidth: true
                text: dialog.selectedStatusTextColor.length > 0
                    ? KI18n.i18nc("@action", "Status text: %1", dialog.selectedStatusTextColor)
                    : KI18n.i18nc("@action", "Set status text color")
                Accessible.name: KI18n.i18nc("@label", "Tab status text color")
                onClicked: dialog.openHighlightColorPicker("status-text")
            }
        }
        RowLayout {
            Layout.fillWidth: true
            visible: dialog.statusTemplate().length > 0
            Controls.Button {
                objectName: "outputWatchResetStatusIndicatorColor"
                text: KI18n.i18nc("@action", "Automatic dot")
                enabled: dialog.selectedStatusIndicatorColor.length > 0
                onClicked: dialog.selectedStatusIndicatorColor = ""
            }
            Controls.Button {
                objectName: "outputWatchResetStatusTextColor"
                text: KI18n.i18nc("@action", "Theme text")
                enabled: dialog.selectedStatusTextColor.length > 0
                onClicked: dialog.selectedStatusTextColor = ""
            }
        }
        Controls.Label {
            Layout.fillWidth: true
            visible: (dialog.regexMode || dialog.eventMode) && sendTextTemplateField.text.length > 0
            wrapMode: Text.Wrap
            text: visible
                ? KI18n.i18nc("@info", "Each match creates a proposal in Captured Output. Review the exact expanded text and check Review before sending it to this pane. Event values depend on the selected event. No Enter is added.")
                : ""
        }
        Controls.ComboBox {
            id: conditionMode
            objectName: "watchCondition"
            Layout.fillWidth: true
            visible: !dialog.regexMode && !dialog.eventMode
            enabled: !dialog.regexMode && !dialog.eventMode
            model: [KI18n.i18nc("@item", "Single phrase"), KI18n.i18nc("@item", "Any term (OR)"),
                KI18n.i18nc("@item", "All terms within 4 KiB (AND)"), KI18n.i18nc("@item", "Terms in order within 4 KiB")]
            Accessible.name: KI18n.i18nc("@label", "Watch condition")
        }
        Controls.TextArea {
            id: extraTerms
            visible: conditionMode.currentIndex > 0 && !dialog.regexMode && !dialog.eventMode
            Layout.fillWidth: true
            Layout.preferredHeight: Kirigami.Units.gridUnit * 3
            placeholderText: KI18n.i18nc("@info:placeholder", "Up to three additional literal terms, one per line")
            Accessible.name: placeholderText
            onTextChanged: if (text.length > 768) text = text.slice(0, 768)
        }
        RowLayout {
            Layout.fillWidth: true
            Controls.TextField {
                id: testField
                Layout.fillWidth: true
                maximumLength: 4096
                placeholderText: dialog.eventMode && eventTypeMode.currentIndex === 1
                    ? KI18n.i18nc("@info:placeholder", "Sample exit code or unknown")
                    : dialog.eventMode && eventTypeMode.currentIndex === 2
                        ? KI18n.i18nc("@info:placeholder", "Sample new directory path")
                        : dialog.eventMode && eventTypeMode.currentIndex === 3
                            ? KI18n.i18nc("@info:placeholder", "No sample needed for prompt events")
                            : dialog.eventMode && eventTypeMode.currentIndex === 4
                                ? KI18n.i18nc("@info:placeholder", "No sample needed for command start")
                            : dialog.eventMode && eventTypeMode.currentIndex === 5
                                ? KI18n.i18nc("@info:placeholder", "Current command age in seconds")
                                : dialog.eventMode && eventTypeMode.currentIndex === 6
                                    ? KI18n.i18nc("@info:placeholder", "No sample needed for session end")
                                : dialog.eventMode && [7, 8].includes(eventTypeMode.currentIndex)
                                    ? KI18n.i18nc("@info:placeholder", "Quiet seconds in sample")
                                : dialog.eventMode && eventTypeMode.currentIndex === 9
                                    ? KI18n.i18nc("@info:placeholder", "Sample transition: appeared or disappeared")
                                : dialog.eventMode && eventTypeMode.currentIndex === 10
                                    ? KI18n.i18nc("@info:placeholder", "Sample notification title and body")
                                : dialog.eventMode && eventTypeMode.currentIndex === 11
                                    ? KI18n.i18nc("@info:placeholder", "Sample OSC identifier, such as 1337")
                                : dialog.eventMode && eventTypeMode.currentIndex === 17
                                    ? KI18n.i18nc("@info:placeholder", "Sample shared identity:payload")
                                : dialog.eventMode && [12, 13].includes(eventTypeMode.currentIndex)
                                    ? KI18n.i18nc("@info:placeholder", "Sample local process name")
                                : dialog.eventMode && eventTypeMode.currentIndex === 14
                                    ? KI18n.i18nc("@info:placeholder", "Sample user variable key")
                                : dialog.eventMode && [15, 16].includes(eventTypeMode.currentIndex)
                                    ? KI18n.i18nc("@info:placeholder", "Sample reported host or user")
                        : KI18n.i18nc("@info:placeholder", "Optional sample for a dry run")
                Accessible.name: placeholderText
            }
            Controls.Button {
                text: dialog.eventMode ? KI18n.i18nc("@action:button", "Test Event") : KI18n.i18nc("@action:button", "Test Match")
                enabled: !!dialog.target && (dialog.eventMode
                    ? dialog.target.validEventOutputFilter(dialog.eventType(), phraseField.text)
                        && ([0, 3, 4, 6].includes(eventTypeMode.currentIndex) || testField.text.length > 0)
                    : phraseField.text.length > 0 && testField.text.length > 0)
                Accessible.description: enabled ? "" : !dialog.target
                    ? KI18n.i18nc("@info:accessibility", "Open a terminal pane first.")
                    : dialog.eventMode ? KI18n.i18nc("@info:accessibility", "Enter a valid event filter and sample value for the selected event.")
                    : phraseField.text.length === 0 ? KI18n.i18nc("@info:accessibility", "Enter a phrase to watch for.")
                    : KI18n.i18nc("@info:accessibility", "Enter sample text for a dry run.")
                onClicked: dialog.message = (dialog.eventMode
                    ? dialog.target.testEventOutputRule(dialog.eventType(), phraseField.text, testField.text)
                    : dialog.regexMode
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
            Controls.CheckBox {
                id: instantWatch
                objectName: "instantWatchOption"
                visible: dialog.regexMode
                text: KI18n.i18nc("@option:check", "Fire on match, before newline (once per line)")
                Accessible.description: KI18n.i18nc("@info:accessibility", "Only applies to regular expression watches. A match can fire on an unfinished line, including a prompt without a newline.")
            }
            Controls.Button {
                text: dialog.eventMode ? KI18n.i18nc("@action:button", "Add and Arm Event Watch") : KI18n.i18nc("@action:button", "Add and Arm Watch")
                enabled: !!dialog.target && dialog.target.active && !dialog.target.privatePane
                    && nameField.text.trim().length > 0 && dialog.rules.length < 8
                    && dialog.target.validOutputWatchJobFilter(dialog.jobFilter())
                    && dialog.target.validOutputWatchNotificationTemplate(dialog.notificationTemplate())
                    && dialog.target.validOutputWatchSendTextTemplate(sendTextTemplateField.text)
                    && (titleTemplateField.text.trim().length === 0
                        || dialog.target.validOutputWatchTitleTemplate(titleTemplateField.text.trim()))
                    && (statusTemplateField.text.trim().length === 0
                        || dialog.target.validOutputWatchTitleTemplate(statusTemplateField.text.trim()))
                    && dialog.validUserVariableAction()
                    && dialog.target.validOutputWatchStatusColor(dialog.statusIndicatorColorValue())
                    && dialog.target.validOutputWatchStatusColor(dialog.statusTextColorValue())
                    && (dialog.eventMode ? dialog.target.validEventOutputFilter(dialog.eventType(), phraseField.text)
                        : phraseField.text.length > 0 && (!dialog.regexMode || dialog.target.validRegexOutputPattern(phraseField.text)))
                    && !(dialog.eventMode && ["command-finished", "prompt-detected", "command-started", "long-running-command"].includes(dialog.eventType()) && !dialog.target.commandTracking)
                Accessible.description: enabled ? "" : dialog.addWatchReason()
                onClicked: {
                    const ok = dialog.eventMode
                        ? dialog.target.addEventOutputRuleWithJobFilter(nameField.text.trim(), dialog.eventType(),
                            phraseField.text, repeatWatch.checked, dialog.jobFilter(), dialog.notificationTemplate(),
                            markOnMatchOption.checked, sendTextTemplateField.text, dialog.titleTemplate(),
                            dialog.statusTemplate(), dialog.statusIndicatorColorValue(), dialog.statusTextColorValue(), dialog.stopProcessing(),
                            dialog.userVariableName(), dialog.userVariableTemplate())
                        : dialog.regexMode
                            ? dialog.target.addRegexOutputRuleWithJobFilter(nameField.text.trim(), phraseField.text,
                                repeatWatch.checked, instantWatch.checked, dialog.jobFilter(), captureOutputOption.checked,
                                markOnMatchOption.checked, sendTextTemplateField.text,
                                dialog.highlightMode(), dialog.highlightForegroundColorValue(), dialog.highlightBackgroundColorValue(),
                                dialog.titleTemplate(), dialog.statusTemplate(), dialog.statusIndicatorColorValue(), dialog.statusTextColorValue(),
                                dialog.stopProcessing(), dialog.userVariableName(), dialog.userVariableTemplate())
                            : dialog.target.addComposedOutputRuleWithJobFilter(nameField.text.trim(), dialog.selectedTerms(), dialog.condition(), repeatWatch.checked, dialog.jobFilter());
                    dialog.message = ok ? KI18n.i18nc("@info", "Watch armed and waiting for its event.") : KI18n.i18nc("@info", "Unable to arm watch. Check the pane, event filter, watch limit and shell integration state.");
                    if (ok) {
                        nameField.clear();
                        phraseField.clear();
                        conditionMode.currentIndex = 0;
                        watchType.currentIndex = 0;
                        extraTerms.clear();
                        testField.clear();
                        jobGateField.clear();
                        notificationTemplateField.clear();
                        markOnMatchOption.checked = false;
                        captureOutputOption.checked = false;
                        sendTextTemplateField.clear();
                        titleTemplateField.clear();
                        statusTemplateField.clear();
                        userVariableNameField.clear();
                        userVariableTemplateField.clear();
                        dialog.selectedStatusIndicatorColor = "";
                        dialog.selectedStatusTextColor = "";
                        stopProcessingField.checked = false;
                        highlightModeField.currentIndex = 0;
                        dialog.selectedHighlightForegroundColor = "";
                        dialog.selectedHighlightBackgroundColor = "";
                        repeatWatch.checked = false;
                        instantWatch.checked = false;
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
            onTextChanged: if (visible && text.length > 0) Accessible.announce(text, Accessible.Polite)
        }
    }
}
