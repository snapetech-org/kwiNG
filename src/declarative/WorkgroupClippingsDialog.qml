// SPDX-License-Identifier: GPL-2.0-or-later
pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls as Controls
import QtQuick.Layouts
import org.kde.ki18n
import org.kde.kirigami as Kirigami
import io.github.snapetech_org.kwing

Controls.Dialog {
    id: dialog
    objectName: "workgroupClippingsDialog"
    required property TabModel sessionModel
    property TerminalSession targetSession: null
    property var clippingRows: []
    property var selectedIds: []
    property string statusText: ""

    modal: true
    anchors.centerIn: parent
    width: Math.min(parent.width - 32, Kirigami.Units.gridUnit * 54)
    height: Math.min(parent.height - 32, Kirigami.Units.gridUnit * 38)
    title: KI18n.i18nc("@title:window", "Workgroup Clippings")
    standardButtons: Controls.Dialog.Close

    function refresh(): void {
        if (!targetSession || sessionModel.activeWorkgroup(targetSession).length === 0) {
            clippingRows = []
            selectedIds = []
            return
        }
        clippingRows = sessionModel.workgroupClippings(targetSession)
        selectedIds = selectedIds.filter(id => clippingRows.some(row => row.id === id))
    }

    function openForSession(session: TerminalSession): void {
        targetSession = session
        selectedIds = []
        statusText = ""
        refresh()
        open()
    }

    function setSelected(id: string, selected: bool): void {
        const next = selectedIds.filter(current => current !== id)
        if (selected) next.push(id)
        selectedIds = next
    }

    function addClipping(): void {
        if (!targetSession) return
        const id = sessionModel.addWorkgroupClipping(targetSession, titleField.text.trim(), detailField.text)
        if (id.length === 0) {
            statusText = KI18n.i18nc("@info", "Enter a title and detail with supported text, and keep the Workgroup under its clipping limit.")
            return
        }
        titleField.text = ""
        detailField.text = ""
        selectedIds = [id]
        refresh()
        statusText = KI18n.i18nc("@info", "Clipping added to this Workgroup.")
    }

    function removeClipping(id: string): void {
        if (targetSession && sessionModel.removeWorkgroupClipping(targetSession, id)) {
            selectedIds = selectedIds.filter(current => current !== id)
            refresh()
        }
    }

    function copySelected(): void {
        if (targetSession && sessionModel.copyWorkgroupClippings(targetSession, selectedIds))
            statusText = KI18n.i18nc("@info", "Selected clippings copied to the clipboard.")
        else
            statusText = KI18n.i18nc("@info", "Select available clippings before copying.")
    }

    function sendSelected(): void {
        if (targetSession && sessionModel.sendWorkgroupClippings(targetSession, selectedIds)) {
            refresh()
            statusText = KI18n.i18nc("@info", "Selected clippings sent to the Workgroup's main session without pressing Enter.")
        } else {
            statusText = KI18n.i18nc("@info", "The main session cannot accept the selected clippings right now.")
        }
    }

    onAboutToShow: refresh()

    Connections {
        target: dialog.sessionModel
        function onWorkgroupClippingsChanged(name): void {
            if (dialog.targetSession && dialog.sessionModel.activeWorkgroup(dialog.targetSession) === name)
                dialog.refresh()
        }
        function onWorkgroupChanged(): void { dialog.refresh() }
    }

    contentItem: ColumnLayout {
        spacing: Kirigami.Units.smallSpacing

        Controls.Label {
            Layout.fillWidth: true
            wrapMode: Text.WordWrap
            text: KI18n.i18nc("@info", "Clippings are shared by every session in the active Workgroup. Add a finding or note, select one or more entries, then copy or send them to the main session.")
        }

        Item {
            Layout.fillWidth: true
            Layout.fillHeight: true
            ListView {
                id: clippingList
                objectName: "workgroupClippingList"
                anchors.fill: parent
                clip: true
                spacing: Kirigami.Units.smallSpacing
                model: dialog.clippingRows
                delegate: Controls.Frame {
                    required property var modelData
                    width: ListView.view.width

                    RowLayout {
                        anchors.fill: parent
                        Controls.CheckBox {
                            checked: dialog.selectedIds.includes(modelData.id)
                            Accessible.name: KI18n.i18nc("@label", "Select clipping %1", modelData.title)
                            onToggled: dialog.setSelected(modelData.id, checked)
                        }
                        ColumnLayout {
                            Layout.fillWidth: true
                            Controls.Label {
                                Layout.fillWidth: true
                                text: modelData.title
                                font.bold: true
                                wrapMode: Text.WordWrap
                            }
                            Controls.Label {
                                Layout.fillWidth: true
                                text: modelData.detail
                                textFormat: Text.MarkdownText
                                wrapMode: Text.WordWrap
                            }
                            Controls.Label {
                                text: modelData.sentToMain
                                    ? KI18n.i18nc("@info", "Sent to main · %1", modelData.source)
                                    : KI18n.i18nc("@info", "From %1", modelData.source)
                                opacity: 0.7
                            }
                        }
                        Controls.ToolButton {
                            icon.name: "edit-delete"
                            text: KI18n.i18nc("@action:button", "Remove")
                            Accessible.name: KI18n.i18nc("@action:button", "Remove clipping %1", modelData.title)
                            onClicked: dialog.removeClipping(modelData.id)
                        }
                    }
                }
            }
            Controls.Label {
                anchors.centerIn: clippingList
                visible: dialog.clippingRows.length === 0
                text: KI18n.i18nc("@info", "No clippings in this Workgroup yet.")
            }
        }

        Controls.Label { text: KI18n.i18nc("@title:group", "New clipping"); font.bold: true }
        Controls.TextField {
            id: titleField
            objectName: "workgroupClippingTitle"
            Layout.fillWidth: true
            maximumLength: 80
            placeholderText: KI18n.i18nc("@label", "Title")
            Accessible.name: KI18n.i18nc("@label", "Clipping title")
        }
        Controls.TextArea {
            id: detailField
            objectName: "workgroupClippingDetail"
            Layout.fillWidth: true
            Layout.preferredHeight: Kirigami.Units.gridUnit * 5
            placeholderText: KI18n.i18nc("@label", "Detail or review finding")
            wrapMode: TextEdit.Wrap
            Accessible.name: KI18n.i18nc("@label", "Clipping detail")
        }

        Controls.Label {
            Layout.fillWidth: true
            visible: dialog.statusText.length > 0
            text: dialog.statusText
            wrapMode: Text.WordWrap
            textFormat: Text.PlainText
            Accessible.role: Accessible.StatusBar
        }
        RowLayout {
            Controls.Button {
                text: KI18n.i18nc("@action:button", "Add clipping")
                icon.name: "list-add"
                enabled: !!dialog.targetSession && titleField.text.trim().length > 0 && detailField.text.trim().length > 0
                onClicked: dialog.addClipping()
            }
            Item { Layout.fillWidth: true }
            Controls.Button {
                text: KI18n.i18nc("@action:button", "Copy selected")
                icon.name: "edit-copy"
                enabled: dialog.selectedIds.length > 0
                onClicked: dialog.copySelected()
            }
            Controls.Button {
                text: KI18n.i18nc("@action:button", "Send to main")
                icon.name: "go-next"
                enabled: dialog.selectedIds.length > 0
                onClicked: dialog.sendSelected()
            }
        }
    }
}
