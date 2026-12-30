// SPDX-FileCopyrightText: 2026 SnapeTech contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL

pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls as Controls
import QtQuick.Layouts
import org.kde.ki18n
import io.github.snapetech_org.kwing

Controls.Dialog {
    id: root

    objectName: "paneLayoutTemplatesDialog"
    required property AppSettings appSettings
    property TerminalTab targetTab: null
    property string message: ""
    property int selectedTemplateIndex: -1
    readonly property var templates: {
        try {
            const decoded = JSON.parse(root.appSettings.paneLayoutTemplates || "[]");
            return Array.isArray(decoded) ? decoded : [];
        } catch (error) {
            return [];
        }
    }

    parent: Controls.Overlay.overlay
    modal: true
    closePolicy: Controls.Popup.CloseOnEscape
    title: KI18n.i18nc("@title:window", "Pane Layout Templates")
    standardButtons: Controls.Dialog.NoButton
    width: Math.min(560, Math.max(380, (parent?.width ?? 560) - 48))
    height: Math.min(380, Math.max(320, (parent?.height ?? 380) - 48))

    function saveCurrentLayout(): bool {
        const name = templateName.text.trim();
        if (!root.targetTab || root.targetTab.paneCount < 2 || name.length === 0) {
            root.message = KI18n.i18nc("@info", "Choose a name and keep at least two panes open.");
            return false;
        }
        const layoutText = root.targetTab.paneLayoutTemplate();
        if (!layoutText) {
            root.message = KI18n.i18nc("@info", "The current pane layout could not be saved.");
            return false;
        }

        const entries = root.templates.slice();
        const existingIndex = entries.findIndex(entry => String(entry.name).toLowerCase() === name.toLowerCase());
        const entry = { name: name, layout: JSON.parse(layoutText) };
        if (existingIndex >= 0)
            entries[existingIndex] = entry;
        else
            entries.push(entry);
        const error = root.appSettings.savePaneLayoutTemplates(entries);
        if (error.length > 0) {
            root.message = error;
            return false;
        }

        root.message = existingIndex >= 0
            ? KI18n.i18nc("@info", "Pane layout template updated.")
            : KI18n.i18nc("@info", "Pane layout template saved.");
        return true;
    }

    function applyTemplate(entry): void {
        if (!root.targetTab || root.targetTab.paneCount !== entry.layout.paneCount) {
            root.message = KI18n.i18nc("@info", "This template needs exactly %1 panes.", entry.layout.paneCount);
            return;
        }
        if (root.targetTab.applyPaneLayoutTemplate(JSON.stringify(entry.layout))) {
            root.close();
        } else {
            root.message = KI18n.i18nc("@info", "The pane layout changed. Reopen this dialog and try again.");
        }
    }

    function removeTemplate(name: string): void {
        const entries = root.templates.filter(entry => entry.name !== name);
        const error = root.appSettings.savePaneLayoutTemplates(entries);
        root.message = error.length > 0 ? error : KI18n.i18nc("@info", "Pane layout template deleted.");
        if (error.length === 0)
            root.selectedTemplateIndex = Math.min(root.selectedTemplateIndex, entries.length - 1);
    }

    function applySelectedTemplate(): void {
        if (root.selectedTemplateIndex < 0 || root.selectedTemplateIndex >= root.templates.length) {
            return;
        }
        root.applyTemplate(root.templates[root.selectedTemplateIndex]);
    }

    ColumnLayout {
        anchors.fill: parent
        spacing: 8

        Controls.Label {
            Layout.fillWidth: true
            text: root.targetTab
                ? KI18n.i18nc("@info", "Save the current split tree for reuse with a tab that has the same number of live panes. Applying a template keeps every running shell.")
                : KI18n.i18nc("@info", "Choose a tab with at least two live panes to save or apply a layout template.")
            wrapMode: Text.WordWrap
        }

        Controls.TextField {
            id: templateName

            objectName: "paneLayoutTemplateName"
            Layout.fillWidth: true
            maximumLength: 64
            placeholderText: KI18n.i18nc("@info:placeholder", "Template name")
            Accessible.name: KI18n.i18nc("@label:textbox", "Pane layout template name")
            onAccepted: root.saveCurrentLayout()
        }

        Controls.Label {
            Layout.fillWidth: true
            text: KI18n.i18nc("@info", "Saving an existing name replaces that template.")
            wrapMode: Text.WordWrap
        }

        Controls.Label {
            Layout.fillWidth: true
            visible: root.templates.length === 0
            text: KI18n.i18nc("@info", "No saved pane layouts yet.")
        }

        RowLayout {
            Layout.fillWidth: true
            visible: root.templates.length > 0
            spacing: 8

            Controls.ComboBox {
                id: templatePicker

                objectName: "savedPaneLayoutTemplatePicker"
                Layout.fillWidth: true
                model: root.templates.map(entry => entry.name)
                currentIndex: root.selectedTemplateIndex < 0 && root.templates.length > 0 ? 0 : root.selectedTemplateIndex
                Accessible.name: KI18n.i18nc("@label", "Saved pane layouts")
                onCurrentIndexChanged: root.selectedTemplateIndex = currentIndex
            }

            Controls.Button {
                objectName: "applySavedPaneLayoutTemplate"
                text: KI18n.i18nc("@action:button", "Apply")
                enabled: root.selectedTemplateIndex >= 0 && root.selectedTemplateIndex < root.templates.length
                    && root.targetTab && root.targetTab.paneCount === root.templates[root.selectedTemplateIndex].layout.paneCount
                Accessible.description: enabled ? "" : root.selectedTemplateIndex >= 0 && root.selectedTemplateIndex < root.templates.length
                    ? KI18n.i18nc("@info:accessibility", "This template requires %1 panes.", root.templates[root.selectedTemplateIndex].layout.paneCount)
                    : KI18n.i18nc("@info:accessibility", "Choose a saved pane layout.")
                onClicked: root.applySelectedTemplate()
            }

            Controls.Button {
                objectName: "deleteSavedPaneLayoutTemplate"
                text: KI18n.i18nc("@action:button", "Delete")
                enabled: root.selectedTemplateIndex >= 0 && root.selectedTemplateIndex < root.templates.length
                Accessible.name: enabled
                    ? KI18n.i18nc("@action:button", "Delete %1 pane layout template", root.templates[root.selectedTemplateIndex].name)
                    : text
                onClicked: root.removeTemplate(root.templates[root.selectedTemplateIndex].name)
            }
        }

        Controls.Label {
            objectName: "paneLayoutTemplateMessage"
            Layout.fillWidth: true
            visible: root.message.length > 0
            text: root.message
            wrapMode: Text.WordWrap
            textFormat: Text.PlainText
            Accessible.role: Accessible.StatusBar
            Accessible.name: text
        }
    }

    footer: Controls.DialogButtonBox {
        Controls.Button {
            objectName: "closePaneLayoutTemplatesDialog"
            text: KI18n.i18nc("@action:button", "Close")
            Controls.DialogButtonBox.buttonRole: Controls.DialogButtonBox.RejectRole
        }
        Controls.Button {
            objectName: "savePaneLayoutTemplate"
            text: KI18n.i18nc("@action:button", "Save Current Layout")
            Controls.DialogButtonBox.buttonRole: Controls.DialogButtonBox.ActionRole
            enabled: root.targetTab && root.targetTab.paneCount > 1 && templateName.text.trim().length > 0
            onClicked: root.saveCurrentLayout()
        }
    }

    onOpened: {
        root.message = "";
        if (root.selectedTemplateIndex < 0 && root.templates.length > 0)
            root.selectedTemplateIndex = 0;
        templateName.forceActiveFocus();
        templateName.selectAll();
    }
}
