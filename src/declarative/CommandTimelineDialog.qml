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
    objectName: "commandTimelineDialog"
    required property TabModel sessionModel
    property TerminalSession session: null
    property string reviewedContext: ""
    property bool showHook: false
    readonly property string shellHook: dialog.sessionModel.commandTimelineHook(hookShell.currentValue ?? "bash")
    property var results: []
    property var savedResults: []
    property string selectedId: ""
    property var preview: null
    property string message: ""
    modal: true
    anchors.centerIn: parent
    width: Math.min(parent.width - Kirigami.Units.largeSpacing * 2, Kirigami.Units.gridUnit * 44)
    height: Math.min(parent.height - Kirigami.Units.largeSpacing * 2, Kirigami.Units.gridUnit * 31)
    title: KI18n.i18nc("@title:window", "Command Timeline")
    standardButtons: Controls.Dialog.Close
    readonly property var displayResults: results.concat(savedResults)
    readonly property var selected: displayResults.find(row => row.id === selectedId) ?? null
    function refresh(): void {
        results = session?.commandResults() ?? [];
        savedResults = (session && !session.privatePane ? session.settings.commandHistoryEntries : []).map((entry, index) => ({
            id: "saved-" + index, created: "", label: "", running: false, status: -1, duration: 0,
            privilegeBoundary: false, captured: false, command: entry.command, commandCaptured: true,
            commandTruncated: false, directory: entry.directory, remoteDirectory: entry.remoteDirectory ?? "",
            sshUser: entry.sshUser, sshHost: entry.sshHost, persisted: true
        }));
        if (!selected) {
            selectedId = "";
            preview = null;
            labelField.clear();
        }
        if (!session || session.privatePane) {
            selectedId = "";
            preview = null;
        }
    }
    onAboutToShow: {
        reviewedContext = session?.contextRevision ?? "";
        selectedId = "";
        preview = null;
        message = "";
        capture.checked = session?.commandOutputCapture ?? false;
        captureCommand.checked = session?.commandTextCapture ?? false;
        persistHistory.checked = session?.settings?.persistCommandHistory ?? false;
        showHook = false;
        filter.currentIndex = 0;
        historyScope.currentIndex = 0;
        search.clear();
        refresh();
    }
    onClosed: {
        session = null;
        showHook = false;
        results = [];
        savedResults = [];
        preview = null;
        selectedId = "";
        search.clear();
        labelField.clear();
        message = "";
    }
    Connections {
        target: dialog.session
        function onCommandTimelineChanged(): void { if (dialog.visible) dialog.refresh(); }
        function onPrivatePaneChanged(): void { if (dialog.visible) dialog.refresh(); }
    }
    Connections {
        target: dialog.session ? dialog.session.settings : null
        ignoreUnknownSignals: true
        function onCommandHistoryChanged(): void { if (dialog.visible) { dialog.selectedId = ""; dialog.refresh(); } }
        function onPersistCommandHistoryChanged(): void {
            persistHistory.checked = dialog.session?.settings?.persistCommandHistory ?? false;
            if (dialog.visible) dialog.refresh();
        }
    }
    Timer { interval: 500; repeat: true; running: dialog.visible && !!dialog.session?.commandTracking; onTriggered: dialog.refresh() }

    function state(row): string {
        if (row.persisted) return KI18n.i18nc("@info:status", "Saved locally");
        if (row.running) return KI18n.i18nc("@info:status", "Running");
        if (row.status < 0) return KI18n.i18nc("@info:status", "Unknown / interrupted");
        if (row.status === 0) return KI18n.i18nc("@info:status", "Success");
        return KI18n.i18nc("@info:status", "Exit %1", row.status);
    }
    function promptDetails(row): string {
        if (!row || row.persisted || (!row.promptKind && !row.shellId)) return "";
        const labels = {i: KI18n.i18nc("@item", "initial"), s: KI18n.i18nc("@item", "secondary"),
            c: KI18n.i18nc("@item", "continuation"), r: KI18n.i18nc("@item", "right-hand")};
        const kinds = row.promptKinds ?? (row.promptKind ? [row.promptKind] : []);
        const kindText = kinds.map(kind => labels[kind] ?? kind).join(", ");
        const parts = [];
        if (kindText) parts.push(KI18n.i18nc("@info", "Prompt kinds: %1", kindText));
        if (row.shellId) parts.push(KI18n.i18nc("@info", "Shell: %1", row.shellId));
        return parts.join(" · ");
    }
    function historyContext(row): string {
        if (!row) return "";
        const parts = [];
        if (row.directory) parts.push(KI18n.i18nc("@info", "Directory: %1", row.directory));
        if (row.remoteDirectory) parts.push(KI18n.i18nc("@info", "Remote directory: %1", row.remoteDirectory));
        if (row.sshUser || row.sshHost) parts.push(KI18n.i18nc("@info", "SSH: %1%2",
            row.sshUser ?? "", row.sshHost ? "@" + row.sshHost : ""));
        return parts.join(" · ");
    }
    contentItem: ColumnLayout {
        Controls.Label {
            Layout.fillWidth: true
            text: KI18n.i18nc("@info", "Track results reported by shell integration (OSC 133, 633 or 3008). Tracking begins at the next marked prompt or reported command. Any program can emit marks. Command text and output capture are separate options, and both may contain secrets. You can keep captured command text on this device across restarts; this does not start tracking. Other active recordings can also preserve shell integration data.")
            wrapMode: Text.WordWrap
        }
        Controls.Button {
            text: dialog.showHook ? KI18n.i18nc("@action:button", "Hide shell setup") : KI18n.i18nc("@action:button", "Shell setup help…")
            onClicked: dialog.showHook = !dialog.showHook
        }
        ColumnLayout {
            visible: dialog.showHook
            Layout.fillWidth: true
            Controls.ComboBox {
                id:hookShell; Layout.fillWidth:true
                textRole:"label"; valueRole:"value"
                model:[{label:"Bash 4.4+",value:"bash"},{label:"Zsh",value:"zsh"},{label:"Fish",value:"fish"},{label:"PowerShell + PSReadLine",value:"powershell"},{label:"Nushell",value:"nushell"},{label:"Elvish",value:"elvish"},{label:"tcsh",value:"tcsh"},{label:"Xonsh",value:"xonsh"}]
                Accessible.name:KI18n.i18nc("@info:accessibility","Shell integration type")
            }
            Controls.Label {
                Layout.fillWidth: true
                text: KI18n.i18nc("@info", "Use only in the selected interactive shell without an existing OSC 133 or OSC 633 integration. Review and copy the temporary setup, then paste it yourself. It does not change startup files. Nushell emits OSC 133 and OSC 633 by default, plus OSC 7 on non-Windows. Elvish and PowerShell setups retain existing prompt hooks; PowerShell requires ConsoleHost with PSReadLine loaded. tcsh replaces precmd and postcmd for this shell session, so do not paste it over custom aliases; it does not capture command text. Xonsh uses interactive command events for command text and shell-reported status.")
                wrapMode: Text.WordWrap
            }
            Controls.ScrollView {
                Layout.fillWidth: true
                Layout.preferredHeight: Kirigami.Units.gridUnit * 7
                WorkspaceTextArea {
                    text: dialog.shellHook; readOnly: true; textFormat: TextEdit.PlainText; selectByMouse: true
                    wrapMode: TextEdit.WrapAnywhere
                    Accessible.name: KI18n.i18nc("@info:accessibility", "Temporary shell integration hook to review and copy")
                }
            }
            Controls.Button {
                text: KI18n.i18nc("@action:button", "Copy reviewed shell setup")
                enabled:dialog.shellHook.length>0
                onClicked: dialog.sessionModel.copyDraft(dialog.shellHook)
            }
        }
        Controls.Label {
            visible: !dialog.session || dialog.session.privatePane
            text: KI18n.i18nc("@info", "Command tracking is unavailable in this pane.")
            Layout.fillWidth: true
            wrapMode: Text.WordWrap
        }
        GridLayout {
            Layout.fillWidth: true
            columns: width < Kirigami.Units.gridUnit * 29 ? 1 : 2
            Controls.CheckBox {
                id: capture
                Layout.fillWidth: true
                enabled: !!dialog.session && !dialog.session.privatePane && !dialog.session.commandTracking
                checked: false
                text: KI18n.i18nc("@option:check", "Also capture bounded command output (may contain secrets)")
                contentItem: Controls.Label {
                    leftPadding: capture.indicator.width + capture.spacing
                    text: capture.text
                    wrapMode: Text.WordWrap
                    verticalAlignment: Text.AlignVCenter
                    color: Kirigami.Theme.textColor
                }
            }
            Controls.CheckBox {
                id: captureCommand
                Layout.fillWidth: true
                enabled: !!dialog.session && !dialog.session.privatePane && !dialog.session.commandTracking
                checked: false
                text: KI18n.i18nc("@option:check", "Capture bounded command text (may contain secrets)")
                contentItem: Controls.Label {
                    leftPadding: captureCommand.indicator.width + captureCommand.spacing
                    text: captureCommand.text
                    wrapMode: Text.WordWrap
                    verticalAlignment: Text.AlignVCenter
                    color: Kirigami.Theme.textColor
                }
            }
            Controls.CheckBox {
                id: persistHistory
                Layout.fillWidth: true
                enabled: !!dialog.session && !dialog.session.privatePane && !dialog.session.settings.isPersistCommandHistoryImmutable
                checked: dialog.session?.settings?.persistCommandHistory ?? false
                text: KI18n.i18nc("@option:check", "Keep captured commands on this device after restart")
                Accessible.description: KI18n.i18nc("@info:accessibility", "Stores up to 200 shell-reported command lines with their available local directory and reported SSH user/host context in the local settings file. It does not start command tracking. Turning it off erases saved command history and context.")
                onToggled: {
                    if (!dialog.session) return;
                    dialog.session.settings.persistCommandHistory = checked;
                    if (!dialog.session.settings.saveChanges())
                        dialog.message = KI18n.i18nc("@info", "Command history settings could not be saved.");
                }
            }
            Controls.Button {
                text: dialog.session?.commandTracking ? KI18n.i18nc("@action:button", "Stop tracking") : KI18n.i18nc("@action:button", "Start tracking")
                enabled: !!dialog.session && !dialog.session.privatePane && (dialog.session.active || dialog.session.commandTracking)
                onClicked: {
                    if (dialog.session.commandTracking) dialog.session.stopCommandTracking();
                    else if (!dialog.session.startCommandTracking(capture.checked, captureCommand.checked)) dialog.message = KI18n.i18nc("@info", "Tracking could not start.");
                    dialog.refresh();
                }
            }
            Controls.CheckBox {
                Layout.fillWidth: true
                enabled: !!dialog.session?.commandTracking
                checked: dialog.session?.commandFailureWatch ?? false
                text: KI18n.i18nc("@option:check", "Notify on next reported failure")
                onToggled: if (dialog.session) dialog.session.commandFailureWatch = checked
            }
            Controls.CheckBox {
                Layout.fillWidth: true
                enabled: !!dialog.session?.commandTracking
                checked: dialog.session?.commandCompletionWatch ?? false
                text: KI18n.i18nc("@option:check", "Alert when this or the next command finishes")
                onToggled: if (dialog.session) dialog.session.commandCompletionWatch = checked
            }
            Controls.Label {
                Layout.fillWidth: true
                text: dialog.session?.commandTracking
                    ? (dialog.session.commandOutputCapture && dialog.session.commandTextCapture ? KI18n.i18nc("@info:status", "Tracking command text and output")
                        : dialog.session.commandOutputCapture ? KI18n.i18nc("@info:status", "Tracking with output")
                        : dialog.session.commandTextCapture ? KI18n.i18nc("@info:status", "Tracking command text")
                        : KI18n.i18nc("@info:status", "Tracking metadata only"))
                    : KI18n.i18nc("@info:status", "Tracking off")
                font.bold: true
                wrapMode: Text.WordWrap
            }
        }
        RowLayout {
            Layout.fillWidth: true
            Controls.Button {
                text: KI18n.i18nc("@action:button", "Previous shell command")
                enabled: !!dialog.session && !dialog.session.privatePane
                onClicked: dialog.session.scrollPrompt(-1)
            }
            Controls.Button {
                text: KI18n.i18nc("@action:button", "Next shell command")
                enabled: !!dialog.session && !dialog.session.privatePane
                onClicked: dialog.session.scrollPrompt(1)
            }
        }
        RowLayout {
            Layout.fillWidth: true
            Controls.TextField {
                id: search
                Layout.fillWidth: true
                placeholderText: KI18n.i18nc("@info:placeholder", "Filter command text or labels")
                Accessible.name: placeholderText
                onTextChanged: if (!dialog.selected) dialog.preview = null
            }
            Controls.ComboBox {
                id: filter
                Layout.fillWidth: true
                model: [KI18n.i18nc("@item", "All results"), KI18n.i18nc("@item", "Failures"), KI18n.i18nc("@item", "Successful"), KI18n.i18nc("@item", "Unknown")]
                Accessible.name: KI18n.i18nc("@info:accessibility", "Filter command results")
            }
            Controls.ComboBox {
                id: historyScope
                Layout.fillWidth: true
                model: [KI18n.i18nc("@item", "All contexts"), KI18n.i18nc("@item", "Current local directory"),
                    KI18n.i18nc("@item", "Current remote directory"), KI18n.i18nc("@item", "Current SSH user"),
                    KI18n.i18nc("@item", "Current SSH host"), KI18n.i18nc("@item", "Current SSH user and host")]
                Accessible.name: KI18n.i18nc("@info:accessibility", "Scope command history")
                Accessible.description: KI18n.i18nc("@info:accessibility", "Directory scopes compare the saved local path or shell-reported remote file URL. Remote paths are display and search context only.")
            }
            Controls.Button {
                text: KI18n.i18nc("@action:button", "Clear timeline")
                enabled: dialog.results.length > 0
                onClicked: { dialog.session.clearCommandTimeline(); dialog.refresh(); }
            }
            Controls.Button {
                text: KI18n.i18nc("@action:button", "Clear saved history")
                enabled: dialog.savedResults.length > 0
                onClicked: { dialog.session.settings.clearCommandHistory(); dialog.refresh(); }
            }
        }
        GridLayout {
            columns: width < Kirigami.Units.gridUnit * 32 ? 1 : 2
            Layout.fillWidth: true
            Layout.fillHeight: true
            Controls.ScrollView {
                Layout.fillWidth: true
                Layout.fillHeight: true
                contentWidth: availableWidth
                WorkspaceList {
                    listName: KI18n.i18nc("@region", "Command history")
                    clip: true
                    model: dialog.displayResults.filter(row => {
                        const stateMatches = row.persisted ? filter.currentIndex === 0
                            : filter.currentIndex === 0 || (filter.currentIndex === 1 && !row.running && row.status > 0)
                                || (filter.currentIndex === 2 && !row.running && row.status === 0) || (filter.currentIndex === 3 && !row.running && row.status < 0);
                        const query = search.text.trim().toLowerCase();
                        const searchable = (row.command + " " + row.label + " " + (row.directory ?? "") + " "
                            + (row.remoteDirectory ?? "") + " "
                            + (row.sshUser ?? "") + " " + (row.sshHost ?? "")).toLowerCase();
                        const currentDirectory = dialog.session?.commandHistoryDirectory ?? "";
                        const currentRemoteDirectory = dialog.session?.remoteWorkingDirectoryUrl ?? "";
                        const currentUser = dialog.session?.sshUserName ?? "";
                        const currentHost = dialog.session?.sshHostName ?? "";
                        let scopeMatches = true;
                        if (historyScope.currentIndex === 1) scopeMatches = !!currentDirectory && row.directory === currentDirectory;
                        else if (historyScope.currentIndex === 2)
                            scopeMatches = !!currentRemoteDirectory && row.remoteDirectory === currentRemoteDirectory;
                        else if (historyScope.currentIndex === 3) scopeMatches = !!currentUser && row.sshUser === currentUser;
                        else if (historyScope.currentIndex === 4) scopeMatches = !!currentHost && row.sshHost === currentHost;
                        else if (historyScope.currentIndex === 5)
                            scopeMatches = !!currentUser && !!currentHost && row.sshUser === currentUser && row.sshHost === currentHost;
                        return stateMatches && scopeMatches && (!query || searchable.includes(query));
                    })
                    delegate: Controls.ItemDelegate {
                        id: result
                        required property var modelData
                        width: ListView.view.width
                        highlighted: dialog.selectedId === modelData.id
                        Accessible.selected: highlighted
                        text: (modelData.persisted ? KI18n.i18nc("@info", "[Saved] ") : (modelData.privilegeBoundary ? KI18n.i18nc("@info", "[Privilege change] ") : ""))
                            + (modelData.label.length ? modelData.label : (modelData.commandCaptured && modelData.command.length ? modelData.command : modelData.created))
                        Accessible.description: dialog.state(modelData) + (modelData.persisted ? "" : " · " + Math.max(0, modelData.duration) + " ms")
                        contentItem: ColumnLayout {
                            Controls.Label { Layout.fillWidth: true; text: result.text; elide: Text.ElideRight; textFormat: Text.PlainText; font.bold: true }
                            Controls.Label {
                                Layout.fillWidth: true
                                wrapMode: Text.WordWrap
                                text: result.modelData.persisted ? KI18n.i18nc("@info:status", "Saved locally")
                                    : dialog.state(result.modelData) + " · " + (Math.max(0, result.modelData.duration) / 1000).toFixed(1) + " s"
                                color: result.modelData.status > 0 ? Kirigami.Theme.negativeTextColor : Kirigami.Theme.textColor
                            }
                        }
                        onClicked: {
                            dialog.selectedId = modelData.id;
                            labelField.text = modelData.label;
                            dialog.preview = null;
                            dialog.message = "";
                        }
                    }
                }
            }
            ColumnLayout {
                Layout.fillWidth: visible
                Layout.fillHeight: visible
                visible: dialog.selected !== null
                Controls.TextField {
                    id: labelField
                    Layout.fillWidth: true
                    placeholderText: KI18n.i18nc("@info:placeholder", "Optional result label")
                    Accessible.name: placeholderText
                    maximumLength: 100
                }
                RowLayout {
                    Layout.fillWidth: true
                    Controls.Button {
                        text: KI18n.i18nc("@action:button", "Save label")
                        enabled: dialog.selected !== null && !dialog.selected.persisted
                        onClicked: {
                            if (!dialog.session.renameCommandResult(dialog.selectedId, labelField.text.trim()))
                                dialog.message = KI18n.i18nc("@info", "Invalid label.")
                        }
                    }
                    Controls.Button {
                        text: KI18n.i18nc("@action:button", "Remove")
                        enabled: dialog.selected !== null && !dialog.selected.persisted && !dialog.selected.running
                        onClicked: { dialog.session.removeCommandResult(dialog.selectedId); dialog.refresh(); }
                    }
                }
                Controls.Label {
                    Layout.fillWidth: true
                    visible: !!dialog.selected?.commandCaptured
                    text: dialog.selected?.commandTruncated
                        ? KI18n.i18nc("@info", "Shell-reported command text, truncated at 4 KiB.")
                        : KI18n.i18nc("@info", "Shell-reported command text. This can include secrets.")
                    wrapMode: Text.WordWrap
                }
                Controls.Label {
                    Layout.fillWidth: true
                    objectName: "commandTimelinePromptDetails"
                    visible: dialog.promptDetails(dialog.selected).length > 0
                    text: dialog.promptDetails(dialog.selected)
                    textFormat: Text.PlainText
                    wrapMode: Text.WordWrap
                    Accessible.name: KI18n.i18nc("@info:accessibility", "Shell prompt metadata")
                }
                Controls.Label {
                    Layout.fillWidth: true
                    objectName: "commandHistoryContextDetails"
                    visible: !!dialog.selected?.persisted && dialog.historyContext(dialog.selected).length > 0
                    text: dialog.historyContext(dialog.selected)
                    textFormat: Text.PlainText
                    wrapMode: Text.WordWrap
                    Accessible.name: KI18n.i18nc("@info:accessibility", "Saved command context")
                }
                Controls.ScrollView {
                    Layout.fillWidth: true
                    Layout.preferredHeight: Kirigami.Units.gridUnit * 4
                    visible: !!dialog.selected?.commandCaptured
                    Controls.TextArea {
                        text: dialog.selected?.command ?? ""
                        readOnly: true
                        textFormat: TextEdit.PlainText
                        selectByMouse: true
                        wrapMode: TextEdit.WrapAnywhere
                        Accessible.name: KI18n.i18nc("@info:accessibility", "Shell-reported command text")
                    }
                }
                Controls.Button {
                    text: KI18n.i18nc("@action:button", "Copy command text")
                    visible: !!dialog.selected?.commandCaptured && !!dialog.selected?.command.length
                    onClicked: dialog.message = dialog.sessionModel.copyDraft(dialog.selected.command)
                        ? KI18n.i18nc("@info", "Command text copied.")
                        : KI18n.i18nc("@info", "Command text could not be copied.")
                }
                Controls.Button {
                    text: KI18n.i18nc("@action:button", "Insert as unsubmitted draft")
                    enabled: !!dialog.selected?.commandCaptured && !!dialog.selected?.command.length
                        && dialog.session?.contextRevision === dialog.reviewedContext && !dialog.session?.privilegeBoundary
                        && dialog.sessionModel.currentSession === dialog.session && !dialog.session?.readOnly && !dialog.session?.privatePane
                    onClicked: {
                        if (dialog.sessionModel.pasteDraft(dialog.sessionModel.currentPaneId(), dialog.selected.command))
                            dialog.message = KI18n.i18nc("@info", "Command text inserted without sending Enter.");
                        else
                            dialog.message = KI18n.i18nc("@info", "Command text could not be inserted into the current pane.");
                    }
                }
                Controls.Button {
                    text: KI18n.i18nc("@action:button", "Preview output")
                    enabled: !!dialog.selected?.captured && !dialog.selected.persisted && !dialog.selected.running
                    onClicked: {
                        const result = dialog.session.commandResultPreview(dialog.selectedId);
                        if (result.ok) dialog.preview = result;
                        else dialog.message = KI18n.i18nc("@info", "Output preview is unavailable.");
                    }
                }
                Controls.Button {
                    objectName: "commandTimelineCopyOutput"
                    text: KI18n.i18nc("@action:button", "Copy captured output")
                    enabled: !!dialog.selected?.captured && !dialog.selected.persisted && !dialog.selected.running
                    onClicked: {
                        const result = dialog.session.commandResultPreview(dialog.selectedId);
                        if (!result.ok) {
                            dialog.message = KI18n.i18nc("@info", "Output preview is unavailable.");
                            return;
                        }
                        dialog.message = dialog.sessionModel.copyDraft(result.text)
                            ? KI18n.i18nc("@info", "Captured output copied as text.")
                            : KI18n.i18nc("@info", "Output could not be copied.");
                    }
                }
                Controls.Label {
                    Layout.fillWidth: true
                    visible: dialog.preview !== null
                    text: dialog.preview?.truncated ? KI18n.i18nc("@info", "Output truncated at 32 KiB. Text replay; full-screen graphics may differ.")
                        : KI18n.i18nc("@info", "Isolated text replay; full-screen graphics may differ.")
                    wrapMode: Text.WordWrap
                }
                Controls.ScrollView {
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    visible: dialog.preview !== null
                    WorkspaceTextArea {
                        text: dialog.preview?.text ?? ""
                        textFormat: TextEdit.PlainText; wrapMode: TextEdit.WrapAnywhere
                        selectByMouse: true; readOnly: true
                        Accessible.name: KI18n.i18nc("@info:accessibility", "Recorded command output preview")
                    }
                }
            }
        }
        Controls.Label {
            Layout.fillWidth: true
            visible: dialog.results.length === 0
            text: KI18n.i18nc("@info", "No results yet. Start tracking, then run a command at a shell with integration enabled.")
            wrapMode: Text.WordWrap
        }
        Controls.Label {
            Layout.fillWidth: true
            text: dialog.message
            visible: text.length > 0
            wrapMode: Text.WordWrap
            Accessible.role: Accessible.StatusBar
            Accessible.name: text
            onTextChanged: if (visible && this.text.length > 0) Accessible.announce(this.text, Accessible.Polite)
        }
    }
}
