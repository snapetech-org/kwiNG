// SPDX-FileCopyrightText: 2026 Eike Hein <hein@kde.org>
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL

pragma ComponentBehavior: Bound

import QtQuick
import org.kde.kirigami as Kirigami
import io.github.snapetech_org.kwing

DropArea {
    id: root

    required property WindowManager windowManager
    required property TabModel sessions
    required property TerminalSession session
    readonly property int edge: edgeAt(drag.x, drag.y)

    objectName: "paneDropArea"
    keys: ["application/x-kwi-terminal-pane", "application/x-kwi-terminal-tab"]

    function edgeAt(x: real, y: real): int {
        const horizontal = x / width;
        const vertical = y / height;

        if (Math.min(horizontal, 1 - horizontal) <= Math.min(vertical, 1 - vertical))
            return horizontal < 0.5 ? Qt.LeftEdge : Qt.RightEdge;

        return vertical < 0.5 ? Qt.TopEdge : Qt.BottomEdge;
    }

    onEntered: event => {
        event.accepted = false;
        const token = event.getDataAsString(event.formats.includes("application/x-kwi-terminal-pane") ? "application/x-kwi-terminal-pane" : "application/x-kwi-terminal-tab");

        if ((event.supportedActions & Qt.MoveAction) !== 0 && windowManager && windowManager.acceptsPaneDrop(token, sessions, session))
            event.accept(Qt.MoveAction);
    }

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
        border.width: 1
        Accessible.ignored: true
    }
}
