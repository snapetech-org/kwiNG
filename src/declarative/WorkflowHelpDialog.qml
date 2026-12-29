// SPDX-FileCopyrightText: 2026 SnapeTech contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL
pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls as Controls
import QtQuick.Layouts
import org.kde.ki18n
import org.kde.kirigami as Kirigami

Controls.Dialog {
    id: dialog
    objectName: "workflowHelpDialog"
    property var topics: []
    property var selectedTopic: null
    property var pendingAction: null
    readonly property var filteredTopics: topics.filter(topic => query.text.toLocaleLowerCase().trim().split(/\s+/).every(word =>
        (topic.title + " " + topic.details + " " + topic.keywords).toLocaleLowerCase().includes(word)))
    signal openTool(var action)
    property string unavailableUrl: ""
    property string guideBase: "https://github.com/snapetech-org/kwiNG/blob/main/docs/"
    property string initialTopic: ""
    property bool referenceOnly: false
    readonly property var guides: [
        {id: "bells", title: KI18n.i18nc("@title", "Find a ringing pane"),
            details: KI18n.i18nc("@info", "Choose the bell count on the toolbar. Select a pane to visit it. A bell can belong to another split in the same tab. Visiting one pane leaves the others marked."),
            keywords: "", documentationUrl: guideBase + "workspace-tools.md#tabs-and-quick-terminal"},
        {id: "remote-edit", title: KI18n.i18nc("@title", "Recover an unsaved remote edit"),
            details: KI18n.i18nc("@info", "Keep this editor open. Copy the draft before reconnecting. If the original changed, save a copy with a new name and compare the files. If a rename failed, inspect the staged path before retrying. Approve the destination again."),
            keywords: "", documentationUrl: guideBase + "workspace-tools.md#integrated-remote-tools"},
        {id: "vault-paste", title: KI18n.i18nc("@title", "Unlock and paste a credential"),
            details: KI18n.i18nc("@info", "Choose the receiving shell first. Leave full-screen programs and turn off read-only mode. Review the effects of making the pane private, then reopen the vault. Confirm the label and target before unlocking. If authentication fails, retry in the system keychain."),
            keywords: "", documentationUrl: guideBase + "workspace-tools.md#native-credentials-and-team-workflows"},
        {id: "cloud", title: KI18n.i18nc("@title", "Choose a cloud account"),
            details: KI18n.i18nc("@info", "Select a provider, then verify the account and region before opening a resource. If sign-in needs a redirect or a pop-up, open the official console in the system browser."),
            keywords: "", documentationUrl: guideBase + "workspace-tools.md#cloud-account-and-resource-explorer"},
        {id: "mux", title: KI18n.i18nc("@title", "Release tmux direct input"),
            details: KI18n.i18nc("@info", "Pick a release shortcut before arming direct input. Check the selected pane. Press the displayed shortcut or use Release direct input to return to review controls. If the pane changes, check it again before rearming."),
            keywords: "", documentationUrl: guideBase + "workspace-tools.md#multiplexers-and-programmable-extensions"},
        {id: "extensions", title: KI18n.i18nc("@title", "Review an extension"),
            details: KI18n.i18nc("@info", "Choose an extension and read the requested actions and permissions. Check the publisher and the target pane before approving a command. Cancel and return to the manifest if the request differs from what you expected."),
            keywords: "", documentationUrl: guideBase + "workspace-tools.md#multiplexers-and-programmable-extensions"},
        {id: "review", title: KI18n.i18nc("@title", "Review terminal output"),
            details: KI18n.i18nc("@info", "Enter keyboard selection mode and use arrows to move. Hold Shift to extend. Enter copies and exits. Escape exits without copying. If output invalidates the selection, select the text again."),
            keywords: "", documentationUrl: guideBase + "workspace-tools.md#keyboard-and-accessibility"},
        {id: "conflicts", title: KI18n.i18nc("@title", "Resolve a shortcut conflict"),
            details: KI18n.i18nc("@info", "In Keyboard settings, enter the sequence. Check both the primary and alternate bindings. Change one action if the sequence matches or starts another shortcut. Check desktop shortcuts and terminal programs separately."),
            keywords: "", documentationUrl: guideBase + "workspace-tools.md#keyboard-and-accessibility"}
    ]
    function openDocumentation(url: string): void {
        unavailableUrl = Qt.openUrlExternally(url) ? "" : url;
    }
    function browse(index: int): void {
        selectResult(index);
        if (selectedTopic) query.Accessible.announce(selectedTopic.title, Accessible.Polite);
    }
    function selectResult(index: int): void {
        const pos = Math.max(0, Math.min(filteredTopics.length - 1, index));
        results.currentIndex = filteredTopics.length ? pos : -1;
        selectedTopic = filteredTopics[pos] ?? null;
        if (selectedTopic) results.positionViewAtIndex(pos, ListView.Contain);
    }
    onFilteredTopicsChanged: if (opened) selectResult(0)
    onSelectedTopicChanged: {
        unavailableUrl = "";
        if (detailsScroll.contentItem) detailsScroll.contentItem.contentY = 0;
    }
    modal: true
    anchors.centerIn: parent
    width: Math.min(parent.width - Kirigami.Units.largeSpacing * 2, Kirigami.Units.gridUnit * 42)
    height: Math.min(parent.height - Kirigami.Units.largeSpacing * 2, Kirigami.Units.gridUnit * 28)
    title: KI18n.i18nc("@title:window", "Workspace Tools Help")

    onAboutToShow: {
        query.clear();
        unavailableUrl = "";
        selectResult(initialTopic.length ? topics.findIndex(t => t.id === initialTopic) : 0);
        pendingAction = null;
    }
    onOpened: query.forceActiveFocus()
    onClosed: {
        const action = pendingAction;
        selectedTopic = null;
        topics = [];
        pendingAction = null;
        query.clear();
        if (action) openTool(action);
    }

    contentItem: ColumnLayout {
        Controls.TextField {
            id: query
            Layout.fillWidth: true
            placeholderText: KI18n.i18nc("@info:placeholder", "Find a tool or how to use it")
            Accessible.name: placeholderText
            Accessible.description: KI18n.i18nc("@info:accessibility", "Searches tool names, descriptions, and related terms.")
            Accessible.searchEdit: true
            objectName: "helpQuery"
            Keys.onDownPressed: dialog.browse(results.currentIndex + 1)
            Keys.onUpPressed: dialog.browse(results.currentIndex - 1)
            onAccepted: {
                if (!dialog.selectedTopic) return;
                dialog.selectResult(results.currentIndex);
                details.forceActiveFocus(Qt.TabFocusReason);
                details.Accessible.announce(dialog.selectedTopic.title + ". " + dialog.selectedTopic.details, Accessible.Polite);
            }
        }
        RowLayout {
            Layout.fillWidth: true
            Controls.Label {
                Layout.fillWidth: true
                wrapMode: Text.WordWrap
                text: dialog.filteredTopics.length
                    ? KI18n.i18nc("@info", "%1 topics. Use arrows to browse and Enter to read.", dialog.filteredTopics.length)
                    : KI18n.i18nc("@info", "No results. Try a shorter name or clear the search.")
                Accessible.role: Accessible.StatusBar
                onTextChanged: if (dialog.opened) Accessible.announce(this.text, Accessible.Polite)
            }
            Controls.Button {
                visible: query.text.length > 0
                text: KI18n.i18nc("@action:button", "Clear search")
                onClicked: { query.clear(); query.forceActiveFocus(); }
            }
        }
        GridLayout {
            Layout.fillWidth: true
            Layout.fillHeight: true
            columns: dialog.width >= Kirigami.Units.gridUnit * 34 ? 2 : 1
            Controls.ScrollView {
                Layout.fillWidth: true
                Layout.fillHeight: true
                contentWidth: availableWidth
                WorkspaceList {
                    id: results
                    objectName: "helpResults"
                    onCurrentIndexChanged: if (activeFocus && currentIndex >= 0) dialog.selectedTopic = dialog.filteredTopics[currentIndex] ?? null
                    listName: KI18n.i18nc("@region", "Help topics")
                    clip: true
                    model: dialog.filteredTopics
                    delegate: Controls.ItemDelegate {
                        id: helpTopic
                        required property int index
                        required property var modelData
                        width: ListView.view.width
                        highlighted: dialog.selectedTopic?.title === modelData.title
                        text: modelData.title
                        Accessible.description: modelData.details
                        Accessible.selected: highlighted
                        onClicked: dialog.selectResult(index)
                    }
                }
            }
            Controls.ScrollView {
                id: detailsScroll
                Layout.fillWidth: true
                Layout.fillHeight: true
                Layout.preferredWidth: dialog.width >= Kirigami.Units.gridUnit * 34 ? dialog.width * 0.52 : -1
                contentWidth: availableWidth
                ColumnLayout {
                    width: parent.width
                    Controls.Label {
                        Layout.fillWidth: true
                        id: details
                        Accessible.role: Accessible.Heading
                        Accessible.description: dialog.selectedTopic?.details ?? ""
                        font.bold: true
                        font.underline: activeFocus
                        Keys.onEscapePressed: query.forceActiveFocus()
                        wrapMode: Text.WordWrap
                        text: dialog.selectedTopic?.title ?? KI18n.i18nc("@info", "Choose a topic")
                        textFormat: Text.PlainText
                    }
                    Controls.Label {
                        Layout.fillWidth: true
                        wrapMode: Text.WordWrap
                        textFormat: Text.PlainText
                        text: dialog.selectedTopic?.details ?? (dialog.filteredTopics.length ? "" : KI18n.i18nc("@info", "No matching help topics."))
                    }
                    Controls.Button {
                        Layout.alignment: Qt.AlignLeft
                        visible: !!dialog.selectedTopic?.documentationUrl
                        text: KI18n.i18nc("@action:button", "Open full guide")
                        Accessible.name: KI18n.i18nc("@action:button", "Open the full guide for %1", dialog.selectedTopic?.title ?? "")
                        onClicked: dialog.openDocumentation(dialog.selectedTopic.documentationUrl)
                    }
                    Controls.Label {
                        Layout.fillWidth: true
                        wrapMode: Text.WordWrap
                        visible: !dialog.referenceOnly && !!dialog.selectedTopic?.action && !dialog.selectedTopic.available
                        text: dialog.selectedTopic?.reason ?? ""
                        textFormat: Text.PlainText
                    }
                }
            }
        }
        GuideFailure { Layout.fillWidth: true; url: dialog.unavailableUrl }
    }
    footer: Controls.DialogButtonBox {
        Controls.Button {
            text: KI18n.i18nc("@action:button", "Close")
            Controls.DialogButtonBox.buttonRole: Controls.DialogButtonBox.RejectRole
        }
        Controls.Button {
            text: KI18n.i18nc("@action:button", "All Documentation")
            Accessible.description: KI18n.i18nc("@info:accessibility", "Open the documentation index in the default browser.")
            Controls.DialogButtonBox.buttonRole: Controls.DialogButtonBox.ActionRole
            onClicked: dialog.openDocumentation(dialog.guideBase + "index.md")
        }
        Controls.Button {
            visible: !dialog.referenceOnly && !!dialog.selectedTopic?.action
            text: dialog.selectedTopic?.label || KI18n.i18nc("@action:button", "Open Tool")
            enabled: dialog.selectedTopic?.available ?? false
            Accessible.description: enabled ? "" : (dialog.selectedTopic?.reason ?? "")
            Controls.DialogButtonBox.buttonRole: Controls.DialogButtonBox.ActionRole
            onClicked: {
                dialog.pendingAction = dialog.selectedTopic.action;
                dialog.close();
            }
        }
    }
}
