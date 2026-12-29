// SPDX-FileCopyrightText: 2026 SnapeTech contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL
pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls as Controls
import QtQuick.Layouts
import org.kde.ki18n
import org.kde.kirigami as Kirigami
import io.github.snapetech_org.kwing

Controls.Dialog {
    id: dialog
    objectName: "tabOrganizer"
    required property TabModel sessionModel
    property TerminalTab targetTab: null
    readonly property bool filteredOut: mode === "all" && !!targetTab && filter.text.length > 0
        && !(targetTab.title + " " + targetTab.group).toLocaleLowerCase().includes(filter.text.toLocaleLowerCase())
    onFilteredOutChanged: if (filteredOut) selectTab(null)
    signal optionsRequested(TerminalTab tab, Item anchor)
    property string mode: "all"
    readonly property bool recentOnly: mode === "recent"
    property var recent: []
    property string message: ""
    modal: true
    anchors.centerIn: parent
    width: Math.min(parent.width - Kirigami.Units.largeSpacing * 2, Kirigami.Units.gridUnit * 38)
    height: Math.min(parent.height - Kirigami.Units.largeSpacing * 2, Kirigami.Units.gridUnit * (mode === "group" ? 16 : 32))
    title: recentOnly ? KI18n.i18nc("@title:window", "Recently Closed Tabs and Panes")
        : mode === "group" ? KI18n.i18nc("@title:window", "New Group") : KI18n.i18nc("@title:window", "Organize Tabs")
    standardButtons: Controls.Dialog.Close

    function selectTab(tab: TerminalTab): void {
        targetTab = tab;
        groupField.text = tab?.group ?? "";
        message = "";
    }
    function refresh(): void { recent = sessionModel.closedTabs; }
    onAboutToShow: {
        filter.clear();
        refresh();
        selectTab(targetTab ?? sessionModel.currentTab);
    }
    onOpened: {
        if (mode === "group") {
            groupField.clear();
            groupField.forceActiveFocus();
        } else if (!recentOnly) filter.forceActiveFocus();
    }
    onClosed: { mode = "all"; targetTab = null; recent = []; groupField.clear(); message = ""; }
    Connections {
        target: dialog.sessionModel
        function onClosedTabsChanged(): void { if (dialog.visible) dialog.refresh(); }
        function onCountChanged(): void {
            if (dialog.visible && (!dialog.targetTab || dialog.sessionModel.indexOfTab(dialog.targetTab) < 0)) {
                if (dialog.mode === "group") dialog.reject();
                else dialog.selectTab(null);
            }
        }
    }
    contentItem: Controls.ScrollView {
        id: scroll
        contentWidth: availableWidth
        ColumnLayout {
            width: scroll.availableWidth
            spacing: Kirigami.Units.smallSpacing
            Controls.Label {
                visible: dialog.mode === "all"
                Layout.fillWidth: true
                text: KI18n.i18nc("@info", "Pinned tabs stay at the start of the tab strip and are protected from individual closure. Unpin to close. Groups travel with saved layouts; sort to bring related tabs together.")
                wrapMode: Text.WordWrap
            }
            RowLayout {
                visible: dialog.mode === "all"
                Layout.fillWidth: true
                Controls.TextField {
                    id: filter
                    Layout.fillWidth: true
                    placeholderText: KI18n.i18nc("@info:placeholder", "Filter tabs by title or group")
                    Accessible.name: placeholderText
                }
                Controls.ComboBox {
                    id: order
                    textRole: "label"
                    valueRole: "mode"
                    model: [
                        {label: KI18n.i18nc("@item", "Group"), mode: "group"},
                        {label: KI18n.i18nc("@item", "Title"), mode: "title"},
                        {label: KI18n.i18nc("@item", "Recent use"), mode: "recent"}
                    ]
                    Accessible.name: KI18n.i18nc("@info:accessibility", "Tab sort order")
                }
                Controls.Button {
                    text: KI18n.i18nc("@action:button", "Sort")
                    onClicked: dialog.sessionModel.sortTabs(order.currentValue)
                }
            }
            Repeater {
                model: dialog.mode === "all" ? dialog.sessionModel : null
                delegate: Controls.ItemDelegate {
                    id: tabRow
                    focusPolicy: Qt.StrongFocus
                    required property TerminalTab tab
                    Layout.fillWidth: true
                    visible: filter.text.length === 0 || (tab.title + " " + tab.group).toLocaleLowerCase().includes(filter.text.toLocaleLowerCase())
                    highlighted: dialog.targetTab === tab
                    Accessible.selected: highlighted
                    Accessible.description: bell.description
                    text: (tab.pinned ? KI18n.i18nc("@info:status", "Pinned: %1", tab.title) : tab.title)
                          + (tab.group.length ? " · " + tab.group : "")
                    contentItem: RowLayout {
                        spacing: Kirigami.Units.smallSpacing
                        BellIndicator {
                            id: bell
                            objectName: "organizerBell"
                            pending: tabRow.tab?.bellPending ?? false
                            selected: tabRow.highlighted || tabRow.down
                        }
                        Controls.Label {
                            Layout.fillWidth: true
                            text: tabRow.text
                            textFormat: Text.PlainText
                            elide: Text.ElideRight
                            color: tabRow.highlighted || tabRow.down ? Kirigami.Theme.highlightedTextColor : Kirigami.Theme.textColor
                        }
                        TabOptionsButton {
                            row: tabRow
                            tab: tabRow.tab
                            onRequested: (target, anchor) => dialog.optionsRequested(target, anchor)
                        }
                    }
                    onClicked: dialog.selectTab(tab)
                }
            }
            Kirigami.Separator { Layout.fillWidth: true; visible: dialog.mode === "all" }
            Controls.Label {
                visible: !dialog.recentOnly
                Layout.fillWidth: true
                textFormat: Text.PlainText
                elide: Text.ElideRight
                text: dialog.targetTab ? dialog.targetTab.title : KI18n.i18nc("@info", "Select a tab.")
                font.bold: true
            }
            GridLayout {
                visible: !dialog.recentOnly
                Layout.fillWidth: true
                columns: width < Kirigami.Units.gridUnit * 20 ? 1 : 3
                Controls.TextField {
                    id: groupField
                    Layout.fillWidth: true
                    enabled: dialog.targetTab !== null
                    maximumLength: 48
                    placeholderText: dialog.mode === "group" ? KI18n.i18nc("@info:placeholder", "Group name") : KI18n.i18nc("@info:placeholder", "Group name (empty to remove)")
                    Accessible.name: placeholderText
                    onAccepted: if (applyGroup.enabled) applyGroup.clicked()
                }
                Controls.Button {
                    id: applyGroup
                    text: KI18n.i18nc("@action:button", "Apply group")
                    enabled: dialog.targetTab !== null && (dialog.mode !== "group" || groupField.text.trim().length > 0)
                    onClicked: {
                        if (dialog.sessionModel.setTabGroup(dialog.targetTab, groupField.text.trim())) {
                            if (dialog.mode === "group") dialog.close();
                            else dialog.message = KI18n.i18nc("@info:status", "Group updated.");
                        } else dialog.message = KI18n.i18nc("@info:status", "Enter a valid group name.");
                    }
                }
                Controls.Button {
                    visible: dialog.mode === "all"
                    text: dialog.targetTab?.pinned ? KI18n.i18nc("@action:button", "Unpin") : KI18n.i18nc("@action:button", "Pin")
                    enabled: dialog.targetTab !== null
                    onClicked: dialog.sessionModel.setTabPinned(dialog.targetTab, !dialog.targetTab.pinned)
                }
                Controls.Button {
                    visible: dialog.mode === "all"
                    text: KI18n.i18nc("@action:button", "Go to tab")
                    enabled: dialog.targetTab !== null
                    onClicked: {
                        const index = dialog.sessionModel.indexOfTab(dialog.targetTab);
                        if (index >= 0) { dialog.sessionModel.currentIndex = index; dialog.close(); }
                    }
                }
            }
            Kirigami.Separator { Layout.fillWidth: true; visible: dialog.mode === "all" }
            RowLayout {
                visible: dialog.mode !== "group"
                Layout.fillWidth: true
                Controls.Label {
                    Layout.fillWidth: true
                    text: KI18n.i18nc("@title:group", "Recently closed")
                    font.bold: true
                }
                Controls.Button {
                    text: KI18n.i18nc("@action:button", "Clear")
                    enabled: dialog.recent.length > 0
                    onClicked: dialog.sessionModel.clearClosedTabs()
                }
            }
            Controls.Label {
                Layout.fillWidth: true
                visible: dialog.mode !== "group"
                text: KI18n.i18nc("@info", "A pane reopens beside its original neighbour, or in a new tab if that neighbour is gone. Reopening starts fresh system shells, never previous commands, connections or history. Private panes are excluded. This list is cleared when the window closes.")
                wrapMode: Text.WordWrap
            }
            Controls.Label {
                Layout.fillWidth: true
                visible: dialog.mode !== "group" && dialog.recent.length === 0
                text: KI18n.i18nc("@info", "No recently closed local tabs or panes.")
                opacity: 0.7
            }
            Repeater {
                model: dialog.mode === "group" ? [] : dialog.recent
                delegate: RowLayout {
                    required property var modelData
                    Layout.fillWidth: true
                    ColumnLayout {
                        Layout.fillWidth: true
                        Controls.Label { Layout.fillWidth: true; text: modelData.label; textFormat: Text.PlainText; elide: Text.ElideRight }
                        Controls.Label { Layout.fillWidth: true; text: modelData.directories.join("\n"); textFormat: Text.PlainText; wrapMode: Text.WrapAnywhere; opacity: 0.7 }
                    }
                    Controls.Button {
                        text: modelData.pane ? KI18n.i18nc("@action:button", "Reopen pane") : KI18n.i18nc("@action:button", "Reopen tab")
                        enabled: modelData.available
                        Accessible.description: enabled ? "" : KI18n.i18nc("@info", "A saved directory is missing.")
                        onClicked: {
                            if (dialog.sessionModel.reopenClosedTab(modelData.id)) dialog.close();
                            else { dialog.refresh(); dialog.message = KI18n.i18nc("@info:status", "Cannot reopen. Check the saved directories."); }
                        }
                    }
                }
            }
            Controls.Label {
                Layout.fillWidth: true
                text: dialog.message
                visible: text.length > 0
                wrapMode: Text.WordWrap
                Accessible.role: Accessible.StatusBar
                Accessible.name: text
                onTextChanged: if (visible && this.text.length > 0) Accessible.announce(this.text, Accessible.Polite)
            }
        }
    }
}
