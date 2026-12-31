// SPDX-FileCopyrightText: 2026 Eike Hein <hein@kde.org>
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL

pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls as Controls
import QtQuick.Layouts
import org.kde.ki18n
import org.kde.kirigami as Kirigami

Kirigami.PromptDialog {
    id: dialog

    objectName: "markdownSelectionDialog"
    property string sourceText: ""
    property bool showSource: false
    property bool sourceIsMarkdown: true
    property bool wideMode: false
    property bool sourceIsSafe: false
    property string previewTitle: ""

    parent: Controls.Overlay.overlay
    preferredWidth: Math.min(parent.width - Kirigami.Units.largeSpacing * 2, Kirigami.Units.gridUnit * 48)
    contentBottomPadding: Kirigami.Units.smallSpacing
    modal: true
    closePolicy: Controls.Popup.CloseOnEscape
    dialogType: Kirigami.PromptDialog.Information
    title: dialog.previewTitle.length > 0 ? dialog.previewTitle : KI18n.i18nc("@title:window", "Render Selection Natively")

    footer: PromptDialogFooter {
        onRejected: dialog.reject()

        action: Kirigami.Action {
            text: KI18n.i18nc("@action:button", "Close")
            icon.name: "dialog-close"
            onTriggered: dialog.close()
        }
    }

    function safeMarkdown(value: string): string {
        let safe = value;
        if (!dialog.sourceIsSafe)
            safe = safe.replace(/<[^>\r\n]{0,2048}>/g, "");
        safe = safe.replace(/!\[([^\]\r\n]{0,1024})\]\([^\r\n)]{0,4096}\)/g, "$1");
        safe = safe.replace(/!\[([^\]\r\n]{0,1024})\]\[[^\]\r\n]{0,512}\]/g, "$1");
        // Catch shortcut references and malformed inline forms so Qt's Markdown
        // parser never sees an image marker that could load a remote resource.
        safe = safe.replace(/!\[/g, "[");
        return safe;
    }

    ColumnLayout {
        Layout.fillWidth: true
        spacing: Kirigami.Units.largeSpacing

        Controls.Label {
            Layout.fillWidth: true
            text: dialog.sourceIsSafe
                ? KI18n.i18nc("@info", "A read-only native view of the inline document. Its terminal text stays selectable, embedded images are omitted, and wide mode can scroll horizontally.")
                : KI18n.i18nc("@info", "A read-only native preview of the selected Markdown. The terminal selection stays unchanged, and embedded images are omitted.")
            wrapMode: Text.WordWrap
        }

        Controls.CheckBox {
            objectName: "markdownSelectionShowSource"
            text: KI18n.i18nc("@option:check", "Show source Markdown")
            checked: dialog.showSource
            onToggled: dialog.showSource = checked
        }

        Controls.ScrollView {
            id: previewScroll
            objectName: "inlineDocumentScrollView"
            Layout.fillWidth: true
            Layout.preferredHeight: Math.min(Kirigami.Units.gridUnit * 28, dialog.parent.height * 0.64)
            contentWidth: dialog.wideMode ? Math.max(availableWidth, dialog.showSource ? sourceArea.contentWidth : renderedArea.contentWidth) : availableWidth
            Controls.ScrollBar.horizontal.policy: Controls.ScrollBar.AsNeeded

            StackLayout {
                currentIndex: dialog.showSource ? 1 : 0
                width: dialog.wideMode ? Math.max(previewScroll.availableWidth, dialog.showSource ? sourceArea.contentWidth : renderedArea.contentWidth) : previewScroll.availableWidth

                Controls.TextArea {
                    id: renderedArea
                    objectName: "markdownSelectionText"
                    text: dialog.sourceIsMarkdown ? dialog.safeMarkdown(dialog.sourceText) : dialog.sourceText
                    textFormat: dialog.sourceIsMarkdown ? TextEdit.MarkdownText : TextEdit.PlainText
                    readOnly: true
                    selectByMouse: true
                    wrapMode: dialog.wideMode ? TextEdit.NoWrap : TextEdit.Wrap
                    width: parent.width
                    background: null
                    Accessible.name: dialog.sourceIsSafe
                        ? KI18n.i18nc("@info:accessibility", "Native inline document view")
                        : KI18n.i18nc("@info:accessibility", "Native Markdown preview")
                }

                Controls.TextArea {
                    id: sourceArea
                    objectName: "markdownSelectionSourceText"
                    text: dialog.sourceText
                    textFormat: TextEdit.PlainText
                    readOnly: true
                    selectByMouse: true
                    wrapMode: dialog.wideMode ? TextEdit.NoWrap : TextEdit.Wrap
                    width: parent.width
                    background: null
                    Accessible.name: dialog.sourceIsSafe
                        ? KI18n.i18nc("@info:accessibility", "Inline document source")
                        : KI18n.i18nc("@info:accessibility", "Selected Markdown source")
                }
            }
        }
    }

    onOpened: showSource = false
    onClosed: {
        sourceText = "";
        sourceIsMarkdown = true;
        wideMode = false;
        sourceIsSafe = false;
        previewTitle = "";
    }
}
