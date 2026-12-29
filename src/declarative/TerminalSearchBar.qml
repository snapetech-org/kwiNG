// SPDX-FileCopyrightText: 2026 Eike Hein <hein@kde.org>
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL

import QtQuick
import QtQuick.Controls as Controls
import QtQuick.Layouts
import org.kde.ki18n
import org.kde.kirigami as Kirigami
import io.github.snapetech_org.kwing.terminal

Controls.ToolBar {
    id: root

    objectName: "terminalSearchBar"

    required property TerminalView terminal
    property bool tabBarAtTop: false
    property bool allowWorkspaceSearch: false
    signal workspaceSearchRequested()
    property alias text: findField.text
    property var filters: ({})
    readonly property string activeFilters: [filters.matchCase ? caseOption.text : "",
        filters.wholeWord ? wordOption.text : "", filters.regex ? patternOption.text : "",
        filters.latestCommand ? commandOption.text : ""].filter(name => name.length).join(", ")
    signal filtersEdited(var options)

    function toggleFilter(name: string): void {
        const next = Object.assign({}, filters);
        next[name] = !next[name];
        filtersEdited(next);
        if (findField.text.length) findTimer.restart();
    }

    signal closeRequested()
    signal queryEdited(string query)

    Keys.onEscapePressed: root.closeRequested()

    Timer {
        id: announceResults
        property string spoken: ""
        interval: 350
        onTriggered: {
            if (root.visible && root.terminal && !root.terminal.searchBusy && findField.text.length
                    && !findTimer.running && feedbackLabel.text.length && spoken !== feedbackLabel.text) {
                spoken = feedbackLabel.text;
                feedbackLabel.Accessible.announce(spoken, Accessible.Polite);
            }
        }
    }
    Connections {
        target: root.terminal
        function onSearchStatusChanged(): void { announceResults.restart(); }
    }
    onVisibleChanged: if (!visible) {
        filterMenu.close();
        findTimer.stop();
        announceResults.stop();
        announceResults.spoken = "";
    }

    Binding {
        when: root.tabBarAtTop
        target: root.Kirigami.Theme
        property: "colorSet"
        value: Kirigami.Theme.Window
    }

    function focusSearch(): void {
        findField.forceActiveFocus();
        findField.selectAll();
    }

    function cancelPendingSearch(): void { findTimer.stop(); }

    function search(forward: bool): void {
        findTimer.stop();
        queryEdited(findField.text);

        if (!terminal || !findField.text.length) return;
        if (activeFilters.length)
            terminal.findFiltered(findField.text, forward, !!filters.regex, !!filters.matchCase, !!filters.wholeWord, !!filters.latestCommand);
        else
            terminal.find(findField.text, forward);
    }

    onTerminalChanged: {
        cancelPendingSearch();
        announceResults.stop();
        announceResults.spoken = "";
    }

    Connections {
        target: root.terminal

        function onSessionChanged(): void {
            root.cancelPendingSearch();
        }
    }

    RowLayout {
        id: searchControls

        anchors.fill: parent
        anchors.margins: Kirigami.Units.smallSpacing
        spacing: Kirigami.Units.smallSpacing
        Kirigami.Theme.colorSet: Kirigami.Theme.View
        Kirigami.Theme.inherit: false

        TerminalSearchField {
            id: findField

            objectName: "findField"
            matchCount: root.terminal ? root.terminal.searchMatchCount : -1
            // The status padding depends on width, so exclude it from implicitWidth.
            implicitWidth: Kirigami.Units.gridUnit * 24
            Layout.fillWidth: true
            placeholderText: KI18n.i18nc("@info:placeholder", "Find in terminal…")
            Accessible.name: KI18n.i18nc("@label:textbox", "Find in terminal")
            Accessible.description: [root.activeFilters, root.terminal ? root.terminal.searchStatus : "",
                KI18n.i18nc("@info:accessibility", "Press Enter for the next match, Shift+Enter for the previous match, or Escape to close search.")]
                .filter(text => text.length > 0).join(" ")
            Accessible.searchEdit: true
            Kirigami.Theme.colorSet: Kirigami.Theme.View
            Kirigami.Theme.inherit: false
            Kirigami.Theme.backgroundColor: !hasResults ? searchControls.Kirigami.Theme.backgroundColor : matchCount > 0 ? searchControls.Kirigami.Theme.positiveBackgroundColor : searchControls.Kirigami.Theme.negativeBackgroundColor
            palette.base: Kirigami.Theme.backgroundColor

            // Reserve status space so updates don't move the text or buttons.
            leftPadding: root.mirrored ? feedback.width + padding + Kirigami.Units.smallSpacing : padding
            rightPadding: root.mirrored ? padding : feedback.width + padding + Kirigami.Units.smallSpacing

            onTextEdited: {
                announceResults.spoken = "";
                root.queryEdited(text);

                if (text.length > 0) {
                    findTimer.restart();
                } else {
                    findTimer.stop();
                    if (root.terminal)
                        root.terminal.clearSearch();
                }
            }

            onAccepted: root.search(true)
            Keys.onReturnPressed: event => root.search(!(event.modifiers & Qt.ShiftModifier))
            Keys.onEnterPressed: event => root.search(!(event.modifiers & Qt.ShiftModifier))

            RowLayout {
                id: feedback

                anchors.right: parent.right
                anchors.rightMargin: findField.padding
                anchors.verticalCenter: parent.verticalCenter
                width: Math.min(findField.width * 0.4, Kirigami.Units.gridUnit * 12)
                spacing: Kirigami.Units.smallSpacing
                LayoutMirroring.enabled: root.mirrored
                LayoutMirroring.childrenInherit: true

                Controls.Label {
                    id: feedbackLabel
                    Accessible.name: text

                    Layout.fillWidth: true
                    Layout.minimumWidth: 0
                    text: (root.terminal ? root.terminal.searchStatus : "")
                    textFormat: Text.PlainText
                    font: findField.font
                    color: findField.color
                    horizontalAlignment: Text.AlignRight
                    elide: Text.ElideRight
                    Accessible.role: Accessible.StaticText

                    HoverHandler { id: statusHover }

                    Controls.ToolTip {
                        objectName: "searchStatusToolTip"
                        text: feedbackLabel.text
                        visible: feedbackLabel.truncated && (statusHover.hovered || findField.activeFocus)
                        delay: Kirigami.Units.toolTipDelay
                    }
                }

                Controls.BusyIndicator {
                    objectName: "searchProgress"
                    running: root.terminal && root.terminal.searchBusy
                    implicitWidth: Kirigami.Units.iconSizes.smallMedium
                    implicitHeight: implicitWidth
                    Accessible.name: KI18n.i18nc("@info:accessibility", "Searching terminal output")
                    Accessible.ignored: !running
                }
            }

            Timer {
                id: findTimer

                interval: 120

                onTriggered: root.search(true)
            }
        }

        Controls.ToolButton {
            id: filterButton
            objectName: "findFilters"
            icon.name: "view-filter"
            text: KI18n.i18nc("@action:button", "Find options")
            display: Controls.AbstractButton.IconOnly
            highlighted: root.activeFilters.length > 0
            Accessible.name: text
            Accessible.description: root.activeFilters
            Controls.ToolTip.text: root.activeFilters || text
            Controls.ToolTip.visible: (hovered || activeFocus) && !filterMenu.visible
            Controls.ToolTip.delay: Kirigami.Units.toolTipDelay
            onClicked: filterMenu.open()

            Controls.Menu {
                id: filterMenu
                y: filterButton.height
                onClosed: if (root.visible) findField.forceActiveFocus()
                Controls.MenuItem {
                    id: caseOption
                    objectName: "findMatchCase"
                    text: KI18n.i18nc("@option:check", "Match case")
                    checkable: true
                    checked: !!root.filters.matchCase
                    onTriggered: root.toggleFilter("matchCase")
                }
                Controls.MenuItem {
                    id: wordOption
                    objectName: "findWholeWord"
                    text: KI18n.i18nc("@option:check", "Whole word")
                    checkable: true
                    checked: !!root.filters.wholeWord
                    onTriggered: root.toggleFilter("wholeWord")
                }
                Controls.MenuItem {
                    id: patternOption
                    objectName: "findRegex"
                    text: KI18n.i18nc("@option:check", "Regular expression")
                    checkable: true
                    checked: !!root.filters.regex
                    onTriggered: root.toggleFilter("regex")
                }
                Controls.MenuItem {
                    id: commandOption
                    objectName: "findLatestCommand"
                    text: KI18n.i18nc("@option:check", "Latest marked command output")
                    checkable: true
                    checked: !!root.filters.latestCommand
                    onTriggered: root.toggleFilter("latestCommand")
                }
                Controls.MenuSeparator {}
                Controls.MenuItem {
                    text: KI18n.i18nc("@action", "Clear filters")
                    enabled: root.activeFilters.length > 0
                    onTriggered: {
                        root.filtersEdited({});
                        if (findField.text.length) findTimer.restart();
                    }
                }
            }
        }

        Controls.ToolButton {
            icon.name: "go-up"
            Kirigami.MnemonicData.enabled: false
            text: KI18n.i18nc("@action:button", "Next Match")
            display: Controls.AbstractButton.IconOnly
            Accessible.name: text
            Accessible.description: KI18n.i18nc("@info:accessibility", "Move to the next result. Press Enter in the search field.")
            enabled: findField.text.length > 0

            onClicked: root.search(true)

            Controls.ToolTip.text: text
            Controls.ToolTip.visible: hovered || activeFocus
            Controls.ToolTip.delay: Kirigami.Units.toolTipDelay
        }

        Controls.ToolButton {
            icon.name: "go-down"
            Kirigami.MnemonicData.enabled: false
            text: KI18n.i18nc("@action:button", "Previous Match")
            display: Controls.AbstractButton.IconOnly
            Accessible.name: text
            Accessible.description: KI18n.i18nc("@info:accessibility", "Move to the previous result. Press Shift+Enter in the search field.")
            enabled: findField.text.length > 0

            onClicked: root.search(false)

            Controls.ToolTip.text: text
            Controls.ToolTip.visible: hovered || activeFocus
            Controls.ToolTip.delay: Kirigami.Units.toolTipDelay
        }

        Controls.ToolButton {
            visible: root.allowWorkspaceSearch
            icon.name: "view-grid"
            Kirigami.MnemonicData.enabled: false
            text: KI18n.i18nc("@action:button", "Find Across Panes")
            display: Controls.AbstractButton.IconOnly
            Accessible.name: text
            onClicked: root.workspaceSearchRequested()
            Controls.ToolTip.text: text
            Controls.ToolTip.visible: hovered || activeFocus
            Controls.ToolTip.delay: Kirigami.Units.toolTipDelay
        }

        Controls.ToolButton {
            icon.name: "dialog-close"
            Kirigami.MnemonicData.enabled: false
            text: KI18n.i18nc("@action:button", "Close Find Bar")
            display: Controls.AbstractButton.IconOnly
            Accessible.name: text
            Accessible.description: KI18n.i18nc("@info:accessibility", "Escape also closes the Find bar.")

            onClicked: root.closeRequested()

            Controls.ToolTip.text: text
            Controls.ToolTip.visible: hovered || activeFocus
            Controls.ToolTip.delay: Kirigami.Units.toolTipDelay
        }
    }
}
