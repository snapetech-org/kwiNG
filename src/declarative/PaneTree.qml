// SPDX-FileCopyrightText: 2026 Eike Hein <hein@kde.org>
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL

pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls as Controls
import org.kde.ki18n
import org.kde.kirigami as Kirigami
import io.github.snapetech_org.kwing

Item {
    id: root

    required property PaneNode node
    required property TerminalTab tab
    property real minimumPaneWidth: Kirigami.Units.gridUnit * 8
    property real minimumPaneHeight: Kirigami.Units.gridUnit * 5
    readonly property BranchView split: branchLoader.item as BranchView
    readonly property real minimumWidth: split ? split.minimumWidth : minimumPaneWidth
    readonly property real minimumHeight: split ? split.minimumHeight : minimumPaneHeight

    function holderFor(pane: PaneNode): Item {
        if (!node)
            return null;

        if (node === pane)
            return root;

        return split ? split.holderFor(pane) : null;
    }

    function containsPane(pane: PaneNode): bool {
        return node === pane || (split !== null && split.containsPane(pane));
    }

    function focusDividerFor(pane: PaneNode): bool {
        return split ? split.focusDividerFor(pane) : false;
    }

    Loader {
        id: branchLoader

        anchors.fill: parent
        active: root.node && root.node.first !== null
        sourceComponent: BranchView {}
    }

    Rectangle {
        objectName: "floatingPanePlaceholder"
        anchors.fill: parent
        visible: root.node && root.node.session && root.tab && root.tab.floatingPaneCount >= 0 && root.tab.isPaneFloating(root.node.session)
        color: Kirigami.Theme.alternateBackgroundColor
        border.color: Kirigami.Theme.disabledTextColor

        Column {
            anchors.centerIn: parent
            spacing: Kirigami.Units.smallSpacing

            Controls.Label {
                anchors.horizontalCenter: parent.horizontalCenter
                text: root.node && root.node.session ? root.node.session.title : ""
                elide: Text.ElideRight
                Accessible.ignored: true
            }

            Controls.Button {
                anchors.horizontalCenter: parent.horizontalCenter
                text: KI18n.i18nc("@action:button", "Return to tiled panes")
                onClicked: if (root.node && root.node.session) root.tab.setPaneFloating(root.node.session, false)
            }
        }
    }

    component BranchView: Controls.SplitView {
        id: control

        readonly property real dpr: Window.window ? Window.window.devicePixelRatio : Screen.devicePixelRatio
        readonly property real handleThickness: Math.max(1, Math.floor(dpr)) / dpr
        readonly property real minimumWidth: orientation === Qt.Horizontal ? first.minimumWidth + second.minimumWidth + handleThickness : Math.max(first.minimumWidth, second.minimumWidth)
        readonly property real minimumHeight: orientation === Qt.Vertical ? first.minimumHeight + second.minimumHeight + handleThickness : Math.max(first.minimumHeight, second.minimumHeight)
        property Item dividerHandle: null

        orientation: root.node.orientation

        handle: Rectangle {
            id: divider

            readonly property bool horizontal: control.orientation === Qt.Horizontal
            readonly property bool highlighted: Controls.SplitHandle.hovered || Controls.SplitHandle.pressed || activeFocus

            implicitWidth: control.handleThickness
            implicitHeight: control.handleThickness
            color: highlighted ? Kirigami.Theme.highlightColor : Kirigami.Theme.backgroundColor
            Kirigami.Theme.colorSet: Kirigami.Theme.Window
            Kirigami.Theme.inherit: false
            activeFocusOnTab: true
            Accessible.role: Accessible.Splitter
            Accessible.name: KI18n.i18nc("@info:accessibility", "Pane divider between %1 and %2", control.firstTitle(root.node.first), control.firstTitle(root.node.second))
            Accessible.description: horizontal
                ? KI18n.i18nc("@info:accessibility", "Use the left and right arrow keys to resize the panes. Hold Shift for a larger step.")
                : KI18n.i18nc("@info:accessibility", "Use the up and down arrow keys to resize the panes. Hold Shift for a larger step.")
            Accessible.focusable: true
            Accessible.focused: activeFocus

            Keys.priority: Keys.BeforeItem
            Keys.onLeftPressed: event => {
                if (horizontal) {
                    control.resizeDivider(-((event.modifiers & Qt.ShiftModifier) ? 64 : 16));
                    event.accepted = true;
                }
            }
            Keys.onRightPressed: event => {
                if (horizontal) {
                    control.resizeDivider((event.modifiers & Qt.ShiftModifier) ? 64 : 16);
                    event.accepted = true;
                }
            }
            Keys.onUpPressed: event => {
                if (!horizontal) {
                    control.resizeDivider(-((event.modifiers & Qt.ShiftModifier) ? 64 : 16));
                    event.accepted = true;
                }
            }
            Keys.onDownPressed: event => {
                if (!horizontal) {
                    control.resizeDivider((event.modifiers & Qt.ShiftModifier) ? 64 : 16);
                    event.accepted = true;
                }
            }

            Controls.ToolTip.text: horizontal
                ? KI18n.i18nc("@info:tooltip", "Resize panes with the left and right arrow keys; hold Shift for a larger step.")
                : KI18n.i18nc("@info:tooltip", "Resize panes with the up and down arrow keys; hold Shift for a larger step.")
            Controls.ToolTip.visible: Controls.SplitHandle.hovered || activeFocus
            Controls.ToolTip.delay: Kirigami.Units.toolTipDelay

            Component.onCompleted: control.dividerHandle = divider
            Component.onDestruction: {
                if (control.dividerHandle === divider)
                    control.dividerHandle = null;
            }

            Rectangle {
                anchors.centerIn: parent
                width: divider.horizontal ? Kirigami.Units.gridUnit * 2 : Kirigami.Units.gridUnit / 2
                height: divider.horizontal ? Kirigami.Units.gridUnit / 2 : Kirigami.Units.gridUnit * 2
                radius: Kirigami.Units.smallSpacing
                color: Kirigami.Theme.highlightColor
                visible: divider.activeFocus
                Accessible.ignored: true
            }

            containmentMask: Item {
                x: (divider.width - width) / 2
                y: (divider.height - height) / 2
                width: divider.horizontal ? 5 : divider.width
                height: divider.horizontal ? divider.height : 5
            }

            HoverHandler {
                margin: (5 - control.handleThickness) / 2
                cursorShape: divider.horizontal ? Qt.SplitHCursor : Qt.SplitVCursor
            }

            Kirigami.Separator {
                anchors.fill: parent
                visible: !divider.highlighted
            }
        }

        function firstPaneSize(available: real): real {
            return Math.round((available - handleThickness) * root.node.ratio * dpr) / dpr;
        }

        function firstTitle(node: PaneNode): string {
            if (!node) return "";
            if (node.session) return node.session.title;
            return firstTitle(node.first) || firstTitle(node.second);
        }

        function focusDivider(): bool {
            if (!dividerHandle)
                return false;
            dividerHandle.forceActiveFocus(Qt.ShortcutFocusReason);
            return dividerHandle.activeFocus;
        }

        function containsPane(pane: PaneNode): bool {
            return first.tree?.containsPane(pane) === true || second.tree?.containsPane(pane) === true;
        }

        function focusDividerFor(pane: PaneNode): bool {
            if (first.tree?.containsPane(pane)) {
                if (first.tree.focusDividerFor(pane))
                    return true;
                return focusDivider();
            }

            if (second.tree?.containsPane(pane)) {
                if (second.tree.focusDividerFor(pane))
                    return true;
                return focusDivider();
            }

            return false;
        }

        function resizeDivider(delta: real): void {
            const horizontal = orientation === Qt.Horizontal;
            const available = horizontal ? availableWidth : availableHeight;
            const extent = available - handleThickness;
            if (extent <= 0) return;

            const firstMinimum = horizontal ? first.minimumWidth : first.minimumHeight;
            const secondMinimum = horizontal ? second.minimumWidth : second.minimumHeight;
            const minimumRatio = firstMinimum / extent;
            const maximumRatio = 1 - secondMinimum / extent;
            const ratio = Math.max(minimumRatio, Math.min(maximumRatio, root.node.ratio + delta / extent));
            if (ratio === root.node.ratio) return;

            root.tab.beginPaneLayoutEdit();
            root.node.ratio = ratio;
            root.tab.endPaneLayoutEdit();
            divider.Accessible.announce(KI18n.i18nc("@info:accessibility", "Divider moved. First pane is %1 percent of the available space.", Math.round(ratio * 100)), Accessible.Polite);
        }

        function holderFor(pane: PaneNode): Item {
            return first.tree?.holderFor(pane) ?? second.tree?.holderFor(pane) ?? null;
        }

        onResizingChanged: {
            if (!root.tab || !root.node) return;
            if (resizing) {
                root.tab.beginPaneLayoutEdit();
                return;
            }

            const extent = (orientation === Qt.Horizontal ? availableWidth : availableHeight) - handleThickness;
            if (extent > 0) {
                root.node.ratio = (orientation === Qt.Horizontal ? first.width : first.height) / extent;
            }
            root.tab.endPaneLayoutEdit();
        }

        Loader {
            id: first

            readonly property PaneTree tree: item as PaneTree
            readonly property real minimumWidth: tree ? tree.minimumWidth : root.minimumPaneWidth
            readonly property real minimumHeight: tree ? tree.minimumHeight : root.minimumPaneHeight

            Controls.SplitView.minimumWidth: minimumWidth
            Controls.SplitView.minimumHeight: minimumHeight
            Controls.SplitView.preferredWidth: control.firstPaneSize(control.availableWidth)
            Controls.SplitView.preferredHeight: control.firstPaneSize(control.availableHeight)

            Component.onCompleted: setSource(Qt.resolvedUrl("PaneTree.qml"), {
                node: Qt.binding(() => root.node.first),
                tab: Qt.binding(() => root.tab),
                minimumPaneWidth: Qt.binding(() => root.minimumPaneWidth),
                minimumPaneHeight: Qt.binding(() => root.minimumPaneHeight)
            })
        }

        Loader {
            id: second

            readonly property PaneTree tree: item as PaneTree
            readonly property real minimumWidth: tree ? tree.minimumWidth : root.minimumPaneWidth
            readonly property real minimumHeight: tree ? tree.minimumHeight : root.minimumPaneHeight

            Controls.SplitView.minimumWidth: minimumWidth
            Controls.SplitView.minimumHeight: minimumHeight
            Controls.SplitView.fillWidth: true
            Controls.SplitView.fillHeight: true

            Component.onCompleted: setSource(Qt.resolvedUrl("PaneTree.qml"), {
                node: Qt.binding(() => root.node.second),
                tab: Qt.binding(() => root.tab),
                minimumPaneWidth: Qt.binding(() => root.minimumPaneWidth),
                minimumPaneHeight: Qt.binding(() => root.minimumPaneHeight)
            })
        }
    }
}
