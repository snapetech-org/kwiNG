// SPDX-FileCopyrightText: 2021 Felipe Kinoshita <kinofhek@gmail.com>
// SPDX-FileCopyrightText: 2023 Michael Lang <criticaltemp@protonmail.com>
// SPDX-FileCopyrightText: 2025 Devin Lin <devin@kde.org>
// SPDX-FileCopyrightText: 2026 Kwi contributors
// SPDX-License-Identifier: LGPL-2.0-or-later

import QtQuick
import QtQuick.Controls as Controls
import QtQuick.Layouts
import org.kde.ki18n
import org.kde.kirigami as Kirigami
import io.github.snapetech_org.kwing

Controls.TabButton {
    id: control

    required property int index
    required property TerminalTab tab
    readonly property TerminalSession session: tab?.currentSession ?? null
    readonly property color profileTabColor: session?.presetTabColor ?? "transparent"
    readonly property string title: tab?.group ? tab.group + " · " + tab.title : tab?.title ?? ""
    readonly property string pinDescription: tab?.pinned ? KI18n.i18nc("@info:tooltip", "Pinned tab — unpin to close") : ""
    readonly property string programStatusIcon: session?.programStatusIcon ?? ""
    readonly property string programStatusDescription: showStatusIcons ? (session?.programStatusDescription ?? "") : ""
    readonly property string statusIcon: programStatusIcon.length > 0 ? programStatusIcon : (tab?.attention ? "notifications" : (session?.iconName ?? ""))
    readonly property string watchStatusText: session?.outputWatchStatusText ?? ""
    readonly property color watchStatusIndicatorColor: session?.outputWatchStatusIndicatorColor?.length > 0
        ? session.outputWatchStatusIndicatorColor : Kirigami.Theme.linkColor
    readonly property color watchStatusTextColor: session?.outputWatchStatusTextColor?.length > 0
        ? session.outputWatchStatusTextColor : Kirigami.Theme.textColor
    readonly property bool hasPresetIcon: (session?.presetIcon?.length ?? 0) > 0
    property bool sidebar: false
    property bool compact: false
    property real outerPadding: 0
    property bool showStatusIcons: true
    property bool draggable: false
    property bool dragging: false
    readonly property bool dragGestureActive: tabDrag.active
    readonly property string monitoringDescription: !session ? "" : session.monitorActivity && session.monitorSilence ? KI18n.i18nc("@info:tooltip", "Monitoring activity and silence") : session.monitorActivity ? KI18n.i18nc("@info:tooltip", "Monitoring activity") : session.monitorSilence ? KI18n.i18nc("@info:tooltip", "Monitoring silence") : ""
    readonly property string contextMenuHint: KI18n.i18nc("@info:accessibility", "Press Shift+F10 or the Menu key for tab options.")
    readonly property alias progressDescription: progress.description

    signal closeRequested
    signal contextRequested
    signal renameRequested
    signal dragRequested(point hotSpot, point scenePosition)
    signal dragMoved(point scenePosition)
    signal dragReleased(bool accepted)
    signal navigationRequested(int key)

    objectName: "terminalTab" + index

    // Avoid painting the title twice with qqc2-desktop-style.
    // HACK: Union's QWidget style skips tab frames with empty native text.
    // Keep one space until it paints frames without native text or icons.
    text: " "
    leftPadding: Kirigami.Units.smallSpacing * 1.5
    rightPadding: leftPadding
    topPadding: Kirigami.Units.smallSpacing / 2
    bottomPadding: topPadding
    // HACK: Desktop's tab background uses anchors instead of control insets.
    background.opacity: sidebar ? 0 : 1
    background.anchors.topMargin: topInset
    background.anchors.bottomMargin: bottomInset
    implicitWidth: Math.max(implicitBackgroundWidth + leftInset + rightInset, implicitContentWidth + leftPadding + rightPadding)
    // Reserve progress space even when hidden to keep the tab height stable.
    implicitHeight: Math.max(implicitBackgroundHeight, implicitContentHeight + topPadding + bottomPadding, tabTextColumn.implicitHeight + 2 * (progress.height + progress.frameMargin) + Kirigami.Units.smallSpacing / 2) + outerPadding
    Accessible.role: Accessible.PageTab
    Accessible.name: tab?.attention ? KI18n.i18nc("@info:accessibility", "%1, needs attention", title) : tab?.hasUnreadOutput ? KI18n.i18nc("@info:accessibility", "%1, new output", title) : title
    Accessible.description: [watchStatusText, programStatusDescription, progressDescription, pinDescription, monitoringDescription, contextMenuHint].filter(text => text.length > 0).join("\n")
    Accessible.selected: checked

    Keys.onPressed: event => {
        if (event.key === Qt.Key_Left || event.key === Qt.Key_Right || event.key === Qt.Key_Up || event.key === Qt.Key_Down || event.key === Qt.Key_Home || event.key === Qt.Key_End) {
            control.navigationRequested(event.key);
            event.accepted = true;
        } else if (event.key === Qt.Key_Menu || (event.key === Qt.Key_F10 && (event.modifiers & Qt.ShiftModifier))) {
            control.contextRequested();
            event.accepted = true;
        }
    }

    Rectangle {
        objectName: "terminalTabProfileColor" + control.index
        anchors.left: parent.left
        anchors.leftMargin: 1
        anchors.top: parent.top
        anchors.bottom: parent.bottom
        anchors.topMargin: Kirigami.Units.smallSpacing
        anchors.bottomMargin: Kirigami.Units.smallSpacing
        width: 3
        radius: width / 2
        color: control.profileTabColor
        visible: control.session?.presetTabColor?.length > 0
        z: 2
    }

    Rectangle {
        anchors.fill: parent
        visible: control.sidebar
        z: -1
        radius: Kirigami.Units.smallSpacing
        color: control.checked || control.hovered
            ? Qt.tint(Kirigami.Theme.backgroundColor, Qt.alpha(Kirigami.Theme.highlightColor, control.checked ? 0.20 : 0.12))
            : Qt.tint(Kirigami.Theme.backgroundColor, Qt.alpha(Kirigami.Theme.textColor, 0.07))
        border.color: control.visualFocus ? Kirigami.Theme.highlightColor : Qt.alpha(Kirigami.Theme.textColor, 0.19)
        border.width: 1

        // Breeze marks the active document tab at its outer edge.
        Rectangle {
            anchors.left: parent.left
            anchors.verticalCenter: parent.verticalCenter
            anchors.leftMargin: 2
            width: 3
            height: parent.height - 2 * Kirigami.Units.smallSpacing
            radius: width / 2
            color: Kirigami.Theme.highlightColor
            visible: control.checked
        }
    }

    contentItem: Item {
        implicitWidth: tabContents.implicitWidth
        implicitHeight: tabContents.implicitHeight

        RowLayout {
            id: tabContents

            y: control.topInset
            width: parent.width
            height: control.height - control.topInset - control.bottomInset - control.topPadding - control.bottomPadding
            spacing: Kirigami.Units.smallSpacing

            Image {
                objectName: "terminalTabProfileImage" + control.index
                visible: control.session?.presetIconIsImage ?? false
                source: visible ? control.session.presetIcon : ""
                sourceSize.width: Kirigami.Units.iconSizes.small
                sourceSize.height: Kirigami.Units.iconSizes.small
                Layout.preferredWidth: Kirigami.Units.iconSizes.small
                Layout.preferredHeight: Kirigami.Units.iconSizes.small
                fillMode: Image.PreserveAspectFit
                Accessible.ignored: true
            }

            Controls.Label {
                objectName: "terminalTabProfileEmoji" + control.index
                visible: (control.session?.presetIcon?.length ?? 0) > 0 && !(control.session?.presetIconIsImage ?? false)
                text: visible ? control.session.presetIcon : ""
                Layout.preferredWidth: Kirigami.Units.iconSizes.small
                Layout.preferredHeight: Kirigami.Units.iconSizes.small
                horizontalAlignment: Text.AlignHCenter
                verticalAlignment: Text.AlignVCenter
                Accessible.ignored: true
            }

            Kirigami.Icon {
                objectName: "terminalTabIcon" + control.index
                visible: control.sidebar || (control.compact ? !control.hasPresetIcon : (control.showStatusIcons && control.statusIcon.length > 0))
                Layout.preferredWidth: Kirigami.Units.iconSizes.small
                Layout.preferredHeight: Kirigami.Units.iconSizes.small
                source: control.showStatusIcons && control.statusIcon.length > 0 ? control.statusIcon : "utilities-terminal"
                Kirigami.Theme.textColor: titleLabel.color
                Accessible.ignored: true
            }

            Kirigami.Icon {
                visible: !control.compact && (control.tab?.pinned ?? false)
                source: "pin"
                Layout.preferredWidth: Kirigami.Units.iconSizes.small
                Layout.preferredHeight: Kirigami.Units.iconSizes.small
                Accessible.ignored: true
            }

            Rectangle {
                objectName: "terminalTabStatusDot" + control.index
                visible: control.watchStatusText.length > 0
                Layout.preferredWidth: Kirigami.Units.smallSpacing
                Layout.preferredHeight: Kirigami.Units.smallSpacing
                radius: width / 2
                color: control.watchStatusIndicatorColor
                Accessible.ignored: true
            }

            ColumnLayout {
                id: tabTextColumn
                Layout.fillWidth: true
                spacing: 0

                Controls.Label {
                    id: titleLabel

                    objectName: "terminalTabLabel" + control.index
                    visible: !control.compact
                    Layout.fillWidth: true
                    text: control.title
                    font: control.font
                    textFormat: Text.PlainText
                    elide: Text.ElideLeft
                    Accessible.ignored: true

                    states: State {
                        when: control.tab?.hasUnreadOutput ?? false
                        PropertyChanges {
                            // HACK: Use a 50/50 blend of normal and active text colors. This works
                            // around many (especially light) color schemes not providing pleasing
                            // contrast between `activeTextColor` and the background. It's not great
                            // to let the color schemes get away with this, but it's pragmatic for
                            // now. On the back of Union theming, we may revisit tab button theming
                            // later on and perhaps move toward background effects.
                            titleLabel.color: Qt.tint(titleLabel.Kirigami.Theme.textColor, Qt.alpha(titleLabel.Kirigami.Theme.activeTextColor, 0.5))
                        }
                    }
                }

                Controls.Label {
                    objectName: "terminalTabStatusLabel" + control.index
                    visible: !control.compact && control.watchStatusText.length > 0
                    Layout.fillWidth: true
                    text: control.watchStatusText
                    color: control.watchStatusTextColor
                    font: control.font
                    textFormat: Text.PlainText
                    elide: Text.ElideRight
                    Accessible.ignored: true
                }
            }

            TabCloseButton {
                id: closeButton

                objectName: "closeTerminalTab" + control.index
                Kirigami.MnemonicData.enabled: false

                readonly property string closeLabel: KI18n.i18nc("@action:button", "Close %1", control.title)

                Layout.alignment: Qt.AlignVCenter
                selected: control.checked
                visible: !control.compact
                enabled: !(control.tab?.pinned ?? false)
                opacity: enabled && (control.checked || control.hovered || hovered || activeFocus) ? 1 : 0
                icon.name: control.sidebar ? "window-close" : "tab-close-other"
                focusPolicy: Qt.TabFocus

                // A terminal title's ampersands must not create Qt button shortcuts.
                text: closeLabel.replace(/&/g, "&&")
                Accessible.name: closeLabel
                Accessible.description: control.tab?.pinned ? control.pinDescription : ""
                onClicked: control.closeRequested()

                Controls.ToolTip.text: control.tab?.pinned ? control.pinDescription : TextFormatting.plainTextToHtml(closeLabel)
                Controls.ToolTip.visible: hovered || activeFocus
                Controls.ToolTip.delay: Kirigami.Units.toolTipDelay
            }
        }
    }

    SessionProgress {
        id: progress

        readonly property real frameMargin: 1

        objectName: "terminalTabProgress" + control.index
        y: control.Controls.TabBar.position === Controls.TabBar.Footer ? frameMargin : control.height - height - frameMargin
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.leftMargin: control.leftPadding
        anchors.rightMargin: control.rightPadding
        height: Math.max(2, Math.floor(Kirigami.Units.smallSpacing / 2))
        session: control.session
        Accessible.name: control.title
    }

    DragHandler {
        id: tabDrag

        target: null
        enabled: control.draggable
        acceptedButtons: Qt.LeftButton
        acceptedDevices: PointerDevice.Mouse | PointerDevice.TouchPad

        onActiveChanged: {
            if (active && !closeButton.contains(closeButton.mapFromItem(control, centroid.pressPosition)))
                control.dragRequested(centroid.pressPosition, centroid.scenePosition);
        }

        onCentroidChanged: {
            if (active)
                control.dragMoved(centroid.scenePosition);
        }

        onGrabChanged: transition => {
            if (transition === PointerDevice.UngrabExclusive)
                control.dragReleased(true);
        }

        onCanceled: control.dragReleased(false)
    }

    TapHandler {
        acceptedButtons: Qt.MiddleButton

        onTapped: { if (!control.tab?.pinned) control.closeRequested(); }
    }

    TapHandler {
        acceptedButtons: Qt.RightButton

        onTapped: control.contextRequested()
    }

    TapHandler {
        onDoubleTapped: control.renameRequested()
    }

    opacity: dragging ? 0.6 : 1

    Controls.ToolTip {
        objectName: "terminalTabToolTip" + control.index
        text: TextFormatting.plainTextToHtml(control.title + "\n" + control.contextMenuHint + (control.pinDescription.length ? "\n" + control.pinDescription : "") + (control.watchStatusText.length > 0 ? "\n" + control.watchStatusText : "") + (control.programStatusDescription.length > 0 ? "\n" + control.programStatusDescription : "") + (control.progressDescription.length > 0 ? "\n" + control.progressDescription : "") + (control.monitoringDescription.length > 0 ? "\n" + control.monitoringDescription : ""))
        visible: (control.hovered || control.activeFocus) && !closeButton.hovered && !closeButton.activeFocus && (titleLabel.truncated || control.watchStatusText.length > 0 || control.pinDescription.length > 0 || control.programStatusDescription.length > 0 || control.progressDescription.length > 0 || control.monitoringDescription.length > 0)
        delay: Kirigami.Units.toolTipDelay
    }
}
