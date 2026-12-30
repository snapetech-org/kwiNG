// SPDX-FileCopyrightText: 2026 Eike Hein <hein@kde.org>
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL

import QtQuick
import QtQuick.Layouts
import org.kde.kirigami as Kirigami
import io.github.snapetech_org.kwing

FocusScope {
    id: root

    property TerminalSession session: null
    property string hostError
    property bool findVisible: false
    readonly property var findBar: findBarLoader.item
    readonly property bool canFindNext: findVisible && !!findBar?.activeFocus && (findBar?.text?.length ?? 0) > 0
    readonly property alias terminalView: pane.view

    function ensureFindBarLoaded(): void {
        if (findBarLoader.source.toString().length === 0) {
            findBarLoader.setSource(Qt.resolvedUrl("TerminalSearchBar.qml"), {
                terminal: Qt.binding(() => pane.terminal),
                visible: Qt.binding(() => root.findVisible),
                tabBarAtTop: Qt.binding(() => root.session && root.session.settings.tabBarPosition === AppSettings.Top)
            });
        }
        findBarLoader.active = true;
    }

    function showFind(): void {
        findVisible = true;
        ensureFindBarLoaded();
        if (findBar)
            findBar.focusSearch();
    }

    function hideFind(): void {
        findVisible = false;
        if (findBar)
            findBar.cancelPendingSearch();
        pane.terminal.clearSearch();
        pane.terminal.forceActiveFocus();
    }

    function findNext(forward: bool): void {
        if (findVisible && findBar)
            findBar.search(forward);
    }

    onFindVisibleChanged: if (findVisible) ensureFindBarLoaded()

    ColumnLayout {
        anchors.fill: parent
        spacing: 0

        Loader {
            id: findBarLoader
            Layout.fillWidth: true
            asynchronous: false
        }

        Connections {
            target: root.findBar

            function onFiltersEdited(options): void {
                if (target)
                    target.filters = options;
            }

            function onCloseRequested(): void {
                root.hideFind();
            }
        }

        Kirigami.InlineMessage {
            objectName: "embeddedErrorMessage"
            Layout.fillWidth: true
            position: Kirigami.InlineMessage.Position.Header
            visible: text.length > 0
            type: Kirigami.MessageType.Error
            text: TextFormatting.plainTextToHtml(root.hostError || (root.session ? root.session.errorString : ""))
            Accessible.role: Accessible.StatusBar
            Accessible.name: root.hostError || (root.session ? root.session.errorString : "")
            onTextChanged: if (visible) Accessible.announce(root.hostError || (root.session ? root.session.errorString : ""), Accessible.Polite)
        }

        TerminalPane {
            id: pane

            Layout.fillWidth: true
            Layout.fillHeight: true
            applicationSession: root.session
        }
    }
}
