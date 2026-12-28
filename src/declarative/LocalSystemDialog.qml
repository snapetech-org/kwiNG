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
    objectName: "localSystemDialog"
    required property TabModel sessionModel
    property var snapshot: ({processes: []})
    property string message: ""
    modal: true
    anchors.centerIn: parent
    width: Math.min(parent.width - Kirigami.Units.largeSpacing * 2, Kirigami.Units.gridUnit * 43)
    height: Math.min(parent.height - Kirigami.Units.largeSpacing * 2, Kirigami.Units.gridUnit * 32)
    title: KI18n.i18nc("@title:window", "Local System Overview")
    standardButtons: Controls.Dialog.Close

    function refresh(): void {
        snapshot = sessionModel.localSystemSnapshot();
        message = "";
    }
    onAboutToShow: refresh()
    onClosed: {
        snapshot = ({processes: []});
        query.clear();
        message = "";
    }

    contentItem: ColumnLayout {
        Controls.Label {
            Layout.fillWidth: true
            wrapMode: Text.WordWrap
            text: KI18n.i18nc("@info", "Read-only snapshot of the machine running kwiNG, not the remote host. Linux process rows show only processes owned by the current user; command lines and environments are not read.")
        }
        RowLayout {
            Layout.fillWidth: true
            ColumnLayout {
                Layout.fillWidth: true
                Controls.Label {
                    Layout.fillWidth: true
                    textFormat: Text.PlainText
                    text: dialog.snapshot.os ?? ""
                    font.bold: true
                    elide: Text.ElideRight
                }
                Controls.Label {
                    Layout.fillWidth: true
                    textFormat: Text.PlainText
                    text: dialog.snapshot.kernel ?? ""
                    elide: Text.ElideRight
                }
                Controls.Label {
                    Layout.fillWidth: true
                    textFormat: Text.PlainText
                    text: KI18n.i18nc("@info", "%1 · %2 logical CPUs", dialog.snapshot.architecture ?? "", dialog.snapshot.threads ?? 0)
                }
            }
            Controls.Button {
                text: KI18n.i18nc("@action:button", "Refresh")
                icon.name: "view-refresh"
                onClicked: dialog.refresh()
            }
        }
        RowLayout {
            Layout.fillWidth: true
            ColumnLayout {
                Layout.fillWidth: true
                Controls.Label {
                    text: KI18n.i18nc("@label", "Memory")
                    font.bold: true
                }
                Controls.Label {
                    Layout.fillWidth: true
                    text: dialog.snapshot.memoryLabel ?? ""
                    wrapMode: Text.WordWrap
                }
                Controls.ProgressBar {
                    Layout.fillWidth: true
                    visible: dialog.snapshot.memoryValid ?? false
                    value: dialog.snapshot.memoryUsed ?? 0
                    Accessible.name: KI18n.i18nc("@info:accessibility", "Used memory")
                }
            }
            ColumnLayout {
                Layout.fillWidth: true
                Controls.Label {
                    text: KI18n.i18nc("@label", "Current local volume")
                    font.bold: true
                }
                Controls.Label {
                    Layout.fillWidth: true
                    text: dialog.snapshot.diskLabel ?? ""
                    wrapMode: Text.WordWrap
                }
                Controls.ProgressBar {
                    Layout.fillWidth: true
                    visible: dialog.snapshot.diskValid ?? false
                    value: dialog.snapshot.diskUsed ?? 0
                    Accessible.name: KI18n.i18nc("@info:accessibility", "Unavailable volume space")
                }
            }
        }
        Controls.Label {
            Layout.fillWidth: true
            text: KI18n.i18nc("@info", "Load (1 / 5 / 15 min): %1", dialog.snapshot.load || KI18n.i18nc("@info", "Unavailable"))
        }
        RowLayout {
            Layout.fillWidth: true
            Controls.TextField {
                id: query
                Layout.fillWidth: true
                placeholderText: KI18n.i18nc("@info:placeholder", "Filter by name, PID or parent PID")
                Accessible.name: placeholderText
                enabled: dialog.snapshot.processAvailable ?? false
            }
            Controls.Label {
                text: KI18n.i18nc("@info", "%1 process(es)", dialog.snapshot.processes.length)
            }
        }
        Controls.ScrollView {
            Layout.fillWidth: true
            Layout.fillHeight: true
            contentWidth: availableWidth
            WorkspaceList {
                listName: KI18n.i18nc("@region", "Local processes")
                readingOnly: true
                clip: true
                model: dialog.snapshot.processes.filter(p => p.name.toLowerCase().includes(query.text.toLowerCase())
                    || String(p.pid).includes(query.text) || String(p.parent).includes(query.text))
                delegate: Controls.Frame {
                    id: processRow
                    required property var modelData
                    width: ListView.view.width
                    background: Rectangle {
                        color: processRow.modelData.pane || processRow.modelData.foreground
                            ? Qt.alpha(Kirigami.Theme.highlightColor, 0.16) : "transparent"
                    }
                    Accessible.role: Accessible.ListItem
                    Accessible.focusable: true
                    Accessible.focused: activeFocus
                    Accessible.description: KI18n.i18nc("@info", "Parent %1, %2, %3", modelData.parent, modelData.state, modelData.memory)
                    Accessible.selected: false
                    Accessible.name: processRow.modelData.name + ", " + KI18n.i18nc("@info:accessibility", "PID %1", processRow.modelData.pid)
                        + (processRow.modelData.foreground ? ", " + KI18n.i18nc("@info:accessibility", "foreground process") : "")
                        + (processRow.modelData.pane ? ", " + KI18n.i18nc("@info:accessibility", "pane process") : "")
                    contentItem: RowLayout {
                        ColumnLayout {
                            Layout.fillWidth: true
                            Controls.Label {
                                Layout.fillWidth: true
                                textFormat: Text.PlainText
                                elide: Text.ElideRight
                                text: processRow.modelData.name
                            }
                            Controls.Label {
                                Layout.fillWidth: true
                                textFormat: Text.PlainText
                                elide: Text.ElideRight
                                text: KI18n.i18nc("@info", "PID %1 · Parent %2 · %3", processRow.modelData.pid, processRow.modelData.parent, processRow.modelData.state)
                            }
                        }
                        Controls.Label {
                            text: processRow.modelData.foreground ? KI18n.i18nc("@info", "Foreground") : processRow.modelData.pane ? KI18n.i18nc("@info", "Pane process") : ""
                            visible: text.length > 0
                        }
                        Controls.Label {
                            text: processRow.modelData.memory
                            textFormat: Text.PlainText
                        }
                    }
                }
            }
        }
        Controls.Label {
            Layout.fillWidth: true
            wrapMode: Text.WordWrap
            text: !dialog.snapshot.processAvailable ? KI18n.i18nc("@info", "Local process enumeration is unavailable.")
                : dialog.snapshot.truncated ? KI18n.i18nc("@info", "Snapshot capped at 512 readable processes or 8192 directory entries.") : KI18n.i18nc("@info", "Sorted by pane relevance, then resident memory.")
        }
        RowLayout {
            Layout.fillWidth: true
            Controls.Label {
                Layout.fillWidth: true
                text: dialog.snapshot.time ?? ""
                textFormat: Text.PlainText
            }
            Controls.Button {
                text: KI18n.i18nc("@action:button", "Copy System Summary")
                enabled: !!dialog.snapshot.summary
                onClicked: dialog.message = dialog.sessionModel.copyDraft(dialog.snapshot.summary)
                    ? KI18n.i18nc("@info", "Copied summary without host name, paths or process names.") : KI18n.i18nc("@info", "Clipboard unavailable.")
            }
        }
        Controls.Label {
            Layout.fillWidth: true
            wrapMode: Text.WordWrap
            text: dialog.message
            visible: text.length > 0
            Accessible.role: Accessible.StatusBar
            Accessible.name: text
            onTextChanged: if (visible && this.text.length > 0) Accessible.announce(this.text, Accessible.Polite)
        }
    }
}
