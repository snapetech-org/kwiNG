// SPDX-FileCopyrightText: 2026 SnapeTech contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL
pragma ComponentBehavior: Bound

import QtQuick
import QtQml.Models
import QtQuick.Controls as Controls
import org.kde.ki18n
import io.github.snapetech_org.kwing

TabPopupMenu {
    id: tabMenu

    objectName: "tabContextMenu"
    title: KI18n.i18nc("@title:menu", "Tab")
    required property TabModel sessions
    required property WindowManager windows
    required property DesktopIntegration desktop
    required property bool vertical
    required property bool reversed
    property TerminalTab targetTab: null
    property TerminalSession pane: null
    property int targetIndex: -1
    property var destinations: []
    property var groups: []
    property int others: 0
    property int following: 0
    property bool localFolder: false
    property bool duplicable: false

    signal renameRequested(TerminalTab tab)
    signal organizeRequested(TerminalTab tab, bool editGroup)
    signal colorRequested(TerminalTab tab)
    signal recentRequested()
    signal focusRequested()
    signal failed(string reason)

    function valid(): bool {
        return targetTab !== null && sessions.indexOfTab(targetTab) >= 0;
    }
    function hasPane(): bool {
        return valid() && pane !== null && sessions.tabForSession(pane) === targetTab;
    }
    function refresh(): void {
        if (!valid() || !hasPane()) {
            close();
            return;
        }
        targetIndex = sessions.indexOfTab(targetTab);
        others = sessions.closeCandidateCount(targetTab, false);
        following = sessions.closeCandidateCount(targetTab, true);
        localFolder = sessions.localTabDirectory(pane).length > 0;
        duplicable = sessions.canDuplicateTab(targetTab);
    }
    function move(step: int): void {
        if (!valid()) return;
        const index = sessions.indexOfTab(targetTab);
        sessions.moveTab(index, index + step);
    }
    function split(edge: int): void {
        if (hasPane() && sessions.splitTabPane(pane, edge))
            focusRequested();
        else
            failed(KI18n.i18nc("@info", "Could not split this pane."));
    }

    onClosed: {
        targetTab = null;
        pane = null;
        destinations = [];
        groups = [];
    }
    onAboutToShow: {
        pane = targetTab?.currentSession ?? null;
        destinations = windows.tabDestinations(sessions);
        groups = sessions.tabGroups();
        refresh();
    }

    Connections {
        target: tabMenu.visible ? tabMenu.sessions : null
        function onRowsAboutToBeRemoved(parent: var, first: int, last: int): void {
            if (tabMenu.targetIndex >= first && tabMenu.targetIndex <= last) tabMenu.close();
        }
        function onCountChanged(): void { tabMenu.refresh(); }
        function onRowsMoved(): void { tabMenu.refresh(); }
        function onPinBoundaryChanged(): void { tabMenu.refresh(); }
    }
    Connections {
        target: tabMenu.visible ? tabMenu.targetTab : null
        function onPaneCountChanged(): void { tabMenu.close(); }
        function onCurrentSessionChanged(): void { tabMenu.close(); }
    }
    Connections {
        target: tabMenu.visible ? tabMenu.pane : null
        function onPrivatePaneChanged(): void { tabMenu.refresh(); }
        function onWorkingDirectoryChanged(): void { tabMenu.refresh(); }
        function onSshInfoChanged(): void { tabMenu.refresh(); }
    }

    readonly property bool agentAvailable: hasPane() && !pane.privatePane && !pane.hasSshInfo
        && pane.processId > 0 && desktop.hasAgentDashboard()

    function showBrowser(take: bool): void {
        if (agentAvailable)
            desktop.openUrl("http://127.0.0.1:18445/#pid=" + pane.processId + (take ? "&take=1" : ""));
    }

    Controls.MenuItem {
        objectName: "tabContextViewAgent"
        visible: tabMenu.agentAvailable
        text: KI18n.i18nc("@action:inmenu", "View Agent Browser")
        icon.name: "internet-web-browser"
        onTriggered: tabMenu.showBrowser(false)
    }
    Controls.MenuItem {
        objectName: "tabContextTakeAgent"
        visible: tabMenu.agentAvailable
        text: KI18n.i18nc("@action:inmenu", "Take Control of Agent Browser…")
        icon.name: "input-mouse"
        onTriggered: tabMenu.showBrowser(true)
    }
    Controls.MenuItem {
        objectName: "tabContextRename"
        text: KI18n.i18nc("@action", "Rename Tab…")
        icon.name: "edit-rename"
        onTriggered: if (tabMenu.valid()) tabMenu.renameRequested(tabMenu.targetTab)
    }
    Controls.MenuItem {
        objectName: "tabContextResetTitle"
        text: KI18n.i18nc("@action:inmenu", "Use Automatic Title")
        icon.name: "edit-undo"
        enabled: !!tabMenu.targetTab?.customTitle
        onTriggered: if (tabMenu.valid()) tabMenu.targetTab.customTitle = ""
    }
    Controls.MenuItem {
        objectName: "tabContextRestoreTitle"
        text: KI18n.i18nc("@action:inmenu", "Restore Launch Name")
        visible: !!tabMenu.targetTab?.launchTitle && tabMenu.targetTab.launchTitle !== tabMenu.targetTab.customTitle
        // Qt's Menu can focus a hidden item if it stays enabled.
        enabled: visible
        height: visible ? implicitHeight : 0
        onTriggered: if (enabled && tabMenu.valid()) tabMenu.targetTab.customTitle = tabMenu.targetTab.launchTitle
    }
    TabPopupMenu {
        id: appearance
        objectName: "tabAppearanceMenu"
        title: KI18n.i18nc("@title:menu", "Tab Appearance")
        icon.name: "preferences-desktop-color"
        Controls.MenuItem {
            objectName: "tabContextColor"
            text: KI18n.i18nc("@action:inmenu", "Choose Tab Colour…")
            icon.name: "color-picker"
            onTriggered: if (tabMenu.valid()) tabMenu.colorRequested(tabMenu.targetTab)
        }
        Controls.MenuItem {
            text: KI18n.i18nc("@action:inmenu", "Clear Tab Colour")
            enabled: !!tabMenu.targetTab?.tabColor
            onTriggered: if (tabMenu.valid()) tabMenu.targetTab.tabColor = ""
        }
        Controls.MenuSeparator {}
        Controls.MenuItem {
            text: KI18n.i18nc("@action:inmenu", "Automatic Icon")
            checkable: true
            checked: !tabMenu.targetTab?.customIcon
            onTriggered: if (tabMenu.valid()) tabMenu.targetTab.customIcon = ""
        }
        Instantiator {
            model: TabIcons.choices()
            delegate: Controls.MenuItem {
                required property var modelData
                text: modelData.label
                objectName: "tabIconChoice-" + modelData.name
                icon.name: modelData.name
                icon.source: modelData.fallback
                icon.color: "transparent"
                checkable: true
                checked: tabMenu.targetTab?.customIcon === modelData.name
                onTriggered: if (tabMenu.valid()) tabMenu.targetTab.customIcon = modelData.name
            }
            onObjectAdded: (index, item) => appearance.addItem(item)
            onObjectRemoved: (index, item) => appearance.removeItem(item)
        }
    }
    Controls.MenuSeparator {}
    Controls.MenuItem {
        objectName: "tabContextNewHere"
        text: KI18n.i18nc("@action:inmenu", "New Tab Here")
        icon.name: "tab-new"
        enabled: tabMenu.localFolder
        Accessible.description: KI18n.i18nc("@info:accessibility", "Open a fresh shell in this pane’s local directory.")
        onTriggered: {
            if (tabMenu.hasPane() && tabMenu.sessions.newTabHere(tabMenu.pane)) tabMenu.focusRequested();
            else tabMenu.failed(KI18n.i18nc("@info", "The local directory is no longer available."));
        }
    }
    Controls.MenuItem {
        objectName: "tabContextDuplicate"
        text: KI18n.i18nc("@action:inmenu", "Duplicate Tab Layout")
        icon.name: "tab-duplicate"
        enabled: tabMenu.duplicable
        Accessible.description: KI18n.i18nc("@info:accessibility", "Start fresh shells in the same directories. Requires local, non-private shell panes.")
        onTriggered: {
            if (tabMenu.valid() && tabMenu.sessions.duplicateTab(tabMenu.targetTab)) tabMenu.focusRequested();
            else tabMenu.failed(KI18n.i18nc("@info", "Could not duplicate this local shell layout."));
        }
    }
    TabPopupMenu {
        title: KI18n.i18nc("@title:menu", "Current Pane")
        icon.name: "view-split-left-right"
        Controls.MenuItem {
            objectName: "tabContextSplitRight"
            text: KI18n.i18nc("@action:inmenu", "Split Right")
            icon.name: "view-split-left-right"
            onTriggered: tabMenu.split(Qt.RightEdge)
        }
        Controls.MenuItem {
            objectName: "tabContextSplitBelow"
            text: KI18n.i18nc("@action:inmenu", "Split Below")
            icon.name: "view-split-top-bottom"
            onTriggered: tabMenu.split(Qt.BottomEdge)
        }
        Controls.MenuSeparator {}
        Controls.MenuItem {
            objectName: "tabContextCopyPath"
            text: KI18n.i18nc("@action:inmenu", "Copy Working Directory")
            enabled: tabMenu.localFolder
            icon.name: "edit-copy"
            onTriggered: if (!tabMenu.sessions.copyTabDirectory(tabMenu.pane))
                tabMenu.failed(KI18n.i18nc("@info", "The local directory is no longer available."))
        }
        Controls.MenuItem {
            objectName: "tabContextOpenFolder"
            text: KI18n.i18nc("@action:inmenu", "Open Folder")
            enabled: tabMenu.localFolder
            icon.name: "folder-open"
            onTriggered: if (tabMenu.hasPane()) tabMenu.desktop.openTabDirectory(tabMenu.pane)
        }
        Controls.MenuSeparator {}
        Controls.MenuItem {
            objectName: "tabContextActivity"
            text: KI18n.i18nc("@action:inmenu", "Monitor for Activity")
            checkable: true
            enabled: tabMenu.pane?.active ?? false
            checked: tabMenu.pane?.monitorActivity ?? false
            onTriggered: if (tabMenu.hasPane()) tabMenu.pane.monitorActivity = !tabMenu.pane.monitorActivity
        }
        Controls.MenuItem {
            objectName: "tabContextSilence"
            text: KI18n.i18nc("@action:inmenu", "Monitor for Silence")
            checkable: true
            enabled: tabMenu.pane?.active ?? false
            checked: tabMenu.pane?.monitorSilence ?? false
            onTriggered: if (tabMenu.hasPane()) tabMenu.pane.monitorSilence = !tabMenu.pane.monitorSilence
        }
    }
    TabPopupMenu {
        id: alerts
        objectName: "tabAlertMenu"
        title: KI18n.i18nc("@title:menu", "Tab Alerts")
        icon.name: "notifications"
        enabled: tabMenu.targetTab?.attention ?? false
        Instantiator {
            model: alerts.enabled ? (tabMenu.targetTab?.paneCount ?? 0) : 0
            delegate: Controls.MenuItem {
                required property int index
                readonly property TerminalSession origin: tabMenu.targetTab?.sessionAt(index) ?? null
                visible: origin?.attention ?? false
                enabled: visible
                height: visible ? implicitHeight : 0
                objectName: "tabAlertPane" + index
                readonly property string paneName: (origin?.title ?? "").replace(/[\r\n]/g, " ").slice(0, 48).replace(/&/g, "&&")
                text: paneName ? KI18n.i18nc("@action:inmenu", "Go to Pane %1 — %2", index + 1, paneName)
                               : KI18n.i18nc("@action:inmenu", "Go to Alerting Pane %1", index + 1)
                Accessible.description: origin?.title ?? ""
                onTriggered: {
                    if (origin?.attention && tabMenu.sessions.tabForSession(origin) === tabMenu.targetTab) {
                        const selected = origin;
                        tabMenu.sessions.activateSession(selected);
                        tabMenu.desktop.dismissAlert(selected);
                        tabMenu.focusRequested();
                    }
                }
            }
            onObjectAdded: (index, item) => alerts.insertItem(index, item)
            onObjectRemoved: (index, item) => alerts.removeItem(item)
        }
        Controls.MenuItem {
            objectName: "tabContextDismissAlerts"
            text: KI18n.i18nc("@action:inmenu", "Dismiss Tab Alerts")
            onTriggered: {
                if (!tabMenu.valid()) return;
                for (let i = 0; i < tabMenu.targetTab.paneCount; ++i)
                    tabMenu.desktop.dismissAlert(tabMenu.targetTab.sessionAt(i));
            }
        }
    }
    Controls.MenuSeparator {}
    Controls.MenuItem {
        objectName: "tabContextPin"
        text: tabMenu.targetTab?.pinned ? KI18n.i18nc("@action:inmenu", "Unpin Tab") : KI18n.i18nc("@action:inmenu", "Pin Tab")
        icon.name: "pin"
        onTriggered: if (tabMenu.valid()) tabMenu.sessions.setTabPinned(tabMenu.targetTab, !tabMenu.targetTab.pinned)
    }
    Controls.MenuItem {
        objectName: "toggleCollapsedGroup"
        visible: !!tabMenu.targetTab?.group
        enabled: visible
        height: visible ? implicitHeight : 0
        text: tabMenu.sessions.collapsedGroups.includes(tabMenu.targetTab?.group ?? "")
            ? KI18n.i18nc("@action:inmenu", "Expand Group") : KI18n.i18nc("@action:inmenu", "Collapse Group")
        onTriggered: if (tabMenu.valid()) tabMenu.sessions.toggleTabGroup(tabMenu.targetTab.group)
    }
    TabPopupMenu {
        id: groupMenu
        title: KI18n.i18nc("@title:menu", "Assign Group")
        Controls.MenuItem {
            text: KI18n.i18nc("@action:inmenu", "New Group…")
            onTriggered: if (tabMenu.valid()) tabMenu.organizeRequested(tabMenu.targetTab, true)
        }
        Controls.MenuItem {
            text: KI18n.i18nc("@action:inmenu", "Remove from Group")
            enabled: !!tabMenu.targetTab?.group
            onTriggered: tabMenu.sessions.setTabGroup(tabMenu.targetTab, "")
        }
        Instantiator {
            model: tabMenu.groups
            delegate: Controls.MenuItem {
                required property string modelData
                text: modelData.replace(/&/g, "&&")
                checkable: true
                checked: tabMenu.targetTab?.group === modelData
                onTriggered: tabMenu.sessions.setTabGroup(tabMenu.targetTab, modelData)
            }
            onObjectAdded: (index, item) => groupMenu.addItem(item)
            onObjectRemoved: (index, item) => groupMenu.removeItem(item)
        }
    }
    Controls.MenuItem {
        objectName: "tabContextOrganize"
        text: KI18n.i18nc("@action:inmenu", "Organize Tabs…")
        icon.name: "view-list-details"
        onTriggered: if (tabMenu.valid()) tabMenu.organizeRequested(tabMenu.targetTab, false)
    }
    Controls.MenuItem {
        objectName: "tabContextMoveLeft"
        text: tabMenu.vertical ? KI18n.i18nc("@action:inmenu", "Move Tab Up")
            : tabMenu.reversed ? KI18n.i18nc("@action:inmenu", "Move Tab Right") : KI18n.i18nc("@action:inmenu", "Move Tab Left")
        icon.name: tabMenu.vertical ? "go-up" : "go-previous"
        enabled: tabMenu.targetIndex > (tabMenu.targetTab?.pinned ? 0 : tabMenu.sessions.pinnedCount)
        Accessible.description: enabled ? "" : KI18n.i18nc("@info:accessibility", "First tab in this pin group.")
        onTriggered: tabMenu.move(-1)
    }
    Controls.MenuItem {
        objectName: "tabContextMoveRight"
        text: tabMenu.vertical ? KI18n.i18nc("@action:inmenu", "Move Tab Down")
            : tabMenu.reversed ? KI18n.i18nc("@action:inmenu", "Move Tab Left") : KI18n.i18nc("@action:inmenu", "Move Tab Right")
        icon.name: tabMenu.vertical ? "go-down" : "go-next"
        enabled: tabMenu.targetIndex >= 0 && tabMenu.targetIndex + 1 < (tabMenu.targetTab?.pinned ? tabMenu.sessions.pinnedCount : tabMenu.sessions.count)
        Accessible.description: enabled ? "" : KI18n.i18nc("@info:accessibility", "Last tab in this pin group.")
        onTriggered: tabMenu.move(1)
    }
    TabPopupMenu {
        id: windowMenu
        title: KI18n.i18nc("@title:menu", "Move to Window")
        enabled: tabMenu.destinations.length > 0
        Instantiator {
            model: tabMenu.destinations
            delegate: Controls.MenuItem {
                required property var modelData
                text: modelData.label.replace(/&/g, "&&")
                onTriggered: {
                    if (!tabMenu.windows.moveTabToWindow(tabMenu.sessions, tabMenu.targetTab, modelData.id))
                        tabMenu.failed(KI18n.i18nc("@info", "This window is no longer available."));
                }
            }
            onObjectAdded: (index, item) => windowMenu.addItem(item)
            onObjectRemoved: (index, item) => windowMenu.removeItem(item)
        }
    }
    Controls.MenuItem {
        objectName: "tabContextDetach"
        text: KI18n.i18nc("@action:inmenu", "Detach Tab")
        icon.name: "window-new"
        enabled: tabMenu.sessions.count > 1
        Accessible.description: enabled ? "" : KI18n.i18nc("@info:accessibility", "Open another tab before detaching this tab.")
        onTriggered: if (tabMenu.valid() && tabMenu.sessions.count > 1) tabMenu.sessions.detachTab(tabMenu.sessions.indexOfTab(tabMenu.targetTab))
    }
    Controls.MenuSeparator {}
    Controls.MenuItem {
        objectName: "tabContextReopen"
        text: KI18n.i18nc("@action:inmenu", "Reopen Closed Tab or Pane…")
        enabled: tabMenu.sessions.closedTabs.length > 0
        icon.name: "edit-undo"
        onTriggered: tabMenu.recentRequested()
    }
    TabPopupMenu {
        title: KI18n.i18nc("@title:menu", "Close Multiple Tabs")
        enabled: tabMenu.others > 0
        Controls.MenuItem {
            objectName: "tabContextCloseOthers"
            text: KI18n.i18nc("@action:inmenu", "Close Other Tabs (%1)…", tabMenu.others)
            enabled: tabMenu.others > 0
            onTriggered: tabMenu.sessions.requestCloseTabs(tabMenu.targetTab, false)
        }
        Controls.MenuItem {
            objectName: "tabContextCloseFollowing"
            text: tabMenu.vertical ? KI18n.i18nc("@action:inmenu", "Close Tabs Below (%1)…", tabMenu.following)
                : tabMenu.reversed ? KI18n.i18nc("@action:inmenu", "Close Tabs to the Left (%1)…", tabMenu.following)
                : KI18n.i18nc("@action:inmenu", "Close Tabs to the Right (%1)…", tabMenu.following)
            enabled: tabMenu.following > 0
            onTriggered: tabMenu.sessions.requestCloseTabs(tabMenu.targetTab, true)
        }
    }
    Controls.MenuItem {
        objectName: "tabContextClose"
        text: KI18n.i18nc("@action", "Close Tab")
        icon.name: "tab-close"
        enabled: !!tabMenu.targetTab && !tabMenu.targetTab.pinned
        Accessible.description: enabled ? "" : KI18n.i18nc("@info:accessibility", "Unpin this tab before closing it.")
        onTriggered: if (tabMenu.valid()) tabMenu.sessions.closeTab(tabMenu.sessions.indexOfTab(tabMenu.targetTab))
    }
}
