// SPDX-FileCopyrightText: 2026 Eike Hein <hein@kde.org>
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL

pragma ComponentBehavior: Bound

import QtQuick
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
    readonly property TerminalTab tab: workspace ? workspace.tab : null
    readonly property alias terminalPane: terminalPane
    readonly property bool selected: content.tab && content.tab.currentSession === session

    parent: workspace ? workspace.holderFor(pane) : null
    anchors.fill: parent
    visible: content.tab && (!content.tab.maximized || selected)
    focus: selected

    onParentChanged: {
        if (parent && tab && tab.currentSession === session && workspace.activeFocus)
            terminalPane.forceActiveFocus();
    }

    function activate(): void {
        if (tab)
            tab.currentSession = session;

        terminalPane.terminal.forceActiveFocus();
    }

    PaneHeader {
        id: header

        anchors.left: parent.left
        anchors.right: parent.right
        anchors.top: parent.top
        height: visible ? implicitHeight : 0
        visible: content.tab && content.tab.paneCount > 1 && content.session.settings.showPaneHeaders
        session: content.session
        tab: content.tab
        active: content.selected

        onFocusRequested: content.activate()
        onCloseRequested: content.workspace.closePaneRequested(content.session)
        onMenuRequested: position => content.workspace.paneMenuRequested(header.mapToItem(content.workspace, position))
        onDragRequested: hotSpot => content.workspace.dragPaneRequested(content.session, header, hotSpot)
    }

    ColumnLayout {
        id: messages

        anchors.left: parent.left
        anchors.right: parent.right
        anchors.top: header.bottom
        spacing: 0

        Kirigami.InlineMessage {
            objectName: "sessionErrorMessage"
            Layout.fillWidth: true
            position: Kirigami.InlineMessage.Position.Header
            visible: text.length > 0
            type: Kirigami.MessageType.Error
            text: TextFormatting.plainTextToHtml(content.session ? content.session.errorString : "")
        }

        Kirigami.InlineMessage {
            Layout.fillWidth: true
            position: Kirigami.InlineMessage.Position.Header
            visible: content.session && content.session.finished && !content.session.errorString
            type: content.session && content.session.exitCode !== 0 ? Kirigami.MessageType.Warning : Kirigami.MessageType.Information
            text: content.session && content.session.exitCode !== 0 ? KI18n.i18nc("@info", "Process exited with status %1.", content.session.exitCode) : KI18n.i18nc("@info", "Process finished.")
        }
    }

    TerminalPane {
        id: terminalPane

        focus: true
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.top: messages.bottom
        anchors.bottom: parent.bottom
        applicationSession: content.session
        activePane: content.selected

        onActiveFocusChanged: {
            if (activeFocus && content.workspace && content.tab)
                content.tab.currentSession = content.session;
        }

        onMultilinePasteRequested: (origin, text) => content.workspace.multilinePasteRequested(origin, text)
        onContextMenuRequested: position => {
            content.activate();
            content.workspace.contextMenuRequested(terminal, position);
        }
        onLinkActivated: url => content.workspace.linkActivated(url)
    }

    PaneDropArea {
        anchors.fill: parent
        enabled: content.workspace !== null && content.workspace.dropEnabled
        windowManager: content.workspace ? content.workspace.windowManager : null
        sessions: content.workspace ? content.workspace.sessions : null
        session: content.session
    }
}
