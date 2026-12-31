// SPDX-FileCopyrightText: 2026 SnapeTech contributors
// SPDX-License-Identifier: GPL-2.0-or-later

import QtQuick
import QtQuick.Controls as Controls
import QtQuick.Layouts
import org.kde.kirigami as Kirigami
import org.kde.ki18n
import io.github.snapetech_org.kwing
import io.github.snapetech_org.kwing.terminal as TerminalComponents

Kirigami.PromptDialog {
    id: dialog

    objectName: "advancedPasteDialog"
    property TerminalComponents.TerminalView terminalView: null
    property var targetSession: null
    property string pasteContent: ""
    property string transformError: ""
    property var clipboardRepresentations: []
    signal pasteHistoryRequested()

    parent: Controls.Overlay.overlay
    preferredWidth: Math.min(parent.width - Kirigami.Units.largeSpacing * 2, Kirigami.Units.gridUnit * 42)
    contentBottomPadding: Kirigami.Units.smallSpacing
    modal: true
    closePolicy: Controls.Popup.CloseOnEscape
    dialogType: Kirigami.PromptDialog.Information
    title: KI18n.i18nc("@title:window", "Advanced Paste")

    footer: PromptDialogFooter {
        onRejected: dialog.reject()

        action: Kirigami.Action {
            text: KI18n.i18nc("@action:button", "Paste")
            icon.name: "edit-paste"
            enabled: !!dialog.terminalView && !!dialog.targetSession && !dialog.targetSession.readOnly
            onTriggered: dialog.accept()
        }
    }

    function applyTransform(operation: string): void {
        if (!terminalView)
            return;
        const pattern = operation === "tabs_to_spaces" ? String(tabSpaces.value) : regexPattern.text;
        const result = terminalView.transformPasteText(pasteEditor.text, operation, pattern, regexReplacement.text);
        if (!result.ok) {
            transformError = result.error;
            return;
        }
        pasteEditor.text = result.text;
        transformError = "";
    }

    function setClipboardSource(text: string): void {
        pasteEditor.text = text;
        transformError = "";
        pasteEditor.forceActiveFocus();
    }

    function loadClipboardRepresentation(index: int): void {
        if (index < 0 || index >= clipboardRepresentations.length)
            return;
        setClipboardSource(clipboardRepresentations[index].text);
    }

    ColumnLayout {
        Layout.fillWidth: true
        spacing: Kirigami.Units.smallSpacing

        Controls.Label {
            Layout.fillWidth: true
            text: KI18n.i18nc("@info", "Review and edit clipboard text before it enters the terminal. A clipboard image can be loaded as PNG Base64 text. Choose another representation when available. Multiline input still uses the normal paste confirmation.")
            wrapMode: Text.WordWrap
        }

        Controls.Label {
            Layout.fillWidth: true
            visible: dialog.clipboardRepresentations.length === 0
            text: KI18n.i18nc("@info", "The clipboard has no supported text or bounded image representation within the 4 MiB review limit.")
            wrapMode: Text.WordWrap
        }

        Controls.Button {
            objectName: "advancedPasteHistoryButton"
            Layout.alignment: Qt.AlignLeft
            visible: !!dialog.targetSession && !dialog.targetSession.privatePane
            text: KI18n.i18nc("@action", "Choose from Paste History…")
            icon.name: "edit-paste"
            onClicked: dialog.pasteHistoryRequested()
        }

        RowLayout {
            Layout.fillWidth: true
            visible: dialog.clipboardRepresentations.length > 1
                || (dialog.clipboardRepresentations.length === 1
                    && dialog.clipboardRepresentations[0].mimeType !== "text/plain")
            spacing: Kirigami.Units.smallSpacing

            Controls.ComboBox {
                id: clipboardRepresentationCombo
                objectName: "advancedPasteRepresentationCombo"
                Layout.fillWidth: true
                model: dialog.clipboardRepresentations
                textRole: "label"
                Accessible.name: KI18n.i18nc("@label", "Clipboard representation")
            }

            Controls.Button {
                objectName: "advancedPasteLoadRepresentationButton"
                text: KI18n.i18nc("@action", "Load Representation")
                icon.name: "document-import"
                onClicked: dialog.loadClipboardRepresentation(clipboardRepresentationCombo.currentIndex)
            }
        }

        Flow {
            Layout.fillWidth: true
            spacing: Kirigami.Units.smallSpacing

            Controls.Button {
                text: KI18n.i18nc("@action", "Escape Spaces and Backslashes")
                onClicked: dialog.applyTransform("escape_special")
            }
            Controls.Button {
                text: KI18n.i18nc("@action", "Base64 Encode")
                onClicked: dialog.applyTransform("base64_encode")
            }
            Controls.Button {
                text: KI18n.i18nc("@action", "Base64 Decode")
                onClicked: dialog.applyTransform("base64_decode")
            }
            Controls.Button {
                text: KI18n.i18nc("@action", "URL Component Encode")
                onClicked: dialog.applyTransform("url_component_encode")
            }
            Controls.Button {
                text: KI18n.i18nc("@action", "URL Component Decode")
                onClicked: dialog.applyTransform("url_component_decode")
            }
            Controls.Button {
                text: KI18n.i18nc("@action", "Pretty-print JSON")
                onClicked: dialog.applyTransform("pretty_json")
            }
        }

        RowLayout {
            Layout.fillWidth: true
            spacing: Kirigami.Units.smallSpacing

            Controls.Label { text: KI18n.i18nc("@label", "Spaces per tab") }
            Controls.SpinBox {
                id: tabSpaces
                objectName: "advancedPasteTabSpaces"
                from: 1
                to: 16
                value: 4
                Accessible.name: KI18n.i18nc("@label", "Spaces to replace each tab")
            }
            Controls.Button {
                text: KI18n.i18nc("@action", "Convert Tabs to Spaces")
                onClicked: dialog.applyTransform("tabs_to_spaces")
            }
        }

        GridLayout {
            Layout.fillWidth: true
            columns: 2

            Controls.Label { text: KI18n.i18nc("@label", "Regular expression") }
            Controls.TextField {
                id: regexPattern
                Layout.fillWidth: true
                maximumLength: 256
                placeholderText: KI18n.i18nc("@info:placeholder", "Pattern (bounded match and depth)")
            }

            Controls.Label { text: KI18n.i18nc("@label", "Replacement") }
            Controls.TextField {
                id: regexReplacement
                Layout.fillWidth: true
                maximumLength: 4096
                placeholderText: KI18n.i18nc("@info:placeholder", "Replacement text; use \\1 for capture groups")
            }
        }

        Controls.Button {
            text: KI18n.i18nc("@action", "Replace Matches")
            enabled: regexPattern.text.length > 0
            onClicked: dialog.applyTransform("regex_replace")
        }

        Controls.ScrollView {
            Layout.fillWidth: true
            Layout.preferredHeight: Math.min(Kirigami.Units.gridUnit * 14, dialog.parent.height / 2)
            contentWidth: availableWidth
            Controls.ScrollBar.horizontal.policy: Controls.ScrollBar.AlwaysOff

            Controls.TextArea {
                id: pasteEditor
                objectName: "advancedPasteText"
                textFormat: TextEdit.PlainText
                wrapMode: TextEdit.Wrap
                selectByMouse: true
                Accessible.name: KI18n.i18nc("@info:accessibility", "Editable advanced paste text")
            }
        }

        Controls.Label {
            Layout.fillWidth: true
            visible: dialog.transformError.length > 0
            text: dialog.transformError
            color: Kirigami.Theme.negativeTextColor
            wrapMode: Text.WordWrap
            Accessible.role: Accessible.AlertMessage
        }
    }

    onOpened: {
        pasteEditor.text = pasteContent;
        transformError = "";
        clipboardRepresentations = terminalView ? terminalView.clipboardTextRepresentations() : [];
        clipboardRepresentationCombo.currentIndex = 0;
        regexPattern.clear();
        regexReplacement.clear();
        pasteEditor.forceActiveFocus();
    }
    onClosed: {
        pasteContent = "";
        clipboardRepresentations = [];
        targetSession = null;
        terminalView = null;
    }
    onAccepted: {
        if (terminalView && targetSession && targetSession === terminalView.session && !targetSession.readOnly)
            terminalView.requestPaste(pasteEditor.text);
    }
    onRejected: transformError = ""
}
