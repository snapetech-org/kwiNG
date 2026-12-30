// SPDX-FileCopyrightText: 2026 Eike Hein <hein@kde.org>
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL

pragma ComponentBehavior: Bound

import QtQml
import org.kde.ki18n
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
    readonly property bool multiplePanesEnabled: enabled && currentTab && currentTab.paneCount > 1

    signal focusRequested
    signal focusDividerRequested
    signal saveLayoutTemplateRequested

    function arrange(layout: string): void {
        if (root.currentTab && root.currentTab.arrangePanes(layout))
            root.focusRequested();
    }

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

    readonly property Kirigami.Action splitLeft: Kirigami.Action {
        objectName: "splitLeftAction"
        AC.ActionCollection.collection: "io.github.snapetech_org.kwing.panes"
        AC.ActionCollection.action: "split_left"
        enabled: root.enabled && root.currentTab

        onTriggered: {
            root.sessionModel.splitPane(Qt.LeftEdge);
            root.focusRequested();
        }
    }

    readonly property Kirigami.Action splitAbove: Kirigami.Action {
        objectName: "splitUpAction"
        AC.ActionCollection.collection: "io.github.snapetech_org.kwing.panes"
        AC.ActionCollection.action: "split_above"
        enabled: root.enabled && root.currentTab

        onTriggered: {
            root.sessionModel.splitPane(Qt.TopEdge);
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

    readonly property Kirigami.Action duplicateRight: Kirigami.Action {
        objectName: "duplicatePaneRightAction"
        AC.ActionCollection.collection: "io.github.snapetech_org.kwing.panes"
        AC.ActionCollection.action: "duplicate_pane_right"
        enabled: root.enabled && root.currentTab && root.currentSession && !root.currentSession.privatePane
        onTriggered: {
            if (root.sessionModel.splitPane(Qt.RightEdge)) root.focusRequested();
        }
    }

    readonly property Kirigami.Action duplicateBelow: Kirigami.Action {
        objectName: "duplicatePaneDownAction"
        AC.ActionCollection.collection: "io.github.snapetech_org.kwing.panes"
        AC.ActionCollection.action: "duplicate_pane_down"
        enabled: root.enabled && root.currentTab && root.currentSession && !root.currentSession.privatePane
        onTriggered: {
            if (root.sessionModel.splitPane(Qt.BottomEdge)) root.focusRequested();
        }
    }

    readonly property Kirigami.Action duplicateLeft: Kirigami.Action {
        objectName: "duplicatePaneLeftAction"
        AC.ActionCollection.collection: "io.github.snapetech_org.kwing.panes"
        AC.ActionCollection.action: "duplicate_pane_left"
        enabled: root.enabled && root.currentTab && root.currentSession && !root.currentSession.privatePane
        onTriggered: {
            if (root.sessionModel.splitPane(Qt.LeftEdge)) root.focusRequested();
        }
    }

    readonly property Kirigami.Action duplicateAbove: Kirigami.Action {
        objectName: "duplicatePaneUpAction"
        AC.ActionCollection.collection: "io.github.snapetech_org.kwing.panes"
        AC.ActionCollection.action: "duplicate_pane_up"
        enabled: root.enabled && root.currentTab && root.currentSession && !root.currentSession.privatePane
        onTriggered: {
            if (root.sessionModel.splitPane(Qt.TopEdge)) root.focusRequested();
        }
    }

    readonly property Kirigami.Action close: Kirigami.Action {
        objectName: "closePaneAction"
        AC.ActionCollection.collection: "io.github.snapetech_org.kwing.panes"
        AC.ActionCollection.action: "close_pane"
        enabled: root.enabled && root.currentTab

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

    readonly property Kirigami.Action undoLayout: Kirigami.Action {
        objectName: "undoPaneLayoutAction"
        AC.ActionCollection.collection: "io.github.snapetech_org.kwing.panes"
        AC.ActionCollection.action: "undo_pane_layout"
        enabled: root.currentTab && root.currentTab.canUndoPaneLayout
        onTriggered: {
            if (root.currentTab.undoPaneLayout())
                root.focusRequested();
        }
    }

    readonly property Kirigami.Action redoLayout: Kirigami.Action {
        objectName: "redoPaneLayoutAction"
        AC.ActionCollection.collection: "io.github.snapetech_org.kwing.panes"
        AC.ActionCollection.action: "redo_pane_layout"
        enabled: root.currentTab && root.currentTab.canRedoPaneLayout
        onTriggered: {
            if (root.currentTab.redoPaneLayout())
                root.focusRequested();
        }
    }

    readonly property Kirigami.Action saveLayoutTemplate: Kirigami.Action {
        objectName: "savePaneLayoutTemplateAction"
        AC.ActionCollection.collection: "io.github.snapetech_org.kwing.panes"
        AC.ActionCollection.action: "save_pane_layout_template"
        enabled: root.multiplePanesEnabled
        onTriggered: root.saveLayoutTemplateRequested()
    }

    readonly property Kirigami.Action stack: Kirigami.Action {
        objectName: "stackPanesAction"
        AC.ActionCollection.collection: "io.github.snapetech_org.kwing.panes"
        AC.ActionCollection.action: "stack_panes"
        enabled: root.multiplePanesEnabled
        checkable: true
        checked: root.currentTab ? root.currentTab.stacked : false

        onTriggered: {
            root.currentTab.setStacked(!root.currentTab.stacked);
            root.focusRequested();
        }
    }

    readonly property Kirigami.Action floatPane: Kirigami.Action {
        objectName: "floatPaneAction"
        AC.ActionCollection.collection: "io.github.snapetech_org.kwing.panes"
        AC.ActionCollection.action: "float_pane"
        enabled: root.multiplePanesEnabled && root.currentSession
        checkable: true
        checked: root.currentTab && root.currentSession && root.currentTab.floatingPaneCount >= 0
            ? root.currentTab.isPaneFloating(root.currentSession) : false
        text: checked ? KI18n.i18nc("@action", "Tile Pane") : KI18n.i18nc("@action", "Float Pane")

        onTriggered: {
            root.currentTab.setPaneFloating(root.currentSession, !root.currentTab.isPaneFloating(root.currentSession));
            root.focusRequested();
        }
    }

    readonly property Kirigami.Action toggleFloatingPanes: Kirigami.Action {
        objectName: "toggleFloatingPanesAction"
        AC.ActionCollection.collection: "io.github.snapetech_org.kwing.panes"
        AC.ActionCollection.action: "toggle_floating_panes"
        enabled: root.currentTab && root.currentTab.floatingPaneCount > 0
        checkable: true
        checked: root.currentTab ? root.currentTab.floatingPanesVisible : false

        onTriggered: root.currentTab.setFloatingPanesVisible(!root.currentTab.floatingPanesVisible)
    }

    readonly property Kirigami.Action pinFloatingPane: Kirigami.Action {
        objectName: "pinFloatingPaneAction"
        AC.ActionCollection.collection: "io.github.snapetech_org.kwing.panes"
        AC.ActionCollection.action: "pin_floating_pane"
        enabled: root.currentTab && root.currentSession && root.currentTab.floatingPaneCount > 0
            && root.currentTab.isPaneFloating(root.currentSession)
        checkable: true
        checked: root.currentTab && root.currentSession && root.currentTab.floatingPaneCount >= 0
            && root.currentTab.floatingPanePinned(root.currentSession)

        onTriggered: root.currentTab.setFloatingPanePinned(root.currentSession, !root.currentTab.floatingPanePinned(root.currentSession))
    }

    readonly property Kirigami.Action moveFloatingLeft: Kirigami.Action {
        objectName: "moveFloatingPaneLeftAction"
        AC.ActionCollection.collection: "io.github.snapetech_org.kwing.panes"
        AC.ActionCollection.action: "move_floating_pane_left"
        enabled: root.currentTab && root.currentSession && root.currentTab.floatingPaneCount > 0 && root.currentTab.isPaneFloating(root.currentSession)
        onTriggered: root.currentTab.moveFloatingPane(root.currentSession, Qt.LeftEdge)
    }

    readonly property Kirigami.Action moveFloatingRight: Kirigami.Action {
        objectName: "moveFloatingPaneRightAction"
        AC.ActionCollection.collection: "io.github.snapetech_org.kwing.panes"
        AC.ActionCollection.action: "move_floating_pane_right"
        enabled: root.currentTab && root.currentSession && root.currentTab.floatingPaneCount > 0 && root.currentTab.isPaneFloating(root.currentSession)
        onTriggered: root.currentTab.moveFloatingPane(root.currentSession, Qt.RightEdge)
    }

    readonly property Kirigami.Action moveFloatingUp: Kirigami.Action {
        objectName: "moveFloatingPaneUpAction"
        AC.ActionCollection.collection: "io.github.snapetech_org.kwing.panes"
        AC.ActionCollection.action: "move_floating_pane_up"
        enabled: root.currentTab && root.currentSession && root.currentTab.floatingPaneCount > 0 && root.currentTab.isPaneFloating(root.currentSession)
        onTriggered: root.currentTab.moveFloatingPane(root.currentSession, Qt.TopEdge)
    }

    readonly property Kirigami.Action moveFloatingDown: Kirigami.Action {
        objectName: "moveFloatingPaneDownAction"
        AC.ActionCollection.collection: "io.github.snapetech_org.kwing.panes"
        AC.ActionCollection.action: "move_floating_pane_down"
        enabled: root.currentTab && root.currentSession && root.currentTab.floatingPaneCount > 0 && root.currentTab.isPaneFloating(root.currentSession)
        onTriggered: root.currentTab.moveFloatingPane(root.currentSession, Qt.BottomEdge)
    }

    readonly property Kirigami.Action resizeFloatingLeft: Kirigami.Action {
        objectName: "resizeFloatingPaneLeftAction"
        AC.ActionCollection.collection: "io.github.snapetech_org.kwing.panes"
        AC.ActionCollection.action: "resize_floating_pane_left"
        enabled: root.currentTab && root.currentSession && root.currentTab.floatingPaneCount > 0 && root.currentTab.isPaneFloating(root.currentSession)
        onTriggered: root.currentTab.resizeFloatingPane(root.currentSession, Qt.LeftEdge)
    }

    readonly property Kirigami.Action resizeFloatingRight: Kirigami.Action {
        objectName: "resizeFloatingPaneRightAction"
        AC.ActionCollection.collection: "io.github.snapetech_org.kwing.panes"
        AC.ActionCollection.action: "resize_floating_pane_right"
        enabled: root.currentTab && root.currentSession && root.currentTab.floatingPaneCount > 0 && root.currentTab.isPaneFloating(root.currentSession)
        onTriggered: root.currentTab.resizeFloatingPane(root.currentSession, Qt.RightEdge)
    }

    readonly property Kirigami.Action resizeFloatingUp: Kirigami.Action {
        objectName: "resizeFloatingPaneUpAction"
        AC.ActionCollection.collection: "io.github.snapetech_org.kwing.panes"
        AC.ActionCollection.action: "resize_floating_pane_up"
        enabled: root.currentTab && root.currentSession && root.currentTab.floatingPaneCount > 0 && root.currentTab.isPaneFloating(root.currentSession)
        onTriggered: root.currentTab.resizeFloatingPane(root.currentSession, Qt.TopEdge)
    }

    readonly property Kirigami.Action resizeFloatingDown: Kirigami.Action {
        objectName: "resizeFloatingPaneDownAction"
        AC.ActionCollection.collection: "io.github.snapetech_org.kwing.panes"
        AC.ActionCollection.action: "resize_floating_pane_down"
        enabled: root.currentTab && root.currentSession && root.currentTab.floatingPaneCount > 0 && root.currentTab.isPaneFloating(root.currentSession)
        onTriggered: root.currentTab.resizeFloatingPane(root.currentSession, Qt.BottomEdge)
    }

    readonly property Kirigami.Action arrangeColumns: Kirigami.Action {
        objectName: "arrangePanesColumnsAction"
        AC.ActionCollection.collection: "io.github.snapetech_org.kwing.panes"
        AC.ActionCollection.action: "arrange_panes_columns"
        enabled: root.multiplePanesEnabled
        onTriggered: root.arrange("columns")
    }

    readonly property Kirigami.Action arrangeRows: Kirigami.Action {
        objectName: "arrangePanesRowsAction"
        AC.ActionCollection.collection: "io.github.snapetech_org.kwing.panes"
        AC.ActionCollection.action: "arrange_panes_rows"
        enabled: root.multiplePanesEnabled
        onTriggered: root.arrange("rows")
    }

    readonly property Kirigami.Action arrangeGrid: Kirigami.Action {
        objectName: "arrangePanesGridAction"
        AC.ActionCollection.collection: "io.github.snapetech_org.kwing.panes"
        AC.ActionCollection.action: "arrange_panes_grid"
        enabled: root.multiplePanesEnabled
        onTriggered: root.arrange("grid")
    }

    readonly property Kirigami.Action arrangeMainLeft: Kirigami.Action {
        objectName: "arrangePanesMainLeftAction"
        AC.ActionCollection.collection: "io.github.snapetech_org.kwing.panes"
        AC.ActionCollection.action: "arrange_panes_main_left"
        enabled: root.multiplePanesEnabled
        onTriggered: root.arrange("main-left")
    }

    readonly property Kirigami.Action arrangeMainTop: Kirigami.Action {
        objectName: "arrangePanesMainTopAction"
        AC.ActionCollection.collection: "io.github.snapetech_org.kwing.panes"
        AC.ActionCollection.action: "arrange_panes_main_top"
        enabled: root.multiplePanesEnabled
        onTriggered: root.arrange("main-top")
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
