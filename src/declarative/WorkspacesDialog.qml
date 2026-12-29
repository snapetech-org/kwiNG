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

    required property TabModel sessionModel
    required property WindowManager windowManager
    property var records: []
    property var review: ({})
    property string preferredName: ""
    property string message: ""
    property bool deleting: false
    property bool importing: false
    property string importTarget: ""
    property url importSource: ""
    property var importedReview: ({})
    property string exportName: ""
    property string exportRevision: ""
    property bool editingChoices: false
    property var choices: []
    property var selectedPane: null
    property string requestedMuxPane: ""
    property string discoveredMuxPaneTarget: ""
    property var presetRecords: []
    property var muxProviderRecords: [{id: "tmux", label: "tmux"}, {id: "zellij", label: "Zellij"}]
    property var planReview: ({})
    property string requestedMuxSession: ""
    readonly property bool planReady: !!planReview.valid && !editingChoices
    readonly property var activeReview: importing ? importedReview : planReady ? planReview : review
    readonly property var currentChoice: selectedPane ? choices.find(choice => choice.key === selectedPane.key) : null
    readonly property bool choiceDirty: editingChoices && selectedPane !== null
        && (skipPane.checked !== (currentChoice?.skip ?? false) || locateField.text !== (currentChoice?.directory ?? "")
            || (presetBox.currentValue ?? "") !== (currentChoice?.presetId ?? "")
            || attachMux.checked !== ((currentChoice?.muxSession ?? "").length > 0)
            || (attachMux.checked ? muxProviderBox.currentValue : "") !== ((currentChoice?.muxSession ?? "").length > 0 ? currentChoice.context : "")
            || (attachMux.checked ? (muxSessionBox.currentValue ?? "") : "") !== (currentChoice?.muxSession ?? ""))
    readonly property var selectedMuxSessions: muxProviderBox.currentValue === "zellij" ? muxProbe.zellijSessions : muxProbe.sessions
    readonly property var selectedMuxRecord: selectedMuxSessions.find(session => session.name === muxSessionBox.currentValue) ?? null
    readonly property var selectedMuxPaneRecord: muxProbe.panes.find(pane => pane.id === muxPaneBox.currentValue) ?? null
    readonly property string selectedName: workspaceBox.currentIndex >= 0 ? records[workspaceBox.currentIndex]?.name ?? "" : ""
    readonly property bool selectedIsRecovery: workspaceBox.currentIndex >= 0 && records[workspaceBox.currentIndex]?.kind === "recovery"

    ConsoleProbe {
        id: muxProbe
        objectName: "workspaceMuxProbe"
    }
    Connections {
        target: muxProbe
        function onChanged(): void {
            if (!dialog.selectedPane || dialog.requestedMuxSession.length === 0) return;
            const index = dialog.selectedMuxSessions.findIndex(session => session.name === dialog.requestedMuxSession);
            if (index < 0) return;
            if (muxSessionBox.currentIndex !== index) muxSessionBox.currentIndex = index;
            const paneTarget = muxProviderBox.currentValue + ":" + dialog.requestedMuxSession;
            if (dialog.discoveredMuxPaneTarget !== paneTarget && !muxProbe.busy) {
                dialog.discoverMuxPanes();
                return;
            }
            if (muxProbe.panes.length === 0) return;
            const paneIndex = dialog.requestedMuxPane.length > 0
                ? muxProbe.panes.findIndex(pane => pane.id === dialog.requestedMuxPane)
                : muxProbe.panes.findIndex(pane => pane.focused);
            const selectedIndex = paneIndex >= 0 ? paneIndex : 0;
            muxPaneBox.currentIndex = selectedIndex;
            dialog.requestedMuxPane = muxProbe.panes[selectedIndex].id;
        }
    }

    objectName: "workspacesDialog"
    modal: true
    anchors.centerIn: parent
    width: Math.min(parent.width - Kirigami.Units.largeSpacing * 2, Kirigami.Units.gridUnit * 40)
    height: Math.min(parent.height - Kirigami.Units.largeSpacing * 2, Kirigami.Units.gridUnit * 36)
    title: KI18n.i18nc("@title:window", "Workspaces")

    function openWorkspace(name: string): void {
        preferredName = name;
        open();
    }

    function refresh(name: string): void {
        records = sessionModel.workspaceEntries();
        workspaceBox.currentIndex = records.findIndex(record => record.name === name);
        if (workspaceBox.currentIndex < 0 && name.length === 0)
            workspaceBox.currentIndex = records.findIndex(record => record.kind === "recovery");
        if (workspaceBox.currentIndex < 0 && records.length > 0)
            workspaceBox.currentIndex = 0;
        updateReview();
    }

    function exists(name: string): bool {
        return records.some(record => record.name === name);
    }

    function discoverMux(): void {
        discoveredMuxPaneTarget = "";
        requestedMuxPane = "";
        if (muxProviderBox.currentValue === "zellij") muxProbe.discoverZellij();
        else muxProbe.discoverTmux();
    }

    function discoverMuxPanes(): void {
        const sessionName = muxSessionBox.currentValue ?? "";
        if (sessionName.length === 0) return;
        discoveredMuxPaneTarget = muxProviderBox.currentValue + ":" + sessionName;
        requestedMuxPane = "";
        if (muxProviderBox.currentValue === "zellij") muxProbe.discoverZellijPanes(sessionName);
        else muxProbe.discoverTmuxPanes(sessionName);
    }

    function resetPlan(): void {
        muxProbe.clearPreview();
        editingChoices = false;
        choices = [];
        selectedPane = null;
        requestedMuxPane = "";
        discoveredMuxPaneTarget = "";
        requestedMuxSession = "";
        presetRecords = [];
        planReview = ({});
        replacement.checked = false;
    }

    function customize(): void {
        presetRecords = [{id: "", label: KI18n.i18nc("@item", "Keep saved preset")}].concat(sessionModel.workspacePresets());
        selectedPane = null;
        requestedMuxSession = "";
        editingChoices = true;
        planReview = ({});
        replacement.checked = false;
        message = "";
        discoverMux();
    }

    function selectPane(row: var): void {
        if (choiceDirty) {
            message = KI18n.i18nc("@info", "Apply or discard the current pane choice first.");
            return;
        }
        selectedPane = row;
        muxProbe.clearPreview();
        requestedMuxPane = "";
        discoveredMuxPaneTarget = "";
        const choice = choices.find(item => item.key === row.key);
        skipPane.checked = choice?.skip ?? false;
        locateField.text = choice?.directory ?? "";
        presetBox.currentIndex = Math.max(0, presetRecords.findIndex(preset => preset.id === (choice?.presetId ?? "")));
        attachMux.checked = (choice?.muxSession ?? "").length > 0;
        const provider = attachMux.checked ? choice.context : "tmux";
        muxProviderBox.currentIndex = Math.max(0, muxProviderRecords.findIndex(item => item.id === provider));
        requestedMuxSession = choice?.muxSession ?? "";
        muxSessionBox.currentIndex = requestedMuxSession.length > 0
            ? selectedMuxSessions.findIndex(session => session.name === requestedMuxSession) : -1;
        discoverMux();
        message = "";
    }

    function applyChoice(): void {
        if (!selectedPane) return;
        const override = {key: selectedPane.key, skip: skipPane.checked, directory: skipPane.checked ? "" : locateField.text,
            presetId: skipPane.checked ? "" : presetBox.currentValue ?? "",
            muxProvider: skipPane.checked || !attachMux.checked ? "" : muxProviderBox.currentValue,
            muxSession: skipPane.checked || !attachMux.checked ? "" : muxSessionBox.currentValue ?? ""};
        if (!override.skip && attachMux.checked && override.muxSession.length === 0) {
            message = KI18n.i18nc("@info", "Choose a discovered tmux or Zellij session, or turn off reattachment.");
            return;
        }
        const next = choices.filter(item => item.key !== selectedPane.key);
        if (override.skip || override.directory.length || override.presetId.length || override.muxSession.length) next.push(override);
        choices = next;
        selectedPane = null;
        requestedMuxSession = "";
        muxProbe.clearPreview();
        message = "";
    }

    function cancelImport(): void {
        importing = false;
        importTarget = "";
        importSource = "";
        importedReview = ({});
        replacement.checked = false;
    }

    function updateReview(): void {
        cancelImport();
        resetPlan();
        review = workspaceBox.currentIndex >= 0 ? sessionModel.reviewWorkspace(selectedName) : ({});
        replacement.checked = false;
        deleting = false;
    }

    onAboutToShow: {
        saveName.clear();
        message = "";
        refresh(preferredName);
    }
    onClosed: {
        cancelImport();
        resetPlan();
        muxProbe.cancel();
        exportName = "";
        exportRevision = "";
        records = [];
        review = ({});
        saveName.clear();
        replacement.checked = false;
        deleting = false;
    }

    Dialogs.FileDialog {
        id: importPicker
        title: KI18n.i18nc("@title:window", "Review Portable Workspace")
        fileMode: Dialogs.FileDialog.OpenFile
        nameFilters: [KI18n.i18nc("@item:inlistbox", "Workspace JSON files (*.json)")]
        onAccepted: {
            dialog.resetPlan();
            dialog.importing = true;
            dialog.importSource = selectedFile;
            dialog.importedReview = dialog.sessionModel.reviewWorkspaceImport(dialog.importTarget, dialog.importSource);
            replacement.checked = false;
            dialog.message = dialog.importedReview.valid ? KI18n.i18nc("@info", "Review the portable layout. Importing only saves it; no shells will be opened.")
                : KI18n.i18nc("@info", "The portable workspace is invalid or the destination cannot be used.");
        }
    }
    Dialogs.FileDialog {
        id: exportPicker
        title: KI18n.i18nc("@title:window", "Export Saved Workspace")
        fileMode: Dialogs.FileDialog.SaveFile
        defaultSuffix: "json"
        nameFilters: [KI18n.i18nc("@item:inlistbox", "Workspace JSON files (*.json)")]
        onAccepted: dialog.message = dialog.sessionModel.exportWorkspace(dialog.exportName, dialog.exportRevision, selectedFile)
            ? KI18n.i18nc("@info", "Workspace exported. It contains paths, titles and profile references, not process history.")
            : KI18n.i18nc("@info", "Export failed. Review the saved workspace and choose a writable external destination.")
    }
    Dialogs.FileDialog {
        id: workspaceSetImportPicker
        title: KI18n.i18nc("@title:window", "Review Portable Multi-window Template")
        fileMode: Dialogs.FileDialog.OpenFile
        nameFilters: [KI18n.i18nc("@item:inlistbox", "kwiNG workspace set JSON files (*.json)")]
        onAccepted: {
            workspaceSetDialog.importingSet = true;
            workspaceSetDialog.importSetSource = selectedFile;
            workspaceSetDialog.importSetTarget = setName.text.trim();
            workspaceSetDialog.setReview = dialog.windowManager.reviewWorkspaceSetImport(
                workspaceSetDialog.importSetTarget, workspaceSetDialog.importSetSource);
            setReplacement.checked = false;
            workspaceSetDialog.setMessage = workspaceSetDialog.setReview.valid
                ? KI18n.i18nc("@info", "Review every window and pane. Import saves the template only; it will not open shells.")
                : KI18n.i18nc("@info", "The template is invalid or its destination name cannot be used.");
        }
    }
    Dialogs.FileDialog {
        id: workspaceSetExportPicker
        title: KI18n.i18nc("@title:window", "Export Portable Multi-window Template")
        fileMode: Dialogs.FileDialog.SaveFile
        defaultSuffix: "json"
        nameFilters: [KI18n.i18nc("@item:inlistbox", "kwiNG workspace set JSON files (*.json)")]
        onAccepted: workspaceSetDialog.setMessage = dialog.windowManager.exportWorkspaceSet(
            workspaceSetDialog.exportSetName, workspaceSetDialog.exportSetRevision, selectedFile)
            ? KI18n.i18nc("@info", "Portable template exported without screen positions or window state.")
            : KI18n.i18nc("@info", "Export failed. Review the saved set and choose a writable destination outside kwiNG data.")
    }

    Controls.Dialog {
        id: workspaceSetDialog
        objectName: "workspaceSetDialog"
        parent: Controls.Overlay.overlay
        modal: true
        anchors.centerIn: parent
        width: Math.min(parent.width - Kirigami.Units.largeSpacing * 2, Kirigami.Units.gridUnit * 42)
        height: Math.min(parent.height - Kirigami.Units.largeSpacing * 2, Kirigami.Units.gridUnit * 32)
        title: KI18n.i18nc("@title:window", "Multi-window Workspace Sets")
        property var setRecords: []
        property var setReview: ({})
        property string setMessage: ""
        property bool confirmingRemoval: false
        property bool importingSet: false
        property string importSetTarget: ""
        property url importSetSource: ""
        property string exportSetName: ""
        property string exportSetRevision: ""
        property var livePanePreviews: ({})
        readonly property string selectedSetName: setBox.currentIndex >= 0 ? setRecords[setBox.currentIndex]?.name ?? "" : ""
        readonly property bool selectedSetIsRecovery: setBox.currentIndex >= 0 && setRecords[setBox.currentIndex]?.kind === "recovery"
        readonly property bool selectedSetIsLive: setBox.currentIndex >= 0 && setRecords[setBox.currentIndex]?.kind === "live"
        readonly property bool selectedSetIsSaved: setBox.currentIndex >= 0 && setRecords[setBox.currentIndex]?.kind === "saved"
        readonly property bool selectedSetHasRunningGroup: setBox.currentIndex >= 0 && setRecords[setBox.currentIndex]?.running === true
        readonly property string saveRevision: {
            const targetName = setName.text.trim();
            const record = setRecords.find(item => item.name === targetName && item.kind === "saved");
            return record?.revision ?? "";
        }

        function refreshSets(name: string): void {
            setRecords = dialog.windowManager.workspaceSetEntries();
            setBox.currentIndex = setRecords.findIndex(record => record.name === name);
            if (setBox.currentIndex < 0 && setRecords.length > 0) setBox.currentIndex = 0;
            updateSetReview();
        }
        function updateSetReview(): void {
            cancelSetImport();
            setReview = selectedSetName.length > 0 ? dialog.windowManager.reviewWorkspaceSet(selectedSetName) : ({});
            livePanePreviews = ({});
            confirmingRemoval = false;
            setReplacement.checked = false;
        }
        function cancelSetImport(): void {
            importingSet = false;
            importSetTarget = "";
            importSetSource = "";
            setReplacement.checked = false;
        }
        function reviewRows(): var {
            const rows = [];
            for (const window of setReview.windows ?? []) {
                rows.push({title: KI18n.i18nc("@item", "Window %1 · %2 · %3 × %4", window.index, window.state,
                    window.width, window.height), description: KI18n.i18nc("@info", "Saved position: %1, %2", window.x, window.y), issue: "", paneId: ""});
                for (const pane of window.review.panes ?? [])
                    rows.push({title: pane.title, description: pane.description, issue: pane.issue, paneId: pane.paneId ?? ""});
            }
            return rows;
        }
        function toggleLivePanePreview(paneId: string): void {
            const previews = Object.assign({}, livePanePreviews);
            if (Object.prototype.hasOwnProperty.call(previews, paneId)) {
                delete previews[paneId];
                livePanePreviews = previews;
                return;
            }
            const result = dialog.windowManager.previewLiveWorkspacePane(selectedSetName, setReview.revision, paneId, true);
            if (!result.valid) {
                setMessage = KI18n.i18nc("@info", "Preview is unavailable because the workspace or pane changed, or the pane is private or in an alternate screen.");
                return;
            }
            const onlyPreview = {};
            onlyPreview[paneId] = result.text;
            livePanePreviews = onlyPreview;
        }
        onAboutToShow: {
            setName.clear();
            setMessage = "";
            refreshSets("");
        }
        onClosed: {
            cancelSetImport();
            setReview = ({});
            livePanePreviews = ({});
            setRecords = [];
            setMessage = "";
            confirmingRemoval = false;
            setReplacement.checked = false;
        }

        contentItem: ColumnLayout {
            spacing: Kirigami.Units.smallSpacing
            Controls.Label {
                Layout.fillWidth: true
                text: workspaceSetDialog.importingSet
                    ? KI18n.i18nc("@info", "Portable templates contain window, tab and pane layouts with directory and profile references. Screen placement and running process state are not shared.")
                    : workspaceSetDialog.selectedSetIsLive
                    ? KI18n.i18nc("@info", "These windows and terminal processes are still running in the background. Switch to them to continue the same sessions. You can preview up to 8,192 characters of recent output from one non-private pane at a time; output may contain sensitive text.")
                    : workspaceSetDialog.selectedSetHasRunningGroup
                    ? KI18n.i18nc("@info", "This saved set has a running workspace group. Switch to it to reveal the same terminal sessions, or open new windows from the saved layout.")
                    : workspaceSetDialog.selectedSetIsRecovery
                    ? KI18n.i18nc("@info", "This multi-window checkpoint came from an uncleanly closed application. Review every pane before restoring fresh local shells; commands, processes, terminal output, private panes and remote sessions are never restored.")
                    : KI18n.i18nc("@info", "Save all open regular terminal windows as a named set. Review each tab and pane before restoring; restore opens new windows with fresh local shells and never replays commands, process state, terminal output or remote sessions. The quick terminal is excluded. Window placement depends on desktop compositor support.")
                wrapMode: Text.WordWrap
            }
            RowLayout {
                Layout.fillWidth: true
                Controls.TextField {
                    id: setName
                    Layout.fillWidth: true
                    maximumLength: 100
                    placeholderText: KI18n.i18nc("@info:placeholder", "Name all open windows")
                    Accessible.name: KI18n.i18nc("@info:accessibility", "Multi-window workspace set name")
                }
                Controls.Button {
                    text: workspaceSetDialog.saveRevision.length > 0
                        ? KI18n.i18nc("@action:button", "Replace All Windows") : KI18n.i18nc("@action:button", "Save All Windows")
                    enabled: setName.text.trim().length > 0
                    onClicked: {
                        const name = setName.text.trim();
                        const ok = dialog.windowManager.saveWorkspaceSet(name, workspaceSetDialog.saveRevision);
                        setMessage = ok ? KI18n.i18nc("@info", "Multi-window workspace set saved.")
                            : KI18n.i18nc("@info", "Save failed. Private panes are excluded; close or unmark them, then retry.");
                        if (ok) refreshSets(name);
                    }
                }
            }
            RowLayout {
                Layout.fillWidth: true
                Controls.Button {
                    objectName: "exportWorkspaceSet"
                    text: KI18n.i18nc("@action:button", "Export Template…")
                    visible: !workspaceSetDialog.importingSet && workspaceSetDialog.selectedSetIsSaved
                    enabled: !!workspaceSetDialog.setReview.valid
                    onClicked: {
                        workspaceSetDialog.exportSetName = workspaceSetDialog.selectedSetName;
                        workspaceSetDialog.exportSetRevision = workspaceSetDialog.setReview.revision;
                        workspaceSetExportPicker.open();
                    }
                }
                Controls.Button {
                    objectName: "importWorkspaceSet"
                    text: KI18n.i18nc("@action:button", "Import Template…")
                    visible: !workspaceSetDialog.importingSet
                    enabled: setName.text.trim().length > 0
                    onClicked: workspaceSetImportPicker.open()
                }
                Controls.Button {
                    text: KI18n.i18nc("@action:button", "Cancel Import")
                    visible: workspaceSetDialog.importingSet
                    onClicked: {
                        workspaceSetDialog.cancelSetImport();
                        workspaceSetDialog.updateSetReview();
                        workspaceSetDialog.setMessage = "";
                    }
                }
            }
            RowLayout {
                Layout.fillWidth: true
                Controls.ComboBox {
                    id: setBox
                    enabled: !workspaceSetDialog.importingSet
                    Layout.fillWidth: true
                    model: workspaceSetDialog.setRecords
                    textRole: "label"
                    displayText: currentIndex < 0 ? KI18n.i18nc("@info:placeholder", "No workspaces") : currentText
                    Accessible.name: KI18n.i18nc("@info:accessibility", "Saved multi-window workspace set")
                    onActivated: {
                        setName.text = workspaceSetDialog.selectedSetIsSaved ? workspaceSetDialog.selectedSetName : "";
                        workspaceSetDialog.updateSetReview();
                    }
                }
                Controls.Button {
                    text: KI18n.i18nc("@action:button", "Refresh")
                    enabled: !workspaceSetDialog.importingSet
                    onClicked: workspaceSetDialog.refreshSets(workspaceSetDialog.selectedSetName)
                }
                Controls.Button {
                    visible: !workspaceSetDialog.selectedSetIsLive && !workspaceSetDialog.importingSet
                    text: workspaceSetDialog.confirmingRemoval
                        ? (workspaceSetDialog.selectedSetIsRecovery ? KI18n.i18nc("@action:button", "Confirm Discard")
                           : KI18n.i18nc("@action:button", "Confirm Removal"))
                        : (workspaceSetDialog.selectedSetIsRecovery ? KI18n.i18nc("@action:button", "Discard Recovery")
                           : KI18n.i18nc("@action:button", "Remove Set"))
                    enabled: !!workspaceSetDialog.setReview.valid && !workspaceSetDialog.selectedSetIsLive
                    onClicked: {
                        if (!workspaceSetDialog.confirmingRemoval) {
                            workspaceSetDialog.confirmingRemoval = true;
                            return;
                        }
                        const ok = dialog.windowManager.removeWorkspaceSet(workspaceSetDialog.selectedSetName,
                            workspaceSetDialog.setReview.revision);
                        workspaceSetDialog.setMessage = ok ? KI18n.i18nc("@info", "Workspace set removed.")
                            : KI18n.i18nc("@info", "The workspace set changed or could not be removed.");
                        workspaceSetDialog.refreshSets("");
                    }
                }
            }
            Controls.Label {
                Layout.fillWidth: true
                visible: !!workspaceSetDialog.setReview.valid
                text: visible ? KI18n.i18nc("@info", "Review: %1 windows, %2 tabs, %3 panes", workspaceSetDialog.setReview.windows.length,
                    workspaceSetDialog.setReview.tabs, workspaceSetDialog.setReview.panes) : ""
                wrapMode: Text.WordWrap
            }
            Controls.ScrollView {
                Layout.fillWidth: true
                Layout.fillHeight: true
                contentWidth: availableWidth
                ListView {
                    clip: true
                    model: workspaceSetDialog.setReview.valid ? workspaceSetDialog.reviewRows() : []
                    delegate: Controls.ItemDelegate {
                        required property var modelData
                        width: ListView.view.width
                        text: modelData.title
                        Accessible.description: modelData.description + (modelData.issue.length ? " " + modelData.issue : "")
                        contentItem: ColumnLayout {
                            Controls.Label { Layout.fillWidth: true; text: modelData.title; font.bold: true; wrapMode: Text.WordWrap }
                            Controls.Label { Layout.fillWidth: true; text: modelData.description; wrapMode: Text.WrapAnywhere }
                            Controls.Label {
                                Layout.fillWidth: true
                                visible: modelData.issue.length > 0
                                text: modelData.issue
                                color: Kirigami.Theme.negativeTextColor
                                wrapMode: Text.WordWrap
                            }
                            Controls.Button {
                                objectName: "previewLiveWorkspacePane"
                                visible: workspaceSetDialog.selectedSetIsLive && modelData.paneId.length > 0
                                text: workspaceSetDialog.livePanePreviews[modelData.paneId] !== undefined
                                    ? KI18n.i18nc("@action:button", "Hide Recent Output")
                                    : KI18n.i18nc("@action:button", "Preview Recent Output…")
                                Accessible.description: KI18n.i18nc("@info", "Reads up to 8,192 characters of recent retained text from this pane. The text may contain sensitive information; it is not copied or saved.")
                                onClicked: workspaceSetDialog.toggleLivePanePreview(modelData.paneId)
                            }
                            Controls.TextArea {
                                objectName: "liveWorkspaceOutputPreview"
                                Layout.fillWidth: true
                                Layout.preferredHeight: 120
                                visible: workspaceSetDialog.livePanePreviews[modelData.paneId] !== undefined
                                readOnly: true
                                selectByMouse: true
                                wrapMode: TextEdit.Wrap
                                textFormat: Text.PlainText
                                text: visible ? workspaceSetDialog.livePanePreviews[modelData.paneId] : ""
                                Accessible.name: KI18n.i18nc("@info:accessibility", "Recent pane output preview")
                            }
                        }
                    }
                }
            }
            Controls.CheckBox {
                id: setReplacement
                Layout.fillWidth: true
                visible: workspaceSetDialog.importingSet ? !!workspaceSetDialog.setReview.exists
                    : !!workspaceSetDialog.setReview.needsReplacement
                        && !workspaceSetDialog.selectedSetIsLive && !workspaceSetDialog.selectedSetHasRunningGroup
                text: workspaceSetDialog.importingSet ? KI18n.i18nc("@option:check", "Replace the existing saved set")
                    : KI18n.i18nc("@option:check", "Use Home and the default profile for unavailable panes")
                Accessible.description: KI18n.i18nc("@info", "Restored windows will start fresh local shells.")
            }
            Controls.Label {
                Layout.fillWidth: true
                visible: workspaceSetDialog.setMessage.length > 0
                text: workspaceSetDialog.setMessage
                textFormat: Text.PlainText
                wrapMode: Text.WordWrap
                Accessible.role: Accessible.StatusBar
            }
        }
        footer: Controls.DialogButtonBox {
            Controls.Button {
                visible: !workspaceSetDialog.importingSet
                    && (workspaceSetDialog.selectedSetIsLive || workspaceSetDialog.selectedSetIsSaved)
                text: workspaceSetDialog.selectedSetIsLive
                    ? KI18n.i18nc("@action:button", "Switch to Running Workspace")
                    : KI18n.i18nc("@action:button", "Switch Workspace")
                Controls.DialogButtonBox.buttonRole: Controls.DialogButtonBox.ActionRole
                enabled: !!workspaceSetDialog.setReview.valid
                    && (workspaceSetDialog.selectedSetIsLive || workspaceSetDialog.selectedSetHasRunningGroup
                        || !workspaceSetDialog.setReview.needsReplacement || setReplacement.checked)
                onClicked: {
                    const ok = dialog.windowManager.switchWorkspaceSet(workspaceSetDialog.selectedSetName,
                        workspaceSetDialog.setReview.revision, setReplacement.checked);
                    workspaceSetDialog.setMessage = ok
                        ? KI18n.i18nc("@info", "Workspace switched. Its existing terminal sessions are still running.")
                        : KI18n.i18nc("@info", "Switch failed or the workspace changed. Review it again.");
                    if (ok) workspaceSetDialog.close();
                }
            }
            Controls.Button {
                visible: workspaceSetDialog.importingSet || !workspaceSetDialog.selectedSetIsLive
                text: workspaceSetDialog.importingSet ? KI18n.i18nc("@action:button", "Import Template")
                    : workspaceSetDialog.selectedSetIsRecovery
                    ? KI18n.i18nc("@action:button", "Restore Recovered Windows")
                    : KI18n.i18nc("@action:button", "Open New Windows")
                Controls.DialogButtonBox.buttonRole: Controls.DialogButtonBox.ActionRole
                enabled: !!workspaceSetDialog.setReview.valid && (workspaceSetDialog.importingSet
                    ? (!workspaceSetDialog.setReview.exists || setReplacement.checked)
                    : (!workspaceSetDialog.setReview.needsReplacement || setReplacement.checked))
                onClicked: {
                    if (workspaceSetDialog.importingSet) {
                        const ok = dialog.windowManager.importWorkspaceSet(workspaceSetDialog.importSetTarget,
                            workspaceSetDialog.importSetSource, workspaceSetDialog.setReview.revision, setReplacement.checked);
                        const name = workspaceSetDialog.importSetTarget;
                        workspaceSetDialog.cancelSetImport();
                        workspaceSetDialog.refreshSets(ok ? name : workspaceSetDialog.selectedSetName);
                        workspaceSetDialog.setMessage = ok
                            ? KI18n.i18nc("@info", "Template imported. Review it separately before opening fresh shells.")
                            : KI18n.i18nc("@info", "Import failed or the source/destination changed. Review it again.");
                        return;
                    }
                    const ok = dialog.windowManager.restoreWorkspaceSet(workspaceSetDialog.selectedSetName,
                        workspaceSetDialog.setReview.revision, setReplacement.checked);
                    workspaceSetDialog.setMessage = ok
                        ? (workspaceSetDialog.selectedSetIsRecovery ? KI18n.i18nc("@info", "Recovered workspace windows opened.")
                           : KI18n.i18nc("@info", "Fresh workspace windows opened."))
                        : KI18n.i18nc("@info", "Restore failed or the saved set changed. Review it again.");
                    if (ok) workspaceSetDialog.close();
                }
            }
            Controls.Button {
                text: KI18n.i18nc("@action:button", "Close")
                Controls.DialogButtonBox.buttonRole: Controls.DialogButtonBox.RejectRole
            }
        }
    }

    contentItem: ColumnLayout {
        spacing: Kirigami.Units.smallSpacing

        Controls.Label {
            Layout.fillWidth: true
            text: dialog.selectedIsRecovery
                ? KI18n.i18nc("@info", "This checkpoint came from an uncleanly closed window. Review every pane before opening fresh local shells; running processes, commands, terminal output and remote sessions are never restored.")
                : KI18n.i18nc("@info", "Save tab titles, split shapes, directories and presets. A reviewed pane choice can attach to an existing local tmux or Zellij session; all other panes start fresh local shells.")
            wrapMode: Text.WordWrap
        }

        Controls.Button {
            Layout.fillWidth: true
            objectName: "manageWorkspaceSets"
            text: KI18n.i18nc("@action:button", "Manage Multi-window Sets…")
            Accessible.name: KI18n.i18nc("@action:button", "Manage multi-window workspace sets")
            onClicked: workspaceSetDialog.open()
        }

        RowLayout {
            Layout.fillWidth: true
            Controls.TextField {
                id: saveName
                enabled: !dialog.importing
                Layout.fillWidth: true
                maximumLength: 100
                placeholderText: KI18n.i18nc("@info:placeholder", "Name this window's layout")
                Accessible.name: KI18n.i18nc("@info:accessibility", "Workspace name")
            }
            Controls.Button {
                text: dialog.exists(saveName.text.trim()) ? KI18n.i18nc("@action:button", "Replace Workspace") : KI18n.i18nc("@action:button", "Save Workspace")
                enabled: !dialog.importing && saveName.text.trim().length > 0 && dialog.sessionModel.count > 0
                onClicked: {
                    const name = saveName.text.trim();
                    if (dialog.sessionModel.hasPrivatePanes()) {
                        dialog.message = KI18n.i18nc("@info", "Private panes are not saved in workspaces. Close or unmark them first.");
                        return;
                    }
                    const ok = dialog.sessionModel.saveWorkspace(name);
                    dialog.message = ok ? KI18n.i18nc("@info", "Workspace saved.") : KI18n.i18nc("@info", "Could not save the workspace.");
                    if (ok)
                        dialog.refresh(name);
                }
            }
        }

        RowLayout {
            Layout.fillWidth: true
            Controls.ComboBox {
                id: workspaceBox
                enabled: !dialog.importing
                objectName: "workspaceChooser"
                Layout.fillWidth: true
                model: dialog.records
                textRole: "label"
                displayText: currentIndex < 0 ? KI18n.i18nc("@info:placeholder", "No saved workspaces") : currentText
                Accessible.name: KI18n.i18nc("@info:accessibility", "Saved workspace")
                onActivated: {
                    dialog.message = "";
                    dialog.updateReview();
                }
            }
            Controls.Button {
                text: KI18n.i18nc("@action:button", "Refresh")
                enabled: !dialog.importing
                onClicked: dialog.refresh(dialog.selectedName)
            }
            Controls.Button {
                text: dialog.deleting ? KI18n.i18nc("@action:button", "Confirm Removal")
                    : dialog.selectedIsRecovery ? KI18n.i18nc("@action:button", "Discard Recovery") : KI18n.i18nc("@action:button", "Remove")
                enabled: !dialog.importing && dialog.selectedName.length > 0 && !!dialog.review.valid
                onClicked: {
                    if (!dialog.deleting) {
                        dialog.deleting = true;
                        return;
                    }
                    const ok = dialog.sessionModel.removeWorkspace(dialog.selectedName, dialog.review.revision);
                    dialog.message = ok ? KI18n.i18nc("@info", "Workspace removed.") : KI18n.i18nc("@info", "The workspace changed or could not be removed.");
                    dialog.refresh("");
                }
            }
        }

        RowLayout {
            Layout.fillWidth: true
            Controls.Button {
                text: KI18n.i18nc("@action:button", "Export Selected…")
                enabled: !dialog.importing && !!dialog.review.valid
                onClicked: {
                    dialog.exportName = dialog.selectedName;
                    dialog.exportRevision = dialog.review.revision;
                    exportPicker.open();
                }
            }
            Controls.Button {
                text: KI18n.i18nc("@action:button", "Import Using Name Above…")
                enabled: !dialog.importing && saveName.text.trim().length > 0
                onClicked: {
                    dialog.importTarget = saveName.text.trim();
                    importPicker.open();
                }
            }
            Controls.Button {
                visible: dialog.importing
                text: KI18n.i18nc("@action:button", "Cancel Import")
                onClicked: {
                    dialog.cancelImport();
                    dialog.message = "";
                }
            }
        }
        Controls.Label {
            visible: !!dialog.activeReview.valid
            Layout.fillWidth: true
            text: visible ? (dialog.importing ? KI18n.i18nc("@info", "Import as %1: %2 tabs, %3 panes", dialog.importTarget, dialog.activeReview.tabs, dialog.activeReview.panes.length)
                : dialog.planReady && dialog.activeReview.muxAttachments > 0
                    ? KI18n.i18nc("@info", "Reviewed plan: %1 tabs, %2 panes, %3 multiplexer attachments", dialog.activeReview.tabs, dialog.activeReview.panes.length, dialog.activeReview.muxAttachments)
                : dialog.planReady ? KI18n.i18nc("@info", "Reviewed plan: %1 tabs, %2 panes", dialog.activeReview.tabs, dialog.activeReview.panes.length)
                : KI18n.i18nc("@info", "Preview: %1 tabs, %2 panes", dialog.activeReview.tabs, dialog.activeReview.panes.length)) : ""
            textFormat: Text.PlainText
            wrapMode: Text.WordWrap
        }

        Controls.ScrollView {
            Layout.fillWidth: true
            Layout.fillHeight: true
            contentWidth: availableWidth

            ListView {
                clip: true
                model: dialog.activeReview.panes ?? []
                delegate: Controls.ItemDelegate {
                    id: row
                    required property var modelData
                    width: ListView.view.width
                    text: modelData.title
                    highlighted: dialog.editingChoices && dialog.selectedPane?.key === modelData.key
                    Accessible.selected: highlighted
                    onClicked: if (dialog.editingChoices) dialog.selectPane(modelData)
                    Accessible.description: modelData.description + " " + modelData.issue
                    Dialogs.FileDialog {
        id: importPicker
        title: KI18n.i18nc("@title:window", "Review Portable Workspace")
        fileMode: Dialogs.FileDialog.OpenFile
        nameFilters: [KI18n.i18nc("@item:inlistbox", "Workspace JSON files (*.json)")]
        onAccepted: {
            dialog.resetPlan();
            dialog.importing = true;
            dialog.importSource = selectedFile;
            dialog.importedReview = dialog.sessionModel.reviewWorkspaceImport(dialog.importTarget, dialog.importSource);
            replacement.checked = false;
            dialog.message = dialog.importedReview.valid ? KI18n.i18nc("@info", "Review the portable layout. Importing only saves it; no shells will be opened.")
                : KI18n.i18nc("@info", "The portable workspace is invalid or the destination cannot be used.");
        }
    }
    Dialogs.FileDialog {
        id: exportPicker
        title: KI18n.i18nc("@title:window", "Export Saved Workspace")
        fileMode: Dialogs.FileDialog.SaveFile
        defaultSuffix: "json"
        nameFilters: [KI18n.i18nc("@item:inlistbox", "Workspace JSON files (*.json)")]
        onAccepted: dialog.message = dialog.sessionModel.exportWorkspace(dialog.exportName, dialog.exportRevision, selectedFile)
            ? KI18n.i18nc("@info", "Workspace exported. It contains paths, titles and profile references, not process history.")
            : KI18n.i18nc("@info", "Export failed. Review the saved workspace and choose a writable external destination.")
    }

    contentItem: ColumnLayout {
                        Controls.Label {
                            Layout.fillWidth: true
                            text: row.modelData.title
                            font.bold: true
                            textFormat: Text.PlainText
                        }
                        Controls.Label {
                            Layout.fillWidth: true
                            text: row.modelData.description
                            wrapMode: Text.WrapAnywhere
                            textFormat: Text.PlainText
                        }
                        Controls.Label {
                            Layout.fillWidth: true
                            visible: dialog.editingChoices && dialog.choices.some(choice => choice.key === row.modelData.key)
                            text: dialog.choices.find(choice => choice.key === row.modelData.key)?.skip
                                ? KI18n.i18nc("@info", "Skip this pane") : KI18n.i18nc("@info", "Custom directory or preset selected")
                            color: Kirigami.Theme.positiveTextColor
                        }
                        Controls.Label {
                            Layout.fillWidth: true
                            visible: row.modelData.issue.length > 0
                            text: row.modelData.issue
                            color: Kirigami.Theme.negativeTextColor
                            wrapMode: Text.WordWrap
                            textFormat: Text.PlainText
                        }
                    }
                }
            }
        }

        RowLayout {
            Layout.fillWidth: true
            visible: !dialog.importing && !!dialog.review.valid
            Controls.Button {
                text: dialog.choices.length > 0 ? KI18n.i18nc("@action:button", "Edit Pane Choices") : KI18n.i18nc("@action:button", "Customize Panes…")
                visible: !dialog.editingChoices
                onClicked: dialog.customize()
            }
            Controls.Button {
                text: KI18n.i18nc("@action:button", "Clear Choices")
                visible: dialog.editingChoices || dialog.planReady
                onClicked: dialog.resetPlan()
            }
            Item { Layout.fillWidth: true }
            Controls.Button {
                visible: dialog.editingChoices
                enabled: !dialog.choiceDirty
                text: KI18n.i18nc("@action:button", "Review Planned Layout")
                onClicked: {
                    const result = dialog.sessionModel.reviewWorkspacePlan(dialog.selectedName, dialog.review.revision, dialog.choices);
                    if (result.valid) {
                        dialog.planReview = result;
                        dialog.editingChoices = false;
                        dialog.selectedPane = null;
                        dialog.message = "";
                        replacement.checked = false;
                    } else {
                        dialog.message = KI18n.i18nc("@info", "Plan invalid: check directories and presets, and keep at least one pane.");
                    }
                }
            }
        }
        Controls.Label {
            visible: dialog.editingChoices && !dialog.selectedPane
            Layout.fillWidth: true
            wrapMode: Text.WordWrap
            text: KI18n.i18nc("@info", "Select a pane above to locate a directory, choose a different preset, or skip it. Empty fields keep saved values.")
        }
        ColumnLayout {
            visible: dialog.editingChoices && !!dialog.selectedPane
            Layout.fillWidth: true
            Controls.CheckBox {
                id: skipPane
                text: KI18n.i18nc("@option:check", "Skip this pane")
            }
            RowLayout {
                Layout.fillWidth: true
                Controls.TextField {
                    id: locateField
                    Layout.fillWidth: true
                    enabled: !skipPane.checked && !attachMux.checked
                    placeholderText: dialog.selectedPane?.directory || KI18n.i18nc("@info:placeholder", "Absolute replacement directory")
                    Accessible.name: KI18n.i18nc("@info:accessibility", "Replacement directory")
                }
                Controls.ComboBox {
                    id: presetBox
                    Layout.fillWidth: true
                    enabled: !skipPane.checked
                    model: dialog.presetRecords
                    textRole: "label"
                    valueRole: "id"
                    Accessible.name: KI18n.i18nc("@info:accessibility", "Replacement preset")
                }
            }
            RowLayout {
                Layout.fillWidth: true
                Controls.CheckBox {
                    id: attachMux
                    objectName: "attachMuxToWorkspace"
                    enabled: !skipPane.checked
                    text: KI18n.i18nc("@option:check", "Attach existing local multiplexer session")
                }
                Controls.ComboBox {
                    id: muxProviderBox
                    objectName: "workspaceMuxProvider"
                    enabled: attachMux.checked && !skipPane.checked
                    model: dialog.muxProviderRecords
                    textRole: "label"
                    valueRole: "id"
                    Accessible.name: KI18n.i18nc("@info:accessibility", "Local multiplexer")
                    onActivated: {
                        muxProbe.clearPreview();
                        dialog.requestedMuxSession = "";
                        dialog.requestedMuxPane = "";
                        dialog.discoveredMuxPaneTarget = "";
                        muxSessionBox.currentIndex = -1;
                        dialog.discoverMux();
                    }
                }
                Controls.ComboBox {
                    id: muxSessionBox
                    objectName: "workspaceMuxSession"
                    Layout.fillWidth: true
                    enabled: attachMux.checked && !skipPane.checked && !muxProbe.busy
                    model: dialog.selectedMuxSessions
                    textRole: "label"
                    valueRole: "name"
                    Accessible.name: KI18n.i18nc("@info:accessibility", "Discovered local multiplexer session")
                    onActivated: {
                        dialog.requestedMuxSession = currentValue ?? "";
                        dialog.discoveredMuxPaneTarget = "";
                        dialog.requestedMuxPane = "";
                        dialog.discoverMuxPanes();
                    }
                }
                Controls.Button {
                    objectName: "discoverWorkspaceMux"
                    text: muxProbe.busy ? KI18n.i18nc("@action:button", "Discovering…") : KI18n.i18nc("@action:button", "Discover")
                    enabled: !muxProbe.busy
                    onClicked: dialog.discoverMux()
                }
            }
            Controls.Label {
                Layout.fillWidth: true
                visible: attachMux.checked
                text: muxProbe.message.length > 0 ? muxProbe.message
                    : muxProviderBox.currentValue === "zellij"
                    ? KI18n.i18nc("@info", "Running Zellij sessions keep their panes and processes. Exited sessions restore their layout; commands stay behind Zellij's Enter confirmation. kwiNG checks that the session exists before opening any workspace panes.")
                    : KI18n.i18nc("@info", "The tmux session keeps its existing panes and processes. kwiNG checks that it still exists before opening any workspace panes.")
                wrapMode: Text.WordWrap
                textFormat: Text.PlainText
            }
            Controls.ComboBox {
                id: muxPaneBox
                objectName: "workspaceMuxPane"
                Layout.fillWidth: true
                visible: attachMux.checked && !!dialog.selectedMuxRecord && muxProbe.panes.length > 0
                enabled: !muxProbe.busy
                model: muxProbe.panes
                textRole: "label"
                valueRole: "id"
                Accessible.name: KI18n.i18nc("@info:accessibility", "Preview pane in selected multiplexer session")
                onActivated: {
                    dialog.requestedMuxPane = currentValue ?? "";
                    muxProbe.clearPreview();
                }
            }
            Controls.Label {
                Layout.fillWidth: true
                visible: attachMux.checked && !!dialog.selectedMuxRecord && !muxProbe.busy
                    && dialog.discoveredMuxPaneTarget === (muxProviderBox.currentValue + ":" + muxSessionBox.currentValue)
                    && muxProbe.panes.length === 0 && muxProbe.message.length > 0
                text: muxProbe.message
                wrapMode: Text.WordWrap
            }
            RowLayout {
                Layout.fillWidth: true
                visible: attachMux.checked
                Controls.Button {
                    objectName: "previewWorkspaceMuxSession"
                    visible: !!dialog.selectedMuxRecord && !!dialog.selectedMuxPaneRecord
                        && (muxProviderBox.currentValue !== "zellij" || !dialog.selectedMuxRecord.exited)
                    enabled: !muxProbe.busy
                    text: muxProbe.previewReady ? KI18n.i18nc("@action:button", "Hide Session Preview")
                        : muxProbe.busy ? KI18n.i18nc("@action:button", "Reading Session…")
                        : KI18n.i18nc("@action:button", "Preview Session Output…")
                    Accessible.description: KI18n.i18nc("@info", "Reads up to 16 KiB from the selected live multiplexer pane. It may contain sensitive text and is kept in memory only.")
                    onClicked: {
                        if (muxProbe.previewReady) muxProbe.clearPreview();
                        else if (muxProviderBox.currentValue === "zellij") muxProbe.previewZellijPane(muxSessionBox.currentValue, muxPaneBox.currentValue);
                        else muxProbe.previewTmuxPane(muxSessionBox.currentValue, muxPaneBox.currentValue);
                    }
                }
                Controls.Button {
                    objectName: "followWorkspaceMuxPane"
                    visible: !!dialog.selectedMuxRecord && !!dialog.selectedMuxPaneRecord
                        && (muxProviderBox.currentValue !== "zellij" || !dialog.selectedMuxRecord.exited)
                    enabled: !muxProbe.busy
                    text: muxProbe.previewLive ? KI18n.i18nc("@action:button", "Stop Following Pane")
                        : KI18n.i18nc("@action:button", "Follow Pane")
                    Accessible.description: KI18n.i18nc("@info", "Refreshes a bounded read-only snapshot of the selected pane every half second. Output stays in memory and may contain sensitive text.")
                    onClicked: muxProbe.setPreviewLive(!muxProbe.previewLive, muxProviderBox.currentValue,
                                                       muxSessionBox.currentValue, muxPaneBox.currentValue)
                }
                Controls.Label {
                    Layout.fillWidth: true
                    visible: muxProviderBox.currentValue === "zellij" && !!(dialog.selectedMuxRecord && dialog.selectedMuxRecord.exited)
                    text: KI18n.i18nc("@info", "Exited sessions can be resurrected; their saved screen output is not previewed. Commands remain behind Zellij's Enter confirmation.")
                    wrapMode: Text.WordWrap
                }
            }
            Controls.TextArea {
                objectName: "workspaceMultiplexerSessionPreview"
                Layout.fillWidth: true
                Layout.preferredHeight: 150
                visible: muxProbe.previewReady
                readOnly: true
                selectByMouse: true
                wrapMode: TextEdit.Wrap
                textFormat: Text.PlainText
                text: muxProbe.previewText
                Accessible.name: KI18n.i18nc("@info:accessibility", "Selected multiplexer pane output preview")
            }
            RowLayout {
                Layout.fillWidth: true
                Item { Layout.fillWidth: true }
                Controls.Button {
                    text: KI18n.i18nc("@action:button", "Discard Choice Changes")
                    onClicked: { dialog.selectedPane = null; dialog.message = ""; }
                }
                Controls.Button {
                    text: KI18n.i18nc("@action:button", "Apply Pane Choice")
                    enabled: !attachMux.checked || skipPane.checked || muxSessionBox.currentIndex >= 0
                    onClicked: dialog.applyChoice()
                }
            }
        }
        Controls.Label {
            Layout.fillWidth: true
            visible: !dialog.importing && workspaceBox.currentIndex >= 0 && !dialog.review.valid
            text: KI18n.i18nc("@info", "This workspace is missing or invalid. No shells will be opened.")
            wrapMode: Text.WordWrap
        }

        Controls.CheckBox {
            id: replacement
            Layout.fillWidth: true
            visible: dialog.importing ? !!dialog.importedReview.exists : !dialog.editingChoices && !!dialog.activeReview.needsReplacement
            text: dialog.importing ? KI18n.i18nc("@option:check", "Replace existing saved workspace")
                : dialog.planReady && dialog.activeReview.muxAttachments > 0
                    ? KI18n.i18nc("@option:check", "Use listed replacements and attach selected multiplexer sessions")
                    : KI18n.i18nc("@option:check", "Accept listed replacements and local shells")
        }

        Controls.Label {
            Layout.fillWidth: true
            visible: dialog.message.length > 0
            text: dialog.message
            textFormat: Text.PlainText
            wrapMode: Text.WordWrap
            Accessible.role: Accessible.StatusBar
            Accessible.name: text
            onTextChanged: if (visible && text.length > 0) Accessible.announce(text, Accessible.Polite)
        }
    }

    footer: Controls.DialogButtonBox {
        Controls.Button {
            text: KI18n.i18nc("@action:button", "Cancel")
            Controls.DialogButtonBox.buttonRole: Controls.DialogButtonBox.RejectRole
        }
        Controls.Button {
            objectName: "restoreWorkspace"
            text: dialog.importing ? KI18n.i18nc("@action:button", "Import Workspace")
                : dialog.planReady && dialog.activeReview.muxAttachments > 0
                    ? KI18n.i18nc("@action:button", "Open Reviewed Plan")
                    : KI18n.i18nc("@action:button", "Open Fresh Shells")
            Controls.DialogButtonBox.buttonRole: Controls.DialogButtonBox.ActionRole
            enabled: dialog.importing ? !!dialog.importedReview.valid && (!dialog.importedReview.exists || replacement.checked)
                : !dialog.editingChoices && !!dialog.activeReview.valid && (!dialog.activeReview.needsReplacement || replacement.checked)
            onClicked: {
                if (dialog.importing) {
                    const name = dialog.importTarget;
                    const ok = dialog.sessionModel.importWorkspace(name, dialog.importSource, dialog.importedReview.revision, replacement.checked);
                    dialog.refresh(ok ? name : dialog.selectedName);
                    dialog.message = ok ? KI18n.i18nc("@info", "Workspace imported. Review it separately before opening fresh shells.")
                        : KI18n.i18nc("@info", "Import failed or the source/destination changed. Review it again.");
                    return;
                }
                const ok = dialog.planReady
                    ? dialog.sessionModel.restoreWorkspacePlan(dialog.selectedName, dialog.review.revision, dialog.planReview.planRevision, dialog.choices, replacement.checked)
                    : dialog.sessionModel.restoreWorkspace(dialog.selectedName, dialog.review.revision, replacement.checked);
                if (ok) {
                    dialog.close();
                } else {
                    dialog.message = KI18n.i18nc("@info", "The workspace or its launch requirements changed. Review it again before opening.");
                    dialog.refresh(dialog.selectedName);
                }
            }
        }
    }
}
