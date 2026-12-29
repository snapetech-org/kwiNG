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
    property string pendingDocumentationUrl: ""
    readonly property var steps: [
        {
            title: KI18n.i18nc("@title", "Open tabs and arrange panes"),
            details: KI18n.i18nc("@info", "Ctrl+Shift+T opens a tab. Ctrl+( and Ctrl+) split the current pane. Search for Focus Pane Divider with Ctrl+Shift+P, then use the arrow keys to resize it; hold Shift for larger steps. Use the tab menu to rename, group, pin, or move a tab."),
            documentationUrl: "https://github.com/snapetech-org/kwiNG/blob/main/docs/workspace-tools.md#tabs-and-quick-terminal"
        },
        {
            title: KI18n.i18nc("@title", "Find an action or pane"),
            details: KI18n.i18nc("@info", "Ctrl+Shift+P searches actions by name, shortcut, group, or related words. Unavailable actions explain what they need. Ctrl+Shift+O searches tabs, and Find a Pane searches pane titles, hosts, and directories."),
            documentationUrl: "https://github.com/snapetech-org/kwiNG/blob/main/docs/workspace-tools.md#search-and-pane-privacy"
        },
        {
            title: KI18n.i18nc("@title", "Review tools and privacy"),
            details: KI18n.i18nc("@info", "Workspace Tools Help explains connections, file transfers, workflows, sharing, and recovery. Review a command or destination before starting work. Private panes are excluded from cross-pane tools, automatic capture, saved layouts, and crash checkpoints."),
            documentationUrl: "https://github.com/snapetech-org/kwiNG/blob/main/docs/workspace-tools.md#keyboard-and-accessibility"
        }
    ]
    readonly property string stepStatus: KI18n.i18nc("@info:status", "Step %1 of %2", currentStep + 1, steps.length)

    signal openWorkspaceHelp()
    signal openDocumentation(string url)

    modal: true
    anchors.centerIn: parent
    width: Math.min(parent.width - Kirigami.Units.largeSpacing * 2, Kirigami.Units.gridUnit * 42)
    height: Math.min(parent.height - Kirigami.Units.largeSpacing * 2, Kirigami.Units.gridUnit * 24)
    title: KI18n.i18nc("@title:window", "Getting Started with kwiNG")

    onAboutToShow: currentStep = 0
    onOpened: nextButton.forceActiveFocus(Qt.PopupFocusReason)
    onCurrentStepChanged: Accessible.announce(stepStatus, Accessible.Polite)
    onClosed: {
        const help = pendingHelp;
        const url = pendingDocumentationUrl;
        pendingHelp = false;
        pendingDocumentationUrl = "";
        if (help) Qt.callLater(() => openWorkspaceHelp());
        else if (url.length > 0) Qt.callLater(() => openDocumentation(url));
    }

    contentItem: ColumnLayout {
        spacing: Kirigami.Units.largeSpacing

        Controls.Label {
            Layout.fillWidth: true
            text: dialog.steps[dialog.currentStep].title
            font.bold: true
            font.pointSize: Kirigami.Theme.defaultFont.pointSize * 1.2
            wrapMode: Text.WordWrap
            Accessible.role: Accessible.Heading
        }

        Controls.Label {
            Layout.fillWidth: true
            Layout.fillHeight: true
            text: dialog.steps[dialog.currentStep].details
            textFormat: Text.PlainText
            wrapMode: Text.WordWrap
            verticalAlignment: Text.AlignTop
        }

        Controls.Label {
            Layout.fillWidth: true
            text: dialog.stepStatus
            Accessible.role: Accessible.StatusBar
            Accessible.name: dialog.stepStatus
        }
    }

    footer: Controls.DialogButtonBox {
        Controls.Button {
            text: KI18n.i18nc("@action:button", "Back")
            enabled: dialog.currentStep > 0
            Accessible.description: enabled ? KI18n.i18nc("@info:accessibility", "Show the previous getting started step.") : ""
            Controls.DialogButtonBox.buttonRole: Controls.DialogButtonBox.ActionRole
            onClicked: --dialog.currentStep
        }

        Controls.Button {
            text: KI18n.i18nc("@action:button", "Close for now")
            Accessible.description: KI18n.i18nc("@info:accessibility", "Close this guide. Open it later from the Help menu.")
            Controls.DialogButtonBox.buttonRole: Controls.DialogButtonBox.RejectRole
            onClicked: dialog.reject()
        }

        Controls.Button {
            text: KI18n.i18nc("@action:button", "Workspace Tools Help")
            Accessible.description: KI18n.i18nc("@info:accessibility", "Open searchable help for actions and workflows.")
            Controls.DialogButtonBox.buttonRole: Controls.DialogButtonBox.ActionRole
            onClicked: {
                dialog.pendingHelp = true;
                dialog.close();
            }
        }

        Controls.Button {
            text: KI18n.i18nc("@action:button", "Open matching guide")
            Accessible.description: KI18n.i18nc("@info:accessibility", "Open the documentation section for this step.")
            Controls.DialogButtonBox.buttonRole: Controls.DialogButtonBox.ActionRole
            onClicked: {
                dialog.pendingDocumentationUrl = dialog.steps[dialog.currentStep].documentationUrl;
                dialog.close();
            }
        }

        Controls.Button {
            id: nextButton
            text: dialog.currentStep + 1 < dialog.steps.length
                ? KI18n.i18nc("@action:button", "Next")
                : KI18n.i18nc("@action:button", "Finish")
            Accessible.description: dialog.currentStep + 1 < dialog.steps.length
                ? KI18n.i18nc("@info:accessibility", "Show the next getting started step.")
                : KI18n.i18nc("@info:accessibility", "Close getting started. Open it later from the Help menu.")
            Controls.DialogButtonBox.buttonRole: Controls.DialogButtonBox.AcceptRole
            onClicked: {
                if (dialog.currentStep + 1 < dialog.steps.length) ++dialog.currentStep;
                else dialog.accept();
            }
        }
    }
}
