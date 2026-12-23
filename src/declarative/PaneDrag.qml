// SPDX-FileCopyrightText: 2026 Eike Hein <hein@kde.org>
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL

pragma ComponentBehavior: Bound

import QtQuick
import org.kde.kirigami as Kirigami
import io.github.snapetech_org.kwing

Item {
    id: root

    required property WindowManager windowManager
    required property TabModel sessions
    property string token
    property PaneHeader header: null
    property var preview: null

    objectName: "terminalPaneDrag"
    width: 0
    height: 0
    clip: true

    Drag.source: root
    Drag.dragType: Drag.Automatic
    Drag.supportedActions: Qt.MoveAction
    Drag.proposedAction: Qt.MoveAction
    Drag.mimeData: ({
            "application/x-kwi-terminal-pane": token
        })
    Drag.onDragFinished: action => finish(action)

    onEnabledChanged: {
        if (!enabled && !Drag.active && token.length > 0)
            finish(Qt.IgnoreAction);
    }

    Loader {
        id: previewHeader

        active: root.header !== null
        sourceComponent: PaneHeader {
            width: Kirigami.Units.gridUnit * 14
            session: root.header ? root.header.session : null
            tab: root.header ? root.header.tab : null
            active: root.header ? root.header.active : false
        }
    }

    function finish(action: int): void {
        windowManager.finishDrag(token, action);
        token = "";
        header = null;
        root.Drag.imageSource = "";
        preview = null;
    }

    function start(session: TerminalSession, header: PaneHeader, hotSpot: point): void {
        if (!enabled)
            return;

        const token = windowManager.beginPaneDrag(sessions, session);

        if (token.length === 0)
            return;

        root.token = token;
        root.header = header;
        const dragHeader = previewHeader.item as PaneHeader;
        const started = dragHeader.grabToImage(result => {
            if (root.token !== token)
                return;

            if (!root.header || !root.header.dragGestureActive || !root.enabled) {
                root.finish(Qt.IgnoreAction);
                return;
            }

            root.preview = result;
            root.Drag.imageSource = result.url;
            root.Drag.hotSpot = Qt.point(hotSpot.x * dragHeader.width / header.width, hotSpot.y);
            root.Drag.active = true;
        });

        if (!started)
            finish(Qt.IgnoreAction);
    }
}
