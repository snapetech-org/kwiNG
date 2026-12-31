// SPDX-FileCopyrightText: 2026 Eike Hein <hein@kde.org>
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL

pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls as Controls
import QtQml.Models
import org.kde.ki18n
import org.kde.kirigami as Kirigami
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
    readonly property real minimumWidth: tab && tab.stacked ? 0 : tree.minimumWidth
    readonly property real minimumHeight: tab && tab.stacked ? 0 : tree.minimumHeight

    signal multilinePasteRequested(TerminalComponents.Session origin, string text)
    signal tabsToSpacesPasteRequested(TerminalComponents.Session origin, string text, bool slowPaste)
    signal slowMultilinePasteRequested(TerminalComponents.Session origin, string text)
    signal terminalFileTransferProgressReceived(TerminalComponents.Session origin, int transferId, string fileName, int receivedBytes, int advertisedSize, bool active)
    signal terminalFileTransferReceived(TerminalComponents.Session origin, int transferId, string fileName, var contents, int byteCount)
    signal terminalFileTransferProgressCancelled(TerminalComponents.Session origin)
    signal terminalInlineDocumentReceived(TerminalSession origin, string fileName, string sourcePath, string text, string mode, bool markdown)
    signal contextMenuRequested(TerminalComponents.TerminalView terminalView, point position)
    signal linkActivated(url url)
    signal closePaneRequested(TerminalSession session)
    signal paneMenuRequested(point position)
    signal dragPaneRequested(TerminalSession session, Item headerItem, point hotSpot)
    signal profileBlurRegionChanged()

    function holderFor(pane: PaneNode): Item {
        if (!pane || !tab)
            return null;
        if (tab.floatingPaneCount >= 0 && tab.isPaneFloating(pane.session))
            return floatingHolder;
        if (tab.maximized && pane.session === tab.currentSession)
            return maximizedHolder;
        if (tab.stacked)
            return stackContent;
        return tree.holderFor(pane);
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
        visible: !root.tab || (!root.tab.maximized && !root.tab.stacked)
    }

    Item {
        id: stackedHolder
        objectName: "stackedPaneHolder"

        anchors.fill: parent
        visible: root.tab && root.tab.stacked && !root.tab.maximized

        Column {
            anchors.fill: parent
            spacing: 0

            Flickable {
                id: stackStrip

                width: parent.width
                height: Kirigami.Units.gridUnit * 2
                contentWidth: stackButtons.width
                contentHeight: height
                clip: true
                boundsBehavior: Flickable.StopAtBounds

                Row {
                    id: stackButtons

                    width: childrenRect.width
                    height: stackStrip.height
                    spacing: 1

                    Repeater {
                        objectName: "stackedPaneButtonRepeater"
                        model: root.tab

                        delegate: Controls.ToolButton {
                            required property int index
                            required property TerminalSession session

                            objectName: "stackedPaneButton_" + index
                            text: session.title
                            width: Math.min(240, Math.max(120, implicitWidth))
                            height: stackStrip.height
                            checkable: true
                            checked: root.tab && root.tab.currentSession === session
                            Accessible.role: Accessible.PageTab
                            Accessible.name: session.title
                            Accessible.description: checked
                                ? KI18n.i18nc("@info:accessibility", "Expanded pane")
                                : KI18n.i18nc("@info:accessibility", "Select this pane in the stacked layout")
                            Accessible.selected: checked

                            onClicked: {
                                root.tab.currentSession = session;
                                root.focusCurrentPane();
                            }
                        }
                    }
                }
            }

            Item {
                id: stackContent

                width: parent.width
                height: parent.height - stackStrip.height
            }
        }
    }

    Item {
        id: maximizedHolder

        anchors.fill: parent
        visible: root.tab && root.tab.maximized
    }

    Item {
        id: floatingHolder
        objectName: "floatingPaneHolder"

        anchors.fill: parent
        visible: root.tab && root.tab.floatingPaneCount > 0
        z: 10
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
