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
    required property TabModel sessionModel
    required property DesktopIntegration desktopIntegration
    property TerminalSession target: null
    property var rules: []
    property var recipes: []
    property var pendingDrafts: []
    property var reviewedRecipe: null
    property string message: ""
    property string selectedId: ""
    property string reviewedText: ""
    property string reviewedTextName: ""
    property string reviewedTextId: ""
    property bool reviewedTextIsPendingDraft: false
    property bool reviewedTextConfirmed: false
    property string captureExportPreview: ""
    property string captureExportRevision: ""
    readonly property bool regexMode: watchType.currentIndex === 1
    readonly property bool eventMode: watchType.currentIndex === 2
    readonly property var selectedRule: rules.find(rule => rule.id === selectedId)
    readonly property int selectedIndex: rules.findIndex(rule => rule.id === selectedId)
    readonly property var eventOptions: [
        { label: KI18n.i18nc("@item", "Bell received"), value: "bell" },
        { label: KI18n.i18nc("@item", "Command finished"), value: "command-finished" },
        { label: KI18n.i18nc("@item", "Command failed"), value: "command-failed" },
        { label: KI18n.i18nc("@item", "Custom OSC escape sequence"), value: "custom-escape-sequence" },
        { label: KI18n.i18nc("@item", "Custom DCS/APC/PM/SOS string"), value: "custom-control-string" },
        { label: KI18n.i18nc("@item", "Directory changed"), value: "directory-changed" },
        { label: KI18n.i18nc("@item", "Foreground job started"), value: "foreground-job-started" },
        { label: KI18n.i18nc("@item", "Foreground job ended"), value: "foreground-job-ended" },
        { label: KI18n.i18nc("@item", "Host changed"), value: "host-changed" },
        { label: KI18n.i18nc("@item", "Long-running command"), value: "long-running-command" },
        { label: KI18n.i18nc("@item", "Idle (silence)"), value: "silence" },
        { label: KI18n.i18nc("@item", "Activity after idle"), value: "activity-after-idle" },
        { label: KI18n.i18nc("@item", "Notification posted"), value: "notification-posted" },
        { label: KI18n.i18nc("@item", "Progress changed"), value: "progress-changed" },
        { label: KI18n.i18nc("@item", "Prompt detected"), value: "prompt-detected" },
        { label: KI18n.i18nc("@item", "Session ended"), value: "session-ended" },
        { label: KI18n.i18nc("@item", "User changed"), value: "user-changed" },
        { label: KI18n.i18nc("@item", "Session variable changed"), value: "variable-changed" }
    ]
    readonly property var actionOptions: [
        { label: KI18n.i18nc("@item", "Post attention notification"), value: "notify" },
        { label: KI18n.i18nc("@item", "Request window attention"), value: "request-attention" },
        { label: KI18n.i18nc("@item", "Buffer input"), value: "buffer-input" },
        { label: KI18n.i18nc("@item", "Ring terminal bell"), value: "ring-bell" },
        { label: KI18n.i18nc("@item", "Set pane title"), value: "set-title" },
        { label: KI18n.i18nc("@item", "Report directory"), value: "report-directory" },
        { label: KI18n.i18nc("@item", "Report user and host"), value: "report-user-host" },
        { label: KI18n.i18nc("@item", "Report prompt detected"), value: "report-prompt" },
        { label: KI18n.i18nc("@item", "Enter tab group"), value: "enter-tab-group" },
        { label: KI18n.i18nc("@item", "Exit tab group"), value: "exit-tab-group" },
        { label: KI18n.i18nc("@item", "Enter Workgroup"), value: "enter-workgroup" },
        { label: KI18n.i18nc("@item", "Exit Workgroup"), value: "exit-workgroup" },
        { label: KI18n.i18nc("@item", "Exit Workgroup from main session only"), value: "exit-workgroup-leader" },
        { label: KI18n.i18nc("@item", "Set tab status"), value: "set-status" },
        { label: KI18n.i18nc("@item", "Set tab color"), value: "set-tab-color" },
        { label: KI18n.i18nc("@item", "Set named mark"), value: "set-mark" },
        { label: KI18n.i18nc("@item", "Set named mark and stop scrolling"), value: "set-mark-stop-scroll" },
        { label: KI18n.i18nc("@item", "Set named mark from template"), value: "set-named-mark" },
        { label: KI18n.i18nc("@item", "Fold output to named mark"), value: "fold-to-named-mark" },
        { label: KI18n.i18nc("@item", "Highlight matched text"), value: "highlight-text" },
        { label: KI18n.i18nc("@item", "Highlight matched line"), value: "highlight-line" },
        { label: KI18n.i18nc("@item", "Set session variable"), value: "set-variable" },
        { label: KI18n.i18nc("@item", "Capture matching output or event data"), value: "capture-output" },
        { label: KI18n.i18nc("@item", "Send text to terminal input"), value: "send-text" },
        { label: KI18n.i18nc("@item", "Run command in matching pane"), value: "run-command" },
        { label: KI18n.i18nc("@item", "Run coprocess"), value: "run-coprocess" },
        { label: KI18n.i18nc("@item", "Run silent coprocess"), value: "run-silent-coprocess" },
        { label: KI18n.i18nc("@item", "Inject bytes into terminal input"), value: "inject-data" },
        { label: KI18n.i18nc("@item", "Prepare text for reviewed insertion"), value: "review-send-text" },
        { label: KI18n.i18nc("@item", "Make matched text a link"), value: "make-hyperlink" },
        { label: KI18n.i18nc("@item", "Annotate matched output"), value: "annotate" },
        { label: KI18n.i18nc("@item", "Change matched text style"), value: "change-style" },
        { label: KI18n.i18nc("@item", "Open credential vault"), value: "open-credential-vault" },
        { label: KI18n.i18nc("@item", "Show alert"), value: "show-alert" },
        { label: KI18n.i18nc("@item", "Set pane setting"), value: "set-profile-setting" }
    ]
    readonly property var selectableActionOptions: actionOptions.filter(function(option) {
        return option.value !== "fold-to-named-mark" || (regexMode && !eventMode)
    })
    readonly property var paneSettingOptions: [
        { label: KI18n.i18nc("@item", "Command Timeline · Track results"), value: "command-timeline" },
        { label: KI18n.i18nc("@item", "Command Timeline · Capture command text"), value: "command-text-capture" },
        { label: KI18n.i18nc("@item", "Command Timeline · Capture output"), value: "command-output-capture" },
        { label: KI18n.i18nc("@item", "Terminal · Show scrollbar"), value: "show-scrollbar" },
        { label: KI18n.i18nc("@item", "Terminal · Auto-hide scrollbar"), value: "auto-hide-scrollbar" },
        { label: KI18n.i18nc("@item", "Terminal · Visual bell"), value: "visual-bell" },
        { label: KI18n.i18nc("@item", "Terminal · Blink cursor"), value: "cursor-blink" },
        { label: KI18n.i18nc("@item", "Terminal · Use bold font"), value: "bold-font" },
        { label: KI18n.i18nc("@item", "Terminal · Bright colors for bold text"), value: "bold-bright-colors" },
        { label: KI18n.i18nc("@item", "Terminal · Sixel advances right"), value: "sixel-scrolls-right" },
        { label: KI18n.i18nc("@item", "Terminal · Confirm multiline paste"), value: "confirm-multiline-paste" },
        { label: KI18n.i18nc("@item", "Terminal · Confirm paste containing control characters"), value: "confirm-control-code-paste" },
        { label: KI18n.i18nc("@item", "Terminal · Confirm large paste"), value: "confirm-large-paste" },
        { label: KI18n.i18nc("@item", "Terminal · Copy selected text"), value: "copy-on-select" },
        { label: KI18n.i18nc("@item", "Terminal · Require Ctrl to open links"), value: "require-ctrl-for-links" },
        { label: KI18n.i18nc("@item", "Terminal · Allow applications to bracket paste"), value: "allow-bracketed-paste" },
        { label: KI18n.i18nc("@item", "Terminal · Allow clipboard writes from programs"), value: "allow-terminal-clipboard-writes" },
        { label: KI18n.i18nc("@item", "Terminal · Allow clipboard reads from programs"), value: "allow-terminal-clipboard-reads" },
        { label: KI18n.i18nc("@item", "Terminal · Allow primary-selection reads from programs"), value: "allow-terminal-primary-reads" },
        { label: KI18n.i18nc("@item", "Terminal · Allow alternate mouse scrolling"), value: "allow-alternate-scroll" },
        { label: KI18n.i18nc("@item", "Terminal · Allow applications to set the pane title"), value: "allow-application-title" },
        { label: KI18n.i18nc("@item", "Terminal · Allow application mouse reporting"), value: "allow-mouse-reporting" },
        { label: KI18n.i18nc("@item", "Terminal · Report mouse wheel events"), value: "allow-mouse-wheel-reporting" },
        { label: KI18n.i18nc("@item", "Terminal · Restrict mouse reporting to alternate screen"), value: "restrict-mouse-reporting-to-alternate-screen" },
        { label: KI18n.i18nc("@item", "Terminal · Report mouse clicks and drags"), value: "allow-mouse-clicks-and-drags" },
        { label: KI18n.i18nc("@item", "Session · Program marks"), value: "program-marks" },
        { label: KI18n.i18nc("@item", "Session · Command failure alerts"), value: "command-failure-watch" },
        { label: KI18n.i18nc("@item", "Session · Command completion alerts"), value: "command-completion-watch" },
        { label: KI18n.i18nc("@item", "Session · Monitor activity"), value: "monitor-activity" },
        { label: KI18n.i18nc("@item", "Session · Monitor silence"), value: "monitor-silence" },
        { label: KI18n.i18nc("@item", "Session · Read-only input"), value: "read-only" },
        { label: KI18n.i18nc("@item", "Session · Keep desktop awake while a job runs"), value: "prevent-idle-sleep" },
        { label: KI18n.i18nc("@item", "Output watches · Inspect interactive apps"), value: "interactive-app-output-watches" },
        { label: KI18n.i18nc("@item", "Notifications · Bell"), value: "notify-bell" },
        { label: KI18n.i18nc("@item", "Notifications · Activity"), value: "notify-activity" },
        { label: KI18n.i18nc("@item", "Notifications · Silence"), value: "notify-silence" },
        { label: KI18n.i18nc("@item", "Notifications · Output watch"), value: "notify-output-watch" },
        { label: KI18n.i18nc("@item", "Notifications · Process exit"), value: "notify-process-exit" },
        { label: KI18n.i18nc("@item", "Notifications · Command failure"), value: "notify-command-failure" },
        { label: KI18n.i18nc("@item", "Notifications · Command completion"), value: "notify-command-completion" },
        { label: KI18n.i18nc("@item", "Notifications · While focused"), value: "notify-while-focused" }
    ]
    property string paneSettingSearchText: ""
    readonly property var filteredPaneSettingOptions: paneSettingOptions.filter(function(option) {
        const query = paneSettingSearchText.trim().toLowerCase()
        return query.length === 0 || option.label.toLowerCase().includes(query)
    })
    readonly property var paneSettingStateOptions: [
        { label: KI18n.i18nc("@item", "On"), value: "on" },
        { label: KI18n.i18nc("@item", "Off"), value: "off" }
    ]
    readonly property var bufferInputStateOptions: [
        { label: KI18n.i18nc("@item", "Start buffering"), value: "start" },
        { label: KI18n.i18nc("@item", "Stop and send buffered input"), value: "stop" }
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
    function eventLabel(type: string): string {
        const event = eventOptions.find(option => option.value === type);
        return event ? event.label : type;
    }
    function actionValueTemplate(): string {
        return actionMode.currentValue === "set-profile-setting" ? paneSettingStateField.currentValue
            : actionMode.currentValue === "buffer-input" ? bufferInputStateField.currentValue : actionValue.text;
    }
    function actionVariableName(): string {
        return actionMode.currentValue === "set-profile-setting" ? paneSettingField.currentValue
            : actionMode.currentValue === "buffer-input" ? "" : variableNameField.text;
    }
    function paneSettingLabel(setting: string): string {
        const option = dialog.paneSettingOptions.find(entry => entry.value === setting);
        return option ? option.label : setting;
    }
    function validMatchDefinition(): bool {
        if (!target) return false;
        if (eventMode) return target.validOutputWatchEvent(eventTypeField.currentValue, eventFilterField.text);
        if (phraseField.text.length === 0) return false;
        return !regexMode || (target.validRegexOutputPattern(phraseField.text)
            && target.validRegexOutputJobFilter(jobFilterField.text.trim()));
    }
    function validActionDefinition(): bool {
        if (!target || !target.validOutputWatchAction(actionMode.currentValue, actionValueTemplate(), actionVariableName())) return false;
        if ((actionMode.currentValue === "highlight-text" || actionMode.currentValue === "highlight-line"
                || actionMode.currentValue === "make-hyperlink" || actionMode.currentValue === "annotate"
                || actionMode.currentValue === "open-credential-vault" || actionMode.currentValue === "change-style"
                || actionMode.currentValue === "report-directory" || actionMode.currentValue === "report-user-host"
                || actionMode.currentValue === "report-prompt")
            && (!regexMode || eventMode)) return false;
        if (actionMode.currentValue === "report-prompt" && !instantWatch.checked) return false;
        return !eventMode || eventTypeField.currentValue !== "session-ended"
            || actionMode.currentValue === "notify" || actionMode.currentValue === "show-alert";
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
        if (!validMatchDefinition()) return eventMode
            ? KI18n.i18nc("@info:accessibility", "Choose a supported event and valid filter.")
            : regexMode ? KI18n.i18nc("@info:accessibility", "Enter a valid bounded regular expression pattern.")
                : KI18n.i18nc("@info:accessibility", "Enter a phrase to watch for.");
        if (!validActionDefinition() && actionMode.currentValue === "report-prompt" && !instantWatch.checked)
            return KI18n.i18nc("@info:accessibility", "Turn on Instant so the prompt boundary is placed while the matching prompt is still at the cursor.");
        if (!validActionDefinition())
            return actionMode.currentValue === "highlight-text" || actionMode.currentValue === "highlight-line"
                    || actionMode.currentValue === "make-hyperlink"
                    || actionMode.currentValue === "annotate" || actionMode.currentValue === "open-credential-vault"
                    || actionMode.currentValue === "change-style" || actionMode.currentValue === "report-directory"
                    || actionMode.currentValue === "report-user-host" || actionMode.currentValue === "report-prompt"
                ? KI18n.i18nc("@info:accessibility", "Visual effects, annotations, credential handoff, directory, identity and prompt reports require a regular expression text watch with valid action-specific fields.")
                : KI18n.i18nc("@info:accessibility", "Check the action template and variable name.");
        if (actionMode.currentValue === "capture-output" && !eventMode && !regexMode)
            return KI18n.i18nc("@info:accessibility", "Capture requires a regular expression or session event watch.");
        if (rules.length >= 8) return KI18n.i18nc("@info:accessibility", "This pane already has the maximum of eight watches.");
        return "";
    }
    function selectedWatchReason(): string {
        if (!selectedRule) return KI18n.i18nc("@info:accessibility", "Select a watch first.");
        return paneActionReason();
    }
    function refresh(): void {
        rules = target ? target.outputRules() : [];
        pendingDrafts = target ? target.outputWatchDrafts : [];
    }
    function selectTextForReview(text: string, name: string, id: string, pending: bool): void {
        reviewedText = text;
        reviewedTextName = name;
        reviewedTextId = id;
        reviewedTextIsPendingDraft = pending;
        reviewedTextConfirmed = false;
    }
    function insertReviewedText(): void {
        if (!target || !reviewedTextConfirmed || sessionModel.currentSession !== target) return;
        if (sessionModel.pasteDraft(sessionModel.currentPaneId(), reviewedText)) {
            if (reviewedTextIsPendingDraft) target.removeOutputWatchDraft(reviewedTextId);
            message = KI18n.i18nc("@info", "Reviewed text inserted into the current terminal input without sending Enter.");
            reviewedText = "";
            reviewedTextId = "";
            reviewedTextConfirmed = false;
            refresh();
        } else {
            message = KI18n.i18nc("@info", "Text was not inserted. The pane may be busy, read-only, private, or in a full-screen program.");
        }
    }
    function reviewCapturedOutputForExport(): void {
        if (!target) return;
        const review = desktopIntegration.reviewOutputWatchCaptures(target);
        if (!review.valid) {
            message = review.error ?? KI18n.i18nc("@info", "Captured output could not be reviewed.");
            return;
        }
        captureExportPreview = review.preview;
        captureExportRevision = review.revision;
        captureExportReviewDialog.open();
    }
    function cancelCaptureExportReview(): void {
        captureExportPreview = "";
        captureExportRevision = "";
        captureExportConfirmation.checked = false;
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
        const eventIndex = dialog.eventOptions.findIndex(option => option.value === recipe.eventType);
        eventTypeField.currentIndex = eventIndex >= 0 ? eventIndex : 0;
        eventFilterField.text = recipe.eventFilter ?? "";
        phraseField.text = recipe.phrase ?? "";
        const terms = recipe.terms ?? [recipe.phrase];
        conditionMode.currentIndex = terms.length <= 1 ? 0 : recipe.mode === "all" ? 2 : recipe.mode === "ordered" ? 3 : 1;
        extraTerms.text = terms.slice(1).join("\n");
        repeatWatch.checked = recipe.repeat;
        const action = recipe.action ?? ({ type: "notify", valueTemplate: "", variableName: "", stopProcessing: false });
        const actionIndex = dialog.actionOptions.findIndex(option => option.value === action.type);
        actionMode.currentIndex = actionIndex >= 0 ? actionIndex : 0;
        actionValue.text = action.valueTemplate ?? "";
        variableNameField.text = action.variableName ?? "";
        const settingIndex = dialog.paneSettingOptions.findIndex(option => option.value === action.variableName);
        paneSettingField.currentIndex = settingIndex >= 0 ? settingIndex : 0;
        paneSettingStateField.currentIndex = action.valueTemplate === "off" ? 1 : 0;
        stopProcessing.checked = action.stopProcessing ?? false;
        instantWatch.checked = action.type === "report-prompt" || (recipe.instant ?? false);
        jobFilterField.text = recipe.jobFilter ?? "";
        testField.clear();
        message = KI18n.i18nc("@info", "Recipe loaded for review. It is not armed.");
    }
    function saveRecipe(): void {
        if (!target || target.privatePane) return;
        const name = nameField.text.trim();
        const revision = reviewedRecipe?.name === name ? reviewedRecipe.revision : "";
        const ok = eventMode
            ? target.saveConfiguredEventWatchRecipe(name,eventTypeField.currentValue,eventFilterField.text,repeatWatch.checked,
                actionMode.currentValue,actionValueTemplate(),actionVariableName(),stopProcessing.checked,revision)
            : regexMode ? target.saveConfiguredRegexWatchRecipe(name, phraseField.text, repeatWatch.checked, actionMode.currentValue,
                actionValueTemplate(), actionVariableName(), stopProcessing.checked, revision, instantWatch.checked, jobFilterField.text.trim())
            : target.saveConfiguredComposedOutputWatchRecipe(name, selectedTerms(), condition(), repeatWatch.checked,
                actionMode.currentValue, actionValueTemplate(), actionVariableName(), stopProcessing.checked, revision);
        if (ok) refreshRecipes();
        message = ok ? KI18n.i18nc("@info", "Recipe saved locally. No watch was armed.")
            : KI18n.i18nc("@info", "Could not save. Check the phrase and name; refresh and review any existing recipe before updating it.");
    }
    onAboutToShow: {
        target = session;
        selectedId = "";
        message = "";
        reviewedText = "";
        reviewedTextId = "";
        reviewedTextConfirmed = false;
        nameField.clear();
        watchType.currentIndex = 0;
        phraseField.clear();
        eventTypeField.currentIndex = 0;
        eventFilterField.clear();
        conditionMode.currentIndex = 0;
        extraTerms.clear();
        testField.clear();
        repeatWatch.checked = false;
        actionMode.currentIndex = 0;
        actionValue.clear();
        variableNameField.clear();
        stopProcessing.checked = false;
        instantWatch.checked = false;
        jobFilterField.clear();
        refresh();
        refreshRecipes();
    }
    onClosed: {
        captureExportFileDialog.close();
        captureExportReviewDialog.close();
        target = null;
        rules = [];
        recipes = [];
        pendingDrafts = [];
        reviewedText = "";
        reviewedTextId = "";
        reviewedTextConfirmed = false;
        cancelCaptureExportReview();
        reviewedRecipe = null;
        recipeBox.currentIndex = -1;
        selectedId = "";
        nameField.clear();
        watchType.currentIndex = 0;
        phraseField.clear();
        eventTypeField.currentIndex = 0;
        eventFilterField.clear();
        conditionMode.currentIndex = 0;
        extraTerms.clear();
        testField.clear();
        actionMode.currentIndex = 0;
        actionValue.clear();
        variableNameField.clear();
        stopProcessing.checked = false;
        instantWatch.checked = false;
        jobFilterField.clear();
        message = "";
    }
    Connections {
        target: dialog.target
        function onOutputRulesChanged(): void { dialog.refresh(); }
        function onOutputWatchDraftsChanged(): void { dialog.refresh(); }
        function onOutputWatchCapturesChanged(): void {
            dialog.refresh();
            if (dialog.captureExportRevision.length > 0) {
                captureExportReviewDialog.close();
                dialog.cancelCaptureExportReview();
                dialog.message = KI18n.i18nc("@info", "Captured output changed. Review it again before export.");
            }
        }
        function onPrivatePaneChanged(): void { if (dialog.target.privatePane) dialog.close(); }
    }

    Controls.Dialog {
        id: captureExportReviewDialog
        objectName: "outputWatchCaptureExportReview"
        parent: Controls.Overlay.overlay
        modal: true
        anchors.centerIn: parent
        width: Math.min(dialog.width, Kirigami.Units.gridUnit * 34)
        height: Math.min(parent.height - Kirigami.Units.largeSpacing * 2, Kirigami.Units.gridUnit * 28)
        title: KI18n.i18nc("@title:window", "Review Captured Output Export")
        standardButtons: Controls.Dialog.Close
        onClosed: dialog.cancelCaptureExportReview()

        contentItem: ColumnLayout {
            Controls.Label {
                Layout.fillWidth: true
                wrapMode: Text.WordWrap
                text: KI18n.i18nc("@info", "Review the exact captured lines below. The export is local, contains only this capture list, and will not include terminal history.")
            }
            Controls.TextArea {
                objectName: "outputWatchCaptureExportPreview"
                Layout.fillWidth: true
                Layout.fillHeight: true
                readOnly: true
                selectByMouse: true
                textFormat: TextEdit.PlainText
                wrapMode: TextEdit.NoWrap
                text: dialog.captureExportPreview
                Accessible.name: KI18n.i18nc("@label", "Captured output export preview")
            }
            Controls.CheckBox {
                id: captureExportConfirmation
                objectName: "outputWatchCaptureExportConfirmation"
                Layout.fillWidth: true
                text: KI18n.i18nc("@option:check", "I reviewed these captured lines and want to save them to a local file")
            }
            RowLayout {
                Layout.fillWidth: true
                Controls.Button {
                    objectName: "outputWatchSaveReviewedCaptures"
                    text: KI18n.i18nc("@action:button", "Choose file and save")
                    enabled: captureExportConfirmation.checked && dialog.captureExportRevision.length > 0
                    onClicked: captureExportFileDialog.open()
                }
                Controls.Button {
                    text: KI18n.i18nc("@action:button", "Cancel")
                    onClicked: captureExportReviewDialog.close()
                }
            }
        }
    }

    Dialogs.FileDialog {
        id: captureExportFileDialog
        objectName: "outputWatchCaptureExportFileDialog"
        title: KI18n.i18nc("@title:window", "Save Reviewed Output-Watch Captures")
        fileMode: Dialogs.FileDialog.SaveFile
        defaultSuffix: "txt"
        nameFilters: [KI18n.i18nc("@item:inlistbox", "Plain text (*.txt)"), KI18n.i18nc("@item:inlistbox", "All files (*)")]
        onAccepted: {
            if (dialog.target && dialog.captureExportRevision.length > 0) {
                dialog.desktopIntegration.exportOutputWatchCaptures(selectedFile, dialog.target, dialog.captureExportRevision);
            }
            captureExportReviewDialog.close();
        }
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
            visible: dialog.target?.outputWatchIdleInhibitActive ?? false
            text: KI18n.i18nc("@status", "Desktop idle actions are inhibited while this pane has a foreground job.")
        }
        Controls.Label {
            Layout.fillWidth: true
            wrapMode: Text.WordWrap
            text: KI18n.i18nc("@info", "Keep desktop awake while a job runs holds an idle-inhibit request only while the pane is busy. It releases when the job ends, the setting turns off, the pane becomes private, or the session ends.")
        }
        Controls.Label {
            Layout.fillWidth: true
            wrapMode: Text.WordWrap
            text: KI18n.i18nc("@info", "Watch literal phrases in new incoming bytes, use a bounded regular expression at line end or immediately as it matches, or react to session events: prompts, tracked command completion or failure, custom OSC identifiers and DCS/APC/PM/SOS strings, directory and SSH identity changes, foreground jobs, long-running commands, idle and resumed activity, bells, notifications, progress, kwiNG session variables, iTerm OSC 1337 SetUserVar updates, and session end. Regex watches can be gated to an exact foreground job name, matched without case sensitivity. Command-finished and command-failed events can filter success, known failure, unknown status, or one exact exit code with `exit:N`; bounded regular-expression filters remain available. Other event data can be filtered with a bounded regular expression; custom OSC filters match the identifier and expose payload as {1}. Variable Changed accepts variable:<name-regex>;value:<optional-value-regex> and exposes the new value as {0} and variable name as {1}; leave the value regex empty to match every value for names that match. Control-string filters match a family-prefixed sequence such as DCS:q;item and expose family as {0} and payload as {1}. Long-running filters use seconds and can add a command-name regex after a semicolon. Idle and command thresholds use seconds. Adding a native prompt, command or long-running-command event watch starts metadata-only command tracking. An Instant regex Report Prompt action can supply a local semantic prompt boundary for shells without native OSC 133 marks. Session-ended watches can notify or show an alert; they cannot change pane settings. Rules can notify, show an in-app alert, request native window attention without activating the window, start or stop typed-input buffering for the matching pane, set program marks, command failure/completion alerts, pane activity/silence monitors, alternate-screen text-watch inspection, seven desktop-notification categories, or focused-pane notification delivery on or off, ring the terminal bell, set a pane title, tab status or color, report a validated existing local directory or user/host identity from a regex capture, or use an Instant regex to report a semantic prompt boundary for shells without native OSC 133 markers and emit a prompt-detected event for other watches. The full match must end at the current terminal cursor; later bytes in the same output chunk suppress the boundary. Native shell markers remain authoritative, and synthetic markers are not sent to the shell. Other actions can create a named mark, highlight matched text or its visible line, change matched text foreground/background and bold/italic/underline/strike style with a bounded `fg=#rrggbb;bg=#rrggbb;bold=on;italic=off` definition, make matched text a safe HTTP or HTTPS link, annotate a matched line with a note, open the credential vault with an optional static saved label, set a session variable, capture output, or prepare text for review. Directory reports are ignored in detected SSH sessions and never accept relative, missing, or non-directory paths. User and host reports update session-local context and their change events without changing the actual SSH connection identity. Alert text is a user-authored template shown in this window and queued in memory. The vault action opens the pane that matched and fixes the target; the pane must be private and the user still confirms the authenticated paste. Prepared text stays in this pane until you inspect it and explicitly insert it into the current terminal input without sending Enter. Captures, annotations, highlights, text styles, links and pending text are bounded and clear on private mode or session end. Recipes store definitions only, never sampled output.")
        }
        Controls.Label {
            Layout.fillWidth: true
            wrapMode: Text.WordWrap
            text: KI18n.i18nc("@info", "A named mark stores the current terminal position for this pane. The stop-scrolling variant moves the viewport to the new mark so later output does not pull the view away.")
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
                        + (modelData.stopProcessing ? " · " + KI18n.i18nc("@info", "Stops lower-priority actions for this match") : "")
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
                                : ruleItem.modelData.action === "report-directory" ? KI18n.i18nc("@info", "Report local directory")
                                : ruleItem.modelData.action === "report-user-host" ? KI18n.i18nc("@info", "Report user and host")
                                : ruleItem.modelData.action === "report-prompt" ? KI18n.i18nc("@info", "Report prompt detected")
                                : ruleItem.modelData.action === "enter-tab-group" ? KI18n.i18nc("@info", "Enter tab group")
                                : ruleItem.modelData.action === "exit-tab-group" ? KI18n.i18nc("@info", "Exit tab group")
                                : ruleItem.modelData.action === "enter-workgroup" ? KI18n.i18nc("@info", "Enter Workgroup")
                                : ruleItem.modelData.action === "exit-workgroup" ? KI18n.i18nc("@info", "Exit Workgroup")
                                : ruleItem.modelData.action === "exit-workgroup-leader" ? KI18n.i18nc("@info", "Exit Workgroup from main session only")
                                : ruleItem.modelData.action === "set-status" ? KI18n.i18nc("@info", "Set tab status")
                                : ruleItem.modelData.action === "set-mark" ? KI18n.i18nc("@info", "Set named mark")
                                : ruleItem.modelData.action === "set-mark-stop-scroll" ? KI18n.i18nc("@info", "Set named mark and stop scrolling")
                                : ruleItem.modelData.action === "fold-to-named-mark" ? KI18n.i18nc("@info", "Fold output to named mark")
                                : ruleItem.modelData.action === "highlight-text" ? KI18n.i18nc("@info", "Highlight matched text")
                                : ruleItem.modelData.action === "highlight-line" ? KI18n.i18nc("@info", "Highlight matched line")
                                : ruleItem.modelData.action === "make-hyperlink" ? KI18n.i18nc("@info", "Make matched text a link")
                                : ruleItem.modelData.action === "annotate" ? KI18n.i18nc("@info", "Annotate matched output")
                                : ruleItem.modelData.action === "change-style" ? KI18n.i18nc("@info", "Change matched text style")
                                : ruleItem.modelData.action === "open-credential-vault" ? KI18n.i18nc("@info", "Open credential vault")
                                : ruleItem.modelData.action === "show-alert" ? KI18n.i18nc("@info", "Show alert")
                                : ruleItem.modelData.action === "request-attention" ? KI18n.i18nc("@info", "Request window attention")
                                : ruleItem.modelData.action === "buffer-input" ? KI18n.i18nc("@info", "Buffer input: %1",
                                    ruleItem.modelData.valueTemplate === "start" ? KI18n.i18nc("@item", "Start") : KI18n.i18nc("@item", "Stop and send"))
                                : ruleItem.modelData.action === "set-profile-setting" ? KI18n.i18nc("@info", "%1: %2",
                                    dialog.paneSettingLabel(ruleItem.modelData.variableName),
                                    ruleItem.modelData.valueTemplate === "on" ? KI18n.i18nc("@item", "On") : KI18n.i18nc("@item", "Off"))
                                : ruleItem.modelData.action === "set-variable" ? KI18n.i18nc("@info", "Set variable %1", ruleItem.modelData.variableName)
                                : ruleItem.modelData.action === "capture-output" ? KI18n.i18nc("@info", "Capture matching line or event data")
                                : ruleItem.modelData.action === "ring-bell" ? KI18n.i18nc("@info", "Ring terminal bell")
                                : ruleItem.modelData.action === "set-tab-color" ? KI18n.i18nc("@info", "Set tab color")
                                : ruleItem.modelData.action === "review-send-text" ? KI18n.i18nc("@info", "Prepare text for reviewed insertion")
                                : ruleItem.modelData.action === "send-text" ? KI18n.i18nc("@info", "Send text to terminal input")
                                : KI18n.i18nc("@info", "Post attention notification")
                        }
                        Controls.Label {
                            Layout.fillWidth: true
                            textFormat: Text.PlainText
                            elide: Text.ElideRight
                            text: (ruleItem.modelData.matchType === "event"
                                ? dialog.eventLabel(ruleItem.modelData.eventType)
                                    + (ruleItem.modelData.eventFilter.length > 0 ? " · " + ruleItem.modelData.eventFilter : "")
                                : (ruleItem.modelData.terms ?? [ruleItem.modelData.phrase]).join(" · "))
                                + " · " + (ruleItem.modelData.armed ? KI18n.i18nc("@info", "Armed") : KI18n.i18nc("@info", "Disarmed"))
                                + " · " + KI18n.i18nc("@info", "%1 alert(s)", ruleItem.modelData.alerts)
                                + (ruleItem.modelData.skipped > 0 ? " · " + KI18n.i18nc("@info", "%1 line(s) skipped by bounds", ruleItem.modelData.skipped) : "")
                                + (ruleItem.modelData.instant ? " · " + KI18n.i18nc("@info", "Instant") : "")
                                + (ruleItem.modelData.jobFilter ? " · " + KI18n.i18nc("@info", "Job: %1", ruleItem.modelData.jobFilter) : "")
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
                text: !dialog.selectedRule ? "" : dialog.selectedRule.matchType === "event"
                    ? dialog.eventLabel(dialog.selectedRule.eventType)
                        + (dialog.selectedRule.eventFilter.length > 0 ? " · " + dialog.selectedRule.eventFilter : "")
                    : (dialog.selectedRule.terms ?? [dialog.selectedRule.phrase]).join(" · ")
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
                objectName: "outputWatchClearTabColor"
                text: KI18n.i18nc("@action:button", "Clear watch tab color")
                enabled: !!dialog.target && dialog.target.outputWatchTabColor.length > 0
                onClicked: dialog.target.clearOutputWatchTabColor()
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
            Controls.Button {
                objectName: "outputWatchClearHighlights"
                text: KI18n.i18nc("@action:button", "Clear highlights and text styles")
                enabled: !!dialog.target && dialog.target.outputWatchHighlightCount > 0
                onClicked: dialog.target.clearOutputWatchHighlights()
            }
            Controls.Button {
                objectName: "outputWatchClearLinks"
                text: KI18n.i18nc("@action:button", "Clear watch links")
                enabled: !!dialog.target && dialog.target.outputWatchLinkCount > 0
                onClicked: dialog.target.clearOutputWatchLinks()
            }
        }
        RowLayout {
            visible: !!dialog.target && dialog.target.outputWatchCaptures.length > 0
            Layout.fillWidth: true
            Controls.Label {
                Layout.fillWidth: true
                text: KI18n.i18nc("@label", "Captured output")
                font.bold: true
            }
            Controls.Button {
                objectName: "outputWatchReviewCaptureExport"
                text: KI18n.i18nc("@action:button", "Review captured export…")
                onClicked: dialog.reviewCapturedOutputForExport()
            }
        }
        ListView {
            id: capturedOutputList
            objectName: "outputWatchCapturesView"
            visible: !!dialog.target && dialog.target.outputWatchCaptures.length > 0 && dialog.reviewedText.length === 0
            Layout.fillWidth: true
            Layout.preferredHeight: visible ? Kirigami.Units.gridUnit * 5 : 0
            clip: true
            model: dialog.target?.outputWatchCaptures ?? []
            Accessible.name: KI18n.i18nc("@label", "Captured output watch lines")
            delegate: RowLayout {
                id: captureRow
                required property var modelData
                width: ListView.view.width
                Controls.Label {
                    Layout.fillWidth: true
                    textFormat: Text.PlainText
                    elide: Text.ElideRight
                    text: captureRow.modelData.ruleName
                        + (captureRow.modelData.annotation ? " · " + captureRow.modelData.annotation
                            + (captureRow.modelData.match ? " · " + captureRow.modelData.match : "") : "")
                        + " · " + captureRow.modelData.line
                    Accessible.description: captureRow.modelData.capturedAt
                        + (captureRow.modelData.annotation ? " · " + captureRow.modelData.annotation : "")
                }
                Controls.ToolButton {
                    text: KI18n.i18nc("@action:button", "Copy captured text")
                    icon.name: "edit-copy"
                    Accessible.name: text
                    onClicked: dialog.message = dialog.sessionModel.copyDraft(captureRow.modelData.line)
                        ? KI18n.i18nc("@info", "Captured text copied.")
                        : KI18n.i18nc("@info", "Captured text could not be copied.")
                }
                Controls.ToolButton {
                    text: KI18n.i18nc("@action:button", "Review captured text for insertion")
                    icon.name: "document-edit"
                    Accessible.name: text
                    onClicked: dialog.selectTextForReview(captureRow.modelData.line,captureRow.modelData.ruleName,"",false)
                }
            }
        }
        Controls.Label {
            Layout.fillWidth: true
            visible: dialog.pendingDrafts.length > 0 && dialog.reviewedText.length === 0
            text: KI18n.i18nc("@label", "Prepared text for review")
            font.bold: true
        }
        ListView {
            id: preparedTextList
            objectName: "outputWatchPreparedTextView"
            visible: dialog.pendingDrafts.length > 0 && dialog.reviewedText.length === 0
            Layout.fillWidth: true
            Layout.preferredHeight: visible ? Kirigami.Units.gridUnit * 4 : 0
            clip: true
            model: dialog.pendingDrafts
            Accessible.name: KI18n.i18nc("@label", "Text prepared by output watches")
            delegate: RowLayout {
                id: preparedTextRow
                required property var modelData
                width: ListView.view.width
                Controls.Label {
                    Layout.fillWidth: true
                    textFormat: Text.PlainText
                    elide: Text.ElideRight
                    text: preparedTextRow.modelData.ruleName + " · " + preparedTextRow.modelData.text
                    Accessible.description: preparedTextRow.modelData.created
                }
                Controls.ToolButton {
                    text: KI18n.i18nc("@action:button", "Review prepared text")
                    icon.name: "document-edit"
                    Accessible.name: text
                    onClicked: dialog.selectTextForReview(preparedTextRow.modelData.text,preparedTextRow.modelData.ruleName,
                        preparedTextRow.modelData.id,true)
                }
                Controls.ToolButton {
                    text: KI18n.i18nc("@action:button", "Dismiss prepared text")
                    icon.name: "edit-delete"
                    Accessible.name: text
                    onClicked: dialog.target.removeOutputWatchDraft(preparedTextRow.modelData.id)
                }
            }
        }
        Controls.Frame {
            visible: dialog.reviewedText.length > 0
            Layout.fillWidth: true
            padding: Kirigami.Units.smallSpacing
            ColumnLayout {
                anchors.fill: parent
                Controls.Label {
                    Layout.fillWidth: true
                    text: KI18n.i18nc("@label", "Review text from %1", dialog.reviewedTextName)
                }
                Controls.TextArea {
                    objectName: "outputWatchReviewedText"
                    Layout.fillWidth: true
                    Layout.preferredHeight: Kirigami.Units.gridUnit * 3
                    readOnly: true
                    selectByMouse: true
                    textFormat: TextEdit.PlainText
                    text: dialog.reviewedText
                    Accessible.name: KI18n.i18nc("@label", "Text to review before inserting")
                }
                Controls.CheckBox {
                    objectName: "outputWatchReviewedTextConfirmation"
                    Layout.fillWidth: true
                    text: KI18n.i18nc("@option:check", "I reviewed this text and want to insert it into the current terminal input without sending Enter")
                    checked: dialog.reviewedTextConfirmed
                    enabled: !!dialog.target && dialog.sessionModel.currentSession === dialog.target
                        && !dialog.target.privatePane && !dialog.target.readOnly && !dialog.target.alternateScreen
                        && !dialog.target.privilegeBoundary
                    onToggled: dialog.reviewedTextConfirmed = checked
                }
                RowLayout {
                    Layout.fillWidth: true
                    Controls.Button {
                        text: KI18n.i18nc("@action:button", "Insert reviewed text")
                        enabled: dialog.reviewedTextConfirmed && !!dialog.target
                            && dialog.sessionModel.currentSession === dialog.target
                        onClicked: dialog.insertReviewedText()
                    }
                    Controls.Button {
                        text: KI18n.i18nc("@action:button", "Cancel review")
                        onClicked: {
                            dialog.reviewedText = "";
                            dialog.reviewedTextId = "";
                            dialog.reviewedTextConfirmed = false;
                        }
                    }
                }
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
                enabled: !!dialog.target && !dialog.target.privatePane && nameField.text.trim().length > 0
                    && dialog.validMatchDefinition() && dialog.validActionDefinition()
                    && (actionMode.currentValue !== "capture-output" || dialog.regexMode || dialog.eventMode)
                Accessible.description: enabled ? "" : !dialog.target
                    ? KI18n.i18nc("@info:accessibility", "Open a terminal pane first.")
                    : dialog.target.privatePane ? KI18n.i18nc("@info:accessibility", "Recipes cannot be saved from a private pane.")
                    : nameField.text.trim().length === 0 ? KI18n.i18nc("@info:accessibility", "Enter a recipe name.")
                    : !dialog.validMatchDefinition() ? dialog.eventMode
                        ? KI18n.i18nc("@info:accessibility", "Choose a supported event and valid filter.")
                        : KI18n.i18nc("@info:accessibility", "Enter a valid phrase or bounded regular expression.")
                    : KI18n.i18nc("@info:accessibility", "Check the action template and variable name.")
                onClicked: dialog.saveRecipe()
            }
        }
        Controls.ComboBox {
            id: watchType
            objectName: "outputWatchType"
            Layout.fillWidth: true
            model: [KI18n.i18nc("@item", "Literal phrase or composed terms"), KI18n.i18nc("@item", "Bounded regular expression"), KI18n.i18nc("@item", "Session event")]
            Accessible.name: KI18n.i18nc("@label", "Output watch match type")
            onActivated: {
                conditionMode.currentIndex = 0;
                extraTerms.clear();
                dialog.reviewedRecipe = null;
            }
        }
        Controls.ComboBox {
            id: eventTypeField
            objectName: "outputWatchEventType"
            visible: dialog.eventMode
            Layout.fillWidth: true
            model: dialog.eventOptions
            textRole: "label"
            valueRole: "value"
            Accessible.name: KI18n.i18nc("@label", "Session event")
            onActivated: {
                eventFilterField.clear();
                dialog.reviewedRecipe = null;
            }
        }
        Controls.TextField {
            id: eventFilterField
            objectName: "outputWatchEventFilter"
            visible: dialog.eventMode && eventTypeField.currentValue !== "bell"
                && eventTypeField.currentValue !== "prompt-detected" && eventTypeField.currentValue !== "session-ended"
            Layout.fillWidth: true
            maximumLength: 256
            placeholderText: eventTypeField.currentValue === "silence" || eventTypeField.currentValue === "activity-after-idle"
                ? KI18n.i18nc("@info:placeholder", "Idle threshold in seconds (default 30; maximum 3600)")
                : eventTypeField.currentValue === "long-running-command"
                    ? KI18n.i18nc("@info:placeholder", "Seconds (default 60); optional command-name regex after ;")
                : eventTypeField.currentValue === "command-finished"
                    ? KI18n.i18nc("@info:placeholder", "Any status, success, failure, unknown, or exit:3; bounded regex also works")
                : eventTypeField.currentValue === "command-failed"
                    ? KI18n.i18nc("@info:placeholder", "Any failure, unknown, or exit:3; bounded regex also works")
                : eventTypeField.currentValue === "custom-escape-sequence"
                    ? KI18n.i18nc("@info:placeholder", "Optional bounded regular expression for OSC identifier")
                : eventTypeField.currentValue === "custom-control-string"
                    ? KI18n.i18nc("@info:placeholder", "Optional bounded regular expression for DCS/APC/PM/SOS family and payload")
                : eventTypeField.currentValue === "variable-changed"
                    ? KI18n.i18nc("@info:placeholder", "variable:<name regex>;value:<optional new-value regex>")
                : KI18n.i18nc("@info:placeholder", "Optional bounded regular expression for event data")
            Accessible.name: placeholderText
        }
        Controls.TextField {
            id: phraseField
            objectName: "outputRecipePhrase"
            visible: !dialog.eventMode
            Layout.fillWidth: true
            maximumLength: 256
            placeholderText: dialog.regexMode ? KI18n.i18nc("@info:placeholder", "Regular expression matched within one output line")
                : KI18n.i18nc("@info:placeholder", "Literal phrase to find")
            Accessible.name: placeholderText
        }
        Controls.CheckBox {
            id: instantWatch
            objectName: "outputWatchInstant"
            visible: dialog.regexMode
            text: KI18n.i18nc("@option:check", "Instant (match before newline)")
        }
        Controls.TextField {
            id: jobFilterField
            objectName: "outputWatchJobFilter"
            visible: dialog.regexMode
            Layout.fillWidth: true
            maximumLength: 128
            placeholderText: KI18n.i18nc("@info:placeholder", "Optional exact foreground job name, case-insensitive")
            Accessible.name: placeholderText
        }
        Controls.ComboBox {
            id: conditionMode
            objectName: "watchCondition"
            visible: !dialog.eventMode
            Layout.fillWidth: true
            enabled: !dialog.regexMode
            model: [KI18n.i18nc("@item", "Single phrase"), KI18n.i18nc("@item", "Any term (OR)"),
                KI18n.i18nc("@item", "All terms within 4 KiB (AND)"), KI18n.i18nc("@item", "Terms in order within 4 KiB")]
            Accessible.name: KI18n.i18nc("@label", "Watch condition")
        }
        WorkspaceTextArea {
            id: extraTerms
            visible: conditionMode.currentIndex > 0 && !dialog.regexMode && !dialog.eventMode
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
            model: dialog.selectableActionOptions
            textRole: "label"
            valueRole: "value"
            Accessible.name: KI18n.i18nc("@label", "Action for a matching watch")
            onActivated: {
                if (currentValue === "report-prompt") instantWatch.checked = true;
                if (currentValue === "notify" || currentValue === "request-attention" || currentValue === "capture-output" || currentValue === "ring-bell"
                    || currentValue === "set-tab-color" || currentValue === "report-prompt" || currentValue === "exit-tab-group"
                    || currentValue === "exit-workgroup" || currentValue === "exit-workgroup-leader") {
                    actionValue.clear();
                    variableNameField.clear();
                } else if (currentValue === "set-mark" || currentValue === "set-mark-stop-scroll") {
                    actionValue.clear();
                    variableNameField.clear();
                } else if (currentValue === "set-named-mark") {
                    actionValue.text = "{1}";
                    variableNameField.clear();
                } else if (currentValue === "fold-to-named-mark") {
                    actionValue.text = "Build";
                    variableNameField.clear();
                } else if (currentValue === "enter-tab-group") {
                    actionValue.text = "Build {1}";
                    variableNameField.clear();
                } else if (currentValue === "enter-workgroup") {
                    actionValue.clear();
                    variableNameField.clear();
                } else if (currentValue === "highlight-text" || currentValue === "highlight-line") {
                    actionValue.text = "#ffd166";
                    variableNameField.clear();
                } else if (currentValue === "make-hyperlink") {
                    actionValue.text = "https://docs.example/build/{1}";
                    variableNameField.clear();
                } else if (currentValue === "annotate") {
                    actionValue.text = "Review match {0}";
                    variableNameField.clear();
                } else if (currentValue === "change-style") {
                    actionValue.text = "fg=#ffbf69;bold=on";
                    variableNameField.clear();
                } else if (currentValue === "open-credential-vault") {
                    actionValue.clear();
                    variableNameField.clear();
                } else if (currentValue === "show-alert") {
                    actionValue.text = "Watch matched: {0}";
                    variableNameField.clear();
                } else if (currentValue === "set-profile-setting") {
                    actionValue.clear();
                    variableNameField.clear();
                    paneSettingField.currentIndex = 0;
                    paneSettingStateField.currentIndex = 0;
                } else if (currentValue === "buffer-input") {
                    actionValue.clear();
                    variableNameField.clear();
                    bufferInputStateField.currentIndex = 0;
                } else if (currentValue === "report-directory") {
                    actionValue.text = "{1}";
                    variableNameField.clear();
                } else if (currentValue === "report-user-host") {
                    actionValue.text = "{1}";
                    variableNameField.clear();
                } else if (currentValue === "send-text" || currentValue === "review-send-text") {
                    actionValue.text = "{0}";
                    variableNameField.clear();
                } else if (currentValue === "inject-data") {
                    actionValue.clear();
                    variableNameField.clear();
                } else if (currentValue === "run-command") {
                    actionValue.clear();
                    variableNameField.clear();
                } else if (currentValue === "run-coprocess" || currentValue === "run-silent-coprocess") {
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
            id: paneSettingSearchField
            objectName: "outputWatchPaneSettingSearch"
            visible: actionMode.currentValue === "set-profile-setting"
            Layout.fillWidth: true
            placeholderText: KI18n.i18nc("@info:placeholder", "Filter pane settings")
            Accessible.name: KI18n.i18nc("@label", "Filter pane settings")
            onTextEdited: {
                dialog.paneSettingSearchText = text
                paneSettingField.currentIndex = dialog.filteredPaneSettingOptions.length > 0 ? 0 : -1
            }
        }
        Controls.ComboBox {
            id: paneSettingField
            objectName: "outputWatchPaneSetting"
            visible: actionMode.currentValue === "set-profile-setting"
            Layout.fillWidth: true
            currentIndex: 0
            model: dialog.filteredPaneSettingOptions
            textRole: "label"
            valueRole: "value"
            Accessible.name: KI18n.i18nc("@label", "Pane setting")
        }
        Controls.Label {
            visible: actionMode.currentValue === "set-profile-setting"
                && ["command-timeline", "command-text-capture", "command-output-capture"].includes(paneSettingField.currentValue)
            Layout.fillWidth: true
            wrapMode: Text.WordWrap
            text: paneSettingField.currentValue === "command-timeline"
                ? KI18n.i18nc("@info", "On starts metadata-only command tracking. Off stops tracking and keeps completed results until you clear them.")
                : KI18n.i18nc("@info", "Capture changes apply at shell command boundaries. Turning capture off immediately clears unfinished command data; captured text and output can contain secrets.")
        }
        Controls.Label {
            visible: actionMode.currentValue === "set-profile-setting"
                && paneSettingField.currentValue === "interactive-app-output-watches"
            Layout.fillWidth: true
            wrapMode: Text.WordWrap
            text: KI18n.i18nc("@info", "On, text watches also inspect output in alternate-screen apps. Event watches run either way.")
        }
        Controls.ComboBox {
            id: paneSettingStateField
            objectName: "outputWatchPaneSettingState"
            visible: actionMode.currentValue === "set-profile-setting"
            Layout.fillWidth: true
            currentIndex: 0
            model: dialog.paneSettingStateOptions
            textRole: "label"
            valueRole: "value"
            Accessible.name: KI18n.i18nc("@label", "Set pane setting")
        }
        Controls.ComboBox {
            id: bufferInputStateField
            objectName: "outputWatchBufferInputState"
            visible: actionMode.currentValue === "buffer-input"
            Layout.fillWidth: true
            currentIndex: 0
            model: dialog.bufferInputStateOptions
            textRole: "label"
            valueRole: "value"
            Accessible.name: KI18n.i18nc("@label", "Buffer input action")
        }
        Controls.TextField {
            id: actionValue
            objectName: "outputWatchActionTemplate"
            visible: actionMode.currentValue !== "capture-output" && actionMode.currentValue !== "ring-bell"
                && actionMode.currentValue !== "request-attention"
                && actionMode.currentValue !== "buffer-input"
                && actionMode.currentValue !== "set-profile-setting" && actionMode.currentValue !== "report-prompt"
                && actionMode.currentValue !== "exit-tab-group"
            Layout.fillWidth: true
            maximumLength: actionMode.currentValue === "change-style" ? 256 : 1024
            placeholderText: actionMode.currentValue === "notify" ? KI18n.i18nc("@info:placeholder", "Optional notification body template")
                : actionMode.currentValue === "set-mark" ? KI18n.i18nc("@info:placeholder", "Optional mark note template")
                : actionMode.currentValue === "set-named-mark" ? KI18n.i18nc("@info:placeholder", "Mark name template, such as Build {1}")
                : actionMode.currentValue === "fold-to-named-mark" ? KI18n.i18nc("@info:placeholder", "Existing named mark, such as Build {1}")
                : actionMode.currentValue === "set-title" ? KI18n.i18nc("@info:placeholder", "Title template, such as Build {1}")
                : actionMode.currentValue === "set-status" ? KI18n.i18nc("@info:placeholder", "Tab status template")
                : actionMode.currentValue === "set-tab-color" ? KI18n.i18nc("@info:placeholder", "Hex color such as #2a7fff; empty clears tab color")
                : actionMode.currentValue === "highlight-text" || actionMode.currentValue === "highlight-line"
                    ? KI18n.i18nc("@info:placeholder", "Highlight color, for example #ffd166")
                : actionMode.currentValue === "make-hyperlink" ? KI18n.i18nc("@info:placeholder", "HTTP(S) URL template, such as https://docs.example/build/{1}")
                : actionMode.currentValue === "annotate" ? KI18n.i18nc("@info:placeholder", "Note template saved with the matched line")
                : actionMode.currentValue === "change-style" ? KI18n.i18nc("@info:placeholder", "Style: fg=#ffbf69;bg=#20252b;bold=on;italic=off;underline=on;strike=off")
                : actionMode.currentValue === "report-directory" ? KI18n.i18nc("@info:placeholder", "Absolute local directory path template, such as {1}")
                : actionMode.currentValue === "report-user-host" ? KI18n.i18nc("@info:placeholder", "Identity template: user@host, user@, or @host")
                : actionMode.currentValue === "enter-tab-group" ? KI18n.i18nc("@info:placeholder", "Group name template, such as Build {1}")
                : actionMode.currentValue === "enter-workgroup" ? KI18n.i18nc("@info:placeholder", "Saved Workgroup name, or a name template using {1}")
                : actionMode.currentValue === "open-credential-vault" ? KI18n.i18nc("@info:placeholder", "Optional exact saved credential label")
                : actionMode.currentValue === "show-alert" ? KI18n.i18nc("@info:placeholder", "Alert text template, such as Build {1} finished")
                : actionMode.currentValue === "review-send-text" ? KI18n.i18nc("@info:placeholder", "Text template; it will be shown for review before insertion")
                : actionMode.currentValue === "send-text" ? KI18n.i18nc("@info:placeholder", "Text template; inserted without submitting the command")
                : actionMode.currentValue === "run-command" ? KI18n.i18nc("@info:placeholder", "Command template to submit to the matching pane")
                : actionMode.currentValue === "run-coprocess" || actionMode.currentValue === "run-silent-coprocess"
                    ? KI18n.i18nc("@info:placeholder", "Local program and arguments, such as tr a-z A-Z; captures use {0}–{9}")
                : actionMode.currentValue === "inject-data" ? KI18n.i18nc("@info:placeholder", "Byte template with escapes, such as \\x1b[31m\\x1b[0m\\n")
                : KI18n.i18nc("@info:placeholder", "Variable value template")
            Accessible.name: placeholderText
        }
        Controls.Label {
            Layout.fillWidth: true
            visible: actionMode.currentValue === "set-named-mark"
            wrapMode: Text.WordWrap
            text: KI18n.i18nc("@info", "Creates a pane-local bookmark at the active terminal position. Capture substitutions form the mark name, which must be a valid name of at most 100 characters.")
        }
        Controls.Label {
            Layout.fillWidth: true
            visible: actionMode.currentValue === "fold-to-named-mark"
            wrapMode: Text.WordWrap
            text: KI18n.i18nc("@info", "Collapses retained output from the closest preceding mark with this name up to the matched line. Click the fold summary to restore the styled output. This action is available for regex watches.")
        }
        Controls.Label {
            Layout.fillWidth: true
            visible: actionMode.currentValue === "run-command"
            wrapMode: Text.WordWrap
            text: KI18n.i18nc("@info", "Runs automatically when this watch matches. kwiNG appends Enter in the exact matching pane; keep the command and any capture substitutions scoped to work you intend to run.")
        }
        Controls.Label {
            Layout.fillWidth: true
            visible: actionMode.currentValue === "run-coprocess" || actionMode.currentValue === "run-silent-coprocess"
            wrapMode: Text.WordWrap
            text: actionMode.currentValue === "run-silent-coprocess"
                ? KI18n.i18nc("@info", "Starts one local program for this pane. Incoming terminal bytes go to its stdin and its stdout is sent to this pane through normal input safeguards. Silent mode hides incoming bytes from the terminal until the process exits; capture values are inserted into one argument without shell evaluation.")
                : KI18n.i18nc("@info", "Starts one local program for this pane. Incoming terminal bytes go to its stdin and its stdout is sent to this pane through normal input safeguards. Capture values are inserted into one argument without shell evaluation.")
        }
        RowLayout {
            Layout.fillWidth: true
            visible: !!dialog.target?.outputWatchCoprocessRunning
            Controls.Label {
                Layout.fillWidth: true
                text: KI18n.i18nc("@info", "A coprocess is active for this pane.")
            }
            Controls.Button {
                objectName: "stopOutputWatchCoprocess"
                text: KI18n.i18nc("@action", "Stop coprocess")
                onClicked: dialog.target?.stopOutputWatchCoprocess()
            }
        }
        Controls.Label {
            Layout.fillWidth: true
            visible: actionMode.currentValue === "inject-data"
            wrapMode: Text.WordWrap
            text: KI18n.i18nc("@info", "Use \\0–\\9 for captures and \\a, \\b, \\e, \\n, \\r, \\t, or \\xNN for bytes. Expanded input is capped at 1 KiB and follows the pane's private, read-only, and input-buffer rules.")
        }
        Controls.Label {
            Layout.fillWidth: true
            visible: actionMode.currentValue === "report-directory" || actionMode.currentValue === "report-user-host"
                || actionMode.currentValue === "report-prompt"
            wrapMode: Text.WordWrap
            text: actionMode.currentValue === "report-directory"
                ? KI18n.i18nc("@info", "Local reports must name an existing absolute directory. When the session has a reported SSH host, absolute remote POSIX or Windows paths become inert file URLs; kwiNG does not probe the remote filesystem. A later native directory report replaces this context.")
                : actionMode.currentValue === "report-user-host"
                    ? KI18n.i18nc("@info", "Reported identity stays in session context and fires user or host change watches. It does not change the SSH connection or authentication identity.")
                    : KI18n.i18nc("@info", "Use Instant so the regex matches while the prompt is still at the cursor. A match emits a prompt-detected event and places a local semantic prompt boundary when the shell has not supplied native OSC 133 markers. The full regex match must end at the current terminal cursor; later bytes in the same output chunk suppress the boundary. The marker is never sent to the shell, and this action runs on every cursor-ending match.")
        }
        Controls.CheckBox {
            id: stopProcessing
            objectName: "outputWatchStopProcessing"
            text: KI18n.i18nc("@option:check", "Stop lower-priority actions for this match or event")
        }
        RowLayout {
            Layout.fillWidth: true
            visible: !dialog.eventMode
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
                visible: actionMode.currentValue !== "report-prompt"
                text: KI18n.i18nc("@option:check", "Repeat (at most once every 5 seconds)")
            }
            Controls.Button {
                text: KI18n.i18nc("@action:button", "Add and Arm Watch")
                enabled: !!dialog.target && dialog.target.active && !dialog.target.privatePane
                    && nameField.text.trim().length > 0 && dialog.validMatchDefinition() && dialog.rules.length < 8
                    && dialog.validActionDefinition()
                    && (actionMode.currentValue !== "capture-output" || dialog.regexMode || dialog.eventMode)
                Accessible.description: enabled ? "" : dialog.addWatchReason()
                onClicked: {
                    const ok = dialog.eventMode
                        ? dialog.target.addConfiguredEventOutputRule(nameField.text.trim(), eventTypeField.currentValue, eventFilterField.text,
                            repeatWatch.checked, actionMode.currentValue, dialog.actionValueTemplate(), dialog.actionVariableName(), stopProcessing.checked)
                        : dialog.regexMode ? dialog.target.addConfiguredRegexOutputRule(nameField.text.trim(), phraseField.text, repeatWatch.checked,
                            actionMode.currentValue, dialog.actionValueTemplate(), dialog.actionVariableName(), stopProcessing.checked,
                            instantWatch.checked, jobFilterField.text.trim())
                        : dialog.target.addConfiguredComposedOutputRule(nameField.text.trim(), dialog.selectedTerms(), dialog.condition(), repeatWatch.checked,
                            actionMode.currentValue, dialog.actionValueTemplate(), dialog.actionVariableName(), stopProcessing.checked);
                    dialog.message = ok ? (dialog.eventMode ? KI18n.i18nc("@info", "Armed and waiting for the selected session event.")
                        : KI18n.i18nc("@info", "Waiting for new output."))
                        : KI18n.i18nc("@info", "Unable to arm watch. Check the pane, watch limit and match definition.");
                    if (ok) {
                        nameField.clear();
                        phraseField.clear();
                        eventTypeField.currentIndex = 0;
                        eventFilterField.clear();
                        conditionMode.currentIndex = 0;
                        watchType.currentIndex = 0;
                        extraTerms.clear();
                        testField.clear();
                        repeatWatch.checked = false;
                        actionMode.currentIndex = 0;
                        actionValue.clear();
                        variableNameField.clear();
                        paneSettingField.currentIndex = 0;
                        paneSettingStateField.currentIndex = 0;
                        stopProcessing.checked = false;
                        instantWatch.checked = false;
                        jobFilterField.clear();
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
