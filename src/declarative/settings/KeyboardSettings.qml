// SPDX-FileCopyrightText: 2026 Eike Hein <hein@kde.org>
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL

pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls as Controls
import QtQuick.Layouts
import org.kde.ki18n
import org.kde.kirigami as Kirigami
import org.kde.kirigami.actioncollection as AC
import io.github.snapetech_org.kwing

Kirigami.Page {
    id: root

    required property WindowManager windowManager
    required property AppSettings appSettings
    required property PresetCatalog terminalPresets
    property AC.ShortcutsEditor editor: editorComponent.createObject(editorHost) as AC.ShortcutsEditor
    property var pendingEdits: ({})
    property var diagnostics: []
    property bool rebuilding: false
    property bool captureArmed: false
    property bool capturePressReleaseArmed: false
    property bool physicalMappingCaptureArmed: false
    property bool customPhysicalCaptureArmed: false
    property bool customEntryPhysicalCaptureArmed: false
    property var customEntryPhysicalStrokes: []
    property var customModePhysicalStrokes: []
    property int profileMappingNativeScanCode: 0
    property int profileMappingModifiers: 0
    property string lastKeyEventDetails: ""
    property var customModes: []
    property var editingBindings: []
    property var editingBindingActions: []
    property var editingSharedModeIds: []
    property var selectedModePresetNames: []
    property var profileMappings: []
    property var shortcutReleaseRows: []
    property string shortcutReleaseActionId: ""
    property int selectedCustomModeIndex: -1
    property string customModeMessage: ""
    property string profileMappingMessage: ""
    readonly property var profileMappingActionOptions: [
        { id: "terminal_send_text", text: KI18n.i18nc("@action", "Insert terminal text") },
        { id: "terminal_send_key", text: KI18n.i18nc("@action", "Forward terminal key") },
        { id: "terminal_ignore", text: KI18n.i18nc("@action", "Ignore key") }
    ]
    readonly property var customModeActionOptions: [
        { id: "terminal_ignore", text: KI18n.i18nc("@action", "Ignore Key") },
        { id: "keyboard_mode_exit", text: KI18n.i18nc("@action", "Exit Keyboard Mode") },
        { id: "pane_focus_left", text: KI18n.i18nc("@action", "Focus Pane Left") },
        { id: "pane_focus_right", text: KI18n.i18nc("@action", "Focus Pane Right") },
        { id: "pane_focus_up", text: KI18n.i18nc("@action", "Focus Pane Up") },
        { id: "pane_focus_down", text: KI18n.i18nc("@action", "Focus Pane Down") },
        { id: "pane_resize_left", text: KI18n.i18nc("@action", "Resize Pane Left") },
        { id: "pane_resize_right", text: KI18n.i18nc("@action", "Resize Pane Right") },
        { id: "pane_resize_up", text: KI18n.i18nc("@action", "Resize Pane Up") },
        { id: "pane_resize_down", text: KI18n.i18nc("@action", "Resize Pane Down") },
        { id: "pane_split_right", text: KI18n.i18nc("@action", "Split Pane Right") },
        { id: "pane_split_below", text: KI18n.i18nc("@action", "Split Pane Below") },
        { id: "pane_maximize", text: KI18n.i18nc("@action", "Maximize Pane") },
        { id: "pane_close", text: KI18n.i18nc("@action", "Close Pane") },
        { id: "tab_previous", text: KI18n.i18nc("@action", "Previous Tab") },
        { id: "tab_next", text: KI18n.i18nc("@action", "Next Tab") },
        { id: "tab_move_left", text: KI18n.i18nc("@action", "Move Tab Left") },
        { id: "tab_move_right", text: KI18n.i18nc("@action", "Move Tab Right") },
        { id: "tab_new", text: KI18n.i18nc("@action", "New Tab") },
        { id: "tab_close", text: KI18n.i18nc("@action", "Close Tab") },
        { id: "tab_rename", text: KI18n.i18nc("@action", "Rename Tab") },
        { id: "terminal_send_text", text: KI18n.i18nc("@action", "Insert Terminal Text") },
        { id: "terminal_send_key", text: KI18n.i18nc("@action", "Forward a Terminal Key") },
        { id: "pane_arrange_columns", text: KI18n.i18nc("@action", "Arrange Panes as Columns") },
        { id: "pane_arrange_rows", text: KI18n.i18nc("@action", "Arrange Panes as Rows") },
        { id: "pane_arrange_grid", text: KI18n.i18nc("@action", "Arrange Panes as Grid") },
        { id: "pane_arrange_main_left", text: KI18n.i18nc("@action", "Arrange Panes with Main on Left") },
        { id: "pane_arrange_main_top", text: KI18n.i18nc("@action", "Arrange Panes with Main on Top") },
        { id: "pane_layout_undo", text: KI18n.i18nc("@action", "Undo Pane Layout Change") },
        { id: "pane_layout_redo", text: KI18n.i18nc("@action", "Redo Pane Layout Change") }
    ]
    readonly property var customModeUnknownKeyOptions: [
        { id: "passthrough", text: KI18n.i18nc("@option", "Pass through to terminal") },
        { id: "beep", text: KI18n.i18nc("@option", "Beep and stay in mode") },
        { id: "ignore", text: KI18n.i18nc("@option", "Ignore and stay in mode") },
        { id: "end", text: KI18n.i18nc("@option", "Beep and exit mode") },
        { id: "passthrough_and_end", text: KI18n.i18nc("@option", "Pass through and exit mode") }
    ]

    objectName: "keyboardSettings"
    title: editor.title
    actions: editor.actions
    padding: 0

    function updateDiagnostics(): void {
        if (!editor || rebuilding) return;
        pendingEdits = windowManager.pendingShortcutEdits(editor.model);
        diagnostics = windowManager.shortcutDiagnostics(editor.model, probe.text);
        updateShortcutReleaseRows();
    }

    function updateShortcutReleaseRows(): void {
        if (!editor || rebuilding) return;
        shortcutReleaseRows = windowManager.shortcutBindingRows(editor.model);
        if (!shortcutReleaseRows.some(row => row.id === shortcutReleaseActionId))
            shortcutReleaseActionId = shortcutReleaseRows.length ? shortcutReleaseRows[0].id : "";
    }

    function selectedShortcutReleaseRow(): var {
        return shortcutReleaseRows.find(row => row.id === shortcutReleaseActionId) ?? null;
    }

    function selectedShortcutBinding(slot: int): string {
        const row = selectedShortcutReleaseRow();
        return row ? (slot === 0 ? row.primary : row.alternate) : "";
    }

    function selectedShortcutReleaseEnabled(slot: int): bool {
        const row = selectedShortcutReleaseRow();
        return row ? (slot === 0 ? row.primaryRelease : row.alternateRelease) : false;
    }

    function setSelectedShortcutReleasePhase(slot: int, enabled: bool): void {
        if (!shortcutReleaseActionId || !windowManager.setShortcutReleasePhase(editor.model, shortcutReleaseActionId, slot, enabled))
            return;
        updateShortcutReleaseRows();
    }

    function diagnosticSeverityLabel(severity: string): string {
        if (severity === "conflict") return KI18n.i18nc("@info", "Binding conflict");
        if (severity === "warning") return KI18n.i18nc("@info", "Routing warning");
        if (severity === "invalid") return KI18n.i18nc("@info", "Invalid sequence");
        return KI18n.i18nc("@info", "Possible route");
    }

    function diagnosticConfidenceLabel(confidence: string): string {
        if (confidence === "certain") return KI18n.i18nc("@info", "confirmed in kwiNG");
        if (confidence === "registered") return KI18n.i18nc("@info", "registered with the desktop");
        return KI18n.i18nc("@info", "possible from common defaults");
    }

    function diagnosticSummaryText(): string {
        const conflicts = root.diagnostics.filter(entry => entry.severity === "conflict").length;
        const registered = root.diagnostics.filter(entry => entry.confidence === "registered").length;
        const possible = root.diagnostics.filter(entry => entry.confidence === "possible").length;
        return KI18n.i18nc("@info", "%1 confirmed kwiNG conflicts · %2 registered desktop routes · %3 possible external routes",
                           conflicts, registered, possible);
    }

    function loadCustomModes(): void {
        try {
            const decoded = JSON.parse(root.appSettings.customKeyboardModes || "[]");
            root.customModes = Array.isArray(decoded) ? decoded.slice(0, 16) : [];
        } catch (error) {
            root.customModes = [];
        }
        if (root.customModes.length > 0)
            root.loadCustomMode(0);
        else
            root.newCustomMode();
    }

    function loadProfileMappings(): void {
        try {
            const decoded = JSON.parse(root.appSettings.profileKeyboardMappings || "[]");
            root.profileMappings = Array.isArray(decoded) ? decoded.slice(0, 2048) : [];
        } catch (error) {
            root.profileMappings = [];
        }
    }

    function addProfileMapping(): void {
        const presetName = profileMappingPreset.currentText;
        const shortcut = profileMappingShortcut.text.trim();
        const option = root.profileMappingActionOptions[profileMappingAction.currentIndex];
        if (!presetName || !shortcut || !option) {
            root.profileMappingMessage = KI18n.i18nc("@info", "Choose a launch profile and enter a key sequence.");
            return;
        }
        if (root.profileMappings.some(mapping => mapping.presetName === presetName && mapping.shortcut.toUpperCase() === shortcut.toUpperCase())) {
            root.profileMappingMessage = KI18n.i18nc("@info", "That sequence already has a mapping in this launch profile.");
            return;
        }
        const mapping = { presetName: presetName, shortcut: shortcut, actionId: option.id };
        if (option.id === "terminal_send_text") {
            if (profileMappingPayload.text.length === 0 || /[\r\n\u0000]/.test(profileMappingPayload.text)) {
                root.profileMappingMessage = KI18n.i18nc("@info", "Enter plain text without line breaks. The mapping never presses Enter.");
                return;
            }
            mapping.text = profileMappingPayload.text;
        } else if (option.id === "terminal_send_key") {
            if (profileMappingPayload.text.trim().length === 0) {
                root.profileMappingMessage = KI18n.i18nc("@info", "Enter a terminal key sequence of one to four strokes.");
                return;
            }
            mapping.forwardKey = profileMappingPayload.text.trim();
        }
        mapping.matchMode = profileMappingPhysicalKey.checked ? "physical" : "logical";
        if (profileMappingPhysicalKey.checked) {
            if (root.profileMappingNativeScanCode <= 0) {
                root.profileMappingMessage = KI18n.i18nc("@info", "Capture a physical key before adding this mapping.");
                return;
            }
            mapping.nativeScanCode = root.profileMappingNativeScanCode;
            mapping.modifiers = root.profileMappingModifiers;
        }
        root.profileMappings = root.profileMappings.concat([mapping]);
        profileMappingShortcut.clear();
        profileMappingPayload.clear();
        root.profileMappingMessage = KI18n.i18nc("@info", "Mapping added. Save the profile mappings to activate it.");
    }

    function removeProfileMapping(presetName: string, shortcut: string): void {
        root.profileMappings = root.profileMappings.filter(mapping => mapping.presetName !== presetName || mapping.shortcut !== shortcut);
    }

    function saveProfileMappings(): void {
        const error = root.appSettings.saveProfileKeyboardMappings(root.profileMappings);
        root.profileMappingMessage = error.length > 0 ? error : KI18n.i18nc("@info", "Profile key mappings saved.");
    }

    function profileMappingLabel(mapping): string {
        const prefix = mapping.matchMode === "physical" ? KI18n.i18nc("@info", "Physical ") : "";
        const timeout = mapping.timeoutMs === undefined || !String(mapping.shortcut ?? "").includes(",") ? ""
            : Number(mapping.timeoutMs) === 0 ? KI18n.i18nc("@info", " · sequence timeout disabled")
            : KI18n.i18nc("@info", " · %1 ms sequence timeout", mapping.timeoutMs);
        if (mapping.actionId === "terminal_send_text")
            return prefix + mapping.shortcut + timeout + " → " + KI18n.i18nc("@info", "text (%1 characters)", String(mapping.text ?? "").length);
        if (mapping.actionId === "terminal_send_key")
            return prefix + mapping.shortcut + timeout + " → " + String(mapping.forwardKey ?? "");
        return prefix + mapping.shortcut + timeout + " → " + KI18n.i18nc("@info", "ignore");
    }

    function capturePhysicalProfileKey(): void {
        const captureWindow = root.Window.window;
        if (root.physicalMappingCaptureArmed) {
            root.windowManager.cancelKeyEventCapture(captureWindow);
            root.physicalMappingCaptureArmed = false;
            return;
        }
        root.profileMappingNativeScanCode = 0;
        root.physicalMappingCaptureArmed = true;
        if (!root.windowManager.captureNextKeyEvent(captureWindow)) {
            root.physicalMappingCaptureArmed = false;
            root.profileMappingMessage = KI18n.i18nc("@info", "Could not start physical key capture.");
        }
    }

    function captureCustomPhysicalStroke(): void {
        const captureWindow = root.Window.window;
        if (root.customPhysicalCaptureArmed) {
            root.windowManager.cancelKeyEventCapture(captureWindow);
            root.customPhysicalCaptureArmed = false;
            return;
        }
        if (root.customModePhysicalStrokes.length >= 4) {
            root.customModeMessage = KI18n.i18nc("@info", "A physical binding can contain at most four captured strokes.");
            return;
        }
        root.customPhysicalCaptureArmed = true;
        if (!root.windowManager.captureNextKeyEvent(captureWindow)) {
            root.customPhysicalCaptureArmed = false;
            root.customModeMessage = KI18n.i18nc("@info", "Could not start physical key capture.");
        }
    }

    function captureCustomEntryPhysicalStroke(): void {
        const captureWindow = root.Window.window;
        if (root.customEntryPhysicalCaptureArmed) {
            root.windowManager.cancelKeyEventCapture(captureWindow);
            root.customEntryPhysicalCaptureArmed = false;
            return;
        }
        if (root.customEntryPhysicalStrokes.length >= 4) {
            root.customModeMessage = KI18n.i18nc("@info", "A physical mode entry can contain at most four captured strokes.");
            return;
        }
        root.customEntryPhysicalCaptureArmed = true;
        if (!root.windowManager.captureNextKeyEvent(captureWindow)) {
            root.customEntryPhysicalCaptureArmed = false;
            root.customModeMessage = KI18n.i18nc("@info", "Could not start physical key capture.");
        }
    }

    function captureKeyPressRelease(): void {
        const captureWindow = root.Window.window;
        if (root.captureArmed && root.capturePressReleaseArmed) {
            root.windowManager.cancelKeyEventCapture(captureWindow);
            root.capturePressReleaseArmed = false;
            return;
        }
        if (root.captureArmed)
            root.windowManager.cancelKeyEventCapture(captureWindow);
        root.physicalMappingCaptureArmed = false;
        root.customPhysicalCaptureArmed = false;
        root.customEntryPhysicalCaptureArmed = false;
        root.capturePressReleaseArmed = true;
        if (!root.windowManager.captureKeyPressAndRelease(captureWindow)) {
            root.capturePressReleaseArmed = false;
            root.lastKeyEventDetails = KI18n.i18nc("@info", "Could not start press-and-release capture.");
        }
    }

    function profileMappingConflictText(): string {
        const sequence = profileMappingShortcut.text.trim();
        if (!sequence || !root.editor)
            return "";
        return root.windowManager.shortcutDiagnostics(root.editor.model, sequence)
            .slice(0, 6)
            .map(entry => entry.key + " · " + root.diagnosticSeverityLabel(entry.severity) + ": " + entry.recommendation)
            .join("; ");
    }

    function loadCustomMode(index: int): void {
        if (index < 0 || index >= root.customModes.length)
            return;
        const mode = root.customModes[index];
        root.selectedCustomModeIndex = index;
        customModeChoice.currentIndex = index;
        customModeName.text = mode.name;
        customModeEntryPhysicalMatch.checked = mode.entryMatchMode === "physical";
        root.customEntryPhysicalStrokes = Array.isArray(mode.entryPhysicalStrokes) ? mode.entryPhysicalStrokes.slice() : [];
        customModeEntryShortcut.text = mode.entryShortcut;
        customModeTimeout.value = Number(mode.timeoutMs);
        const unknownPolicyIndex = root.customModeUnknownKeyOptions.findIndex(option => option.id === (mode.unknownKeyPolicy || "passthrough"));
        customModeUnknownKeyPolicy.currentIndex = unknownPolicyIndex >= 0 ? unknownPolicyIndex : 0;
        customModeExitAfterAction.checked = mode.exitAfterAction !== false;
        customModeActivationPolicy.currentIndex = mode.activationPolicy === "stack" ? 1 : 0;
        root.selectedModePresetNames = Array.isArray(mode.presetNames) ? mode.presetNames.slice() : [];
        customModePresetScope.currentIndex = root.selectedModePresetNames.length > 0 ? 1 : 0;
        root.editingBindings = mode.bindings.map(binding => ({
            shortcut: binding.shortcut,
            matchMode: binding.matchMode || "logical",
            physicalStrokes: Array.isArray(binding.physicalStrokes) ? binding.physicalStrokes.slice() : [],
            triggerOnRelease: !!binding.triggerOnRelease,
            actions: Array.isArray(binding.actions) && binding.actions.length > 0 ? binding.actions.slice() : [{
                actionId: binding.actionId,
                text: binding.text,
                forwardKey: binding.forwardKey
            }],
            shared: !!binding.shared,
            sharingPolicy: binding.sharingPolicy || (binding.shared ? "all" : "none"),
            sharedModeIds: Array.isArray(binding.sharedModeIds) ? binding.sharedModeIds.slice() : []
        }));
        bindingOnRelease.checked = false;
        root.editingBindingActions = [];
        root.customEntryPhysicalStrokes = [];
        customModeEntryPhysicalMatch.checked = false;
        root.customModePhysicalStrokes = [];
        customModePhysicalMatch.checked = false;
        root.editingSharedModeIds = [];
        root.customModeMessage = "";
    }

    function newCustomMode(): void {
        root.selectedCustomModeIndex = -1;
        customModeChoice.currentIndex = -1;
        customModeName.text = "";
        customModeEntryShortcut.text = "";
        customModeEntryPhysicalMatch.checked = false;
        root.customEntryPhysicalStrokes = [];
        customModeTimeout.value = 2000;
        customModeUnknownKeyPolicy.currentIndex = 0;
        customModeExitAfterAction.checked = true;
        customModeActivationPolicy.currentIndex = 0;
        customModePresetScope.currentIndex = 0;
        root.selectedModePresetNames = [];
        root.editingBindings = [];
        bindingOnRelease.checked = false;
        root.editingBindingActions = [];
        root.customModePhysicalStrokes = [];
        customModePhysicalMatch.checked = false;
        root.editingSharedModeIds = [];
        root.customModeMessage = "";
    }

    function customModeActionLabel(actionId: string): string {
        const option = root.customModeActionOptions.find(item => item.id === actionId);
        return option ? option.text : actionId;
    }

    function customModeBindingLabel(binding): string {
        const actions = Array.isArray(binding.actions) ? binding.actions : [{ actionId: binding.actionId, text: binding.text, forwardKey: binding.forwardKey }];
        const labels = actions.map(action => {
            let label = root.customModeActionLabel(action.actionId);
            if (action.actionId === "terminal_send_text")
                label += KI18n.i18nc("@info", " (%1 characters)", String(action.text ?? "").length);
            else if (action.actionId === "terminal_send_key")
                label += " (" + String(action.forwardKey ?? "") + ")";
            return label;
        });
        const sharingPolicy = binding.sharingPolicy || (binding.shared ? "all" : "none");
        const sharingLabel = sharingPolicy === "all" ? KI18n.i18nc("@info", " · shared with all modes")
            : sharingPolicy === "selected" ? KI18n.i18nc("@info", " · shared with selected modes")
            : sharingPolicy === "except" ? KI18n.i18nc("@info", " · shared except selected modes") : "";
        const matchPrefix = binding.matchMode === "physical" ? KI18n.i18nc("@info", "Physical ") : "";
        const releasePrefix = binding.triggerOnRelease ? KI18n.i18nc("@info", "On release · ") : "";
        return matchPrefix + releasePrefix + binding.shortcut + " · " + labels.join(" → ") + sharingLabel;
    }

    function toggleSharedMode(id: string, checked: bool): void {
        if (checked) {
            if (!root.editingSharedModeIds.includes(id))
                root.editingSharedModeIds = root.editingSharedModeIds.concat([id]);
        } else {
            root.editingSharedModeIds = root.editingSharedModeIds.filter(modeId => modeId !== id);
        }
    }

    function toggleModePreset(name: string, checked: bool): void {
        if (checked) {
            if (!root.selectedModePresetNames.includes(name))
                root.selectedModePresetNames = root.selectedModePresetNames.concat([name]);
        } else {
            root.selectedModePresetNames = root.selectedModePresetNames.filter(presetName => presetName !== name);
        }
    }

    function selectedCustomModeAction(): var {
        const option = root.customModeActionOptions[bindingAction.currentIndex];
        if (!option)
            return null;
        const action = { actionId: option.id };
        if (option.id === "terminal_send_text") {
            if (bindingText.text.length === 0 || /[\r\n\u0000]/.test(bindingText.text)) {
                root.customModeMessage = KI18n.i18nc("@info", "Enter plain text without line breaks. The mapping never presses Enter.");
                return null;
            }
            action.text = bindingText.text;
        } else if (option.id === "terminal_send_key") {
            if (bindingForwardKey.text.trim().length === 0) {
                root.customModeMessage = KI18n.i18nc("@info", "Enter a terminal key sequence of one to four strokes.");
                return null;
            }
            action.forwardKey = bindingForwardKey.text.trim();
        }
        return action;
    }

    function addCustomModeActionStep(): void {
        const action = root.selectedCustomModeAction();
        if (!action)
            return;
        if (root.editingBindingActions.length >= 16) {
            root.customModeMessage = KI18n.i18nc("@info", "A binding can contain at most 16 ordered actions.");
            return;
        }
        root.editingBindingActions = root.editingBindingActions.concat([action]);
        root.customModeMessage = KI18n.i18nc("@info", "Action added to the pending chain.");
    }

    function addCustomModeBinding(): void {
        const shortcut = bindingShortcut.text.trim();
        if (shortcut.length === 0) {
            root.customModeMessage = KI18n.i18nc("@info", "Enter the key sequence for this binding.");
            return;
        }
        const physical = customModePhysicalMatch.checked;
        const physicalStrokes = root.customModePhysicalStrokes.slice();
        const shortcutStrokeCount = shortcut.split(",").filter(stroke => stroke.trim().length > 0).length;
        if (physical && (physicalStrokes.length === 0 || physicalStrokes.length !== shortcutStrokeCount)) {
            root.customModeMessage = KI18n.i18nc("@info", "Capture each stroke before adding this physical binding.");
            return;
        }
        const physicalIdentity = physicalStrokes.map(stroke => Number(stroke.nativeScanCode) + ":" + Number(stroke.modifiers)).join(",");
        if (root.editingBindings.some(binding => {
            if ((binding.matchMode === "physical") !== physical)
                return false;
            if (!physical)
                return binding.shortcut.toUpperCase() === shortcut.toUpperCase();
            return Array.isArray(binding.physicalStrokes)
                && binding.physicalStrokes.map(stroke => Number(stroke.nativeScanCode) + ":" + Number(stroke.modifiers)).join(",") === physicalIdentity;
        })) {
            root.customModeMessage = KI18n.i18nc("@info", "That key sequence is already used in this mode.");
            return;
        }
        let actions = root.editingBindingActions.slice();
        if (actions.length === 0) {
            const action = root.selectedCustomModeAction();
            if (!action)
                return;
            actions = [action];
        }
        const sharingPolicy = ["none", "all", "selected", "except"][shareBindingScope.currentIndex] || "none";
        if (sharingPolicy === "selected" && root.editingSharedModeIds.length === 0) {
            root.customModeMessage = KI18n.i18nc("@info", "Choose at least one mode for a selected-mode binding.");
            return;
        }
        root.editingBindings = root.editingBindings.concat([{
            shortcut: shortcut,
            matchMode: physical ? "physical" : "logical",
            physicalStrokes: physical ? physicalStrokes : [],
            triggerOnRelease: bindingOnRelease.checked,
            actions: actions,
            shared: sharingPolicy === "all",
            sharingPolicy: sharingPolicy,
            sharedModeIds: root.editingSharedModeIds.slice()
        }]);
        root.editingBindingActions = [];
        root.customModePhysicalStrokes = [];
        customModePhysicalMatch.checked = false;
        bindingShortcut.clear();
        bindingText.clear();
        bindingForwardKey.clear();
        bindingOnRelease.checked = false;
        shareBindingScope.currentIndex = 0;
        root.editingSharedModeIds = [];
        root.customModeMessage = "";
    }

    function removeCustomModeBinding(index: int): void {
        root.editingBindings = root.editingBindings.filter((binding, bindingIndex) => bindingIndex !== index);
    }

    function saveCustomMode(): void {
        if (customModePresetScope.currentIndex === 1 && root.selectedModePresetNames.length === 0) {
            root.customModeMessage = KI18n.i18nc("@info", "Choose at least one launch profile for a profile-scoped mode.");
            return;
        }
        const mode = {
            id: root.selectedCustomModeIndex >= 0 ? root.customModes[root.selectedCustomModeIndex].id
                : String(Date.now()) + "-" + Math.random().toString(36).slice(2),
            name: customModeName.text.trim(),
            entryShortcut: customModeEntryShortcut.text.trim(),
            entryMatchMode: customModeEntryPhysicalMatch.checked ? "physical" : "logical",
            entryPhysicalStrokes: customModeEntryPhysicalMatch.checked ? root.customEntryPhysicalStrokes.slice() : [],
            timeoutMs: customModeTimeout.value,
            unknownKeyPolicy: root.customModeUnknownKeyOptions[customModeUnknownKeyPolicy.currentIndex]?.id || "passthrough",
            exitAfterAction: customModeExitAfterAction.checked,
            activationPolicy: customModeActivationPolicy.currentIndex === 1 ? "stack" : "replace",
            presetNames: customModePresetScope.currentIndex === 1 ? root.selectedModePresetNames.slice() : [],
            bindings: root.editingBindings.slice()
        };
        const updatedModes = root.customModes.slice();
        const savedIndex = root.selectedCustomModeIndex >= 0 ? root.selectedCustomModeIndex : updatedModes.length;
        if (root.selectedCustomModeIndex >= 0)
            updatedModes[root.selectedCustomModeIndex] = mode;
        else
            updatedModes.push(mode);
        const error = root.appSettings.saveCustomKeyboardModes(updatedModes);
        if (error.length > 0) {
            root.customModeMessage = error;
            return;
        }
        root.customModes = updatedModes;
        root.selectedCustomModeIndex = savedIndex;
        root.loadCustomMode(root.selectedCustomModeIndex);
        root.customModeMessage = KI18n.i18nc("@info", "Shortcut mode saved.");
    }

    function deleteCustomMode(): void {
        if (root.selectedCustomModeIndex < 0)
            return;
        const updatedModes = root.customModes.filter((mode, index) => index !== root.selectedCustomModeIndex);
        const error = root.appSettings.saveCustomKeyboardModes(updatedModes);
        if (error.length > 0) {
            root.customModeMessage = error;
            return;
        }
        root.customModes = updatedModes;
        if (updatedModes.length > 0)
            root.loadCustomMode(Math.min(root.selectedCustomModeIndex, updatedModes.length - 1));
        else
            root.newCustomMode();
        root.customModeMessage = KI18n.i18nc("@info", "Shortcut mode deleted.");
    }

    // ActionModel does not notify views when collections change. Restore only
    // edits made by the user, keyed by actual collection/action identity.
    function refresh(): void {
        const previous = editor;
        const edits = pendingEdits;
        rebuilding = true;
        editor = editorComponent.createObject(editorHost) as AC.ShortcutsEditor;
        windowManager.restoreShortcutEdits(editor.model, edits);
        previous.destroy();
        rebuilding = false;
        updateDiagnostics();
    }

    Component.onCompleted: {
        updateDiagnostics();
        loadCustomModes();
        loadProfileMappings();
    }
    Connections {
        target: root.windowManager
        function onPresetActionsChanged(): void { root.refresh(); }
    }
    Connections {
        target: root.appSettings
        function onProfileKeyboardMappingsChanged(): void { root.loadProfileMappings(); }
        function onShortcutReleaseBindingsChanged(): void { root.updateShortcutReleaseRows(); }
    }
    Connections {
        target: root.editor ? root.editor.model : null
        function onDataChanged(): void { root.updateDiagnostics(); }
        function onModelReset(): void { root.updateDiagnostics(); }
        function onRowsInserted(): void { root.updateDiagnostics(); }
        function onRowsRemoved(): void { root.updateDiagnostics(); }
    }
    Connections {
        target: root.windowManager
        function onKeyboardEventCaptureStateChanged(window, armed): void {
            if (window === root.Window.window) {
                root.captureArmed = armed;
                if (!armed) {
                    root.capturePressReleaseArmed = false;
                    Qt.callLater(() => { root.physicalMappingCaptureArmed = false; });
                    Qt.callLater(() => { root.customPhysicalCaptureArmed = false; });
                    Qt.callLater(() => { root.customEntryPhysicalCaptureArmed = false; });
                }
            }
        }
        function onKeyboardEventCaptured(window, event): void {
            if (window !== root.Window.window)
                return;
            const hex = value => "0x" + Number(value).toString(16).toUpperCase();
            root.lastKeyEventDetails = [
                KI18n.i18nc("@info", "Event phase: %1", event.phase),
                KI18n.i18nc("@info", "Key: %1", event.key.length ? event.key : KI18n.i18nc("@info", "Unmapped")),
                KI18n.i18nc("@info", "Qt key code: %1", hex(event.qtKey)),
                KI18n.i18nc("@info", "Native scan code: %1", hex(event.nativeScanCode)),
                KI18n.i18nc("@info", "Native virtual key: %1", hex(event.nativeVirtualKey)),
                KI18n.i18nc("@info", "Native modifiers: %1", hex(event.nativeModifiers)),
                KI18n.i18nc("@info", "Text code points: %1", event.textCodePoints.length ? event.textCodePoints : KI18n.i18nc("@info", "none")),
                KI18n.i18nc("@info", "Auto-repeat: %1 · count: %2 · timestamp: %3", event.autoRepeat ? KI18n.i18nc("@info", "yes") : KI18n.i18nc("@info", "no"), event.count, event.timestamp),
            ].join("\n");
            if (root.customEntryPhysicalCaptureArmed) {
                root.customEntryPhysicalCaptureArmed = false;
                if (Number(event.nativeScanCode) <= 0 || !String(event.key ?? "").length) {
                    root.customModeMessage = KI18n.i18nc("@info", "This platform did not provide a usable physical key identity.");
                    return;
                }
                const stroke = {
                    nativeScanCode: Number(event.nativeScanCode),
                    modifiers: Number(event.modifiers),
                    shortcut: String(event.key)
                };
                root.customEntryPhysicalStrokes = root.customEntryPhysicalStrokes.concat([stroke]);
                customModeEntryShortcut.text = root.customEntryPhysicalStrokes.map(item => item.shortcut).join(", ");
                root.customModeMessage = KI18n.i18nc("@info", "Captured physical entry stroke %1 of 4.", root.customEntryPhysicalStrokes.length);
            } else if (root.customPhysicalCaptureArmed) {
                root.customPhysicalCaptureArmed = false;
                if (Number(event.nativeScanCode) <= 0 || !String(event.key ?? "").length) {
                    root.customModeMessage = KI18n.i18nc("@info", "This platform did not provide a usable physical key identity.");
                    return;
                }
                const stroke = {
                    nativeScanCode: Number(event.nativeScanCode),
                    modifiers: Number(event.modifiers),
                    shortcut: String(event.key)
                };
                root.customModePhysicalStrokes = root.customModePhysicalStrokes.concat([stroke]);
                bindingShortcut.text = root.customModePhysicalStrokes.map(item => item.shortcut).join(", ");
                root.customModeMessage = KI18n.i18nc("@info", "Captured physical stroke %1 of 4.", root.customModePhysicalStrokes.length);
            } else if (root.physicalMappingCaptureArmed) {
                root.profileMappingNativeScanCode = Number(event.nativeScanCode);
                root.profileMappingModifiers = Number(event.modifiers);
                profileMappingShortcut.text = String(event.key ?? "");
                root.physicalMappingCaptureArmed = false;
                root.profileMappingMessage = root.profileMappingNativeScanCode > 0
                    ? KI18n.i18nc("@info", "Captured physical key with native scan code %1.", "0x" + root.profileMappingNativeScanCode.toString(16).toUpperCase())
                    : KI18n.i18nc("@info", "This platform did not provide a native scan code for the captured key.");
            }
        }
    }
    Connections {
        target: root.appSettings
        function onCustomKeyboardModesChanged(): void { root.loadCustomModes(); }
    }

    ColumnLayout {
        anchors.fill: parent
        spacing: 0
        RowLayout {
            Layout.fillWidth: true
            Layout.margins: Kirigami.Units.smallSpacing
            Controls.Label {
                Layout.fillWidth: true
                text: KI18n.i18nc("@label:spinbox", "Shortcut mode timeout:")
                Accessible.description: KI18n.i18nc("@info:accessibility", "How long a pane or tab shortcut mode remains active before it exits automatically.")
            }
            Controls.SpinBox {
                id: keyModeTimeout
                objectName: "keyModeTimeout"
                from: 250
                to: 10000
                stepSize: 250
                editable: true
                value: root.appSettings.keyModeTimeoutMs
                textFromValue: value => KI18n.i18nc("@label", "%1 ms", value)
                valueFromText: text => Number(text.replace(/[^0-9]/g, ""))
                Accessible.name: KI18n.i18nc("@label:spinbox", "Shortcut mode timeout in milliseconds")
                Accessible.description: KI18n.i18nc("@info:accessibility", "Pane and tab shortcut modes exit after this many milliseconds unless a mode action is used first.")
                onValueModified: {
                    root.appSettings.keyModeTimeoutMs = value;
                    root.appSettings.saveChanges();
                }
            }
        }
        Controls.GroupBox {
            title: KI18n.i18nc("@title", "Profile terminal key mappings")
            Layout.fillWidth: true

            ColumnLayout {
                anchors.fill: parent
                spacing: Kirigami.Units.smallSpacing

                Controls.Label {
                    Layout.fillWidth: true
                    wrapMode: Text.Wrap
                    text: KI18n.i18nc("@info", "These routes apply only while a pane using the selected launch profile is focused. Active named-mode routes take precedence. A matching profile map is checked before application shortcuts, so it can replace a shortcut with the same sequence; unmapped keys continue to the terminal.")
                }
                Controls.ComboBox {
                    id: profileMappingPreset
                    objectName: "profileKeyboardMappingPreset"
                    Layout.fillWidth: true
                    model: root.terminalPresets.names
                    currentIndex: Math.max(0, model.indexOf(root.terminalPresets.defaultPresetName))
                    Accessible.name: KI18n.i18nc("@label", "Launch profile for terminal key mappings")
                }
                Controls.CheckBox {
                    id: profileMappingPhysicalKey
                    objectName: "profileKeyboardMappingPhysicalKey"
                    text: KI18n.i18nc("@option", "Match the physical key, ignoring input layout")
                    Accessible.description: KI18n.i18nc("@info:accessibility", "Physical matching uses a native scan code and is available only for one-stroke mappings on this platform.")
                    onToggled: {
                        root.profileMappingNativeScanCode = 0;
                        root.profileMappingModifiers = 0;
                    }
                }
                RowLayout {
                    Layout.fillWidth: true
                    visible: profileMappingPhysicalKey.checked
                    Controls.Button {
                        objectName: "captureProfilePhysicalKeyButton"
                        text: root.physicalMappingCaptureArmed
                            ? KI18n.i18nc("@action:button", "Cancel physical key capture")
                            : KI18n.i18nc("@action:button", "Capture physical key")
                        onClicked: root.capturePhysicalProfileKey()
                        Accessible.description: KI18n.i18nc("@info:accessibility", "Capture one key event in this settings window. The captured key is consumed and will not reach the terminal or shortcuts.")
                    }
                    Controls.Label {
                        Layout.fillWidth: true
                        text: root.profileMappingNativeScanCode > 0
                            ? KI18n.i18nc("@label", "Native scan code: 0x%1", root.profileMappingNativeScanCode.toString(16).toUpperCase())
                            : root.physicalMappingCaptureArmed
                                ? KI18n.i18nc("@info", "Press one key to capture its physical identity.")
                                : KI18n.i18nc("@info", "No physical key captured.")
                        wrapMode: Text.Wrap
                    }
                }
                Repeater {
                    model: root.profileMappings.filter(mapping => mapping.presetName === profileMappingPreset.currentText)
                    delegate: RowLayout {
                        required property var modelData
                        Layout.fillWidth: true
                        Controls.Label {
                            Layout.fillWidth: true
                            text: root.profileMappingLabel(modelData)
                        }
                        Controls.Button {
                            text: KI18n.i18nc("@action:button", "Remove")
                            Accessible.name: KI18n.i18nc("@action", "Remove profile key mapping")
                            onClicked: root.removeProfileMapping(modelData.presetName, modelData.shortcut)
                        }
                    }
                }
                RowLayout {
                    Layout.fillWidth: true
                    Controls.TextField {
                        id: profileMappingShortcut
                        objectName: "profileKeyboardMappingShortcut"
                        Layout.preferredWidth: Kirigami.Units.gridUnit * 10
                        placeholderText: KI18n.i18nc("@info:placeholder", "Key sequence")
                        Accessible.name: KI18n.i18nc("@label:textbox", "Profile terminal key sequence")
                    }
                    Controls.ComboBox {
                        id: profileMappingAction
                        objectName: "profileKeyboardMappingAction"
                        Layout.fillWidth: true
                        model: root.profileMappingActionOptions
                        textRole: "text"
                        Accessible.name: KI18n.i18nc("@label", "Profile terminal key mapping action")
                    }
                }
                Controls.Label {
                    objectName: "profileKeyboardMappingConflictNotice"
                    Layout.fillWidth: true
                    visible: profileMappingConflictText().length > 0
                    wrapMode: Text.Wrap
                    text: KI18n.i18nc("@info", "This sequence also matches: %1", profileMappingConflictText())
                }
                Controls.TextField {
                    id: profileMappingPayload
                    objectName: "profileKeyboardMappingPayload"
                    Layout.fillWidth: true
                    placeholderText: profileMappingAction.currentIndex === 0
                        ? KI18n.i18nc("@info:placeholder", "Plain terminal text")
                        : KI18n.i18nc("@info:placeholder", "Terminal key sequence, e.g. Ctrl+S")
                    visible: profileMappingAction.currentIndex !== 2
                    Accessible.name: profileMappingAction.currentIndex === 0
                        ? KI18n.i18nc("@label:textbox", "Text to insert into the terminal")
                        : KI18n.i18nc("@label:textbox", "Terminal key sequence to forward")
                }
                RowLayout {
                    Layout.fillWidth: true
                    Controls.Button {
                        objectName: "addProfileKeyboardMappingButton"
                        text: KI18n.i18nc("@action:button", "Add mapping")
                        onClicked: root.addProfileMapping()
                    }
                    Controls.Button {
                        objectName: "saveProfileKeyboardMappingsButton"
                        text: KI18n.i18nc("@action:button", "Save profile mappings")
                        onClicked: root.saveProfileMappings()
                    }
                    Controls.Label {
                        Layout.fillWidth: true
                        text: root.profileMappingMessage
                        wrapMode: Text.Wrap
                    }
                }
            }
        }
        Controls.GroupBox {
            title: KI18n.i18nc("@title", "Custom shortcut modes")
            Layout.fillWidth: true

            ColumnLayout {
                anchors.fill: parent
                spacing: Kirigami.Units.smallSpacing

            Controls.CheckBox {
                id: customKeyboardModesEditor
                objectName: "customKeyboardModesEditor"
                text: KI18n.i18nc("@option", "Configure named shortcut modes")
            }

            ColumnLayout {
                Layout.fillWidth: true
                visible: customKeyboardModesEditor.checked
                spacing: Kirigami.Units.smallSpacing

                RowLayout {
                    Layout.fillWidth: true
                    Controls.ComboBox {
                        id: customModeChoice
                        objectName: "customModeChoice"
                        Layout.fillWidth: true
                        model: root.customModes.map(mode => mode.name)
                        enabled: root.customModes.length > 0
                        onActivated: root.loadCustomMode(currentIndex)
                    }
                    Controls.Button {
                        objectName: "newCustomModeButton"
                        text: KI18n.i18nc("@action:button", "New")
                        onClicked: root.newCustomMode()
                    }
                    Controls.Button {
                        objectName: "deleteCustomModeButton"
                        text: KI18n.i18nc("@action:button", "Delete")
                        enabled: root.selectedCustomModeIndex >= 0
                        onClicked: root.deleteCustomMode()
                    }
                }
                Controls.TextField {
                    id: customModeName
                    objectName: "customModeName"
                    Layout.fillWidth: true
                    placeholderText: KI18n.i18nc("@info:placeholder", "Mode name")
                    Accessible.name: KI18n.i18nc("@label:textbox", "Custom shortcut mode name")
                }
                RowLayout {
                    Layout.fillWidth: true
                    Controls.TextField {
                        id: customModeEntryShortcut
                        objectName: "customModeEntryShortcut"
                        Layout.fillWidth: true
                        placeholderText: KI18n.i18nc("@info:placeholder", "Entry sequence, e.g. Ctrl+K, Ctrl+M")
                        Accessible.name: KI18n.i18nc("@label:textbox", "Custom shortcut mode entry sequence")
                    }
                    Controls.CheckBox {
                        id: customModeEntryPhysicalMatch
                        objectName: "customModeEntryPhysicalMatch"
                        text: KI18n.i18nc("@option", "Physical entry")
                        Accessible.description: KI18n.i18nc("@info:accessibility", "Match a captured sequence of native scan codes instead of the input layout.")
                        onToggled: {
                            root.customEntryPhysicalStrokes = [];
                            customModeEntryShortcut.clear();
                        }
                    }
                    Controls.SpinBox {
                        id: customModeTimeout
                        objectName: "customModeTimeout"
                        from: 0
                        to: 2147483647
                        stepSize: 250
                        editable: true
                        value: 2000
                        textFromValue: value => value === 0 ? KI18n.i18nc("@label", "Disabled") : KI18n.i18nc("@label", "%1 ms", value)
                        valueFromText: text => Number(text.replace(/[^0-9]/g, ""))
                        Accessible.name: KI18n.i18nc("@label:spinbox", "Custom mode timeout in milliseconds")
                        Accessible.description: KI18n.i18nc("@info:accessibility", "Set to zero to keep the mode active until a binding, Escape, or focus change exits it.")
                    }
                }
                RowLayout {
                    Layout.fillWidth: true
                    Controls.Label {
                        text: KI18n.i18nc("@label", "When a key has no binding:")
                    }
                    Controls.ComboBox {
                        id: customModeUnknownKeyPolicy
                        objectName: "customModeUnknownKeyPolicy"
                        Layout.fillWidth: true
                        model: root.customModeUnknownKeyOptions
                        textRole: "text"
                        Accessible.name: KI18n.i18nc("@label:combobox", "Custom mode unknown-key behavior")
                        Accessible.description: KI18n.i18nc("@info:accessibility", "Choose whether an unmatched key beeps, is ignored, exits the mode, or passes to the terminal.")
                    }
                }
                RowLayout {
                    Layout.fillWidth: true
                    visible: customModeEntryPhysicalMatch.checked
                    Controls.Button {
                        objectName: "captureCustomModeEntryPhysicalStrokeButton"
                        text: root.customEntryPhysicalCaptureArmed
                            ? KI18n.i18nc("@action:button", "Cancel capture")
                            : KI18n.i18nc("@action:button", "Capture next entry stroke")
                        onClicked: root.captureCustomEntryPhysicalStroke()
                        Accessible.description: KI18n.i18nc("@info:accessibility", "Capture and consume one key press. Repeat for each physical stroke that enters this mode.")
                    }
                    Controls.Button {
                        text: KI18n.i18nc("@action:button", "Clear captured entry")
                        enabled: root.customEntryPhysicalStrokes.length > 0
                        onClicked: {
                            root.customEntryPhysicalStrokes = [];
                            customModeEntryShortcut.clear();
                        }
                    }
                    Controls.Label {
                        Layout.fillWidth: true
                        text: root.customEntryPhysicalStrokes.length > 0
                            ? KI18n.i18nc("@label", "%1 physical entry stroke(s) captured", root.customEntryPhysicalStrokes.length)
                            : root.customEntryPhysicalCaptureArmed
                                ? KI18n.i18nc("@info", "Press the first key to capture the mode entry.")
                                : KI18n.i18nc("@info", "No physical entry strokes captured.")
                        wrapMode: Text.Wrap
                    }
                }
                Controls.ComboBox {
                    id: customModeActivationPolicy
                    objectName: "customModeActivationPolicy"
                    Layout.fillWidth: true
                    model: [
                        KI18n.i18nc("@option", "Replace the active mode"),
                        KI18n.i18nc("@option", "Stack on the active mode")
                    ]
                    Accessible.name: KI18n.i18nc("@label", "How this mode activates")
                    Accessible.description: KI18n.i18nc("@info:accessibility", "Stacked modes return to the previous mode when Escape or an exit-after-action binding fires.")
                }
                Controls.ComboBox {
                    id: customModePresetScope
                    objectName: "customModePresetScope"
                    Layout.fillWidth: true
                    model: [
                        KI18n.i18nc("@option", "Available in every launch profile"),
                        KI18n.i18nc("@option", "Available only in selected launch profiles")
                    ]
                    Accessible.name: KI18n.i18nc("@label", "Shortcut mode launch profile scope")
                    Accessible.description: KI18n.i18nc("@info:accessibility", "Profile-scoped modes can be entered and route keys only while a pane using a selected launch profile is focused.")
                }
                Flow {
                    Layout.fillWidth: true
                    visible: customModePresetScope.currentIndex === 1
                    Repeater {
                        model: root.terminalPresets.names
                        delegate: Controls.CheckBox {
                            required property string modelData
                            text: modelData
                            checked: root.selectedModePresetNames.includes(modelData)
                            onToggled: root.toggleModePreset(modelData, checked)
                        }
                    }
                }
                Controls.CheckBox {
                    id: customModeExitAfterAction
                    objectName: "customModeExitAfterAction"
                    text: KI18n.i18nc("@option", "Exit after a mapped action")
                    checked: true
                }
                RowLayout {
                    Layout.fillWidth: true
                    Controls.ComboBox {
                        id: bindingAction
                        objectName: "customModeBindingAction"
                        Layout.fillWidth: true
                        model: root.customModeActionOptions
                        textRole: "text"
                    }
                    Controls.TextField {
                        id: bindingShortcut
                        objectName: "customModeBindingShortcut"
                        Layout.preferredWidth: Kirigami.Units.gridUnit * 12
                        placeholderText: KI18n.i18nc("@info:placeholder", "Key sequence")
                        Accessible.name: KI18n.i18nc("@label:textbox", "Shortcut for the selected mode action")
                    }
                    Controls.CheckBox {
                        id: customModePhysicalMatch
                        objectName: "customModePhysicalMatch"
                        text: KI18n.i18nc("@option", "Physical")
                        Accessible.description: KI18n.i18nc("@info:accessibility", "Match captured native scan codes instead of the input layout. Capture one to four strokes below.")
                        onToggled: {
                            root.customModePhysicalStrokes = [];
                            bindingShortcut.clear();
                        }
                    }
                    Controls.Button {
                        objectName: "addCustomModeActionStepButton"
                        text: KI18n.i18nc("@action:button", "Add chain step")
                        onClicked: root.addCustomModeActionStep()
                    }
                    Controls.Button {
                        objectName: "addCustomModeBindingButton"
                        text: KI18n.i18nc("@action:button", "Add binding")
                        onClicked: root.addCustomModeBinding()
                    }
                }
                RowLayout {
                    Layout.fillWidth: true
                    visible: customModePhysicalMatch.checked
                    Controls.Button {
                        objectName: "captureCustomModePhysicalStrokeButton"
                        text: root.customPhysicalCaptureArmed
                            ? KI18n.i18nc("@action:button", "Cancel capture")
                            : KI18n.i18nc("@action:button", "Capture next physical stroke")
                        onClicked: root.captureCustomPhysicalStroke()
                        Accessible.description: KI18n.i18nc("@info:accessibility", "Capture and consume one key press. Repeat for each stroke in this binding.")
                    }
                    Controls.Button {
                        text: KI18n.i18nc("@action:button", "Clear captured strokes")
                        enabled: root.customModePhysicalStrokes.length > 0
                        onClicked: {
                            root.customModePhysicalStrokes = [];
                            bindingShortcut.clear();
                        }
                    }
                    Controls.Label {
                        Layout.fillWidth: true
                        text: root.customModePhysicalStrokes.length > 0
                            ? KI18n.i18nc("@label", "%1 physical stroke(s) captured", root.customModePhysicalStrokes.length)
                            : root.customPhysicalCaptureArmed
                                ? KI18n.i18nc("@info", "Press the first key to capture its physical identity.")
                                : KI18n.i18nc("@info", "No physical strokes captured.")
                        wrapMode: Text.Wrap
                    }
                }
                Controls.CheckBox {
                    id: bindingOnRelease
                    objectName: "customModeBindingOnRelease"
                    text: KI18n.i18nc("@option", "Trigger on key release")
                    Accessible.description: KI18n.i18nc("@info:accessibility", "Consume the matched key press and repeats, then run the binding once when the final key is released. If the window loses focus first, the pending action is cancelled.")
                }
                RowLayout {
                    Layout.fillWidth: true
                    Controls.Label {
                        Layout.fillWidth: true
                        text: root.editingBindingActions.length > 0
                            ? KI18n.i18nc("@info", "%1 ordered action steps are ready for the next binding.", root.editingBindingActions.length)
                            : KI18n.i18nc("@info", "Add one action directly, or build an ordered chain first.")
                        wrapMode: Text.WordWrap
                    }
                    Controls.Button {
                        objectName: "clearCustomModeActionChainButton"
                        visible: root.editingBindingActions.length > 0
                        text: KI18n.i18nc("@action:button", "Clear chain")
                        onClicked: root.editingBindingActions = []
                    }
                }
                Controls.ComboBox {
                    id: shareBindingScope
                    objectName: "customModeBindingSharing"
                    Layout.fillWidth: true
                    model: [
                        KI18n.i18nc("@option", "Keep binding in this mode"),
                        KI18n.i18nc("@option", "Share with every custom mode"),
                        KI18n.i18nc("@option", "Share only with selected modes"),
                        KI18n.i18nc("@option", "Share with all except selected modes")
                    ]
                    Accessible.name: KI18n.i18nc("@label", "Binding sharing scope")
                    Accessible.description: KI18n.i18nc("@info:accessibility", "A binding declared here can be available to every mode, selected modes, or every mode except selected modes. Local bindings take precedence.")
                }
                Flow {
                    Layout.fillWidth: true
                    visible: shareBindingScope.currentIndex === 2 || shareBindingScope.currentIndex === 3
                    Repeater {
                        model: root.customModes.filter(mode => mode.id !== (root.selectedCustomModeIndex >= 0
                            ? root.customModes[root.selectedCustomModeIndex].id : ""))
                        delegate: Controls.CheckBox {
                            required property var modelData
                            text: modelData.name
                            checked: root.editingSharedModeIds.includes(modelData.id)
                            onToggled: root.toggleSharedMode(modelData.id, checked)
                        }
                    }
                }
                Controls.TextField {
                    id: bindingText
                    objectName: "customModeBindingText"
                    Layout.fillWidth: true
                    visible: root.customModeActionOptions[bindingAction.currentIndex]?.id === "terminal_send_text"
                    placeholderText: KI18n.i18nc("@info:placeholder", "Text to insert (maximum 512 characters)")
                    maximumLength: 512
                    Accessible.name: KI18n.i18nc("@label:textbox", "Text inserted into the terminal by this binding")
                    Accessible.description: KI18n.i18nc("@info:accessibility", "Saved in local settings and inserted into the focused writable pane. This binding does not press Enter.")
                }
                Controls.TextField {
                    id: bindingForwardKey
                    objectName: "customModeBindingForwardKey"
                    Layout.fillWidth: true
                    visible: root.customModeActionOptions[bindingAction.currentIndex]?.id === "terminal_send_key"
                    placeholderText: KI18n.i18nc("@info:placeholder", "Terminal key sequence, e.g. Ctrl+S, Escape")
                    Accessible.name: KI18n.i18nc("@label:textbox", "Terminal key sequence forwarded by this binding")
                }
                Controls.Label {
                    Layout.fillWidth: true
                    visible: bindingText.visible || bindingForwardKey.visible
                    text: bindingText.visible
                        ? KI18n.i18nc("@info", "Text is saved locally and inserted without submitting a command. Avoid sensitive values in saved mappings.")
                        : KI18n.i18nc("@info", "The selected terminal key sequence is sent to the focused writable pane.")
                    wrapMode: Text.WordWrap
                }
                ListView {
                    objectName: "customModeBindings"
                    Layout.fillWidth: true
                    Layout.preferredHeight: Math.min(Kirigami.Units.gridUnit * 5, contentHeight)
                    clip: true
                    model: root.editingBindings
                    delegate: RowLayout {
                        required property int index
                        required property var modelData
                        width: ListView.view.width
                        Controls.Label {
                            Layout.fillWidth: true
                            text: root.customModeBindingLabel(modelData)
                            elide: Text.ElideRight
                        }
                        Controls.Button {
                            text: KI18n.i18nc("@action:button", "Remove")
                            Accessible.name: KI18n.i18nc("@action:button", "Remove %1 binding", modelData.shortcut)
                            onClicked: root.removeCustomModeBinding(index)
                        }
                    }
                }
                RowLayout {
                    Layout.fillWidth: true
                    Controls.Button {
                        objectName: "saveCustomModeButton"
                        text: KI18n.i18nc("@action:button", "Save mode")
                        icon.name: "document-save"
                        onClicked: root.saveCustomMode()
                    }
                    Controls.Label {
                        objectName: "customModeMessage"
                        Layout.fillWidth: true
                        text: root.customModeMessage
                        wrapMode: Text.WordWrap
                        Accessible.role: Accessible.StatusBar
                        Accessible.name: text
                    }
                }
            }
            }
        }
        RowLayout {
            Layout.fillWidth: true
            Layout.margins: Kirigami.Units.smallSpacing
            Controls.Button {
                objectName: "captureKeyEventButton"
                text: root.captureArmed
                    ? KI18n.i18nc("@action:button", "Cancel key capture")
                    : KI18n.i18nc("@action:button", "Capture one key event")
                onClicked: {
                    const captureWindow = root.Window.window;
                    if (root.captureArmed)
                        root.windowManager.cancelKeyEventCapture(captureWindow);
                    else {
                        root.physicalMappingCaptureArmed = false;
                        root.windowManager.captureNextKeyEvent(captureWindow);
                    }
                }
                Accessible.description: KI18n.i18nc("@info:accessibility", "Capture and consume one non-modifier key press, showing Qt and native key codes without sending the key to the terminal or triggering an application shortcut.")
            }
            Controls.Button {
                objectName: "captureKeyPressReleaseButton"
                text: root.captureArmed && root.capturePressReleaseArmed
                    ? KI18n.i18nc("@action:button", "Cancel press/release capture")
                    : KI18n.i18nc("@action:button", "Capture press and release")
                onClicked: root.captureKeyPressRelease()
                Accessible.description: KI18n.i18nc("@info:accessibility", "Capture and consume the next non-modifier key press and its matching release. Both phases report native and Qt key identity without retaining literal text.")
            }
            Controls.Label {
                objectName: "keyEventCaptureStatus"
                Layout.fillWidth: true
                text: root.captureArmed
                    ? KI18n.i18nc("@info", "Press a non-modifier key. The captured press will be consumed.")
                    : root.lastKeyEventDetails.length
                        ? root.lastKeyEventDetails
                        : KI18n.i18nc("@info", "No key captured. Captures are temporary and are not saved.")
                textFormat: Text.PlainText
                wrapMode: Text.WordWrap
                Accessible.role: Accessible.StatusBar
                Accessible.name: text
                Accessible.description: KI18n.i18nc("@info:accessibility", "The one-shot key diagnostic displays physical scan and virtual codes, Qt key identity, modifiers and Unicode code points. It does not retain literal text.")
            }
        }
        RowLayout {
            Layout.fillWidth: true
            Layout.margins: Kirigami.Units.smallSpacing
            Controls.Button {
                id: toggle
                checkable: true
                text: KI18n.i18nc("@action:button", "Shortcut routing (%1)", root.diagnostics.length)
                icon.name: "dialog-information"
                Accessible.description: toggle.checked
                    ? KI18n.i18nc("@info:accessibility", "Inspect duplicate, overlapping chord and terminal key routes. Press Space to hide the inspector.")
                    : KI18n.i18nc("@info:accessibility", "Inspect duplicate, overlapping chord and terminal key routes. Press Space to show the inspector.")
            }
            Controls.Label {
                Layout.fillWidth: true
                text: KI18n.i18nc("@info", "Review overlaps before saving.")
                wrapMode: Text.WordWrap
            }
        }
        ColumnLayout {
            visible: toggle.checked
            Layout.fillWidth: true
            Layout.margins: Kirigami.Units.smallSpacing
            Controls.TextField {
                id: probe
                objectName: "shortcutRouteProbe"
                Layout.fillWidth: true
                placeholderText: KI18n.i18nc("@info:placeholder", "Inspect a sequence, e.g. Ctrl+K, Ctrl+C")
                Accessible.name: KI18n.i18nc("@label:textbox", "Shortcut sequence to inspect")
                Accessible.description: KI18n.i18nc("@info:accessibility", "Enter or paste a shortcut sequence to check likely conflicts. Inspection does not change any binding.")
                maximumLength: 128
                onTextChanged: root.updateDiagnostics()
            }
            Controls.Label {
                Layout.fillWidth: true
                wrapMode: Text.WordWrap
                text: KI18n.i18nc("@info", "Identical bindings and chord prefixes may compete. The inspector checks registered KDE desktop shortcuts when available and flags known operating-system, terminal, shell and multiplexer routes. Other compositor shortcuts may not be exposed, and remote programs can differ. These are route clues, not proof of what received a key. Inspection never changes a binding.")
            }
            Controls.ScrollView {
                Layout.fillWidth: true
                Layout.preferredHeight: Math.min(Kirigami.Units.gridUnit * 11, Math.max(Kirigami.Units.gridUnit * 2, resultList.contentHeight))
                contentWidth: availableWidth
                Accessible.name: KI18n.i18nc("@region", "Shortcut routing results")
                ListView {
                    id: resultList
                    clip: true
                    model: root.diagnostics
                    delegate: Controls.ItemDelegate {
                        required property var modelData
                        width: ListView.view.width
                        Accessible.name: modelData.key + ", " + modelData.first + (modelData.second ? ", " + modelData.second : "") + ". "
                            + (modelData.kind === "exact" ? KI18n.i18nc("@info", "Identical binding")
                            : modelData.kind === "prefix" ? KI18n.i18nc("@info", "Overlapping chord prefix")
                            : modelData.kind === "terminal" ? KI18n.i18nc("@info", "Potential terminal routing conflict")
                            : modelData.kind === "global" ? KI18n.i18nc("@info", "Registered desktop shortcut")
                            : modelData.kind === "multiplexer" ? KI18n.i18nc("@info", "Possible multiplexer route")
                            : modelData.kind === "system" ? KI18n.i18nc("@info", "Possible operating-system or window-manager route")
                            : modelData.kind === "shell" ? KI18n.i18nc("@info", "Possible shell route")
                            : KI18n.i18nc("@info", "Check the sequence"))
                            + ". " + root.diagnosticSeverityLabel(modelData.severity) + ", " + root.diagnosticConfidenceLabel(modelData.confidence) + ". "
                            + modelData.recommendation
                        contentItem: Controls.Label {
                            text: modelData.key + " · " + modelData.first + (modelData.second ? " / " + modelData.second : "") + "\n"
                                + (modelData.kind === "exact" ? KI18n.i18nc("@info", "Identical binding")
                                : modelData.kind === "prefix" ? KI18n.i18nc("@info", "Overlapping chord prefix")
                                : modelData.kind === "terminal" ? KI18n.i18nc("@info", "Potential terminal routing conflict")
                                : modelData.kind === "global" ? KI18n.i18nc("@info", "Registered desktop shortcut")
                                : modelData.kind === "multiplexer" ? KI18n.i18nc("@info", "Possible multiplexer route")
                                : modelData.kind === "system" ? KI18n.i18nc("@info", "Possible operating-system or window-manager route")
                                : modelData.kind === "shell" ? KI18n.i18nc("@info", "Possible shell route")
                                : KI18n.i18nc("@info", "Check the sequence")) + "\n"
                                + root.diagnosticSeverityLabel(modelData.severity) + " · " + root.diagnosticConfidenceLabel(modelData.confidence) + "\n"
                                + modelData.recommendation
                            textFormat: Text.PlainText
                            wrapMode: Text.WordWrap
                        }
                    }
                    Controls.Label {
                        anchors.centerIn: parent
                        visible: resultList.count === 0
                        text: KI18n.i18nc("@info", "No known matching routes.")
                    }
                }
            }
            Controls.Label {
                objectName: "shortcutDiagnosticSummary"
                Layout.fillWidth: true
                text: root.diagnosticSummaryText()
                wrapMode: Text.WordWrap
                Accessible.role: Accessible.StatusBar
                Accessible.name: text
            }
        }
        Kirigami.Heading {
            Layout.fillWidth: true
            Layout.leftMargin: Kirigami.Units.smallSpacing
            Layout.rightMargin: Kirigami.Units.smallSpacing
            level: 3
            text: KI18n.i18nc("@title", "Application shortcut trigger phase")
        }
        Controls.Label {
            Layout.fillWidth: true
            Layout.leftMargin: Kirigami.Units.smallSpacing
            Layout.rightMargin: Kirigami.Units.smallSpacing
            text: KI18n.i18nc("@info", "Choose whether each application binding runs when pressed or when its matching key is released. Release bindings consume auto-repeat and are cancelled if focus changes.")
            wrapMode: Text.WordWrap
        }
        RowLayout {
            Layout.fillWidth: true
            Layout.leftMargin: Kirigami.Units.smallSpacing
            Layout.rightMargin: Kirigami.Units.smallSpacing
            Controls.ComboBox {
                id: shortcutReleaseActionSelector
                objectName: "shortcutReleaseActionSelector"
                Layout.fillWidth: true
                model: root.shortcutReleaseRows
                textRole: "label"
                valueRole: "id"
                currentIndex: root.shortcutReleaseRows.findIndex(row => row.id === root.shortcutReleaseActionId)
                Accessible.name: KI18n.i18nc("@label:combobox", "Application action for trigger phase")
                onActivated: index => root.shortcutReleaseActionId = root.shortcutReleaseRows[index].id
            }
            Controls.CheckBox {
                objectName: "primaryShortcutOnRelease"
                text: KI18n.i18nc("@option", "Primary on release")
                enabled: root.selectedShortcutBinding(0).length > 0
                checked: root.selectedShortcutReleaseEnabled(0)
                Accessible.description: root.selectedShortcutBinding(0)
                onToggled: root.setSelectedShortcutReleasePhase(0, checked)
            }
            Controls.CheckBox {
                objectName: "alternateShortcutOnRelease"
                text: KI18n.i18nc("@option", "Alternate on release")
                enabled: root.selectedShortcutBinding(1).length > 0
                checked: root.selectedShortcutReleaseEnabled(1)
                Accessible.description: root.selectedShortcutBinding(1)
                onToggled: root.setSelectedShortcutReleasePhase(1, checked)
            }
        }
        Item {
            id: editorHost
            Layout.fillWidth: true
            Layout.fillHeight: true
        }
    }

    Component {
        id: editorComponent
        AC.ShortcutsEditor {
            anchors.fill: parent
            function closeDialog(): void { root.Window.window.close(); }
        }
    }
}
