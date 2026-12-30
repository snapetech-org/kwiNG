// SPDX-FileCopyrightText: 2026 Eike Hein <hein@kde.org>
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL

pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls as Controls
import QtQuick.Layouts
import org.kde.ki18n
import org.kde.kirigami as Kirigami
import io.github.snapetech_org.kwing

Controls.ToolBar {
    id: root

    required property TerminalSession session
    required property TerminalTab tab
    property bool active: false
    readonly property bool dragGestureActive: paneDrag.active
    property rect floatingMoveStart: Qt.rect(0, 0, 1, 1)

    signal focusRequested
    signal closeRequested
    signal menuRequested(point position)
    signal dragRequested(point hotSpot)

    objectName: "paneHeader"
    implicitHeight: implicitContentHeight + topPadding + bottomPadding
    leftPadding: Kirigami.Units.smallSpacing * 2
    rightPadding: Kirigami.Units.smallSpacing
    topPadding: Kirigami.Units.smallSpacing / 2
    bottomPadding: Kirigami.Units.smallSpacing / 2
    Kirigami.Theme.colorSet: Kirigami.Theme.Window
    Kirigami.Theme.inherit: false
    Accessible.name: session ? session.title : ""
    Accessible.description: [active ? KI18n.i18nc("@info:accessibility", "Active pane") : "", progress.description].filter(text => text.length > 0).join("\n")

    background: Rectangle {
        color: Kirigami.Theme.backgroundColor
    }

    contentItem: RowLayout {
        spacing: Kirigami.Units.smallSpacing

        Item {
            id: dragArea

            Layout.fillWidth: true
            Layout.fillHeight: true
            Layout.minimumWidth: 0
            implicitHeight: titleRow.implicitHeight + 2 * progress.height + Kirigami.Units.smallSpacing

            RowLayout {
                id: titleRow

                anchors.fill: parent
                spacing: Kirigami.Units.smallSpacing

                Kirigami.Icon {
                    visible: root.session && root.session.iconName.length > 0
                    Layout.preferredWidth: Kirigami.Units.iconSizes.small
                    Layout.preferredHeight: Kirigami.Units.iconSizes.small
                    source: root.session ? root.session.iconName : ""
                    Accessible.ignored: true
                }

                Controls.Label {
                    id: titleLabel

                    Layout.fillWidth: true
                    Layout.minimumWidth: 0
                    text: root.session ? root.session.title : ""
                    textFormat: Text.PlainText
                    elide: Text.ElideRight
                    Accessible.ignored: true
                }
            }

            SessionProgress {
                id: progress

                objectName: "paneProgress"
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.bottom: parent.bottom
                session: root.session
                Accessible.name: root.session ? root.session.title : ""
            }

            HoverHandler {
                id: titleHover

                cursorShape: Qt.OpenHandCursor
            }

            Controls.ToolTip.text: TextFormatting.plainTextToHtml(root.session ? root.session.title : "")
            Controls.ToolTip.visible: titleHover.hovered && titleLabel.truncated
            Controls.ToolTip.delay: Kirigami.Units.toolTipDelay

            TapHandler {
                onPressedChanged: {
                    if (pressed)
                        root.focusRequested();
                }
            }

            TapHandler {
                acceptedButtons: Qt.RightButton

                onTapped: eventPoint => {
                    root.focusRequested();
                    root.menuRequested(root.mapFromItem(dragArea, eventPoint.position));
                }
            }

            DragHandler {
                id: paneDrag

                target: null
                acceptedButtons: Qt.LeftButton

                onActiveChanged: {
                    if (active) {
                        root.focusRequested();
                        if (root.tab && root.tab.isPaneFloating(root.session)) {
                            root.floatingMoveStart = root.tab.floatingPaneGeometry(root.session);
                            root.tab.beginPaneLayoutEdit();
                        } else {
                            root.dragRequested(root.mapFromItem(dragArea, centroid.pressPosition));
                        }
                    } else if (root.tab && root.tab.isPaneFloating(root.session)) {
                        root.tab.endPaneLayoutEdit();
                    }
                }

                onTranslationChanged: {
                    if (!active || !root.tab || !root.tab.isPaneFloating(root.session) || !root.parent || !root.parent.parent)
                        return;
                    root.tab.setFloatingPaneGeometry(root.session, Qt.rect(
                        floatingMoveStart.x + translation.x / root.parent.parent.width,
                        floatingMoveStart.y + translation.y / root.parent.parent.height,
                        floatingMoveStart.width, floatingMoveStart.height));
                }
            }
        }

        Controls.ToolButton {
            id: maximizeButton

            objectName: "paneMaximizeButton"
            text: root.tab && root.tab.maximized ? KI18n.i18nc("@action:button", "Restore Panes") : KI18n.i18nc("@action:button", "Maximize Pane")
            icon.name: root.tab && root.tab.maximized ? "view-restore" : "view-fullscreen"
            icon.width: Kirigami.Units.iconSizes.small
            icon.height: Kirigami.Units.iconSizes.small
            display: Controls.AbstractButton.IconOnly
            focusPolicy: Qt.TabFocus

            onPressed: maximizeToolTip.close()
            onClicked: {
                root.focusRequested();
                root.tab.maximized = !root.tab.maximized;
            }

            Controls.ToolTip {
                id: maximizeToolTip

                objectName: "paneMaximizeToolTip"
                text: maximizeButton.text
                visible: maximizeButton.hovered || maximizeButton.activeFocus
                delay: Kirigami.Units.toolTipDelay
                // Close before the tooltip can move with the pane.
                exit: null
            }
        }

        Controls.ToolButton {
            objectName: "paneFloatButton"
            visible: root.tab && root.tab.paneCount > 1
            text: root.tab && root.tab.floatingPaneCount >= 0 && root.tab.isPaneFloating(root.session)
                ? KI18n.i18nc("@action:button", "Tile Pane") : KI18n.i18nc("@action:button", "Float Pane")
            icon.name: root.tab && root.tab.floatingPaneCount >= 0 && root.tab.isPaneFloating(root.session) ? "view-restore" : "window-new"
            icon.width: Kirigami.Units.iconSizes.small
            icon.height: Kirigami.Units.iconSizes.small
            display: Controls.AbstractButton.IconOnly
            focusPolicy: Qt.TabFocus
            onClicked: root.tab.setPaneFloating(root.session, !root.tab.isPaneFloating(root.session))
            Controls.ToolTip.text: text
            Controls.ToolTip.visible: hovered || activeFocus
            Controls.ToolTip.delay: Kirigami.Units.toolTipDelay
        }

        Controls.ToolButton {
            objectName: "pinFloatingPaneButton"
            visible: root.tab && root.tab.floatingPaneCount > 0 && root.tab.isPaneFloating(root.session)
            text: root.tab && root.tab.floatingPaneCount >= 0 && root.tab.floatingPanePinned(root.session)
                ? KI18n.i18nc("@action:button", "Unpin Floating Pane") : KI18n.i18nc("@action:button", "Pin Floating Pane")
            icon.name: root.tab && root.tab.floatingPaneCount >= 0 && root.tab.floatingPanePinned(root.session) ? "pin-down" : "pin"
            icon.width: Kirigami.Units.iconSizes.small
            icon.height: Kirigami.Units.iconSizes.small
            display: Controls.AbstractButton.IconOnly
            focusPolicy: Qt.TabFocus
            onClicked: root.tab.setFloatingPanePinned(root.session, !root.tab.floatingPanePinned(root.session))
            Controls.ToolTip.text: text
            Controls.ToolTip.visible: hovered || activeFocus
            Controls.ToolTip.delay: Kirigami.Units.toolTipDelay
        }

        Controls.ToolButton {
            id: floatingStackButton

            objectName: "floatingPaneStackButton"
            visible: root.tab && root.tab.floatingPaneCount > 1 && root.tab.isPaneFloating(root.session)
            text: root.tab && root.tab.floatingPaneCount >= 0 && root.tab.isPaneInFloatingStack(root.session)
                ? KI18n.i18nc("@action:button", "Manage Floating Stack")
                : KI18n.i18nc("@action:button", "Stack Floating Pane")
            icon.name: "view-list-details"
            icon.width: Kirigami.Units.iconSizes.small
            icon.height: Kirigami.Units.iconSizes.small
            display: Controls.AbstractButton.IconOnly
            focusPolicy: Qt.TabFocus
            onClicked: floatingStackMenu.open()
            Controls.ToolTip.text: text
            Controls.ToolTip.visible: hovered || activeFocus
            Controls.ToolTip.delay: Kirigami.Units.toolTipDelay

            Controls.Menu {
                id: floatingStackMenu
                objectName: "floatingPaneStackMenu"

                title: KI18n.i18nc("@title:menu", "Floating Stack")

                Controls.MenuItem {
                    objectName: "unstackFloatingPaneMenuItem"
                    visible: root.tab && root.tab.floatingPaneCount >= 0 && root.tab.isPaneInFloatingStack(root.session)
                    text: KI18n.i18nc("@action:inmenu", "Remove Current Pane from Stack")
                    onTriggered: root.tab.unstackFloatingPane(root.session)
                }

                Controls.MenuSeparator {
                    visible: root.tab && root.tab.floatingPaneCount >= 0 && root.tab.isPaneInFloatingStack(root.session)
                }

                Repeater {
                    model: root.tab

                    delegate: Controls.MenuItem {
                        required property TerminalSession session

                        visible: root.tab && session && session !== root.session && root.tab.isPaneFloating(session)
                        text: session && root.tab && root.tab.floatingPaneCount >= 0 && root.tab.isPaneInFloatingStack(root.session)
                                && root.tab.floatingPaneStackId(root.session) === root.tab.floatingPaneStackId(session)
                            ? KI18n.i18nc("@action:inmenu", "Bring %1 to Front", session.title)
                            : session ? KI18n.i18nc("@action:inmenu", "Stack with %1", session.title) : ""
                        onTriggered: {
                            if (!root.tab || !session) return;
                            if (root.tab.isPaneInFloatingStack(root.session)
                                && root.tab.floatingPaneStackId(root.session) === root.tab.floatingPaneStackId(session)) {
                                root.tab.currentSession = session;
                            } else {
                                root.tab.stackFloatingPane(root.session, session);
                            }
                        }
                    }
                }
            }
        }

        Controls.ToolButton {
            id: menuButton

            objectName: "paneMenuButton"
            text: KI18n.i18nc("@action:button", "Pane Options")
            icon.name: "application-menu"
            icon.width: Kirigami.Units.iconSizes.small
            icon.height: Kirigami.Units.iconSizes.small
            display: Controls.AbstractButton.IconOnly
            focusPolicy: Qt.TabFocus

            onClicked: {
                root.focusRequested();
                root.menuRequested(root.mapFromItem(menuButton, 0, menuButton.height));
            }

            Controls.ToolTip.text: text
            Controls.ToolTip.visible: hovered || activeFocus
            Controls.ToolTip.delay: Kirigami.Units.toolTipDelay
        }

        Controls.ToolButton {
            objectName: "paneCloseButton"
            text: KI18n.i18nc("@action:button", "Close Pane")
            icon.name: "tab-close-other"
            icon.width: Kirigami.Units.iconSizes.small
            icon.height: Kirigami.Units.iconSizes.small
            display: Controls.AbstractButton.IconOnly
            focusPolicy: Qt.TabFocus

            onClicked: root.closeRequested()

            Controls.ToolTip.text: text
            Controls.ToolTip.visible: hovered || activeFocus
            Controls.ToolTip.delay: Kirigami.Units.toolTipDelay
        }
    }

    Kirigami.Separator {
        readonly property real dpr: Window.window ? Window.window.devicePixelRatio : Screen.devicePixelRatio

        parent: root
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.bottom: parent.bottom
        height: Math.max(1, Math.floor(dpr)) / dpr
        color: root.Kirigami.Theme.highlightColor
        visible: root.active
        Accessible.ignored: true
    }
}
