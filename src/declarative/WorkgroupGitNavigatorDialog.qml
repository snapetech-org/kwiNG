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
    objectName: "workgroupGitNavigatorDialog"
    required property TabModel sessionModel
    property TerminalSession targetSession: null
    property string selectedBase: "HEAD"
    property string selectedFile: ""
    property string statusText: ""
    property var snapshot: ({})
    property int requestId: 0
    property bool refreshing: false
    property string pendingNavigationAction: ""

    modal: true
    anchors.centerIn: parent
    width: Math.min(parent.width - Kirigami.Units.largeSpacing * 2, Kirigami.Units.gridUnit * 48)
    title: KI18n.i18nc("@title:window", "Workgroup Git Navigator")
    standardButtons: Controls.Dialog.Close

    readonly property var files: snapshot.files ?? []
    readonly property var bases: snapshot.bases ?? []
    readonly property string commandPreview: !refreshing && targetSession && selectedFile.length > 0 && snapshot.ok
        ? sessionModel.previewWorkgroupFileCommand(targetSession, selectedFile, snapshot.baseOid) : ""

    function refresh(): void {
        if (!targetSession || !sessionModel.workgroupGitSupported(targetSession)) {
            statusText = KI18n.i18nc("@info", "Git navigation currently requires a local, non-container Workgroup session.")
            snapshot = ({})
            requestId = 0
            refreshing = false
            pendingNavigationAction = ""
            return
        }
        const nextRequest = sessionModel.refreshWorkgroupGitSnapshot(targetSession, selectedBase)
        if (nextRequest === 0) {
            statusText = KI18n.i18nc("@info", "The session is no longer an active Workgroup member.")
            refreshing = false
            pendingNavigationAction = ""
            return
        }
        requestId = nextRequest
        refreshing = true
        statusText = KI18n.i18nc("@info", "Reading Git status…")
    }

    function openForSession(session: TerminalSession, action: string): void {
        if (!session) return
        action = action ?? "open"
        if (visible && targetSession === session) {
            if (action === "git-refresh") refresh()
            else if (action === "git-previous" || action === "git-next") {
                if (refreshing) pendingNavigationAction = action
                else selectOffset(action === "git-previous" ? -1 : 1)
            }
            return
        }
        targetSession = session
        selectedBase = "HEAD"
        selectedFile = ""
        snapshot = ({})
        statusText = ""
        pendingNavigationAction = action === "git-previous" || action === "git-next" ? action : ""
        open()
        refresh()
    }

    function selectOffset(offset: int): void {
        if (files.length === 0) return
        const current = Math.max(0, files.indexOf(selectedFile))
        const next = Math.max(0, Math.min(files.length - 1, current + offset))
        selectedFile = files[next]
        changedFilePicker.currentIndex = next
    }

    function copyBranch(): void {
        if (!snapshot.ok || !sessionModel.copyWorkgroupGitBranch(targetSession, snapshot.branch)) return
        statusText = KI18n.i18nc("@info", "Copied branch %1.", snapshot.branch)
    }

    Connections {
        target: dialog.sessionModel
        function onWorkgroupGitSnapshotReady(session, requestId, result): void {
            if (session !== dialog.targetSession || requestId !== dialog.requestId) return
            dialog.refreshing = false
            dialog.snapshot = result
            if (result.ok) {
                dialog.statusText = KI18n.i18nc("@info", "%1 · %2 changed files", result.branch, result.changedCount)
                if (!dialog.files.includes(dialog.selectedFile)) dialog.selectedFile = dialog.files.length > 0 ? dialog.files[0] : ""
                changedFilePicker.currentIndex = dialog.files.indexOf(dialog.selectedFile)
                if (dialog.pendingNavigationAction.length > 0) {
                    const offset = dialog.pendingNavigationAction === "git-previous" ? -1 : 1
                    dialog.pendingNavigationAction = ""
                    dialog.selectOffset(offset)
                }
            } else {
                dialog.statusText = result.message ?? KI18n.i18nc("@info", "Could not read Git status.")
                dialog.selectedFile = ""
                dialog.pendingNavigationAction = ""
            }
        }
    }

    Timer {
        interval: 5000
        repeat: true
        running: dialog.visible && dialog.targetSession !== null
        onTriggered: dialog.refresh()
    }

    contentItem: ColumnLayout {
        spacing: Kirigami.Units.smallSpacing

        Controls.Label {
            objectName: "workgroupGitStatus"
            Layout.fillWidth: true
            text: dialog.statusText
            wrapMode: Text.WordWrap
            Accessible.role: Accessible.StatusBar
        }
        RowLayout {
            Layout.fillWidth: true
            Controls.Label { text: KI18n.i18nc("@label", "Compare against") }
            Controls.ComboBox {
                id: basePicker
                objectName: "workgroupGitBasePicker"
                Layout.fillWidth: true
                model: dialog.bases
                textRole: "label"
                valueRole: "value"
                currentIndex: Math.max(0, indexOfValue(dialog.snapshot.base ?? dialog.selectedBase))
                Accessible.name: KI18n.i18nc("@label", "Git comparison base")
                onActivated: {
                    dialog.selectedBase = currentValue
                    dialog.snapshot = ({})
                    dialog.selectedFile = ""
                    dialog.refresh()
                }
            }
            Controls.ToolButton {
                text: KI18n.i18nc("@action:button", "Copy Branch")
                icon.name: "edit-copy"
                enabled: dialog.snapshot.ok === true && (dialog.snapshot.branch?.length ?? 0) > 0 && !dialog.refreshing
                Accessible.name: KI18n.i18nc("@action:button", "Copy the current Git branch to the clipboard")
                onClicked: dialog.copyBranch()
            }
            Controls.ToolButton {
                text: KI18n.i18nc("@action:button", "Refresh")
                icon.name: "view-refresh"
                onClicked: dialog.refresh()
            }
        }
        RowLayout {
            Layout.fillWidth: true
            Controls.ToolButton {
                text: KI18n.i18nc("@action:button", "Previous file")
                icon.name: "go-up"
                enabled: changedFilePicker.currentIndex > 0
                onClicked: dialog.selectOffset(-1)
            }
            Controls.ComboBox {
                id: changedFilePicker
                objectName: "workgroupChangedFilePicker"
                Layout.fillWidth: true
                model: dialog.files
                Accessible.name: KI18n.i18nc("@label", "Changed files")
                onActivated: dialog.selectedFile = currentText
            }
            Controls.ToolButton {
                text: KI18n.i18nc("@action:button", "Next file")
                icon.name: "go-down"
                enabled: changedFilePicker.currentIndex >= 0 && changedFilePicker.currentIndex + 1 < dialog.files.length
                onClicked: dialog.selectOffset(1)
            }
        }
        WorkspaceTextArea {
            objectName: "workgroupFileCommandPreview"
            Layout.fillWidth: true
            Layout.preferredHeight: Kirigami.Units.gridUnit * 5
            readOnly: true
            selectByMouse: true
            textFormat: TextEdit.PlainText
            wrapMode: TextEdit.WrapAnywhere
            text: dialog.commandPreview
            placeholderText: KI18n.i18nc("@info:placeholder", "Configure a per-file command in this Workgroup session to run a selected file")
            Accessible.name: KI18n.i18nc("@info:accessibility", "Exact command for the selected file")
        }
        RowLayout {
            Layout.fillWidth: true
            Controls.Label {
                Layout.fillWidth: true
                visible: dialog.snapshot.truncated ?? false
                text: KI18n.i18nc("@info", "Showing the first 500 changed files.")
                wrapMode: Text.WordWrap
            }
            Controls.Button {
                text: KI18n.i18nc("@action:button", "Run for Selected File")
                icon.name: "system-run"
                enabled: dialog.commandPreview.length > 0 && dialog.targetSession && !dialog.targetSession.readOnly
                onClicked: {
                    if (dialog.sessionModel.runWorkgroupFileCommand(dialog.targetSession, dialog.selectedFile, dialog.snapshot.baseOid)) {
                        dialog.statusText = KI18n.i18nc("@info", "The previewed command was sent to the selected Workgroup session.")
                    } else {
                        dialog.statusText = KI18n.i18nc("@info", "The command could not be sent. Review the session and command again.")
                    }
                }
            }
        }
    }

    onClosed: {
        targetSession = null
        snapshot = ({})
        statusText = ""
        requestId = 0
        refreshing = false
        pendingNavigationAction = ""
    }
}
