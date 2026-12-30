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
    property url desktopWallpaperSource: ""
    property bool profileBackgroundImageAcrossWindow: false
    property bool dropEnabled: true
    readonly property PaneContent activeContent: tab ? windowManager.paneContent(tab.paneForSession(tab.currentSession)) as PaneContent : null
    readonly property TerminalPane activePane: activeContent ? activeContent.terminalPane : null
    readonly property TerminalComponents.TerminalView terminal: activePane ? activePane.terminal : null
    readonly property real minimumWidth: tree.minimumWidth
    readonly property real minimumHeight: tree.minimumHeight

    signal multilinePasteRequested(TerminalComponents.Session origin, string text)
    signal contextMenuRequested(TerminalComponents.TerminalView terminalView, point position)
    signal linkActivated(url url)
    signal closePaneRequested(TerminalSession session)
    signal paneMenuRequested(point position)
    signal dragPaneRequested(TerminalSession session, Item headerItem, point hotSpot)
    signal profileBlurRegionChanged()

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

        anchors.fill: parent
        tab: root.tab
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

            property Connections contentGeometryConnections: Connections {
                target: content
                function onXChanged(): void { root.profileBlurRegionChanged(); }
                function onYChanged(): void { root.profileBlurRegionChanged(); }
                function onWidthChanged(): void { root.profileBlurRegionChanged(); }
                function onHeightChanged(): void { root.profileBlurRegionChanged(); }
                function onParentChanged(): void { root.profileBlurRegionChanged(); }
            }

            property Connections terminalGeometryConnections: Connections {
                target: content.terminalPane
                function onXChanged(): void { root.profileBlurRegionChanged(); }
                function onYChanged(): void { root.profileBlurRegionChanged(); }
                function onWidthChanged(): void { root.profileBlurRegionChanged(); }
                function onHeightChanged(): void { root.profileBlurRegionChanged(); }
                function onVisibleChanged(): void { root.profileBlurRegionChanged(); }
            }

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
