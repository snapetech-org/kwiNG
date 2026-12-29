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

    objectName: "gettingStartedDialog"
    property int currentStep: 0
    property bool pendingHelp: false
    property string unavailableUrl: ""
    property string guideBase: "https://github.com/snapetech-org/kwiNG/blob/main/docs/"
    property var bindings: ({})
    function shortcut(key: string): string {
        return bindings[key] || KI18n.i18nc("@info", "use the menu");
    }
    readonly property var steps: [
        {
            title: KI18n.i18nc("@title", "Open tabs and arrange panes"),
            details: KI18n.i18nc("@info", "New Tab (%1), Split Right (%2) and Split Below (%3) arrange your workspace. Focus Tab Bar lets you reach tab options with the keyboard. Use Focus Pane Divider to resize with the arrow keys. Hold Shift for larger changes and press Escape to return.", shortcut("newTab"), shortcut("splitRight"), shortcut("splitBelow")),
            documentationUrl: guideBase + "workspace-tools.md#tabs-and-quick-terminal"
        },
        {
            title: KI18n.i18nc("@title", "Find an action or pane"),
            details: KI18n.i18nc("@info", "Find an Action (%1) searches names and shortcuts. Search Tabs (%2) finds tabs. Choose Find a Pane to search hosts and folders. A bell beside a tab marks a pane that needs attention. The bell count opens the list.", shortcut("palette"), shortcut("tabs")),
            documentationUrl: guideBase + "workspace-tools.md#search-and-pane-privacy"
        },
        {
            title: KI18n.i18nc("@title", "Review tools and privacy"),
            details: KI18n.i18nc("@info", "Workspace Tools Help explains connections, file transfers, workflows, sharing, and recovery. Review a command or destination before starting work. Private panes are excluded from cross-pane tools, automatic capture, saved layouts, and crash checkpoints; enabling privacy also stops recording and sharing and clears temporary bookmarks, output rules, and command timeline."),
            documentationUrl: guideBase + "workspace-tools.md#keyboard-and-accessibility"
        }
    ]
    readonly property string stepStatus: KI18n.i18nc("@info:status", "Step %1 of %2", currentStep + 1, steps.length)

    signal openWorkspaceHelp()
    modal: true
    anchors.centerIn: parent
    width: Math.min(parent.width - Kirigami.Units.largeSpacing * 2, Kirigami.Units.gridUnit * 42)
    height: Math.min(parent.height - Kirigami.Units.largeSpacing * 2, Kirigami.Units.gridUnit * 24)
    title: KI18n.i18nc("@title:window", "Getting Started with kwiNG")

    onAboutToShow: { currentStep = 0; unavailableUrl = ""; }
    onOpened: nextButton.forceActiveFocus(Qt.PopupFocusReason)
    onCurrentStepChanged: {
        unavailableUrl = "";
        if (opened) {
            page.contentItem.contentY = 0;
            stepLabel.Accessible.announce(stepStatus + ". " + steps[currentStep].title, Accessible.Polite);
        }
    }
    onClosed: {
        if (pendingHelp) Qt.callLater(() => openWorkspaceHelp());
        pendingHelp = false;
    }

    contentItem: Controls.ScrollView {
        id: page
        contentWidth: availableWidth
        clip: true
        ColumnLayout {
            width: page.availableWidth
            spacing: Kirigami.Units.largeSpacing
            Controls.Label {
                Layout.fillWidth: true
                id: stepLabel
                text: dialog.stepStatus
                Accessible.role: Accessible.StatusBar
                Accessible.name: text
            }
            Controls.Label {
                Layout.fillWidth: true
                text: dialog.steps[dialog.currentStep].title
                font.bold: true
                wrapMode: Text.Wrap
                Accessible.role: Accessible.Heading
            }
            Controls.Label {
                Layout.fillWidth: true
                text: dialog.steps[dialog.currentStep].details
                textFormat: Text.PlainText
                wrapMode: Text.Wrap
            }
            Controls.Button {
                text: KI18n.i18nc("@action:button", "Workspace Tools Help")
                onClicked: { dialog.pendingHelp = true; dialog.close(); }
            }
            Controls.Button {
                text: KI18n.i18nc("@action:button", "Open matching guide")
                onClicked: {
                    const url = dialog.steps[dialog.currentStep].documentationUrl;
                    dialog.unavailableUrl = Qt.openUrlExternally(url) ? "" : url;
                }
            }
            GuideFailure { Layout.fillWidth: true; url: dialog.unavailableUrl }
        }
    }
    footer: Controls.DialogButtonBox {
        Controls.Button {
            text: KI18n.i18nc("@action:button", "Back")
            enabled: dialog.currentStep > 0
            Controls.DialogButtonBox.buttonRole: Controls.DialogButtonBox.ActionRole
            onClicked: --dialog.currentStep
        }
        Controls.Button {
            text: KI18n.i18nc("@action:button", "Close")
            Accessible.description: KI18n.i18nc("@info", "Hide the startup hint. Reopen Getting Started from Help.")
            Controls.DialogButtonBox.buttonRole: Controls.DialogButtonBox.RejectRole
        }
        Controls.Button {
            id: nextButton
            objectName: "tourNext"
            text: dialog.currentStep + 1 < dialog.steps.length ? KI18n.i18nc("@action:button", "Next") : KI18n.i18nc("@action:button", "Finish")
            Controls.DialogButtonBox.buttonRole: Controls.DialogButtonBox.ActionRole
            onClicked: {
                if (dialog.currentStep + 1 < dialog.steps.length) ++dialog.currentStep;
                else dialog.accept();
            }
        }
    }
}
