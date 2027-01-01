// SPDX-FileCopyrightText: 2026 Eike Hein <hein@kde.org>
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL

pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls as Controls
import QtQuick.Layouts
import org.kde.ki18n
import org.kde.kirigami as Kirigami
import io.github.snapetech_org.kwing

FocusScope {
    id: content

    required property PaneNode pane
    required property TerminalSession session
    property TerminalWorkspace workspace: null
    property bool searchVisible: false
    property string searchText
    property var searchFilters: ({})
    property string activeWorkgroupName: ""
    readonly property TerminalTab tab: workspace ? workspace.tab : null
    readonly property alias terminalPane: terminalPane
    readonly property bool selected: content.tab && content.tab.currentSession === session
    property var workgroupToolbarItems: []
    property var usageGaugeState: workspace && session ? workspace.sessions.workgroupUsageGauge(session) : ({})

    function refreshWorkgroupToolbarItems(): void {
        activeWorkgroupName = workspace && session ? workspace.sessions.activeWorkgroup(session) : ""
        workgroupToolbarItems = workspace && session ? workspace.sessions.workgroupToolbarItems(session) : []
    }

    Component.onCompleted: refreshWorkgroupToolbarItems()
    onWorkspaceChanged: refreshWorkgroupToolbarItems()
    onSessionChanged: refreshWorkgroupToolbarItems()

    parent: workspace ? workspace.holderFor(pane) : null
    anchors.fill: parent
    visible: content.tab && (!content.tab.maximized || selected)
    focus: selected

    onParentChanged: {
        if (parent && tab && tab.currentSession === session && workspace.activeFocus)
            terminalPane.forceActiveFocus();
    }

    Connections {
        target: content.workspace ? content.workspace.sessions : null
        function onWorkgroupUsageGaugeChanged(changedSession): void {
            if (changedSession === content.session && content.workspace)
                content.usageGaugeState = content.workspace.sessions.workgroupUsageGauge(content.session)
        }
        function onWorkgroupChanged(): void {
            if (content.workspace) {
                content.refreshWorkgroupToolbarItems()
                content.usageGaugeState = content.workspace.sessions.workgroupUsageGauge(content.session)
            }
        }
    }

    function workgroupUsageSummary(): string {
        if (usageGaugeState.running) return KI18n.i18nc("@action:button", "AI Usage…")
        const bars = usageGaugeState.bars ?? []
        if (bars.length === 0) return KI18n.i18nc("@action:button", "AI Usage")
        return KI18n.i18nc("@action:button", "AI Usage %1%", Math.round(bars[0].fraction * 100))
    }

    function workgroupUsageDescription(): string {
        const bars = usageGaugeState.bars ?? []
        if (bars.length === 0) return (usageGaugeState.error ?? "").length > 0
            ? KI18n.i18nc("@label", "AI Usage: %1", usageGaugeState.error) : KI18n.i18nc("@label", "AI Usage")
        let details = ""
        for (const bar of bars) {
            const line = bar.label + ": " + Math.round(bar.fraction * 100) + "% used"
                + (bar.detail.length > 0 ? " (" + bar.detail + ")" : "")
            details += (details.length > 0 ? "\n" : "") + line
        }
        if ((usageGaugeState.error ?? "").length > 0) details += "\n" + usageGaugeState.error
        return KI18n.i18nc("@label", "AI Usage: %1", details)
    }

    function activate(): void {
        if (tab)
            tab.currentSession = session;

        terminalPane.terminal.forceActiveFocus();
    }

    Loader {
        id: headerLoader

        objectName: "paneHeaderLoader"
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.top: parent.top
        height: item ? item.implicitHeight : 0
        active: !!content.tab && !!content.session && (content.session.privilegeBoundary || (content.tab.paneCount > 1 && content.session.settings.showPaneHeaders))
        sourceComponent: Component {
            PaneHeader {
                id: header

                session: content.session
                tab: content.tab
                active: content.selected

                onFocusRequested: content.activate()
                onCloseRequested: content.workspace.closePaneRequested(content.session)
                onMenuRequested: position => content.workspace.paneMenuRequested(mapToItem(content.workspace, position))
                onDragRequested: hotSpot => content.workspace.dragPaneRequested(content.session, header, hotSpot)
            }
        }
    }

    Loader {
        id: messages
        objectName: "sessionStatusMessagesLoader"

        anchors.left: parent.left
        anchors.right: parent.right
        anchors.top: headerLoader.bottom
        active: !!content.session && (content.session.errorString.length > 0 || content.session.finished)
        sourceComponent: Component {
            ColumnLayout {
                spacing: 0

                Kirigami.InlineMessage {
                    objectName: "sessionErrorMessage"
                    readonly property string accessibleStatus: content.session ? content.session.errorString : ""
                    property string lastAnnouncedStatus: ""
                    Layout.fillWidth: true
                    position: Kirigami.InlineMessage.Position.Header
                    visible: accessibleStatus.length > 0
                    type: Kirigami.MessageType.Error
                    text: TextFormatting.plainTextToHtml(accessibleStatus)
                    Accessible.role: Accessible.StatusBar
                    Accessible.name: accessibleStatus
                    Component.onCompleted: announceStatus()
                    onAccessibleStatusChanged: announceStatus()

                    function announceStatus(): void {
                        if (accessibleStatus.length === 0) {
                            lastAnnouncedStatus = "";
                            return;
                        }
                        if (accessibleStatus === lastAnnouncedStatus)
                            return;
                        lastAnnouncedStatus = accessibleStatus;
                        Accessible.announce(accessibleStatus, Accessible.Polite);
                    }
                }

                Kirigami.InlineMessage {
                    objectName: "sessionExitMessage"
                    readonly property string accessibleStatus: !content.session || !content.session.finished || content.session.errorString
                        ? ""
                        : content.session.exitCode !== 0
                            ? KI18n.i18nc("@info", "Process exited with status %1.", content.session.exitCode)
                            : KI18n.i18nc("@info", "Process finished.")
                    property string lastAnnouncedStatus: ""
                    Layout.fillWidth: true
                    position: Kirigami.InlineMessage.Position.Header
                    visible: accessibleStatus.length > 0
                    type: content.session && content.session.exitCode !== 0 ? Kirigami.MessageType.Warning : Kirigami.MessageType.Information
                    text: accessibleStatus
                    Accessible.role: Accessible.StatusBar
                    Accessible.name: accessibleStatus
                    Component.onCompleted: announceStatus()
                    onAccessibleStatusChanged: announceStatus()

                    function announceStatus(): void {
                        if (accessibleStatus.length === 0) {
                            lastAnnouncedStatus = "";
                            return;
                        }
                        if (accessibleStatus === lastAnnouncedStatus)
                            return;
                        lastAnnouncedStatus = accessibleStatus;
                        Accessible.announce(accessibleStatus, Accessible.Polite);
                    }
                }
            }
        }
    }

    RowLayout {
        id: workgroupToolbar
        objectName: "workgroupSessionToolbar"
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.top: messages.bottom
        visible: content.activeWorkgroupName.length > 0 && toolbarItems.count > 0
        height: visible ? implicitHeight : 0
        spacing: Kirigami.Units.smallSpacing

        Repeater {
            id: toolbarItems
            model: content.workgroupToolbarItems
            delegate: Item {
                id: delegateItem
                required property string modelData
                Layout.fillWidth: modelData === "spacer"
                implicitWidth: modelData === "spacer" ? 0
                    : modelData === "peer-switcher" ? peerButtons.implicitWidth : toolbarButton.implicitWidth
                implicitHeight: modelData === "spacer" ? 1
                    : modelData === "peer-switcher" ? peerButtons.implicitHeight : toolbarButton.implicitHeight

                RowLayout {
                    id: peerButtons
                    anchors.fill: parent
                    visible: modelData === "peer-switcher" && content.pane && content.pane.peerCount > 1
                    spacing: Kirigami.Units.smallSpacing
                    Repeater {
                        model: content.pane ? content.pane.peerSessions : []
                        delegate: Controls.ToolButton {
                            required property var modelData
                            required property int index
                            text: modelData.customTitle.length > 0 ? modelData.customTitle : modelData.title
                            checkable: true
                            checked: index === content.pane.activePeerIndex
                            Accessible.name: KI18n.i18nc("@action:button", "Switch to peer %1", text)
                            onClicked: if (content.tab) content.tab.currentSession = modelData
                        }
                    }
                }

                Controls.ToolButton {
                    id: toolbarButton
                    objectName: "workgroupToolbarItem_" + modelData
                    visible: modelData !== "spacer" && modelData !== "peer-switcher"
                    text: modelData === "git-navigator" ? KI18n.i18nc("@action:button", "Git Navigator…")
                        : modelData === "clippings" ? KI18n.i18nc("@action:button", "Clippings…")
                        : modelData === "review-prompt" ? KI18n.i18nc("@action:button", "Review Prompt…")
                        : modelData === "auto-review" ? KI18n.i18nc("@action:button", "Auto Review")
                        : modelData === "auto-send-clippings" ? KI18n.i18nc("@action:button", "Auto Send")
                        : modelData === "ai-usage" ? content.workgroupUsageSummary() : ""
                    icon.name: modelData === "git-navigator" ? "vcs-diff"
                        : modelData === "clippings" ? "edit-copy"
                        : modelData === "review-prompt" ? "document-edit"
                        : modelData === "auto-review" ? "view-refresh"
                        : modelData === "auto-send-clippings" ? "mail-send"
                        : modelData === "ai-usage" ? "view-statistics" : ""
                    checkable: modelData === "auto-review" || modelData === "auto-send-clippings"
                    checked: modelData === "auto-review"
                        ? content.workspace.sessions.workgroupAutoReviewWhenIdle(content.session)
                        : modelData === "auto-send-clippings"
                            ? content.workspace.sessions.workgroupAutoSendClippingsWhenIdle(content.session) : false
                    enabled: modelData === "auto-review"
                        ? content.workspace.sessions.canSetWorkgroupAutoReviewWhenIdle(content.session)
                        : modelData === "auto-send-clippings"
                            ? content.workspace.sessions.canSetWorkgroupAutoSendClippingsWhenIdle(content.session) : true
                    Accessible.name: modelData === "git-navigator"
                        ? KI18n.i18nc("@action:button", "Open this Workgroup session's Git navigator")
                        : modelData === "clippings" ? KI18n.i18nc("@action:button", "Open shared Workgroup clippings")
                        : modelData === "review-prompt" ? KI18n.i18nc("@action:button", "Edit the Workgroup review prompt and model")
                        : modelData === "auto-review" ? KI18n.i18nc("@action:button", "Toggle automatic review when the main session becomes idle")
                        : modelData === "auto-send-clippings" ? KI18n.i18nc("@action:button", "Toggle sending review clippings when both sessions become idle")
                        : modelData === "ai-usage" ? content.workgroupUsageDescription() : ""
                    Controls.ToolTip.text: modelData === "auto-review"
                        ? KI18n.i18nc("@tooltip", "Request a review when the main session becomes idle")
                        : modelData === "auto-send-clippings"
                            ? KI18n.i18nc("@tooltip", "Send new review clippings when both sessions become idle")
                            : modelData === "ai-usage" ? content.workgroupUsageDescription() : ""
                    Controls.ToolTip.visible: hovered || activeFocus
                    onClicked: {
                        if (modelData === "git-navigator") content.workspace.sessions.requestWorkgroupGitNavigator(content.session)
                        else if (modelData === "clippings") content.workspace.sessions.requestWorkgroupClippings(content.session)
                        else if (modelData === "review-prompt") content.workspace.sessions.requestWorkgroupReviewPrompt(content.session)
                        else if (modelData === "ai-usage") {
                            usagePopup.open()
                            content.workspace.sessions.refreshWorkgroupUsageGauge(content.session)
                        }
                    }
                    onToggled: {
                        if (modelData === "auto-review") content.workspace.sessions.setWorkgroupAutoReviewWhenIdle(content.session, checked)
                        else if (modelData === "auto-send-clippings") content.workspace.sessions.setWorkgroupAutoSendClippingsWhenIdle(content.session, checked)
                    }
                }

                Controls.Popup {
                    id: usagePopup
                    parent: workgroupToolbar
                    x: toolbarButton.x + delegateItem.x
                    y: workgroupToolbar.height
                    width: Math.min(360, workgroupToolbar.width)
                    padding: Kirigami.Units.largeSpacing
                    closePolicy: Controls.Popup.CloseOnEscape | Controls.Popup.CloseOnPressOutside
                    ColumnLayout {
                        width: parent.width
                        Controls.Label {
                            Layout.fillWidth: true
                            text: KI18n.i18nc("@title", "Claude weekly usage")
                            font.bold: true
                        }
                        Repeater {
                            model: content.usageGaugeState.bars ?? []
                            delegate: ColumnLayout {
                                required property var modelData
                                Layout.fillWidth: true
                                RowLayout {
                                    Layout.fillWidth: true
                                    Controls.Label { text: modelData.label; Layout.fillWidth: true }
                                    Controls.Label { text: Math.round(modelData.fraction * 100) + "%" }
                                }
                                Controls.ProgressBar {
                                    Layout.fillWidth: true
                                    from: 0
                                    to: 1
                                    value: modelData.fraction
                                }
                                Controls.Label {
                                    visible: modelData.detail.length > 0
                                    text: modelData.detail
                                    wrapMode: Text.WordWrap
                                }
                            }
                        }
                        Controls.Label {
                            Layout.fillWidth: true
                            visible: (content.usageGaugeState.error ?? "").length > 0
                            text: content.usageGaugeState.error ?? ""
                            wrapMode: Text.WordWrap
                        }
                        Controls.Button {
                            Layout.alignment: Qt.AlignRight
                            text: content.usageGaugeState.running
                                ? KI18n.i18nc("@action:button", "Updating…")
                                : KI18n.i18nc("@action:button", "Refresh now")
                            enabled: !content.usageGaugeState.running
                            onClicked: content.workspace.sessions.refreshWorkgroupUsageGauge(content.session)
                        }
                    }
                }
            }
        }
    }

    TerminalPane {
        id: terminalPane

        focus: true
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.top: workgroupToolbar.bottom
        anchors.bottom: parent.bottom
        applicationSession: content.session
        activePane: content.selected

        onActiveFocusChanged: {
            if (activeFocus && content.workspace && content.tab)
                content.tab.currentSession = content.session;
        }

        onMultilinePasteRequested: (origin, text) => content.workspace.multilinePasteRequested(origin, text)
        onPasteConfirmationRequested: (origin, text, multiline, controlCodes, large) =>
            content.workspace.pasteConfirmationRequested(origin, text, multiline, controlCodes, large)
        onContextMenuRequested: position => {
            content.activate();
            content.workspace.contextMenuRequested(terminal, position);
        }
        onLinkActivated: url => content.workspace.linkActivated(url)
    }

    Rectangle {
        anchors.fill: terminalPane
        color: "transparent"
        visible: !!content.session?.privilegeBoundary && content.session.elevationAccent
        border.width: 2
        border.color: Kirigami.Theme.negativeTextColor
        Accessible.ignored: true
    }

    PaneDropArea {
        anchors.fill: parent
        enabled: content.workspace !== null && content.workspace.dropEnabled
        windowManager: content.workspace ? content.workspace.windowManager : null
        sessions: content.workspace ? content.workspace.sessions : null
        session: content.session
    }
}
