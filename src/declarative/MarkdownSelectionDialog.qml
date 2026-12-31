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
    property string inlineDocumentPath: ""
    property TerminalSession inlineImageSession: null
    property DesktopIntegration desktopIntegration: null
    property var inlineImageReferences: []
    property string inlineImageSource: ""
    property string inlineImageAlternative: ""
    property string inlineImageError: ""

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
        const localImages = dialog.sourceIsSafe && !!dialog.inlineImageSession && !dialog.inlineImageSession.privatePane
            && !dialog.inlineImageSession.hasSshInfo && !dialog.inlineImageSession.launchContainerId
            && dialog.inlineDocumentPath.length > 0;
        const references = [];
        const lines = safe.split("\n");
        const definitions = Object.create(null);
        const definitionPattern = /^ {0,3}\[([^\]\r\n]{1,512})\]:\s*(<[^>\r\n]{1,4096}>|[^\s]+)(?:\s+["'(].*["')])?\s*$/;
        for (let line = 0; line < lines.length; ++line) {
            const definition = definitionPattern.exec(lines[line]);
            if (definition)
                definitions[definition[1].trim().toLowerCase()] = definition[2].startsWith("<")
                    ? definition[2].slice(1, -1) : definition[2];
        }

        let fenceCharacter = "";
        let fenceLength = 0;
        for (let line = 0; line < lines.length; ++line) {
            const fence = /^ {0,3}(`{3,}|~{3,})/.exec(lines[line]);
            if (fence) {
                const marker = fence[1];
                if (!fenceCharacter) {
                    fenceCharacter = marker[0];
                    fenceLength = marker.length;
                } else if (marker[0] === fenceCharacter && marker.length >= fenceLength) {
                    fenceCharacter = "";
                    fenceLength = 0;
                }
                continue;
            }
            if (fenceCharacter || lines[line].startsWith("    "))
                continue;

            const protectedCode = [];
            let value = lines[line].replace(/(`+)[^`]*\1/g, code => {
                const marker = "\uE000" + protectedCode.length + "\uE001";
                protectedCode.push(code);
                return marker;
            });
            value = value.replace(/!\[([^\]\r\n]{0,1024})\]\((<[^>\r\n]{1,4096}>|[^)\r\n]{1,4096})\)/g,
                (whole, alternative, destination) => {
                    const target = destination.trim().startsWith("<") && destination.trim().includes(">")
                        ? destination.trim().slice(1, destination.trim().indexOf(">"))
                        : destination.trim().split(/\s+/, 1)[0];
                    if (/^https?:\/\//i.test(target))
                        return "[" + alternative + "](" + target + ")";
                    if (!localImages || references.length >= 64 || /^[a-z][a-z0-9+.-]*:/i.test(target))
                        return alternative;
                    const index = references.length;
                    references.push({ path: target, alternative });
                    return "[" + (alternative || KI18n.i18nc("@info", "Image")) + "](kwing-inline-image:" + index + ")";
                });
            value = value.replace(/!\[([^\]\r\n]{0,1024})\](?:\[([^\]\r\n]{0,512})\])?/g,
                (whole, alternative, reference) => {
                    const target = definitions[(reference || alternative).trim().toLowerCase()];
                    if (!target)
                        return alternative;
                    if (/^https?:\/\//i.test(target))
                        return "[" + alternative + "](" + target + ")";
                    if (!localImages || references.length >= 64 || /^[a-z][a-z0-9+.-]*:/i.test(target))
                        return alternative;
                    const index = references.length;
                    references.push({ path: target, alternative });
                    return "[" + (alternative || KI18n.i18nc("@info", "Image")) + "](kwing-inline-image:" + index + ")";
                });
            protectedCode.forEach((code, index) => value = value.replace("\uE000" + index + "\uE001", code));
            lines[line] = value;
        }

        // Remove malformed image markers that the bounded link parser did not
        // recognize, so Qt never receives an image resource to load itself.
        safe = lines.join("\n").replace(/!\[/g, "[");
        dialog.inlineImageReferences = references;
        return safe;
    }

    function openInlineImage(link: string): void {
        const match = /^kwing-inline-image:(\d+)$/.exec(link);
        if (match) {
            const reference = dialog.inlineImageReferences[Number(match[1])];
            if (!reference || !dialog.desktopIntegration || !dialog.inlineImageSession)
                return;
            const preview = dialog.desktopIntegration.previewInlineMarkdownImage(dialog.inlineImageSession,
                                                                                  dialog.inlineDocumentPath, reference.path);
            dialog.inlineImageSource = preview.ok ? preview.dataUrl : "";
            dialog.inlineImageAlternative = reference.alternative || KI18n.i18nc("@info", "Inline image");
            dialog.inlineImageError = preview.ok ? "" : preview.error;
            inlineImagePopup.open();
            return;
        }
        if ((link.startsWith("https://") || link.startsWith("http://")) && dialog.desktopIntegration)
            dialog.desktopIntegration.openUrl(link);
    }

    ColumnLayout {
        Layout.fillWidth: true
        spacing: Kirigami.Units.largeSpacing

        Controls.Label {
            Layout.fillWidth: true
            text: dialog.sourceIsSafe
                ? KI18n.i18nc("@info", "A read-only native view of the inline document. Local images open only when selected; remote images stay links. The terminal text stays selectable.")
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
                    onLinkActivated: link => dialog.openInlineImage(link)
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

    Controls.Popup {
        id: inlineImagePopup
        objectName: "inlineImagePopover"
        parent: Controls.Overlay.overlay
        x: Math.round((parent.width - width) / 2)
        y: Math.round((parent.height - height) / 2)
        width: Math.min(parent.width - Kirigami.Units.largeSpacing * 2, Kirigami.Units.gridUnit * 36)
        height: Math.min(parent.height - Kirigami.Units.largeSpacing * 2, Kirigami.Units.gridUnit * 34)
        modal: true
        closePolicy: Controls.Popup.CloseOnEscape | Controls.Popup.CloseOnPressOutside

        contentItem: ColumnLayout {
            Controls.Label {
                Layout.fillWidth: true
                text: dialog.inlineImageAlternative
                elide: Text.ElideRight
            }
            Image {
                objectName: "inlineImagePreview"
                Layout.fillWidth: true
                Layout.fillHeight: true
                source: dialog.inlineImageSource
                fillMode: Image.PreserveAspectFit
                asynchronous: true
                cache: false
                visible: source.length > 0
            }
            Controls.Label {
                objectName: "inlineImagePreviewError"
                Layout.fillWidth: true
                visible: dialog.inlineImageError.length > 0
                text: dialog.inlineImageError
                wrapMode: Text.WordWrap
            }
            Controls.Button {
                Layout.alignment: Qt.AlignRight
                text: KI18n.i18nc("@action:button", "Close")
                onClicked: inlineImagePopup.close()
            }
        }

        onClosed: {
            dialog.inlineImageSource = "";
            dialog.inlineImageError = "";
        }
    }

    onOpened: showSource = false
    onClosed: {
        sourceText = "";
        sourceIsMarkdown = true;
        wideMode = false;
        sourceIsSafe = false;
        previewTitle = "";
        inlineDocumentPath = "";
        inlineImageSession = null;
        inlineImageReferences = [];
    }
}
