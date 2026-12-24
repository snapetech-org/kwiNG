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
    signal openDocumentation(string url)
    modal: true
    anchors.centerIn: parent
    width: Math.min(parent.width - Kirigami.Units.largeSpacing * 2, Kirigami.Units.gridUnit * 42)
    height: Math.min(parent.height - Kirigami.Units.largeSpacing * 2, Kirigami.Units.gridUnit * 28)
    title: KI18n.i18nc("@title:window", "Workspace Tools Help")

    onAboutToShow: {
        query.clear();
        selectedTopic = topics.length ? topics[0] : null;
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
            onTextEdited: dialog.selectedTopic = null
        }
        GridLayout {
            Layout.fillWidth: true
            Layout.fillHeight: true
            columns: dialog.width >= Kirigami.Units.gridUnit * 34 ? 2 : 1
            Controls.ScrollView {
                Layout.fillWidth: true
                Layout.fillHeight: true
                contentWidth: availableWidth
                ListView {
                    clip: true
                    model: dialog.filteredTopics
                    delegate: Controls.ItemDelegate {
                        id: helpTopic
                        required property var modelData
                        width: ListView.view.width
                        highlighted: dialog.selectedTopic?.title === modelData.title
                        text: modelData.title
                        Accessible.description: modelData.details
                        Accessible.selected: highlighted
                        onClicked: dialog.selectedTopic = modelData
                    }
                }
            }
            Controls.ScrollView {
                Layout.fillWidth: true
                Layout.fillHeight: true
                Layout.preferredWidth: dialog.width >= Kirigami.Units.gridUnit * 34 ? dialog.width * 0.52 : -1
                contentWidth: availableWidth
                ColumnLayout {
                    width: parent.width
                    Controls.Label {
                        Layout.fillWidth: true
                        font.bold: true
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
                        visible: !!dialog.selectedTopic && !dialog.selectedTopic.available
                        text: dialog.selectedTopic?.reason ?? ""
                        textFormat: Text.PlainText
                    }
                }
            }
        }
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
            onClicked: dialog.openDocumentation("https://github.com/snapetech-org/kwiNG/blob/main/docs/index.md")
        }
        Controls.Button {
            text: KI18n.i18nc("@action:button", "Open Tool")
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
