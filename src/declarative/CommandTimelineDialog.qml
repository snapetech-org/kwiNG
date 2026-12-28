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
    property bool showHook: false
    readonly property string shellHook: dialog.sessionModel.commandTimelineHook(hookShell.currentValue ?? "bash")
    property var results: []
    property string selectedId: ""
    property var preview: null
    property string message: ""
    modal: true
    anchors.centerIn: parent
    width: Math.min(parent.width - Kirigami.Units.largeSpacing * 2, Kirigami.Units.gridUnit * 44)
    height: Math.min(parent.height - Kirigami.Units.largeSpacing * 2, Kirigami.Units.gridUnit * 31)
    title: KI18n.i18nc("@title:window", "Command Timeline")
    standardButtons: Controls.Dialog.Close
    readonly property var selected: results.find(row => row.id === selectedId) ?? null
    function refresh(): void {
        results = session?.commandResults() ?? [];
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
        selectedId = "";
        preview = null;
        message = "";
        capture.checked = false;
        showHook = false;
        filter.currentIndex = 0;
        refresh();
    }
    onClosed: {
        session = null;
        showHook = false;
        results = [];
        preview = null;
        selectedId = "";
        labelField.clear();
        message = "";
    }
    Connections {
        target: dialog.session
        function onCommandTimelineChanged(): void { if (dialog.visible) dialog.refresh(); }
        function onPrivatePaneChanged(): void { if (dialog.visible) dialog.refresh(); }
    }
    Timer { interval: 500; repeat: true; running: dialog.visible && !!dialog.session?.commandTracking; onTriggered: dialog.refresh() }

    function state(row): string {
        if (row.running) return KI18n.i18nc("@info:status", "Running");
        if (row.status < 0) return KI18n.i18nc("@info:status", "Unknown / interrupted");
        if (row.status === 0) return KI18n.i18nc("@info:status", "Success");
        return KI18n.i18nc("@info:status", "Exit %1", row.status);
    }
    contentItem: ColumnLayout {
        Controls.Label {
            Layout.fillWidth: true
            text: KI18n.i18nc("@info", "Track results reported by shell integration (OSC 133). Tracking begins at the next marked prompt; without shell marks, no command appears. Marks can be emitted by any terminal program; they are not verified process results. Nothing is saved to disk and keystrokes are not recorded.")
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
                model:[{label:"Bash 4.4+",value:"bash"},{label:"Zsh",value:"zsh"},{label:"Fish",value:"fish"},{label:"PowerShell + PSReadLine",value:"powershell"}]
                Accessible.name:KI18n.i18nc("@info:accessibility","Shell integration type")
            }
            Controls.Label {
                Layout.fillWidth: true
                text: KI18n.i18nc("@info", "Use only in the selected interactive shell without an existing OSC 133 integration. Review and copy this temporary hook, then paste and execute it yourself. It does not change startup files or save command text. Existing prompt hooks are retained; custom prompt setups may require separate configuration. PowerShell requires ConsoleHost with PSReadLine loaded.")
                wrapMode: Text.WordWrap
            }
            Controls.ScrollView {
                Layout.fillWidth: true
                Layout.preferredHeight: Kirigami.Units.gridUnit * 7
                Controls.TextArea {
                    text: dialog.shellHook; readOnly: true; textFormat: TextEdit.PlainText; selectByMouse: true
                    wrapMode: TextEdit.WrapAnywhere
                    Accessible.name: KI18n.i18nc("@info:accessibility", "Temporary shell integration hook to review and copy")
                }
            }
            Controls.Button {
                text: KI18n.i18nc("@action:button", "Copy reviewed shell hook")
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
            Controls.Button {
                text: dialog.session?.commandTracking ? KI18n.i18nc("@action:button", "Stop tracking") : KI18n.i18nc("@action:button", "Start tracking")
                enabled: !!dialog.session && !dialog.session.privatePane && (dialog.session.active || dialog.session.commandTracking)
                onClicked: {
                    if (dialog.session.commandTracking) dialog.session.stopCommandTracking();
                    else if (!dialog.session.startCommandTracking(capture.checked)) dialog.message = KI18n.i18nc("@info", "Tracking could not start.");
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
            Controls.Label {
                Layout.fillWidth: true
                text: dialog.session?.commandTracking
                    ? (dialog.session.commandOutputCapture ? KI18n.i18nc("@info:status", "Tracking with output") : KI18n.i18nc("@info:status", "Tracking metadata only"))
                    : KI18n.i18nc("@info:status", "Tracking off")
                font.bold: true
                wrapMode: Text.WordWrap
            }
        }
        RowLayout {
            Layout.fillWidth: true
            Controls.ComboBox {
                id: filter
                Layout.fillWidth: true
                model: [KI18n.i18nc("@item", "All results"), KI18n.i18nc("@item", "Failures"), KI18n.i18nc("@item", "Successful"), KI18n.i18nc("@item", "Unknown")]
                Accessible.name: KI18n.i18nc("@info:accessibility", "Filter command results")
            }
            Controls.Button {
                text: KI18n.i18nc("@action:button", "Clear timeline")
                enabled: dialog.results.length > 0
                onClicked: { dialog.session.clearCommandTimeline(); dialog.refresh(); }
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
                ListView {
                    clip: true
                    model: dialog.results.filter(row => filter.currentIndex === 0 || (filter.currentIndex === 1 && !row.running && row.status > 0)
                        || (filter.currentIndex === 2 && !row.running && row.status === 0) || (filter.currentIndex === 3 && !row.running && row.status < 0))
                    delegate: Controls.ItemDelegate {
                        id: result
                        required property var modelData
                        width: ListView.view.width
                        highlighted: dialog.selectedId === modelData.id
                        Accessible.selected: highlighted
                        text: modelData.label.length ? modelData.label : modelData.created
                        Accessible.description: dialog.state(modelData) + " · " + Math.max(0, modelData.duration) + " ms"
                        contentItem: ColumnLayout {
                            Controls.Label { Layout.fillWidth: true; text: result.text; elide: Text.ElideRight; textFormat: Text.PlainText; font.bold: true }
                            Controls.Label {
                                Layout.fillWidth: true
                                wrapMode: Text.WordWrap
                                text: dialog.state(result.modelData) + " · " + (Math.max(0, result.modelData.duration) / 1000).toFixed(1) + " s"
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
                        enabled: dialog.selected !== null
                        onClicked: {
                            if (!dialog.session.renameCommandResult(dialog.selectedId, labelField.text.trim()))
                                dialog.message = KI18n.i18nc("@info", "Invalid label.")
                        }
                    }
                    Controls.Button {
                        text: KI18n.i18nc("@action:button", "Remove")
                        enabled: dialog.selected !== null && !dialog.selected.running
                        onClicked: { dialog.session.removeCommandResult(dialog.selectedId); dialog.refresh(); }
                    }
                }
                Controls.Button {
                    text: KI18n.i18nc("@action:button", "Preview output")
                    enabled: !!dialog.selected?.captured && !dialog.selected.running
                    onClicked: {
                        const result = dialog.session.commandResultPreview(dialog.selectedId);
                        if (result.ok) dialog.preview = result;
                        else dialog.message = KI18n.i18nc("@info", "Output preview is unavailable.");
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
                    Controls.TextArea {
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
            onTextChanged: if (visible && text.length > 0) Accessible.announce(text, Accessible.Polite)
        }
    }
}
