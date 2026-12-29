// SPDX-FileCopyrightText: 2026 Kwi contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL

pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls as Controls
import QtQuick.Layouts
import org.kde.ki18n
import org.kde.kirigami as Kirigami
import io.github.snapetech_org.kwing

GridLayout {
    id: root

    signal terminalFocusRequested()
    Keys.onEscapePressed: terminalFocusRequested()
    function focusCurrentTab(): void {
        tabBar.revealCurrent();
        tabBar.currentItem?.forceActiveFocus(Qt.ShortcutFocusReason);
    }

    required property TabModel sessions
    property WindowManager dragController: null
    property int position: Controls.TabBar.Header
    property bool vertical: false
    property real outerPadding: 0
    property bool showStatusIcons: true
    property string renameShortcut: ""
    readonly property int count: tabBar.count
    property int orderRevision: 0
    // Preserve model indexes for drag/drop and context commands. Keep the
    // active tab, pins and pending bells visible even inside collapsed groups.
    readonly property var folded: {
        const groups = sessions.collapsedGroups;
        if (!groups.length) return [];
        const revision = orderRevision;
        const rows = [];
        const leaders = new Map();
        for (let i = 0; i < sessions.count; ++i) {
            const tab = sessions.tabAt(i);
            rows.push(tab);
            if (!tab?.pinned && groups.includes(tab?.group) && (!leaders.has(tab.group) || i === currentIndex))
                leaders.set(tab.group, i);
        }
        return rows.map((tab, i) => !!tab && !tab.pinned && !tab.bellPending && leaders.has(tab.group) && leaders.get(tab.group) !== i);
    }
    readonly property int visibleCount: count - folded.filter(hidden => hidden).length
    function nextVisible(index: int, step: int): int {
        while (index >= 0 && index < count && folded[index]) index += step;
        return index >= 0 && index < count ? index : currentIndex;
    }
    readonly property bool localDragActive: dragHelper.local
    readonly property bool reversed: !vertical && tabBar.mirrored
    readonly property Item selectedButton: tabBar.currentItem
    readonly property int currentIndex: sessions.currentIndex
    readonly property ListView view: tabBar.contentItem as ListView
    columns: vertical ? 1 : 3
    rows: vertical ? 3 : 1
    readonly property real viewportExtent: vertical ? view.height : width
    readonly property real contentOffset: vertical ? view.contentY : view.contentX
    readonly property real contentExtent: vertical ? view.contentHeight : view.contentWidth
    readonly property real minimumTabWidth: Math.ceil(Kirigami.Units.gridUnit * 3.5)
    readonly property real maximumTabWidth: Kirigami.Units.gridUnit * 9
    readonly property real horizontalSpacing: Math.max(0, count - 1) * (view?.spacing ?? 0)
    // Use the width before the scroll buttons appear so their visibility cannot change the threshold.
    readonly property bool overflowing: vertical ? contentExtent > height : visibleCount * minimumTabWidth + horizontalSpacing + tabBar.leftPadding + tabBar.rightPadding > width

    // Clip the selected tab's frame opening to the scrolled viewport.
    readonly property real viewportStart: vertical ? tabBar.y + view.y : tabBar.x + view.x
    readonly property real currentTabPosition: {
        const current = tabBar.currentItem;

        if (!current)
            return 0;

        return vertical
            ? (dragHelper.local && dragHelper.tab === current ? dragHelper.tabY : current.y - view.contentY)
            : (dragHelper.local && dragHelper.tab === current ? dragHelper.tabX : current.x - view.contentX);
    }
    readonly property real selectedTabStart: viewportStart + Math.max(0, Math.min(vertical ? view.height : view.width, currentTabPosition))
    readonly property real selectedTabEnd: viewportStart + Math.max(0, Math.min(vertical ? view.height : view.width, currentTabPosition + (tabBar.currentItem ? (vertical ? tabBar.currentItem.height : tabBar.currentItem.width) : 0)))

    // originX remains the content's left edge in right-to-left layouts.
    readonly property real occupiedStart: vertical ? view.originY - view.contentY : view.originX - view.contentX
    readonly property real occupiedEnd: occupiedStart + contentExtent

    signal activated(int index)
    signal contextRequested(TerminalTab tab, Item anchor)
    signal stripContextRequested()
    signal renameRequested(TerminalTab tab)
    signal newTabRequested

    objectName: "terminalTabs"
    rowSpacing: 0
    columnSpacing: 0

    function scrollTabs(distance: real): void {
        if (vertical)
            view.contentY = Math.max(view.originY, Math.min(view.originY + Math.max(0, view.contentHeight - view.height), view.contentY + distance));
        else
            view.contentX = Math.max(view.originX, Math.min(view.originX + Math.max(0, view.contentWidth - view.width), view.contentX + distance));
    }

    onEnabledChanged: {
        if (!enabled && dragHelper.local)
            dragHelper.finish(Qt.IgnoreAction);
    }

    // The drag must survive removal of its source tab delegate.
    Item {
        id: dragHelper

        objectName: "terminalTabDrag"
        visible: false

        property string token: ""
        property var preview: null
        property TerminalTabButton tab: null
        property point hotSpot
        property point pointerPosition
        property bool exporting: false
        readonly property bool local: tab !== null && !exporting
        readonly property real tabX: tab ? Math.max(0, Math.min(root.vertical ? root.view.height - tab.height : root.view.width - tab.width, root.vertical ? pointerPosition.y - hotSpot.y : pointerPosition.x - hotSpot.x)) : 0
        readonly property real tabY: tabX

        onTabChanged: {
            if (!tab && token.length > 0 && !exporting)
                finish(Qt.IgnoreAction);
        }

        Drag.source: dragHelper
        Drag.dragType: Drag.Automatic
        Drag.supportedActions: Qt.MoveAction
        Drag.proposedAction: Qt.MoveAction
        Drag.mimeData: ({ "application/x-kwi-terminal-tab": token })

        Drag.onDragFinished: action => finish(action)

        function finish(action: int): void {
            root.dragController.finishDrag(token, action);
            token = "";
            tab = null;
            exporting = false;
            dragHelper.Drag.imageSource = "";
            preview = null;
        }

        function start(button: Item, terminalTab: TerminalTab, hotSpot: point, scenePosition: point): void {
            const token = root.dragController.beginTabDrag(root.sessions, terminalTab);

            if (token.length === 0)
                return;

            dragHelper.token = token;
            dragHelper.hotSpot = hotSpot;
            dragHelper.tab = button;
            move(scenePosition);
        }

        function release(button: Item, accepted: bool): void {
            if (tab !== button || !local)
                return;

            const dropped = accepted && root.dragController.dropTab(token, root.sessions, tabDrop.insertionIndex);
            finish(dropped ? Qt.MoveAction : Qt.IgnoreAction);
        }

        function move(scenePosition: point): void {
            if (!local)
                return;

            pointerPosition = root.view.mapFromItem(null, scenePosition);
            const centerX = pointerPosition.x - hotSpot.x + tab.width / 2;
            const centerY = pointerPosition.y - hotSpot.y + tab.height / 2;
            const inside = root.vertical
                ? centerY >= 0 && centerY <= root.view.height && centerX >= -2 * tab.height && centerX <= root.view.width + 2 * tab.height
                : centerX >= 0 && centerX <= root.view.width && centerY >= -2 * tab.height && centerY <= root.view.height + 2 * tab.height;

            if (inside)
                return;

            exporting = true;
            tab.grabToImage(result => {
                if (!dragHelper.tab || !dragHelper.tab.dragGestureActive || !root.enabled) {
                    dragHelper.finish(Qt.IgnoreAction);
                    return;
                }

                dragHelper.preview = result;
                dragHelper.Drag.imageSource = result.url;
                dragHelper.Drag.hotSpot = dragHelper.hotSpot;
                dragHelper.Drag.active = true;
            });
        }
    }

    Shortcut {
        sequence: "Escape"
        enabled: dragHelper.local
        onActivated: dragHelper.finish(Qt.IgnoreAction)
    }

    Controls.ToolButton {
        objectName: "previousTabsButton"
        Layout.row: 0
        Layout.column: 0
        Kirigami.MnemonicData.enabled: false
        visible: root.overflowing
        enabled: root.vertical ? !root.view.atYBeginning : !root.view.atXBeginning
        icon.name: root.vertical ? "arrow-up" : "arrow-left"
        text: root.vertical ? KI18n.i18nc("@action:button", "Scroll Tabs Up") : KI18n.i18nc("@action:button", "Scroll Tabs Left")
        display: Controls.AbstractButton.IconOnly
        Layout.fillWidth: root.vertical

        onClicked: root.scrollTabs(-root.viewportExtent / 2)

        Controls.ToolTip.text: text
        Controls.ToolTip.visible: hovered || activeFocus
        Controls.ToolTip.delay: Kirigami.Units.toolTipDelay
    }

    Controls.TabBar {
        id: tabBar

        objectName: "terminalTabBar"
        Layout.row: root.vertical ? 1 : 0
        Layout.column: root.vertical ? 0 : 1
        // The enclosing toolbar owns the surface behind tabs and buttons.
        background: null
        Layout.fillWidth: true
        Layout.fillHeight: true
        // Keep the outer inset from being rounded to a whole logical pixel.
        Layout.minimumWidth: 0
        Layout.preferredWidth: root.vertical ? 0 : implicitWidth
        Layout.preferredHeight: root.vertical ? implicitHeight : Math.ceil(implicitHeight - root.outerPadding) + root.outerPadding
        Layout.topMargin: !root.vertical && position === Controls.TabBar.Footer ? -root.outerPadding : 0
        Layout.bottomMargin: !root.vertical && position === Controls.TabBar.Header ? -root.outerPadding : 0
        clip: true
        position: root.position
        currentIndex: root.sessions.currentIndex
        contentItem.objectName: "terminalTabList"

        Binding {
            root.view.snapMode: ListView.NoSnap
            root.view.orientation: root.vertical ? ListView.Vertical : ListView.Horizontal
        }

        Binding {
            when: root.vertical
            root.view.spacing: Kirigami.Units.smallSpacing / 2
            root.view.highlightRangeMode: ListView.NoHighlightRange
        }

        // Guard the desktop style's height calculation while the Repeater is empty.
        contentItem.implicitHeight: tabBar.count > 0 && tabBar.itemAt(0) ? tabBar.itemAt(0).implicitHeight : 0

        // Fill the toolbar height without making implicitHeight depend on actual height.
        implicitHeight: Math.max(implicitBackgroundHeight + topInset + bottomInset, contentItem.implicitHeight + topPadding + bottomPadding)
        // TabBar vertically centers buttons with an explicit height.
        // Let it size the sidebar buttons uniformly so ListView owns their y positions.
        contentHeight: root.vertical ? contentItem.implicitHeight : availableHeight

        // Use Qt's clip rounding for the outer margin.
        Item {
            parent: tabBar
            width: parent.width
            height: root.outerPadding
            y: root.position === Controls.TabBar.Header ? 0 : parent.height - height
            z: 2
            clip: true

            Rectangle {
                y: -parent.y
                width: tabBar.width
                height: tabBar.height
                color: root.Kirigami.Theme.backgroundColor
            }
        }

        // Keep short tabs at their natural width and share any remaining space among the longer tabs.
        readonly property real tabWidthLimit: {
            if (root.vertical || count === 0)
                return root.maximumTabWidth;

            let remaining = availableWidth - root.horizontalSpacing;
            if (remaining <= root.visibleCount * root.minimumTabWidth)
                return root.minimumTabWidth;

            const widths = [];
            for (let i = 0; i < count; ++i)
                if (!root.folded[i]) widths.push(Math.max(root.minimumTabWidth, Math.min(root.maximumTabWidth, Math.ceil(itemAt(i)?.implicitWidth ?? root.minimumTabWidth))));
            widths.sort((a, b) => a - b);

            for (let i = 0; i < widths.length; ++i) {
                const share = remaining / (widths.length - i);
                if (share < widths[i])
                    return Math.floor(share);
                remaining -= widths[i];
            }

            return root.maximumTabWidth;
        }

        function revealCurrent(): void {
            setCurrentIndex(root.sessions.currentIndex);

            if (currentIndex >= 0)
                root.view.positionViewAtIndex(currentIndex, ListView.Contain);
        }

        function navigateTo(index: int): void {
            root.activated(index);
            const button = itemAt(index);

            if (button)
                button.forceActiveFocus(Qt.TabFocusReason);
        }

        // Ignore intermediate container indexes during model changes.
        onCurrentIndexChanged: Qt.callLater(revealCurrent)
        onCountChanged: Qt.callLater(revealCurrent)
        onWidthChanged: Qt.callLater(revealCurrent)

        Connections {
            target: root.sessions

            function onRowsMoved(): void { ++root.orderRevision; }
            function onCurrentIndexChanged(): void {
                tabBar.revealCurrent();
            }
        }

        function navigateKey(key: int): bool {
            switch (key) {
            case root.vertical ? Qt.Key_Up : root.reversed ? Qt.Key_Right : Qt.Key_Left:
                navigateTo(root.nextVisible(root.currentIndex - 1, -1));
                break;
            case root.vertical ? Qt.Key_Down : root.reversed ? Qt.Key_Left : Qt.Key_Right:
                navigateTo(root.nextVisible(root.currentIndex + 1, 1));
                break;
            case Qt.Key_Home:
                navigateTo(root.nextVisible(0, 1));
                break;
            case Qt.Key_End:
                navigateTo(root.nextVisible(root.count - 1, -1));
                break;
            default:
                return false;
            }

            return true;
        }

        Keys.onPressed: event => event.accepted = navigateKey(event.key)

        Repeater {
            model: root.sessions

            delegate: TerminalTabButton {
                id: tabButton

                readonly property bool foldedAway: !!root.folded[index]
                visible: !foldedAway
                enabled: !foldedAway
                collapsed: !!tab?.group && root.sessions.collapsedGroups.includes(tab.group)
                width: foldedAway ? 0 : root.vertical ? tabBar.availableWidth : Math.max(root.minimumTabWidth, Math.min(tabBar.tabWidthLimit, Math.ceil(implicitWidth)))
                // Reset the explicit height when leaving the horizontal toolbar.
                // Restoring the old value keeps the height explicit in Qt's TabBar.
                height: foldedAway ? 0 : root.vertical ? undefined : tabBar.availableHeight
                sidebar: root.vertical
                outerPadding: root.outerPadding
                // Keep the native background height exact at fractional scales.
                topInset: !root.vertical && root.position === Controls.TabBar.Header ? height - root.height : 0
                bottomInset: !root.vertical && root.position === Controls.TabBar.Footer ? root.outerPadding : 0
                showStatusIcons: root.showStatusIcons
                renameShortcut: root.renameShortcut
                checked: index === root.sessions.currentIndex
                draggable: root.dragController !== null
                dragging: dragHelper.Drag.active && dragHelper.tab === tabButton
                readonly property bool moving: dragHelper.local && dragHelper.tab === tabButton
                z: moving ? 1 : 0

                transform: Translate {
                    x: root.vertical ? 0 : (tabButton.moving ? dragHelper.tabX - tabButton.x + root.view.contentX : 0)
                    y: root.vertical && tabButton.moving ? dragHelper.tabY - tabButton.y + root.view.contentY : 0
                }

                // Carry the toolbar surface behind the moving tab's styled background.
                Rectangle {
                    anchors.fill: parent
                    z: -2
                    visible: tabButton.moving
                    color: Kirigami.Theme.backgroundColor
                }

                DropArea {
                    id: contentDrop

                    anchors.fill: parent

                    onEntered: event => {
                        event.accepted = false;

                        if ((event.supportedActions & Qt.CopyAction) !== 0
                            && !event.formats.includes("application/x-kwi-terminal-tab")
                            && !event.formats.includes("application/x-kwi-terminal-pane")
                            && (event.hasText || event.hasUrls || event.formats.includes("application/vnd.portal.filetransfer"))) {
                            event.accept(Qt.CopyAction);
                        }
                    }

                    onDropped: event => event.accepted = false

                    Timer {
                        interval: 800 // Matches Dolphin.
                        running: contentDrop.containsDrag && contentDrop.enabled && !tabButton.checked

                        onTriggered: root.activated(tabButton.index)
                    }
                }

                onClicked: root.activated(index)
                onCloseRequested: root.sessions.closeTab(index)
                onContextRequested: keyboard => root.contextRequested(tab, keyboard ? tabButton : null)
                onRenameRequested: root.renameRequested(tab)
                onDragRequested: (hotSpot, scenePosition) => dragHelper.start(tabButton, tab, hotSpot, scenePosition)
                onDragMoved: scenePosition => dragHelper.move(scenePosition)
                onDragReleased: accepted => dragHelper.release(tabButton, accepted)
                onNavigationRequested: key => tabBar.navigateKey(key)
            }
        }

        MouseArea {
            parent: tabBar
            anchors.fill: parent
            z: 3
            acceptedButtons: Qt.NoButton

            onWheel: event => {
                // Consume the wheel even at the ends so the style cannot switch tabs.
                event.accepted = true;
                if (!root.overflowing)
                    return;

                const pixels = event.pixelDelta;
                const hasPixels = pixels.x !== 0 || pixels.y !== 0;
                const delta = hasPixels ? pixels : event.angleDelta;
                // A vertical wheel follows tab order. Horizontal gestures follow the screen.
                const horizontal = !root.vertical && Math.abs(delta.x) > Math.abs(delta.y);
                const distance = horizontal ? -delta.x : root.reversed ? delta.y : -delta.y;
                const step = (root.vertical ? tabBar.contentHeight : root.minimumTabWidth) + root.view.spacing;
                root.scrollTabs(hasPixels ? distance : distance / 120 * step);
            }
        }

        MouseArea {
            parent: root.view
            width: root.vertical ? root.view.width : Math.max(0, Math.min(root.view.width, root.occupiedStart))
            height: root.vertical ? Math.max(0, Math.min(root.view.height, root.occupiedStart)) : root.view.height
            acceptedButtons: Qt.LeftButton | Qt.RightButton
            onClicked: mouse => { if (mouse.button === Qt.RightButton) root.stripContextRequested(); }
            onDoubleClicked: mouse => { if (mouse.button === Qt.LeftButton) root.newTabRequested(); }
        }

        DropArea {
            id: tabDrop

            objectName: "terminalTabDropArea"

            // An explicit parent keeps this overlay out of the TabBar's content model.
            parent: root.view
            anchors.fill: parent
            z: 2
            keys: ["application/x-kwi-terminal-tab", "application/x-kwi-terminal-pane"]

            readonly property real pointerX: root.vertical ? (dragHelper.local ? dragHelper.pointerPosition.y : drag.y) : (dragHelper.local ? dragHelper.pointerPosition.x : drag.x)
            readonly property bool reordering: containsDrag || dragHelper.local
            readonly property int insertionIndex: insertionAt(pointerX)
            readonly property TerminalTab hoveredTab: {
                if (!containsDrag)
                    return null;

                const x = root.vertical ? drag.y + root.view.contentY : drag.x + root.view.contentX;

                for (let index = 0; index < root.count; ++index) {
                    const button = tabBar.itemAt(index) as TerminalTabButton;

                    const start = button ? (root.vertical ? button.y : button.x) : 0;
                    const extent = button ? (root.vertical ? button.height : button.width) : 0;

                    if (button && x >= start && x < start + extent)
                        return button.tab;
                }

                return null;
            }

            onHoveredTabChanged: {
                transferHoverTimer.stop();

                if (hoveredTab && hoveredTab !== root.sessions.currentTab)
                    transferHoverTimer.start();
            }

            function insertionAt(position: real): int {
                for (let index = 0; index < root.count; ++index) {
                    const tab = tabBar.itemAt(index);
                    if (!tab || root.folded[index])
                        continue;

                    const tabPosition = root.vertical ? tab.y : tab.x;
                    const tabExtent = root.vertical ? tab.height : tab.width;
                    const midpoint = tabPosition + tabExtent / 2 - root.contentOffset;

                    if (root.vertical ? position < midpoint : (tabBar.mirrored ? position > midpoint : position < midpoint))
                        return index;
                }

                return root.count;
            }

            readonly property real insertionX: {
                const tab = tabBar.itemAt(Math.min(insertionIndex, root.count - 1));

                if (!tab)
                    return 0;

                const trailing = insertionIndex === root.count;

                const tabPosition = root.vertical ? tab.y : tab.x;
                const tabExtent = root.vertical ? tab.height : tab.width;

                return tabPosition - root.contentOffset + ((trailing !== (!root.vertical && tabBar.mirrored)) ? tabExtent : 0);
            }

            readonly property int scrollDirection: !reordering || !root.overflowing ? 0 : pointerX < Kirigami.Units.gridUnit ? -1 : pointerX > (root.vertical ? height : width) - Kirigami.Units.gridUnit ? 1 : 0

            onEntered: event => {
                const token = event.getDataAsString(event.formats.includes("application/x-kwi-terminal-pane") ? "application/x-kwi-terminal-pane" : "application/x-kwi-terminal-tab");
                event.accepted = root.dragController !== null && root.dragController.acceptsDrag(token);
            }

            onDropped: event => {
                event.accepted = false;

                const token = event.getDataAsString(event.formats.includes("application/x-kwi-terminal-pane") ? "application/x-kwi-terminal-pane" : "application/x-kwi-terminal-tab");

                if (root.dragController !== null && root.dragController.dropTab(token, root.sessions, insertionAt(root.vertical ? event.y : event.x)))
                    event.accept(Qt.MoveAction);
            }

            Rectangle {
                objectName: "terminalTabDropIndicator"
                visible: tabDrop.reordering
                readonly property real inset: Kirigami.Units.smallSpacing
                readonly property real thickness: inset / 2
                x: root.vertical ? inset : Math.max(0, Math.min(tabDrop.width - thickness, tabDrop.insertionX - thickness / 2))
                y: root.vertical ? Math.max(0, Math.min(tabDrop.height - thickness, tabDrop.insertionX - thickness / 2)) : inset
                width: root.vertical ? Math.max(0, tabDrop.width - 2 * inset) : thickness
                height: root.vertical ? thickness : Math.max(0, tabDrop.height - 2 * inset)
                color: Kirigami.Theme.highlightColor
            }

            Timer {
                id: transferHoverTimer

                interval: 800 // Matches the file/text tab hover delay above.

                onTriggered: {
                    const index = root.sessions.indexOfTab(tabDrop.hoveredTab);

                    if (index >= 0)
                        root.activated(index);
                }
            }

            Timer {
                interval: 60
                repeat: true
                running: tabDrop.scrollDirection !== 0

                onTriggered: root.scrollTabs(tabDrop.scrollDirection * Kirigami.Units.gridUnit)
            }
        }

        MouseArea {
            parent: root.view
            x: root.vertical ? 0 : Math.max(0, Math.min(root.view.width, root.occupiedEnd))
            y: root.vertical ? Math.max(0, Math.min(root.view.height, root.occupiedEnd)) : 0
            width: root.vertical ? root.view.width : root.view.width - x
            height: root.vertical ? root.view.height - y : root.view.height
            acceptedButtons: Qt.LeftButton | Qt.RightButton
            onClicked: mouse => { if (mouse.button === Qt.RightButton) root.stripContextRequested(); }
            onDoubleClicked: mouse => { if (mouse.button === Qt.LeftButton) root.newTabRequested(); }
        }
    }

    Controls.ToolButton {
        objectName: "nextTabsButton"
        Layout.row: root.vertical ? 2 : 0
        Layout.column: root.vertical ? 0 : 2
        Kirigami.MnemonicData.enabled: false
        visible: root.overflowing
        enabled: root.vertical ? !root.view.atYEnd : !root.view.atXEnd
        icon.name: root.vertical ? "arrow-down" : "arrow-right"
        text: root.vertical ? KI18n.i18nc("@action:button", "Scroll Tabs Down") : KI18n.i18nc("@action:button", "Scroll Tabs Right")
        display: Controls.AbstractButton.IconOnly
        Layout.fillWidth: root.vertical

        onClicked: root.scrollTabs(root.viewportExtent / 2)

        Controls.ToolTip.text: text
        Controls.ToolTip.visible: hovered || activeFocus
        Controls.ToolTip.delay: Kirigami.Units.toolTipDelay
    }
}
