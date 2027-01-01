// SPDX-FileCopyrightText: 2026 Eike Hein <hein@kde.org>
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL

pragma ComponentBehavior: Bound

import QtQuick
import QtQml.Models
import io.github.snapetech_org.kwing
import io.github.snapetech_org.kwing.terminal as TerminalComponents

FocusScope {
    id: root

    required property TerminalTab tab
    required property WindowManager windowManager
    required property TabModel sessions
    property bool dropEnabled: true
    readonly property PaneContent activeContent: tab ? windowManager.paneContent(tab.paneForSession(tab.currentSession)) as PaneContent : null
    readonly property TerminalPane activePane: activeContent ? activeContent.terminalPane : null
    readonly property TerminalComponents.TerminalView terminal: activePane ? activePane.terminal : null
    readonly property real minimumWidth: tree.minimumWidth
    readonly property real minimumHeight: tree.minimumHeight

    signal multilinePasteRequested(TerminalComponents.Session origin, string text)
    signal pasteConfirmationRequested(TerminalComponents.Session origin, string text, bool multiline, bool controlCodes, bool large)
    signal contextMenuRequested(TerminalComponents.TerminalView terminalView, point position)
    signal linkActivated(url url)
    signal closePaneRequested(TerminalSession session)
    signal paneMenuRequested(point position)
    signal dragPaneRequested(TerminalSession session, Item headerItem, point hotSpot)

    function holderFor(pane: PaneNode): Item {
        return pane && tab && tab.maximized && pane.session === tab.currentSession ? maximizedHolder : tree.holderFor(pane);
    }

    function focusCurrentPane(): void {
        if (terminal)
            terminal.forceActiveFocus();
    }

    function focusDividerForCurrentPane(): bool {
        const pane = tab && tab.currentSession ? tab.paneForSession(tab.currentSession) : null;
        return pane ? tree.focusDividerFor(pane) : false;
    }

    PaneTree {
        id: tree
        returnToPane: () => root.focusCurrentPane()

        anchors.fill: parent
        node: root.tab ? root.tab.root : null
        visible: !root.tab || !root.tab.maximized
    }

    Item {
        id: maximizedHolder

        anchors.fill: parent
        visible: root.tab && root.tab.maximized
    }

    Instantiator {
        model: root.tab
        delegate: QtObject {
            required property PaneNode pane
            readonly property PaneContent content: root.windowManager.paneContent(pane) as PaneContent

            Component.onCompleted: {
                if (content)
                    content.workspace = root;
            }
            Component.onDestruction: {
                if (content && content.workspace === root)
                    content.workspace = null;
            }
        }
    }
}
