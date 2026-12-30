// SPDX-FileCopyrightText: 2026 Eike Hein <hein@kde.org>
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL

pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls as Controls
import org.kde.ki18n
import org.kde.kirigami as Kirigami
import io.github.snapetech_org.kwing

DropArea {
    id: root

    required property WindowManager windowManager
    required property TabModel sessions
    required property TerminalSession session
    readonly property int edge: edgeAt(drag.x, drag.y)
    readonly property TerminalSession draggedSession: windowManager
        ? windowManager.draggedPane ? windowManager.draggedPane.session
            : windowManager.draggedTab ? windowManager.draggedTab.currentSession : null
        : null
    readonly property string previewDescription: descriptionForEdge(edge)
    property string lastAnnouncedPreview: ""

    objectName: "paneDropArea"
    keys: ["application/x-kwi-terminal-pane", "application/x-kwi-terminal-tab"]

    function edgeAt(x: real, y: real): int {
        const horizontal = x / width;
        const vertical = y / height;

        if (Math.min(horizontal, 1 - horizontal) <= Math.min(vertical, 1 - vertical))
            return horizontal < 0.5 ? Qt.LeftEdge : Qt.RightEdge;

        return vertical < 0.5 ? Qt.TopEdge : Qt.BottomEdge;
    }

    function sideName(edge: int): string {
        if (edge === Qt.LeftEdge) return KI18n.i18nc("@info", "left");
        if (edge === Qt.RightEdge) return KI18n.i18nc("@info", "right");
        if (edge === Qt.TopEdge) return KI18n.i18nc("@info", "top");
        return KI18n.i18nc("@info", "bottom");
    }

    function relationName(edge: int): string {
        if (edge === Qt.LeftEdge) return KI18n.i18nc("@info", "left of");
        if (edge === Qt.RightEdge) return KI18n.i18nc("@info", "right of");
        if (edge === Qt.TopEdge) return KI18n.i18nc("@info", "above");
        return KI18n.i18nc("@info", "below");
    }

    function descriptionForEdge(edge: int): string {
        if (!draggedSession || !session)
            return "";
        if (windowManager.draggedPane)
            return KI18n.i18nc("@info:accessibility", "Move pane %1 so it is %2 pane %3.", draggedSession.title, relationName(edge), session.title);
        return KI18n.i18nc("@info:accessibility", "Move tab %1 so its active pane is %2 pane %3.", windowManager.draggedTab.title, relationName(edge), session.title);
    }

    function announcePreview(edge: int): void {
        const description = descriptionForEdge(edge);
        if (description.length > 0 && description !== lastAnnouncedPreview) {
            lastAnnouncedPreview = description;
            Accessible.announce(description, Accessible.Polite);
        }
    }

    Accessible.role: Accessible.Grouping
    Accessible.name: containsDrag ? previewDescription : ""

    onEntered: event => {
        event.accepted = false;
        const token = event.getDataAsString(event.formats.includes("application/x-kwi-terminal-pane") ? "application/x-kwi-terminal-pane" : "application/x-kwi-terminal-tab");

        if ((event.supportedActions & Qt.MoveAction) !== 0 && windowManager && windowManager.acceptsPaneDrop(token, sessions, session)) {
            event.accept(Qt.MoveAction);
            announcePreview(edgeAt(event.x, event.y));
        }
    }

    onPositionChanged: event => {
        if (containsDrag)
            announcePreview(edgeAt(event.x, event.y));
    }

    onExited: lastAnnouncedPreview = ""

    onDropped: event => {
        event.accepted = false;
        const token = event.getDataAsString(event.formats.includes("application/x-kwi-terminal-pane") ? "application/x-kwi-terminal-pane" : "application/x-kwi-terminal-tab");

        if (windowManager && windowManager.dropPane(token, sessions, session, edgeAt(event.x, event.y)))
            event.accept(Qt.MoveAction);
    }

    Rectangle {
        objectName: "paneDropPreview"
        visible: root.containsDrag
        x: root.edge === Qt.RightEdge ? parent.width / 2 : 0
        y: root.edge === Qt.BottomEdge ? parent.height / 2 : 0
        width: root.edge === Qt.LeftEdge || root.edge === Qt.RightEdge ? parent.width / 2 : parent.width
        height: root.edge === Qt.TopEdge || root.edge === Qt.BottomEdge ? parent.height / 2 : parent.height
        color: Qt.alpha(Kirigami.Theme.highlightColor, 0.25)
        border.color: Kirigami.Theme.highlightColor
        border.width: 2

        Column {
            anchors.centerIn: parent
            width: Math.max(1, Math.min(root.width, Kirigami.Units.gridUnit * 18) - Kirigami.Units.largeSpacing * 2)
            spacing: Kirigami.Units.smallSpacing

            Kirigami.Icon {
                anchors.horizontalCenter: parent.horizontalCenter
                width: Kirigami.Units.iconSizes.large
                height: width
                source: root.edge === Qt.LeftEdge ? "go-previous"
                    : root.edge === Qt.RightEdge ? "go-next"
                    : root.edge === Qt.TopEdge ? "go-up" : "go-down"
                Accessible.ignored: true
            }

            Controls.Label {
                width: parent.width
                text: root.draggedSession ? root.draggedSession.title : ""
                font.weight: Font.DemiBold
                horizontalAlignment: Text.AlignHCenter
                elide: Text.ElideRight
                Accessible.ignored: true
            }

            Controls.Label {
                width: parent.width
                text: KI18n.i18nc("@info", "Place on the %1 side of", root.sideName(root.edge))
                horizontalAlignment: Text.AlignHCenter
                wrapMode: Text.WordWrap
                Accessible.ignored: true
            }

            Controls.Label {
                width: parent.width
                text: root.session ? root.session.title : ""
                font.weight: Font.DemiBold
                horizontalAlignment: Text.AlignHCenter
                elide: Text.ElideRight
                Accessible.ignored: true
            }
        }
    }
}
