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

    required property TerminalSession session
    property TerminalSession targetSession: null
    property var records: []
    property string message: ""
    property string metadataRevision: ""
    property bool confirmingDelete: false
    readonly property var visibleRecords: player.filterEntries(records, recordingFilter.text,
        KI18n.i18nc("@info", "Timestamped log"), KI18n.i18nc("@info", "Visual recording"))
    readonly property string selectedId: listBox.currentIndex >= 0 ? visibleRecords[listBox.currentIndex]?.id ?? "" : ""

    objectName: "recordingDialog"
    title: KI18n.i18nc("@title:window", "Terminal Recordings")
    modal: true
    anchors.centerIn: parent
    width: Math.min(parent.width - Kirigami.Units.largeSpacing * 2, Kirigami.Units.gridUnit * 43)
    height: Math.min(parent.height - Kirigami.Units.largeSpacing * 2, Kirigami.Units.gridUnit * 34)
    standardButtons: Controls.Dialog.Close

    RecordingPlayback { id: player }
    Dialogs.FileDialog {
        id: logDestination
        title: KI18n.i18nc("@title:window", "Export Timestamped Output Log")
        fileMode: Dialogs.FileDialog.SaveFile
        defaultSuffix: "jsonl"
        nameFilters: [KI18n.i18nc("@item:inlistbox", "JSON Lines (*.jsonl)")]
        property var reviewedIds: []
        onAccepted: {
            dialog.message = player.exportLogSegments(reviewedIds,selectedFile,true)
                ? KI18n.i18nc("@info", "Timestamped output log exported.")
                : KI18n.i18nc("@info", "Log export failed. Choose a new filename and review available segments; missing segments or existing destinations are refused.")
            reviewedIds = [];
        }
        onRejected: reviewedIds = []
    }
    Dialogs.FileDialog {
        id: castSource
        title: KI18n.i18nc("@title:window", "Import Portable asciicast Recording")
        fileMode: Dialogs.FileDialog.OpenFile
        nameFilters: [KI18n.i18nc("@item:inlistbox", "asciicast v2 and v3 (*.cast)")]
        onAccepted: {
            const imported = player.importPortableRecording(selectedFile, true);
            dialog.refresh();
            dialog.message = imported
                ? KI18n.i18nc("@info", "Portable recording imported for read-only replay. Captured input events were discarded.")
                : KI18n.i18nc("@info", "Import failed. The file may be malformed, oversized, unsupported, or over the local storage limit.");
        }
    }
    Dialogs.FileDialog {
        id: castDestination
        title: KI18n.i18nc("@title:window", "Export Portable Visual Recording")
        fileMode: Dialogs.FileDialog.SaveFile
        defaultSuffix: "cast"
        nameFilters: [KI18n.i18nc("@item:inlistbox", "asciicast v2 or v3 (*.cast)")]
        property string reviewedId: ""
        property int reviewedVersion: 3
        onAccepted: {
            dialog.message = player.exportPortableRecording(reviewedId, selectedFile, true, reviewedVersion)
                ? KI18n.i18nc("@info", "Portable asciicast v%1 visual recording exported. Review the file before sharing; terminal output can contain secrets.", reviewedVersion)
                : KI18n.i18nc("@info", "Export failed. Choose a new filename and check the recording.");
            reviewedId = "";
        }
        onRejected: reviewedId = ""
    }

    function refresh(): void {
        player.clear();
        records = orderedRecordings();
        listBox.currentIndex = -1;
        confirmingDelete = false;
        metadataRevision = "";
        recordingNote.text = "";
        bookmarkCheck.checked = false;
    }

    function loadSelectedMetadata(): void {
        const record = listBox.currentIndex >= 0 ? visibleRecords[listBox.currentIndex] : null;
        metadataRevision = record?.metadataRevision ?? "";
        recordingNote.text = record?.note ?? "";
        bookmarkCheck.checked = record?.bookmarked ?? false;
    }

    function saveRecordingMetadata(): void {
        if (!selectedId || !metadataRevision)
            return;
        if (!player.updateMetadata(selectedId, recordingNote.text, bookmarkCheck.checked, metadataRevision)) {
            message = KI18n.i18nc("@info", "The recording details changed elsewhere or could not be saved. Refresh and review the current details before retrying.");
            return;
        }
        const id = selectedId;
        records = orderedRecordings();
        listBox.currentIndex = visibleRecords.findIndex(record => record.id === id);
        loadSelectedMetadata();
        message = KI18n.i18nc("@info", "Recording details saved locally.");
    }

    function recordingUnavailableReason(): string {
        if (!targetSession) return KI18n.i18nc("@info:accessibility", "Open a terminal pane first.");
        if (targetSession.privatePane) return KI18n.i18nc("@info:accessibility", "Private panes cannot be recorded.");
        if (!targetSession.active) return KI18n.i18nc("@info:accessibility", "The target pane must have a running process.");
        if (targetSession.recording) return KI18n.i18nc("@info:accessibility", "A recording is already active for this pane.");
        return "";
    }

    function timeLabel(ms: real): string {
        const seconds = Math.max(0, Math.floor(ms / 1000));
        const minutes = Math.floor(seconds / 60);
        return String(minutes) + ":" + String(seconds % 60).padStart(2, "0");
    }

    function orderedRecordings(): var {
        return player.entries().sort((left, right) => Number(right.bookmarked) - Number(left.bookmarked));
    }

    onAboutToShow: {
        targetSession = session;
        message = "";
        segments.value = 1;
        recordingFilter.clear();
        refresh();
    }
    onClosed: {
        player.clear();
        records = [];
        logDestination.close(); logDestination.reviewedIds = [];
        castSource.close(); castDestination.close(); castDestination.reviewedId = "";
        recordingFilter.clear();
        targetSession = null;
    }

    contentItem: ColumnLayout {
        spacing: Kirigami.Units.smallSpacing

        Controls.Label {
            Layout.fillWidth: true
            textFormat: Text.PlainText
            text: dialog.targetSession ? KI18n.i18nc("@info", "Target pane: %1", dialog.targetSession.title) : KI18n.i18nc("@info", "No live recording target.")
            elide: Text.ElideRight
        }
        Controls.Label {
            Layout.fillWidth: true
            wrapMode: Text.WordWrap
            text: KI18n.i18nc("@info", "Record incoming output only from now on. Echoed commands, passwords, or tokens can appear in output. Recordings stay locally on this machine, and a private pane cannot record. Each file holds up to 8 MiB; timestamped logs can continue into reviewed segments without deleting older recordings. Capture stops at its segment count, a storage limit, or when the pane exits.")
        }

        RowLayout {
            Layout.fillWidth: true
            Controls.Label {
                text: KI18n.i18nc("@label","Timestamped log segments")
            }
            Controls.SpinBox {
                id: segments
                from: 1; to: 8; value: 1
                enabled: !!dialog.targetSession && !dialog.targetSession.privatePane && !dialog.targetSession.recording
                Accessible.name: KI18n.i18nc("@label","Maximum timestamped log segments")
                Controls.ToolTip.visible: hovered || activeFocus
                Controls.ToolTip.text: KI18n.i18nc("@info","One segment disables rotation. Up to eight segments use existing storage quotas and never delete old logs.")
            }
            Controls.Label {
                Layout.fillWidth: true
                wrapMode: Text.WordWrap
                text: KI18n.i18nc("@info","Maximum %1 MiB stored",segments.value * 8)
            }
        }
        Flow {
            Layout.fillWidth: true
            spacing: Kirigami.Units.smallSpacing
            Controls.Button {
                text: KI18n.i18nc("@action:button", "Start Recording")
                icon.name: "media-record"
                enabled: !!dialog.targetSession && !dialog.targetSession.privatePane && dialog.targetSession.active && !dialog.targetSession.recording
                Accessible.description: enabled ? "" : dialog.recordingUnavailableReason()
                onClicked: dialog.targetSession.startRecording()
            }
            Controls.Button {
                text: KI18n.i18nc("@action:button", "Start Timestamped Log")
                enabled: !!dialog.targetSession && !dialog.targetSession.privatePane && dialog.targetSession.active && !dialog.targetSession.recording
                Accessible.description: enabled ? "" : dialog.recordingUnavailableReason()
                onClicked: segments.value > 1 ? dialog.targetSession.startRotatingLog(segments.value,true) : dialog.targetSession.startTimestampedLog(true)
                Controls.ToolTip.visible: hovered || activeFocus
                Controls.ToolTip.text: KI18n.i18nc("@info", "Record new output with UTC receipt timestamps, not historical command times. Export as JSON Lines after stopping.")
            }
            Controls.Button {
                text: dialog.targetSession?.recordingPaused ? KI18n.i18nc("@action:button", "Resume") : KI18n.i18nc("@action:button", "Pause")
                icon.name: dialog.targetSession?.recordingPaused ? "media-playback-start" : "media-playback-pause"
                enabled: dialog.targetSession?.recording ?? false
                Accessible.description: enabled ? "" : KI18n.i18nc("@info:accessibility", "Start a recording before changing its paused state.")
                onClicked: dialog.targetSession.pauseRecording(!dialog.targetSession.recordingPaused)
            }
            Controls.Button {
                text: KI18n.i18nc("@action:button", "Stop and Save")
                icon.name: "media-playback-stop"
                enabled: dialog.targetSession?.recording ?? false
                Accessible.description: enabled ? "" : KI18n.i18nc("@info:accessibility", "There is no active recording to stop.")
                onClicked: {
                    dialog.targetSession.stopRecording();
                    dialog.refresh();
                }
            }
        }

        Controls.Label {
            visible: text.length > 0
            Layout.fillWidth: true
            wrapMode: Text.WordWrap
            textFormat: Text.PlainText
            text: dialog.targetSession?.recordingStatus ?? ""
        }

        Controls.Label {
            Layout.fillWidth: true
            text: KI18n.i18nc("@info", "Read-only graphical viewport and accessible text; no process, links or clipboard effects. Resuming after a recording pause resets the replay screen.")
            wrapMode: Text.WordWrap
        }
        Controls.Label {
            Layout.fillWidth: true
            text: KI18n.i18nc("@info", "Portable asciicast v2 and v3 files preserve visual output, resize events and timing. Captured input is discarded on import. Output may contain secrets; exported files are your responsibility to review before sharing.")
            wrapMode: Text.WordWrap
        }

        Controls.TextField {
            id: recordingFilter
            objectName: "recordingFilterField"
            Layout.fillWidth: true
            maximumLength: 256
            placeholderText: KI18n.i18nc("@label:placeholder", "Search recordings by host, date, note, segment, or type…")
            Accessible.name: KI18n.i18nc("@info:accessibility", "Search saved recordings")
            onTextEdited: {
                player.clear();
                listBox.currentIndex = -1;
                dialog.metadataRevision = "";
                dialog.confirmingDelete = false;
                recordingNote.text = "";
                bookmarkCheck.checked = false;
            }
        }
        Controls.Label {
            visible: recordingFilter.text.length > 0 && dialog.visibleRecords.length === 0
            Layout.fillWidth: true
            text: KI18n.i18nc("@info", "No saved recordings match every search term.")
            wrapMode: Text.WordWrap
        }

        RowLayout {
            Layout.fillWidth: true
            Controls.ComboBox {
                id: listBox
                Layout.fillWidth: true
                model: dialog.visibleRecords.map(record => (record.bookmarked ? "★ " : "") + record.started
                    + (record.group ? " · " + KI18n.i18nc("@info","Capture %1 · segment %2",record.group.slice(0,8),record.segment) : "")
                    + (record.host ? " · " + TextFormatting.escapeBidiControls(record.host) : "")
                    + (record.wallClock ? " · " + KI18n.i18nc("@info", "Timestamped log") : "")
                    + (record.note ? " · " + TextFormatting.escapeBidiControls(record.note.replace(/\s+/g, " ")).slice(0, 60) : "")
                    + " · " + Math.ceil(record.size / 1024) + " KiB")
                displayText: currentIndex < 0 ? KI18n.i18nc("@info:placeholder", "Choose a saved recording…") : currentText
                Accessible.name: KI18n.i18nc("@info:accessibility", "Saved recordings")
                onActivated: {
                    dialog.confirmingDelete = false;
                    dialog.message = "";
                    player.load(dialog.selectedId);
                    dialog.loadSelectedMetadata();
                }
            }
            Controls.Button {
                text: KI18n.i18nc("@action:button", "Refresh")
                onClicked: dialog.refresh()
            }
            Controls.Button {
                text: dialog.confirmingDelete ? KI18n.i18nc("@action:button", "Confirm Deletion") : KI18n.i18nc("@action:button", "Delete")
                enabled: dialog.selectedId.length > 0
                onClicked: {
                    if (!dialog.confirmingDelete) {
                        dialog.confirmingDelete = true;
                        return;
                    }
                    const id = dialog.selectedId;
                    player.clear();
                    const ok = player.remove(id);
                    dialog.refresh();
                    dialog.message = ok ? KI18n.i18nc("@info", "Recording deleted.") : KI18n.i18nc("@info", "Could not delete the recording.");
                }
            }
        }

        RowLayout {
            visible: dialog.selectedId.length > 0
            Layout.fillWidth: true
            Controls.CheckBox {
                id: bookmarkCheck
                objectName: "recordingBookmarkCheckBox"
                text: KI18n.i18nc("@option:check", "Bookmark recording")
                enabled: dialog.selectedId.length > 0
                Accessible.name: text
            }
            Controls.Label {
                Layout.fillWidth: true
                wrapMode: Text.WordWrap
                text: KI18n.i18nc("@info", "Bookmarked recordings sort first. kwiNG never removes saved recordings automatically.")
            }
        }
        Controls.TextArea {
            id: recordingNote
            objectName: "recordingNoteTextArea"
            visible: dialog.selectedId.length > 0
            Layout.fillWidth: true
            Layout.preferredHeight: Kirigami.Units.gridUnit * 3
            enabled: dialog.selectedId.length > 0
            maximumLength: 1024
            placeholderText: KI18n.i18nc("@label:placeholder", "Add a note to this saved recording…")
            textFormat: TextEdit.PlainText
            wrapMode: TextEdit.Wrap
            Accessible.name: KI18n.i18nc("@info:accessibility", "Saved recording note")
        }
        RowLayout {
            visible: dialog.selectedId.length > 0
            Layout.fillWidth: true
            Controls.Button {
                objectName: "saveRecordingDetailsButton"
                text: KI18n.i18nc("@action:button", "Save Details")
                enabled: dialog.selectedId.length > 0 && !!dialog.metadataRevision
                onClicked: dialog.saveRecordingMetadata()
            }
            Controls.Label {
                Layout.fillWidth: true
                wrapMode: Text.WordWrap
                text: KI18n.i18nc("@info", "Notes are stored with this recording on this device and are not included in portable exports.")
            }
        }

        Flow {
            Layout.fillWidth: true
            spacing: Kirigami.Units.smallSpacing
            Controls.Button {
                text: KI18n.i18nc("@action:button", "Import .cast…")
                onClicked: castSource.open()
            }
            Controls.ComboBox {
                id: castFormat
                model: [KI18n.i18nc("@label", "asciicast v3"), KI18n.i18nc("@label", "asciicast v2")]
                currentIndex: 0
                Accessible.name: KI18n.i18nc("@info:accessibility", "Portable recording export format")
            }
            Controls.Button {
                text: KI18n.i18nc("@action:button", "Export .cast…")
                enabled: listBox.currentIndex >= 0 && !dialog.records[listBox.currentIndex]?.wallClock
                onClicked: {
                    castDestination.reviewedId = dialog.selectedId;
                    castDestination.reviewedVersion = castFormat.currentIndex === 1 ? 2 : 3;
                    castDestination.open();
                }
            }
            Controls.Button {
                text: KI18n.i18nc("@action:button", "Export Log…")
                enabled: listBox.currentIndex >= 0 && !!dialog.records[listBox.currentIndex]?.wallClock
                onClicked: { logDestination.reviewedIds = [dialog.selectedId]; logDestination.open(); }
            }
            Controls.Button {
                text: KI18n.i18nc("@action:button","Export saved segments…")
                visible: !!dialog.records[listBox.currentIndex]?.group
                enabled: {
                    const group=dialog.records[listBox.currentIndex]?.group;
                    const rows=dialog.records.filter(row => row.group === group).sort((a,b) => a.segment-b.segment);
                    return !!group && rows.length > 1 && rows.every((row,index) => row.segment === index+1);
                }
                onClicked: {
                    const group=dialog.records[listBox.currentIndex].group;
                    logDestination.reviewedIds=dialog.records.filter(row => row.group === group).sort((a,b) => a.segment-b.segment).map(row => row.id);
                    logDestination.open();
                }
                Controls.ToolTip.visible: hovered || activeFocus
                Controls.ToolTip.text: KI18n.i18nc("@info","Export the currently listed consecutive saved segments, not uncommitted live output. Elapsed time resets per segment.")
            }
        }

        Controls.TabBar {
            id:replayMode
            Layout.fillWidth:true
            visible:player.loaded
            AccentedTabButton { text:KI18n.i18nc("@title:tab","Graphical viewport") }
            AccentedTabButton { text:KI18n.i18nc("@title:tab","Accessible text") }
        }
        SharedScreenView {
            playback:player
            Layout.fillWidth:true; Layout.fillHeight:true
            visible:player.loaded&&player.hasScreen&&replayMode.currentIndex===0
            Accessible.name:KI18n.i18nc("@info:accessibility","Read-only recorded terminal viewport; text available in adjacent tab")
            Accessible.role:Accessible.Graphic
        }
        Controls.ScrollView {
            Layout.fillWidth: true
            Layout.fillHeight: true
            visible:!player.loaded||!player.hasScreen||replayMode.currentIndex===1
            WorkspaceTextArea {
                id: replayText
                objectName: "recordingPlaybackText"
                readOnly: true
                text: player.text
                textFormat: TextEdit.PlainText
                wrapMode: TextEdit.NoWrap
                selectByMouse: true
                font.family: "monospace"
                Accessible.name: KI18n.i18nc("@info:accessibility", "Read-only recording output")
                onTextChanged: cursorPosition = length
            }
        }

        RowLayout {
            Layout.fillWidth: true
            Controls.Button {
                text: player.playing ? KI18n.i18nc("@action:button", "Pause Replay") : KI18n.i18nc("@action:button", "Play")
                icon.name: player.playing ? "media-playback-pause" : "media-playback-start"
                enabled: player.loaded && !player.busy
                onClicked: player.setPlaying(!player.playing)
            }
            Controls.Slider {
                id: timeline
                Layout.fillWidth: true
                from: 0
                to: Math.max(1, player.duration)
                value: player.position
                enabled: player.loaded
                Accessible.name: KI18n.i18nc("@info:accessibility", "Recording position")
                onMoved: if (!pressed) player.seek(Math.round(value))
                onPressedChanged: {
                    if (pressed) player.setPlaying(false);
                    else if (player.loaded) player.seek(Math.round(value));
                }
            }
            Controls.Label { text: dialog.timeLabel(player.position) + " / " + dialog.timeLabel(player.duration) }
            Controls.ComboBox {
                model:["0.5×","1×","2×","4×"]; currentIndex:1
                enabled:player.loaded
                Accessible.name:KI18n.i18nc("@info:accessibility","Replay speed")
                onActivated:player.speed=[0.5,1.0,2.0,4.0][currentIndex]
            }
            Controls.BusyIndicator {
                running: player.busy
                visible: running
                Layout.preferredWidth: Kirigami.Units.gridUnit * 2
                Layout.preferredHeight: Kirigami.Units.gridUnit * 2
                Accessible.name: KI18n.i18nc("@info:accessibility", "Loading recording")
            }
        }

        RowLayout {
            Layout.fillWidth: true
            visible: player.markers.length > 0
            Controls.Label {
                text: KI18n.i18nc("@label", "Recording markers")
            }
            Controls.ComboBox {
                Layout.fillWidth: true
                model: player.markers.map(marker => marker.label.length > 0
                    ? marker.label + " · " + dialog.timeLabel(marker.time)
                    : dialog.timeLabel(marker.time))
                displayText: currentIndex < 0 ? KI18n.i18nc("@info:placeholder", "Jump to marker…") : currentText
                Accessible.name: KI18n.i18nc("@info:accessibility", "Recording markers")
                onActivated: {
                    if (currentIndex >= 0 && currentIndex < player.markers.length)
                        player.seek(player.markers[currentIndex].time);
                }
            }
            Controls.Label {
                visible: player.markersTruncated
                text: KI18n.i18nc("@info", "Showing the first 256 markers.")
                Accessible.name: text
            }
        }

        Controls.Label {
            Layout.fillWidth: true
            visible: text.length > 0
            wrapMode: Text.WordWrap
            textFormat: Text.PlainText
            text: player.error.length > 0 ? player.error : dialog.message
            Accessible.role: Accessible.StatusBar
            Accessible.name: text
            onTextChanged: if (visible && this.text.length > 0) Accessible.announce(this.text, Accessible.Polite)
        }
    }
}
