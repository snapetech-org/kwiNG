// SPDX-FileCopyrightText: 2026 Eike Hein <hein@kde.org>
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL

pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls as Controls
import org.kde.kirigami as Kirigami
import io.github.snapetech_org.kwing

Item {
    id: root

    required property PaneNode node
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

    Loader {
        id: branchLoader

        anchors.fill: parent
        active: root.node && root.node.first !== null
        sourceComponent: BranchView {}
    }

    component BranchView: Controls.SplitView {
        id: control

        readonly property real dpr: Window.window ? Window.window.devicePixelRatio : Screen.devicePixelRatio
        readonly property real handleThickness: Math.max(1, Math.floor(dpr)) / dpr
        readonly property real minimumWidth: orientation === Qt.Horizontal ? first.minimumWidth + second.minimumWidth + handleThickness : Math.max(first.minimumWidth, second.minimumWidth)
        readonly property real minimumHeight: orientation === Qt.Vertical ? first.minimumHeight + second.minimumHeight + handleThickness : Math.max(first.minimumHeight, second.minimumHeight)

        orientation: root.node.orientation

        handle: Rectangle {
            id: divider

            readonly property bool horizontal: control.orientation === Qt.Horizontal
            readonly property bool highlighted: Controls.SplitHandle.hovered || Controls.SplitHandle.pressed

            implicitWidth: control.handleThickness
            implicitHeight: control.handleThickness
            color: highlighted ? Kirigami.Theme.highlightColor : Kirigami.Theme.backgroundColor
            Kirigami.Theme.colorSet: Kirigami.Theme.Window
            Kirigami.Theme.inherit: false
            Accessible.ignored: true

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

        function holderFor(pane: PaneNode): Item {
            return first.tree?.holderFor(pane) ?? second.tree?.holderFor(pane) ?? null;
        }

        onResizingChanged: {
            if (!resizing && root.node) {
                const extent = (orientation === Qt.Horizontal ? availableWidth : availableHeight) - handleThickness;

                if (extent > 0) {
                    root.node.ratio = (orientation === Qt.Horizontal ? first.width : first.height) / extent;
                }
            }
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
                minimumPaneWidth: Qt.binding(() => root.minimumPaneWidth),
                minimumPaneHeight: Qt.binding(() => root.minimumPaneHeight)
            })
        }
    }
}
