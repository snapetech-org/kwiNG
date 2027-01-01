// SPDX-FileCopyrightText: 2026 Eike Hein <hein@kde.org>
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL

pragma ComponentBehavior: Bound

import QtQml
import org.kde.kirigami as Kirigami
import org.kde.kirigami.actioncollection as AC
import io.github.snapetech_org.kwing

QtObject {
    id: root

    required property TabModel sessionModel
    required property WindowManager windowManager
    required property TerminalPane currentPane
    required property bool enabled
    readonly property TerminalTab currentTab: sessionModel.currentTab
    readonly property TerminalSession currentSession: currentTab ? currentTab.currentSession : null
    readonly property PaneNode activePaneNode: currentTab && currentSession ? currentTab.paneForSession(currentSession) : null
    readonly property bool multiplePanesEnabled: enabled && currentTab && currentTab.paneCount > 1

    signal focusRequested
    signal focusDividerRequested

    readonly property Kirigami.Action splitRight: Kirigami.Action {
        objectName: "splitRightAction"
        AC.ActionCollection.collection: "io.github.snapetech_org.kwing.panes"
        AC.ActionCollection.action: "split_right"
        enabled: root.enabled && root.currentTab

        onTriggered: {
            root.sessionModel.splitPane(Qt.RightEdge);
            root.focusRequested();
        }
    }

    readonly property Kirigami.Action splitBelow: Kirigami.Action {
        objectName: "splitDownAction"
        AC.ActionCollection.collection: "io.github.snapetech_org.kwing.panes"
        AC.ActionCollection.action: "split_below"
        enabled: root.enabled && root.currentTab

        onTriggered: {
            root.sessionModel.splitPane(Qt.BottomEdge);
            root.focusRequested();
        }
    }

    readonly property Kirigami.Action splitAutomatically: Kirigami.Action {
        objectName: "splitAutomaticallyAction"
        AC.ActionCollection.collection: "io.github.snapetech_org.kwing.panes"
        AC.ActionCollection.action: "split_automatically"
        enabled: root.enabled && root.currentTab && root.currentPane

        onTriggered: {
            root.sessionModel.splitPane(root.currentPane.width > root.currentPane.height ? Qt.RightEdge : Qt.BottomEdge);
            root.focusRequested();
        }
    }

    readonly property Kirigami.Action duplicate: Kirigami.Action {
        objectName: "duplicatePaneAction"
        AC.ActionCollection.collection: "io.github.snapetech_org.kwing.panes"
        AC.ActionCollection.action: "duplicate_pane"
        enabled: root.enabled && root.currentTab && root.currentSession && root.currentPane && !root.currentSession.privatePane

        onTriggered: {
            const edge = root.currentPane.width > root.currentPane.height ? Qt.RightEdge : Qt.BottomEdge;
            if (root.sessionModel.splitPane(edge))
                root.focusRequested();
        }
    }

    readonly property Kirigami.Action close: Kirigami.Action {
        objectName: "closePaneAction"
        AC.ActionCollection.collection: "io.github.snapetech_org.kwing.panes"
        AC.ActionCollection.action: "close_pane"
        enabled: root.enabled && root.currentTab && (!root.currentTab.pinned || root.currentTab.paneCount > 1)

        onTriggered: root.sessionModel.closePane(root.currentSession)
    }

    readonly property Kirigami.Action maximize: Kirigami.Action {
        objectName: "maximizePaneAction"
        AC.ActionCollection.collection: "io.github.snapetech_org.kwing.panes"
        AC.ActionCollection.action: "maximize_pane"
        enabled: root.multiplePanesEnabled
        checkable: true
        checked: root.currentTab && root.currentTab.maximized

        onTriggered: {
            root.currentTab.maximized = !root.currentTab.maximized;
            root.focusRequested();
        }
    }

    readonly property Kirigami.Action equalize: Kirigami.Action {
        objectName: "equalizePanesAction"
        AC.ActionCollection.collection: "io.github.snapetech_org.kwing.panes"
        AC.ActionCollection.action: "equalize_panes"
        enabled: root.multiplePanesEnabled

        onTriggered: {
            root.currentTab.equalize();
            root.focusRequested();
        }
    }

    readonly property Kirigami.Action detach: Kirigami.Action {
        objectName: "detachPaneAction"
        AC.ActionCollection.collection: "io.github.snapetech_org.kwing.panes"
        AC.ActionCollection.action: "detach_pane"
        enabled: root.multiplePanesEnabled

        onTriggered: {
            root.windowManager.detachPane(root.sessionModel, root.currentSession);
            root.focusRequested();
        }
    }

    readonly property Kirigami.Action moveToTab: Kirigami.Action {
        objectName: "movePaneToTabAction"
        AC.ActionCollection.collection: "io.github.snapetech_org.kwing.panes"
        AC.ActionCollection.action: "pane_to_tab"
        enabled: root.multiplePanesEnabled

        onTriggered: {
            root.sessionModel.movePaneToTab(root.currentSession);
            root.focusRequested();
        }
    }

    readonly property Kirigami.Action next: Kirigami.Action {
        objectName: "nextPaneAction"
        AC.ActionCollection.collection: "io.github.snapetech_org.kwing.panes"
        AC.ActionCollection.action: "next_pane"
        enabled: root.multiplePanesEnabled

        onTriggered: {
            root.currentTab.cyclePane();
            root.focusRequested();
        }
    }

    readonly property Kirigami.Action previous: Kirigami.Action {
        objectName: "previousPaneAction"
        AC.ActionCollection.collection: "io.github.snapetech_org.kwing.panes"
        AC.ActionCollection.action: "previous_pane"
        enabled: root.multiplePanesEnabled

        onTriggered: {
            root.currentTab.cyclePane(true);
            root.focusRequested();
        }
    }

    readonly property Kirigami.Action nextPeer: Kirigami.Action {
        objectName: "nextPeerAction"
        AC.ActionCollection.collection: "io.github.snapetech_org.kwing.panes"
        AC.ActionCollection.action: "next_peer"
        enabled: root.enabled && root.activePaneNode && root.activePaneNode.peerCount > 1

        onTriggered: {
            root.currentTab.cyclePeer();
            root.focusRequested();
        }
    }

    readonly property Kirigami.Action previousPeer: Kirigami.Action {
        objectName: "previousPeerAction"
        AC.ActionCollection.collection: "io.github.snapetech_org.kwing.panes"
        AC.ActionCollection.action: "previous_peer"
        enabled: root.enabled && root.activePaneNode && root.activePaneNode.peerCount > 1

        onTriggered: {
            root.currentTab.cyclePeer(true);
            root.focusRequested();
        }
    }

    readonly property Instantiator peerSwitchActions: Instantiator {
        model: 9

        delegate: Kirigami.Action {
            required property int index

            objectName: "switchToPeer" + (index + 1) + "Action"
            AC.ActionCollection.collection: "io.github.snapetech_org.kwing.panes"
            AC.ActionCollection.action: "peer_" + (index + 1)
            enabled: root.enabled && root.activePaneNode
                && (index === 8 ? root.activePaneNode.peerCount >= 10 : root.activePaneNode.peerCount > index + 1)

            onTriggered: {
                root.currentTab.activatePeer(index === 8 ? root.activePaneNode.peerCount - 1 : index + 1);
                root.focusRequested();
            }
        }
    }

    readonly property Kirigami.Action focusLeft: Kirigami.Action {
        objectName: "focusPaneLeftAction"
        AC.ActionCollection.collection: "io.github.snapetech_org.kwing.panes"
        AC.ActionCollection.action: "focus_pane_left"
        enabled: root.multiplePanesEnabled

        onTriggered: {
            root.currentTab.focusPane(Qt.LeftEdge);
            root.focusRequested();
        }
    }

    readonly property Kirigami.Action focusRight: Kirigami.Action {
        objectName: "focusPaneRightAction"
        AC.ActionCollection.collection: "io.github.snapetech_org.kwing.panes"
        AC.ActionCollection.action: "focus_pane_right"
        enabled: root.multiplePanesEnabled

        onTriggered: {
            root.currentTab.focusPane(Qt.RightEdge);
            root.focusRequested();
        }
    }

    readonly property Kirigami.Action focusUp: Kirigami.Action {
        objectName: "focusPaneUpAction"
        AC.ActionCollection.collection: "io.github.snapetech_org.kwing.panes"
        AC.ActionCollection.action: "focus_pane_up"
        enabled: root.multiplePanesEnabled

        onTriggered: {
            root.currentTab.focusPane(Qt.TopEdge);
            root.focusRequested();
        }
    }

    readonly property Kirigami.Action focusDown: Kirigami.Action {
        objectName: "focusPaneDownAction"
        AC.ActionCollection.collection: "io.github.snapetech_org.kwing.panes"
        AC.ActionCollection.action: "focus_pane_down"
        enabled: root.multiplePanesEnabled

        onTriggered: {
            root.currentTab.focusPane(Qt.BottomEdge);
            root.focusRequested();
        }
    }

    readonly property Kirigami.Action focusDivider: Kirigami.Action {
        objectName: "focusPaneDividerAction"
        AC.ActionCollection.collection: "io.github.snapetech_org.kwing.panes"
        AC.ActionCollection.action: "focus_pane_divider"
        enabled: root.multiplePanesEnabled && !root.currentTab.maximized

        onTriggered: root.focusDividerRequested()
    }

    readonly property Kirigami.Action resizeLeft: Kirigami.Action {
        objectName: "resizePaneLeftAction"
        AC.ActionCollection.collection: "io.github.snapetech_org.kwing.panes"
        AC.ActionCollection.action: "resize_pane_left"
        enabled: root.multiplePanesEnabled

        onTriggered: {
            root.currentTab.resizePane(Qt.LeftEdge);
            root.focusRequested();
        }
    }

    readonly property Kirigami.Action resizeRight: Kirigami.Action {
        objectName: "resizePaneRightAction"
        AC.ActionCollection.collection: "io.github.snapetech_org.kwing.panes"
        AC.ActionCollection.action: "resize_pane_right"
        enabled: root.multiplePanesEnabled

        onTriggered: {
            root.currentTab.resizePane(Qt.RightEdge);
            root.focusRequested();
        }
    }

    readonly property Kirigami.Action resizeUp: Kirigami.Action {
        objectName: "resizePaneUpAction"
        AC.ActionCollection.collection: "io.github.snapetech_org.kwing.panes"
        AC.ActionCollection.action: "resize_pane_up"
        enabled: root.multiplePanesEnabled

        onTriggered: {
            root.currentTab.resizePane(Qt.TopEdge);
            root.focusRequested();
        }
    }

    readonly property Kirigami.Action resizeDown: Kirigami.Action {
        objectName: "resizePaneDownAction"
        AC.ActionCollection.collection: "io.github.snapetech_org.kwing.panes"
        AC.ActionCollection.action: "resize_pane_down"
        enabled: root.multiplePanesEnabled

        onTriggered: {
            root.currentTab.resizePane(Qt.BottomEdge);
            root.focusRequested();
        }
    }
}
