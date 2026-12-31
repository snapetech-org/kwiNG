// SPDX-FileCopyrightText: 2026 Eike Hein <hein@kde.org>
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL

pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Layouts
import org.kde.ki18n
import org.kde.kirigami as Kirigami
import io.github.snapetech_org.kwing

FocusScope {
    id: content

    required property PaneNode pane
    required property TerminalSession session
    property TerminalWorkspace workspace: null
    property bool searchVisible: false
    property string searchText
    readonly property TerminalTab tab: workspace ? workspace.tab : null
    readonly property alias terminalPane: terminalPane
    readonly property bool selected: content.tab && content.tab.currentSession === session
    readonly property bool floating: content.tab && content.tab.floatingPaneCount >= 0 && content.tab.isPaneFloating(session)
    readonly property rect floatingGeometry: floating && content.tab.floatingPaneCount > 0
        ? content.tab.floatingPaneGeometry(session) : Qt.rect(0, 0, 1, 1)
    readonly property string floatingPositionDescription: floating
        ? KI18n.i18nc("@info:accessibility", "Floating pane positioned %1 percent from the left and %2 percent from the top.",
            Math.round(floatingGeometry.x * 100), Math.round(floatingGeometry.y * 100))
        : ""

    Accessible.role: Accessible.Grouping
    Accessible.name: session ? session.title : ""
    Accessible.description: floating
        ? KI18n.i18nc("@info:accessibility", "%1 %2", selected
            ? KI18n.i18nc("@info:accessibility", "Active floating pane.")
            : KI18n.i18nc("@info:accessibility", "Floating pane."), floatingPositionDescription)
        : selected ? KI18n.i18nc("@info:accessibility", "Active pane.") : ""

    parent: workspace ? workspace.holderFor(pane) : null
    anchors.fill: floating ? undefined : parent
    x: floating ? floatingGeometry.x * workspace.width : 0
    y: floating ? floatingGeometry.y * workspace.height : 0
    width: floating ? floatingGeometry.width * workspace.width : parent ? parent.width : 0
    height: floating ? floatingGeometry.height * workspace.height : parent ? parent.height : 0
    z: floating ? (selected ? 200 : 100) : 0
    visible: content.tab && (floating ? content.tab.floatingPanesVisible || content.tab.floatingPanePinned(session)
        : (!content.tab.maximized || selected) && (!content.tab.stacked || selected))
    focus: selected

    Rectangle {
        objectName: "floatingPaneFocusCue"
        anchors.fill: parent
        z: 300
        enabled: false
        visible: content.floating
        color: "transparent"
        radius: Kirigami.Units.smallSpacing
        border.width: content.selected ? Math.max(2, Kirigami.Units.smallSpacing / 2) : 1
        border.color: content.selected ? Kirigami.Theme.highlightColor : Kirigami.Theme.disabledTextColor
        Accessible.ignored: true
    }

    onParentChanged: {
        if (parent && tab && tab.currentSession === session && workspace.activeFocus)
            terminalPane.forceActiveFocus();
    }

    function activate(): void {
        if (tab)
            tab.currentSession = session;

        terminalPane.terminal.forceActiveFocus();
    }

    PaneHeader {
        id: header

        anchors.left: parent.left
        anchors.right: parent.right
        anchors.top: parent.top
        height: visible ? implicitHeight : 0
        visible: content.tab && content.tab.paneCount > 1 && content.session.settings.showPaneHeaders
        session: content.session
        tab: content.tab
        active: content.selected

        onFocusRequested: content.activate()
        onCloseRequested: content.workspace.closePaneRequested(content.session)
        onMenuRequested: position => content.workspace.paneMenuRequested(header.mapToItem(content.workspace, position))
        onDragRequested: hotSpot => content.workspace.dragPaneRequested(content.session, header, hotSpot)
    }

    Rectangle {
        id: floatingResizeHandle

        objectName: "floatingPaneResizeHandle"
        width: Kirigami.Units.gridUnit
        height: Kirigami.Units.gridUnit
        anchors.right: parent.right
        anchors.bottom: parent.bottom
        z: 200
        visible: content.floating && content.visible
        color: Kirigami.Theme.highlightColor
        opacity: 0.65
        Accessible.role: Accessible.Grip
        Accessible.name: KI18n.i18nc("@info:accessibility", "Resize floating pane")

        DragHandler {
            id: floatingResize
            target: null
            property rect startGeometry: Qt.rect(0, 0, 1, 1)

            onActiveChanged: {
                if (!content.tab || !content.floating)
                    return;
                if (active) {
                    startGeometry = content.tab.floatingPaneGeometry(content.session);
                    content.tab.beginPaneLayoutEdit();
                } else {
                    content.tab.endPaneLayoutEdit();
                }
            }
            onTranslationChanged: {
                if (!active || !content.tab || !content.workspace)
                    return;
                content.tab.setFloatingPaneGeometry(content.session, Qt.rect(startGeometry.x, startGeometry.y,
                    startGeometry.width + translation.x / content.workspace.width,
                    startGeometry.height + translation.y / content.workspace.height));
            }
        }
    }

    ColumnLayout {
        id: messages

        anchors.left: parent.left
        anchors.right: parent.right
        anchors.top: header.bottom
        spacing: 0

        Kirigami.InlineMessage {
            objectName: "sessionErrorMessage"
            readonly property string accessibleStatus: content.session ? content.session.errorString : ""
            Layout.fillWidth: true
            position: Kirigami.InlineMessage.Position.Header
            visible: accessibleStatus.length > 0
            type: Kirigami.MessageType.Error
            text: TextFormatting.plainTextToHtml(accessibleStatus)
            Accessible.role: Accessible.StatusBar
            Accessible.name: accessibleStatus
            onAccessibleStatusChanged: if (accessibleStatus.length > 0) Accessible.announce(accessibleStatus, Accessible.Polite)
        }

        Kirigami.InlineMessage {
            readonly property string accessibleStatus: !content.session || !content.session.finished || content.session.errorString
                ? ""
                : content.session.exitCode !== 0
                    ? KI18n.i18nc("@info", "Process exited with status %1.", content.session.exitCode)
                    : KI18n.i18nc("@info", "Process finished.")
            Layout.fillWidth: true
            position: Kirigami.InlineMessage.Position.Header
            visible: accessibleStatus.length > 0
            type: content.session && content.session.exitCode !== 0 ? Kirigami.MessageType.Warning : Kirigami.MessageType.Information
            text: accessibleStatus
            Accessible.role: Accessible.StatusBar
            Accessible.name: accessibleStatus
            onAccessibleStatusChanged: if (accessibleStatus.length > 0) Accessible.announce(accessibleStatus, Accessible.Polite)
        }
    }

    TerminalPane {
        id: terminalPane

        focus: true
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.top: messages.bottom
        anchors.bottom: parent.bottom
        applicationSession: content.session
        activePane: content.selected
        desktopWallpaperSource: content.workspace?.desktopWallpaperSource ?? ""
        profileBackgroundImageAcrossWindow: content.workspace?.profileBackgroundImageAcrossWindow ?? false

        onActiveFocusChanged: {
            if (activeFocus && content.workspace && content.tab)
                content.tab.currentSession = content.session;
        }

        onMultilinePasteRequested: (origin, text) => content.workspace.multilinePasteRequested(origin, text)
        onTabsToSpacesPasteRequested: (origin, text, slowPaste) => content.workspace.tabsToSpacesPasteRequested(origin, text, slowPaste)
        onSlowMultilinePasteRequested: (origin, text) => content.workspace.slowMultilinePasteRequested(origin, text)
        onFileTransferProgressReceived: (origin, transferId, fileName, receivedBytes, advertisedSize, active) => content.workspace.terminalFileTransferProgressReceived(origin, transferId, fileName, receivedBytes, advertisedSize, active)
        onFileTransferReceived: (origin, transferId, fileName, contents, byteCount) => content.workspace.terminalFileTransferReceived(origin, transferId, fileName, contents, byteCount)
        onInlineDocumentReceived: (origin, fileName, sourcePath, text, mode, markdown) => content.workspace.terminalInlineDocumentReceived(content.session, fileName, sourcePath, text, mode, markdown)
        onFileTransferProgressCancelled: origin => content.workspace.terminalFileTransferProgressCancelled(origin)
        onContextMenuRequested: position => {
            content.activate();
            content.workspace.contextMenuRequested(terminal, position);
        }
        onLinkActivated: url => content.workspace.linkActivated(url)
    }

    PaneDropArea {
        anchors.fill: parent
        enabled: content.workspace !== null && content.workspace.dropEnabled
        windowManager: content.workspace ? content.workspace.windowManager : null
        sessions: content.workspace ? content.workspace.sessions : null
        session: content.session
    }
}
