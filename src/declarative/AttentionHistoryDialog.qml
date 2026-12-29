// SPDX-FileCopyrightText: 2026 SnapeTech contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL
pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls as Controls
import QtQuick.Layouts
import org.kde.ki18n
import org.kde.kirigami as Kirigami

Controls.Dialog {
    id: dialog
    objectName: "attentionHistoryDialog"
    required property var desktopIntegration
    modal: true
    anchors.centerIn: parent
    width: Math.min(parent.width - Kirigami.Units.largeSpacing * 2, Kirigami.Units.gridUnit * 34)
    height: Math.min(parent.height - Kirigami.Units.largeSpacing * 2, Kirigami.Units.gridUnit * 24)
    title: KI18n.i18nc("@title:window", "Attention History")
    standardButtons: Controls.Dialog.Close

    contentItem: ColumnLayout {
        Controls.Label {
            Layout.fillWidth: true
            text: KI18n.i18nc("@info", "Review recent terminal bells, activity, silence, output watches, process exits, and shell command completions or failures. This window keeps event type and time only; it does not retain terminal output, command text, or notification bodies. History is in memory and clears when the window closes or a pane becomes private.")
            wrapMode: Text.WordWrap
        }
        RowLayout {
            Layout.fillWidth: true
            Controls.Label {
                Layout.fillWidth: true
                text: KI18n.i18np("%1 recent event", "%1 recent events", dialog.desktopIntegration.attentionHistory.length)
            }
            Controls.Button {
                text: KI18n.i18nc("@action:button", "Clear History")
                enabled: dialog.desktopIntegration.attentionHistory.length > 0
                onClicked: dialog.desktopIntegration.clearAttentionHistory()
            }
        }
        Controls.ScrollView {
            Layout.fillWidth: true
            Layout.fillHeight: true
            contentWidth: availableWidth
            ListView {
                id: historyList
                objectName: "attentionHistoryList"
                clip: true
                focus: true
                activeFocusOnTab: true
                keyNavigationEnabled: true
                keyNavigationWraps: true
                Accessible.name: KI18n.i18nc("@info:accessibility", "Recent attention events")
                Accessible.description: KI18n.i18nc("@info:accessibility", "Use the arrow keys to review recent events. Press Enter to show the selected pane when it is still open; use Tab to reach Dismiss.")
                Keys.onReturnPressed: event => {
                    const row = dialog.desktopIntegration.attentionHistory[historyList.currentIndex];
                    if (row?.open && dialog.desktopIntegration.openAttentionEvent(row.id)) dialog.close();
                    event.accepted = true;
                }
                Keys.onEnterPressed: event => {
                    const row = dialog.desktopIntegration.attentionHistory[historyList.currentIndex];
                    if (row?.open && dialog.desktopIntegration.openAttentionEvent(row.id)) dialog.close();
                    event.accepted = true;
                }
                model: dialog.desktopIntegration.attentionHistory
                spacing: Kirigami.Units.smallSpacing
                delegate: Controls.Frame {
                    required property var modelData
                    width: ListView.view.width
                    padding: Kirigami.Units.smallSpacing
                    RowLayout {
                        anchors.fill: parent
                        ColumnLayout {
                            Layout.fillWidth: true
                            Controls.Label {
                                Layout.fillWidth: true
                                text: modelData.kind
                                font.bold: true
                                textFormat: Text.PlainText
                            }
                            Controls.Label {
                                Layout.fillWidth: true
                                text: modelData.target + " · " + modelData.time
                                wrapMode: Text.WordWrap
                                textFormat: Text.PlainText
                            }
                        }
                        Controls.Button {
                            text: KI18n.i18nc("@action:button", "Show Pane")
                            enabled: modelData.open
                            Accessible.name: KI18n.i18nc("@action:button", "Show pane for %1", modelData.kind)
                            onClicked: {
                                if (dialog.desktopIntegration.openAttentionEvent(modelData.id))
                                    dialog.close();
                            }
                        }
                        Controls.Button {
                            text: KI18n.i18nc("@action:button", "Dismiss")
                            Accessible.name: KI18n.i18nc("@action:button", "Dismiss %1 event", modelData.kind)
                            onClicked: dialog.desktopIntegration.removeAttentionEvent(modelData.id)
                        }
                    }
                }
            }
        }
        Controls.Label {
            Layout.fillWidth: true
            visible: dialog.desktopIntegration.attentionHistory.length === 0
            text: KI18n.i18nc("@info", "No attention events are retained for this window.")
            wrapMode: Text.WordWrap
        }
    }
}
