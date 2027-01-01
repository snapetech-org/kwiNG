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

AccentedTabButton {
    id: control

    required property int index
    required property TerminalTab tab
    readonly property TerminalSession session: tab?.currentSession ?? null
    property bool collapsed: false
    readonly property string title: tab?.group ? (collapsed ? "▸ " : "") + tab.group + " · " + tab.title : tab?.title ?? ""
    readonly property string pinDescription: tab?.pinned ? KI18n.i18nc("@info:tooltip", "Pinned tab — unpin to close") : ""
    readonly property string programStatusIcon: session?.programStatusIcon ?? ""
    readonly property string programStatusDescription: showStatusIcons ? (session?.programStatusDescription ?? "") : ""
    readonly property string statusIcon: !showStatusIcons ? "" : tab?.attention ? "notifications"
        : programStatusIcon.length > 0 ? programStatusIcon : (session?.iconName ?? "")
    readonly property string statusDescription: [bell.description, session?.privilegeLabel ?? "", tab?.paneStatus ?? "",
        session?.outputWatchStatus ? KI18n.i18nc("@info", "Watch status: %1", session.outputWatchStatus) : "",
        tab?.hasUnreadOutput ? KI18n.i18nc("@info", "New output") : "", programStatusDescription, progressDescription, pinDescription, monitoringDescription]
        .filter(text => text.length > 0).join("\n")
    property bool showStatusIcons: true
    property string renameShortcut: ""
    property bool draggable: false
    property bool dragging: false
    readonly property bool dragGestureActive: tabDrag.active
    readonly property string monitoringDescription: !session ? "" : session.monitorActivity && session.monitorSilence ? KI18n.i18nc("@info:tooltip", "Monitoring activity and silence") : session.monitorActivity ? KI18n.i18nc("@info:tooltip", "Monitoring activity") : session.monitorSilence ? KI18n.i18nc("@info:tooltip", "Monitoring silence") : ""
    readonly property string contextMenuHint: KI18n.i18nc("@info:accessibility", "Right-click for tab options or double-click the label to rename. Keyboard users can press Shift+F10 or the Menu key.")
        + (renameShortcut.length ? " " + KI18n.i18nc("@info", "Rename the current tab with %1.", renameShortcut) : "")
    readonly property alias progressDescription: progress.description

    signal closeRequested
    signal contextRequested(bool keyboard)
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
    implicitHeight: Math.max(implicitBackgroundHeight, implicitContentHeight + topPadding + bottomPadding, titleLabel.implicitHeight + 2 * (progress.height + progress.frameMargin) + Kirigami.Units.smallSpacing / 2) + outerPadding
    Accessible.role: Accessible.PageTab
    Accessible.name: {
        let label = title || KI18n.i18nc("@info:accessibility", "Tab %1", index + 1);
        if (tab?.attention) label = KI18n.i18nc("@info:accessibility", "%1, needs attention", label);
        if (tab?.hasUnreadOutput) label = KI18n.i18nc("@info:accessibility", "%1, new output", label);
        if (tab?.privilegeBoundary) label += ", " + KI18n.i18nc("@info", "Privilege change");
        return tab?.paneStatus ? label + ", " + tab.paneStatus : label;
    }
    Accessible.description: [programStatusDescription, progressDescription, pinDescription, monitoringDescription, contextMenuHint].filter(text => text.length > 0).join("\n")
    Accessible.selected: checked

    // Only a focused tab overrides the application menu shortcut.
    Keys.onShortcutOverride: event => {
        if (event.key === Qt.Key_Menu || (event.key === Qt.Key_F10 && event.modifiers === Qt.ShiftModifier))
            event.accepted = true;
    }

    Keys.onPressed: event => {
        if (event.key === Qt.Key_Left || event.key === Qt.Key_Right || event.key === Qt.Key_Up || event.key === Qt.Key_Down || event.key === Qt.Key_Home || event.key === Qt.Key_End) {
            control.navigationRequested(event.key);
            event.accepted = true;
        } else if (event.key === Qt.Key_Menu || (event.key === Qt.Key_F10 && event.modifiers === Qt.ShiftModifier)) {
            control.contextRequested(true);
            event.accepted = true;
        }
    }

    selectionSurface: checked
        ? WindowColorSchemes.withContrast(Qt.tint(Kirigami.Theme.backgroundColor, Qt.alpha(selectionAccent, 0.34)),
                                         Kirigami.Theme.textColor, Kirigami.Theme.backgroundColor, 4.5)
        : Kirigami.Theme.backgroundColor

    Rectangle {
        id: tabSurface
        objectName: "terminalTabSurface"
        anchors.fill: parent
        anchors.margins: control.sidebar ? 0 : 1
        visible: control.sidebar || control.checked || bell.pending
        // Above the native frame, below the label, icons and progress bar.
        z: -0.5
        radius: Kirigami.Units.smallSpacing
        color: control.checked ? control.selectionSurface
            : bell.pending ? WindowColorSchemes.withContrast(Qt.tint(Kirigami.Theme.backgroundColor, Qt.alpha(Kirigami.Theme.neutralTextColor, control.hovered ? 0.26 : 0.16)),
                                                            Kirigami.Theme.textColor, Kirigami.Theme.backgroundColor, 4.5)
            : control.hovered ? Qt.tint(Kirigami.Theme.backgroundColor, Qt.alpha(control.selectionAccent, 0.12))
            : Qt.tint(Kirigami.Theme.backgroundColor, Qt.alpha(Kirigami.Theme.textColor, 0.05))
        border.color: control.visualFocus ? Kirigami.Theme.textColor
            : control.checked ? Qt.alpha(control.selectionAccent, 0.65) : Qt.alpha(Kirigami.Theme.textColor, 0.19)
        border.width: control.visualFocus ? 2 : 1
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

            // Reuse the leading icon slot, even in compact tabs. Keep the program
            // description available while the bell takes visual precedence.
            BellIndicator {
                id: bell
                objectName: "terminalTabBell" + control.index
                pending: control.tab?.bellPending ?? false
                surface: tabSurface.color
            }

            Rectangle {
                visible: !!control.tab?.tabColor
                color: control.tab?.tabColor || "transparent"
                Layout.preferredWidth: Kirigami.Units.smallSpacing * 2
                Layout.preferredHeight: Layout.preferredWidth
                radius: width / 2
                border.width: 1
                border.color: Qt.alpha(titleLabel.color, 0.45)
                Accessible.ignored: true
            }

            Kirigami.Icon {
                objectName: "terminalTabIcon" + control.index
                visible: !bell.pending && (control.sidebar || control.showStatusIcons || !!control.tab?.customIcon)
                Layout.preferredWidth: Kirigami.Units.iconSizes.small
                Layout.preferredHeight: Kirigami.Units.iconSizes.small
                source: TabIcons.terminal(control.statusIcon, control.tab?.customIcon ?? "")
                animated: false
                Kirigami.Theme.textColor: titleLabel.color
                Accessible.ignored: true
            }

            Kirigami.Icon {
                visible: control.tab?.pinned ?? false
                source: visible ? TabIcons.pin() : ""
                isMask: true
                color: titleLabel.color
                Layout.preferredWidth: Kirigami.Units.iconSizes.small
                Layout.preferredHeight: Kirigami.Units.iconSizes.small
                Accessible.ignored: true
            }

            Controls.Label {
                visible: control.tab?.privilegeBoundary ?? false
                text: KI18n.i18nc("@info:short privilege warning", "PRIV")
                font.bold: true
                color: control.session?.elevationAccent ? Kirigami.Theme.negativeTextColor : titleLabel.color
                Accessible.name: KI18n.i18nc("@info", "A pane has a privilege change or an active privilege helper")
            }

            Controls.Label {
                id: titleLabel

                objectName: "terminalTabLabel" + control.index
                Layout.fillWidth: true
                text: control.title
                font: control.font
                textFormat: Text.PlainText
                elide: Text.ElideLeft
                Accessible.ignored: true

                color: {
                    const normal = Kirigami.Theme.textColor;
                    if (bell.pending || !control.tab?.hasUnreadOutput)
                        return normal;

                    // Another pane can have unread output even on the active tab.
                    const unread = Qt.tint(normal, Qt.alpha(Kirigami.Theme.activeTextColor, 0.5));
                    return control.checked ? WindowColorSchemes.withContrast(unread, control.selectionSurface, normal, 4.5) : unread;
                }
            }

            Controls.Label {
                objectName: "terminalTabWatchStatus" + control.index
                visible: !!control.session?.outputWatchStatus
                text: control.session?.outputWatchStatus ?? ""
                font: control.font
                opacity: 0.78
                textFormat: Text.PlainText
                elide: Text.ElideRight
                Layout.maximumWidth: Math.min(Kirigami.Units.gridUnit * 10, Math.max(0, control.width * 0.38))
                Accessible.name: KI18n.i18nc("@info:accessibility", "Watch status: %1", text)
                color: control.checked ? Kirigami.Theme.highlightedTextColor : Kirigami.Theme.neutralTextColor
            }

            TabCloseButton {
                id: closeButton

                objectName: "closeTerminalTab" + control.index
                Kirigami.MnemonicData.enabled: false

                readonly property string closeLabel: KI18n.i18nc("@action:button", "Close %1", control.title)

                Layout.alignment: Qt.AlignVCenter
                // Some styles allocate most of a compact tab to an invisible close target.
                Layout.maximumWidth: Math.round(Kirigami.Units.iconSizes.small * 1.5)
                selected: control.checked
                enabled: !(control.tab?.pinned ?? false)
                visible: enabled
                opacity: enabled && (control.checked || control.hovered || hovered || activeFocus) ? 1 : 0
                icon.name: control.sidebar ? "window-close" : "tab-close-other"
                focusPolicy: Qt.TabFocus

                // A terminal title's ampersands must not create Qt button shortcuts.
                text: closeLabel.replace(/&/g, "&&")
                Accessible.name: closeLabel
                Accessible.description: control.tab?.pinned ? control.pinDescription : ""
                onClicked: if (opacity > 0) control.closeRequested()

                Controls.ToolTip.text: control.tab?.pinned ? control.pinDescription : TextFormatting.plainTextToHtml(closeLabel)
                Controls.ToolTip.visible: hovered || activeFocus
                Controls.ToolTip.delay: Kirigami.Units.toolTipDelay
            }
        }
    }

    Rectangle {
        objectName: "unreadMarker" + control.index
        visible: control.tab?.hasUnreadOutput ?? false
        width: Math.max(5, Kirigami.Units.smallSpacing * 1.5)
        height: width
        radius: width / 2
        anchors.left: parent.left
        anchors.bottom: parent.bottom
        anchors.margins: 2
        color: Kirigami.Theme.textColor
        border.color: Kirigami.Theme.backgroundColor
        Accessible.ignored: true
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
            if (active && (!closeButton.visible || !closeButton.contains(closeButton.mapFromItem(control, centroid.pressPosition))))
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

        onTapped: control.contextRequested(false)
    }

    TapHandler {
        acceptedButtons: Qt.LeftButton
        onDoubleTapped: point => {
            if (!closeButton.visible || !closeButton.contains(closeButton.mapFromItem(control, point.position)))
                control.renameRequested();
        }
        onLongPressed: {
            if (point.device.type === PointerDevice.TouchScreen)
                control.contextRequested(true);
        }
    }

    opacity: dragging ? 0.6 : 1

    Controls.ToolTip {
        objectName: "terminalTabToolTip" + control.index
        text: TextFormatting.plainTextToHtml([control.title, control.statusDescription, control.contextMenuHint].filter(text => text.length > 0).join("\n"))
        visible: (control.hovered || control.activeFocus) && !closeButton.hovered && !closeButton.activeFocus
        delay: Kirigami.Units.toolTipDelay
    }
}
