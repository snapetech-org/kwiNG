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
    Accessible.name: session?.title || KI18n.i18nc("@info", "Terminal pane")
    Accessible.description: [active ? KI18n.i18nc("@info:accessibility", "Active pane") : "", bell.description,
        session?.privilegeLabel ?? "",
        session?.privatePane ? KI18n.i18nc("@info", "Private pane") : "",
        session?.outputWatchCoprocessRunning ? KI18n.i18nc("@info", "Output-watch coprocess running") : "",
        session?.readOnly ? KI18n.i18nc("@info", "Read-only") : "", progress.description].filter(text => text.length > 0).join("\n")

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

                BellIndicator {
                    id: bell
                    objectName: "paneHeaderBell"
                    pending: root.session?.bellPending ?? false
                }

                Kirigami.Icon {
                    visible: !bell.pending && root.session && root.session.iconName.length > 0
                    Layout.preferredWidth: Kirigami.Units.iconSizes.small
                    Layout.preferredHeight: Kirigami.Units.iconSizes.small
                    source: root.session ? root.session.iconName : ""
                    Accessible.ignored: true
                }

                Controls.Label {
                    visible: !!root.session?.privilegeLabel
                    text: root.session?.privilegeLabel ?? ""
                    textFormat: Text.PlainText
                    font.bold: root.session?.privilegeBoundary ?? false
                    color: font.bold && root.session?.elevationAccent ? Kirigami.Theme.negativeTextColor : Kirigami.Theme.textColor
                    Layout.maximumWidth: dragArea.width * 0.7
                    elide: Text.ElideMiddle
                    Accessible.role: Accessible.StatusBar
                    Accessible.name: text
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

            Controls.ToolTip.text: TextFormatting.plainTextToHtml([titleLabel.text, bell.description].filter(text => text.length > 0).join("\n"))
            Controls.ToolTip.visible: titleHover.hovered && (titleLabel.truncated || bell.pending)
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
                        root.dragRequested(root.mapFromItem(dragArea, centroid.pressPosition));
                    }
                }
            }
        }

        Controls.ToolButton {
            id: maximizeButton
            Kirigami.MnemonicData.enabled: false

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
            id: menuButton
            Kirigami.MnemonicData.enabled: false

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
            Kirigami.MnemonicData.enabled: false
            objectName: "paneCloseButton"
            enabled: !!root.tab && (!root.tab.pinned || root.tab.paneCount > 1)
            Accessible.description: enabled ? "" : KI18n.i18nc("@info", "Unpin this tab before closing it.")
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
