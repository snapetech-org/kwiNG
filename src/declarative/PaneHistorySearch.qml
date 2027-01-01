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
    required property TabModel sessionModel
    required property WindowManager windowManager
    property var results: ({})
    property string initialQuery: ""
    property var initialFilters: null
    property string status: ""
    property bool searchAnnouncementPending: false
    readonly property bool recent: scope.currentIndex === 2
    readonly property var matches: recent ? (results.hits ?? []) : fullSearch.hits
    signal paneChosen(string paneId, string query, bool nativeMatch)

    objectName: "paneHistorySearch"
    modal: true
    anchors.centerIn: parent
    width: Math.min(parent.width - Kirigami.Units.largeSpacing * 2, Kirigami.Units.gridUnit * 42)
    height: Math.min(parent.height - Kirigami.Units.largeSpacing * 2, Kirigami.Units.gridUnit * 29)
    title: KI18n.i18nc("@title:window", "Find Across Panes")

    WorkspaceHistorySearch { id: fullSearch; objectName: "workspaceHistorySearch" }

    Timer {
        id: queryDebounce
        interval: 250
        repeat: false
        onTriggered: {
            if (dialog.visible && queryField.text.length > 0)
                dialog.refresh();
        }
    }

    Connections {
        target: fullSearch

        function onChanged(): void {
            if (dialog.searchAnnouncementPending && !fullSearch.busy)
                dialog.announceSearchResults();
        }
    }

    function clearResults(): void {
        queryDebounce.stop();
        searchAnnouncementPending = false;
        fullSearch.cancel();
        results = ({});
        status = "";
    }
    function scheduleRefresh(): void {
        clearResults();
        if (visible && queryField.text.length > 0)
            queryDebounce.restart();
    }
    function announce(message: string): void {
        if (message.length > 0)
            summaryLabel.Accessible.announce(message, Accessible.Polite);
    }
    function resultSummary(): string {
        if (recent) {
            return results.valid
                ? KI18n.i18nc("@info", "%1 matching panes · %2 searched · %3 excluded", matches.length, results.searched, results.excluded) + (results.limited ? KI18n.i18nc("@info", " · Some output was not sampled") : "")
                : KI18n.i18nc("@info", "Enter literal text and choose Search.");
        }
        return fullSearch.started
            ? KI18n.i18nc("@info", "%1 matching panes · %2 searched of %3 · %4 excluded · %5 unavailable", matches.length, fullSearch.completed, fullSearch.total, fullSearch.excluded, fullSearch.failed) + (fullSearch.limited ? KI18n.i18nc("@info", " · %1 panes reached search limits", fullSearch.limited) : "") + (fullSearch.busy ? KI18n.i18nc("@info", " · Searching…") : "")
            : KI18n.i18nc("@info", "Enter literal text and choose Search.");
    }
    function announceSearchResults(): void {
        searchAnnouncementPending = false;
        announce(resultSummary());
    }
    function effectiveCaseSensitive(): bool {
        return caseSensitive.checked || (smartCase.checked && queryField.text !== queryField.text.toLowerCase());
    }
    function cancelSearch(): void {
        clearResults();
        announce(KI18n.i18nc("@info", "Search cancelled."));
    }
    function refresh(): void {
        clearResults();
        if (queryField.text.length === 0) return;
        if (recent) {
            results = sessionModel.searchPaneHistory(queryField.text, effectiveCaseSensitive(), wholeWord.checked);
            announce(resultSummary());
        } else if (!(commandOnly.checked
            ? fullSearch.startCommandRangeFiltered(windowManager, sessionModel, scope.currentIndex === 0, queryField.text, regex.checked, effectiveCaseSensitive(), wholeWord.checked, commandOrdinal.value)
            : fullSearch.startFiltered(windowManager, sessionModel, scope.currentIndex === 0, queryField.text, regex.checked, effectiveCaseSensitive(), wholeWord.checked))) {
            status = fullSearch.error || KI18n.i18nc("@info", "Enter a nonempty search without control characters.");
            announce(status);
        } else {
            searchAnnouncementPending = true;
            if (!fullSearch.busy)
                announceSearchResults();
        }
    }
    function choose(entry: var, newest: bool, index: int): void {
        if (!recent && !(index >= 0 ? fullSearch.selectIndex(entry.id, index) : fullSearch.selectMatch(entry.id, newest))) {
            status = KI18n.i18nc("@info", "The match changed or is no longer available. Search again to refresh the results.");
            announce(status);
            return;
        }
        const id = entry.id;
        const query = queryField.text;
        const nativeMatch = !recent;
        close();
        paneChosen(id, query, nativeMatch);
    }

    onAboutToShow: {
        if (initialFilters) {
            if (recent) scope.currentIndex = 1;
            caseSensitive.checked = !!initialFilters.matchCase;
            smartCase.checked = initialFilters.smartCase !== false;
            wholeWord.checked = !!initialFilters.wholeWord;
            regex.checked = !!initialFilters.regex;
            commandOnly.checked = !!initialFilters.latestCommand;
            commandOrdinal.value = 1;
        }
        queryField.text = initialQuery;
        clearResults();
    }
    onOpened: {
        queryField.forceActiveFocus();
        queryField.selectAll();
        if (queryField.text.length > 0) refresh();
    }
    onClosed: {
        clearResults();
        queryField.clear();
        initialQuery = "";
        initialFilters = null;
    }

    contentItem: ColumnLayout {
        spacing: Kirigami.Units.smallSpacing

        Controls.ComboBox {
            id: scope
            objectName: "historySearchScope"
            Layout.fillWidth: true
            model: [KI18n.i18nc("@item", "All windows · full retained history"),
                KI18n.i18nc("@item", "This window · full retained history"),
                KI18n.i18nc("@item", "This window · filtered recent output")]
            Accessible.name: KI18n.i18nc("@label", "Search scope")
            onActivated: dialog.scheduleRefresh()
        }
        Controls.Label {
            Layout.fillWidth: true
            text: dialog.recent
                ? KI18n.i18nc("@info", "Case and whole-word filters use a recent snapshot (256 rows and 128 KiB per pane, up to 16 panes).")
                : KI18n.i18nc("@info", "Find literal text or regular expressions in retained output, including soft-wrapped lines. Choose a numbered occurrence to preview and open its exact cells. Expressions match within logical lines.")
            wrapMode: Text.WordWrap
        }
        Controls.Label {
            Layout.fillWidth: true
            text: KI18n.i18nc("@info", "Private and alternate-screen panes are excluded. Results and query stay in memory only while this dialog is open.")
            wrapMode: Text.WordWrap
        }

        RowLayout {
            Layout.fillWidth: true
            Controls.TextField {
                id: queryField
                objectName: "paneHistoryQuery"
                Layout.fillWidth: true
                placeholderText: KI18n.i18nc("@info:placeholder", "Search terminal history…")
                maximumLength: 256
                Accessible.name: KI18n.i18nc("@label:textbox", "Find across panes")
                Accessible.description: KI18n.i18nc("@info:accessibility", "Search updates after a short pause while typing. Press Enter to search immediately.")
                Accessible.searchEdit: true
                onTextEdited: dialog.scheduleRefresh()
                onAccepted: dialog.refresh()
            }
            Controls.Button {
                text: KI18n.i18nc("@action:button", "Search")
                icon.name: "edit-find"
                enabled: queryField.text.length > 0
                onClicked: dialog.refresh()
            }
            Controls.Button {
                visible: !dialog.recent && fullSearch.busy
                text: KI18n.i18nc("@action:button", "Cancel search")
                icon.name: "process-stop"
                onClicked: dialog.cancelSearch()
            }
        }

        RowLayout {
            Controls.CheckBox {
                id: caseSensitive
                objectName: "historyMatchCase"
                text: KI18n.i18nc("@option:check", "Match case")
                onToggled: dialog.scheduleRefresh()
            }
            Controls.CheckBox {
                id: smartCase
                objectName: "historySmartCase"
                checked: true
                text: KI18n.i18nc("@option:check", "Smart case")
                Accessible.description: KI18n.i18nc("@info", "Uppercase letters in the query enable case-sensitive matching. Lowercase-only queries ignore case.")
                onToggled: dialog.scheduleRefresh()
            }
            Controls.CheckBox {
                id: wholeWord
                text: KI18n.i18nc("@option:check", "Whole word")
                onToggled: dialog.scheduleRefresh()
            }
            Controls.CheckBox {
                id: regex
                visible: !dialog.recent
                text: KI18n.i18nc("@option:check", "Regular expression")
                onToggled: dialog.scheduleRefresh()
            }
        }

        RowLayout {
            visible: !dialog.recent
            Layout.fillWidth: true
            Controls.CheckBox {
                id: commandOnly
                Layout.fillWidth: true
                text: KI18n.i18nc("@option:check", "Marked command output only")
                Accessible.description: KI18n.i18nc("@info", "Requires shell integration marks. Panes without the requested retained output range are unavailable.")
                onToggled: dialog.scheduleRefresh()
            }
            Controls.SpinBox {
                id: commandOrdinal
                visible: commandOnly.checked
                from: 1
                to: 100
                editable: true
                Accessible.name: KI18n.i18nc("@label:spinbox", "Marked command number from newest")
                onValueModified: dialog.scheduleRefresh()
            }
        }
        Controls.Label {
            visible: !dialog.recent && commandOnly.checked
            Layout.fillWidth: true
            wrapMode: Text.WordWrap
            text: KI18n.i18nc("@info", "Choose 1 for the latest marked output, 2 for the previous, and so on, separately for each pane. Older unavailable ranges are never guessed.")
        }
        RowLayout {
            Layout.fillWidth: true
            Controls.BusyIndicator {
                running: !dialog.recent && fullSearch.busy
                visible: running
                Layout.preferredWidth: Kirigami.Units.gridUnit * 1.5
                Layout.preferredHeight: Layout.preferredWidth
                Accessible.name: KI18n.i18nc("@info:accessibility", "Searching retained pane history")
                Accessible.ignored: !running
            }
            Controls.Label {
                Layout.fillWidth: true
                wrapMode: Text.WordWrap
                Accessible.role: Accessible.StatusBar
                id: summaryLabel
                Accessible.name: dialog.resultSummary()
                text: dialog.resultSummary()
            }
        }
        Controls.Label {
            visible: dialog.status.length > 0
            Layout.fillWidth: true
            text: dialog.status
            color: Kirigami.Theme.negativeTextColor
            wrapMode: Text.WordWrap
        }
        Controls.ScrollView {
            Layout.fillWidth: true
            Layout.fillHeight: true
            contentWidth: availableWidth
            WorkspaceList {
                listName: KI18n.i18nc("@region", "Matching panes")
                nestedControls: true
                clip: true
                model: dialog.matches
                spacing: Kirigami.Units.smallSpacing
                delegate: Controls.Frame {
                    id: hit
                    readonly property string identity: (dialog.recent ? "" : TextFormatting.escapeBidiControls(modelData.window) + " · ") + TextFormatting.escapeBidiControls(modelData.label)
                    Accessible.name: identity
                    required property var modelData
                    width: ListView.view.width
                    contentItem: ColumnLayout {
                        Controls.Label {
                            Layout.fillWidth: true
                            text: (dialog.recent ? "" : TextFormatting.escapeBidiControls(hit.modelData.window) + " · ") + TextFormatting.escapeBidiControls(hit.modelData.label)
                            font.bold: true
                            textFormat: Text.PlainText
                            wrapMode: Text.WordWrap
                        }
                        Controls.Label {
                            Layout.fillWidth: true
                            text: dialog.recent
                                ? (hit.modelData.count >= 500 ? KI18n.i18nc("@info", "500 or more matches in sampled output") : KI18n.i18ncp("@info", "%1 match in sampled output", "%1 matches in sampled output", hit.modelData.count))
                                : KI18n.i18ncp("@info", "%1 indexed match", "%1 indexed matches", hit.modelData.count) + (hit.modelData.limited ? KI18n.i18nc("@info", " · Search limit reached; partial results") : "")
                            textFormat: Text.PlainText
                        }
                        Controls.Label {
                            Layout.fillWidth: true
                            wrapMode: Text.WrapAnywhere
                            textFormat: Text.PlainText
                            text: dialog.recent ? TextFormatting.escapeBidiControls(hit.modelData.preview ?? "")
                                : TextFormatting.escapeBidiControls(fullSearch.preview(hit.modelData.id, occurrence.value - 1))
                        }
                        RowLayout {
                            Layout.fillWidth: true
                            Controls.SpinBox {
                                id: occurrence
                                visible: !dialog.recent
                                from: 1
                                to: hit.modelData.count
                                editable: true
                                Accessible.name: KI18n.i18nc("@label:spinbox", "Match number for %1, oldest first", hit.identity)
                            }
                            Controls.Button {
                                visible: !dialog.recent
                                text: KI18n.i18nc("@action:button", "Open match")
                                Accessible.name: KI18n.i18nc("@action:button", "Open match %1 in %2", occurrence.value, hit.identity)
                                onClicked: dialog.choose(hit.modelData, false, occurrence.value - 1)
                            }
                            Controls.Button {
                                text: dialog.recent ? KI18n.i18nc("@action:button", "Open Find") : KI18n.i18nc("@action:button", "Newest match")
                                Accessible.name: text + " · " + hit.identity
                                onClicked: dialog.choose(hit.modelData, true, -1)
                            }
                            Controls.Button {
                                visible: !dialog.recent && hit.modelData.count > 1
                                text: KI18n.i18nc("@action:button", "Oldest match")
                                Accessible.name: text + " · " + hit.identity
                                onClicked: dialog.choose(hit.modelData, false, -1)
                            }
                        }
                    }
                }
            }
        }
    }
    standardButtons: Controls.Dialog.Close
}
