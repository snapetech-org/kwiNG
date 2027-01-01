// SPDX-FileCopyrightText: 2026 Eike Hein <hein@kde.org>
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL

pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls as Controls
import QtQuick.Dialogs as Dialogs
import QtQuick.Layouts
import org.kde.ki18n
import org.kde.kirigami as Kirigami
import org.kde.kirigami.forms as Forms
import io.github.snapetech_org.kwing

SettingsPage {
    id: root

    required property AppSettings appSettings
    required property PresetCatalog terminalPresets
    required property ColorSchemeModel terminalPalettes
    required property PresetEditor editor

    readonly property var presetColorSchemes: [{id: "", name: KI18n.i18nc("@item:inlistbox", "Follow application setting")}].concat(root.terminalPalettes.entries)

    function presetColorSchemeName(id: string): string {
        const entry = root.presetColorSchemes.find(item => item.id === id);
        return entry ? entry.name : id;
    }

    function interactionPolicySummary(value: int, enabledText: string, disabledText: string): string {
        return value === 1 ? enabledText : value === 0 ? disabledText : KI18n.i18nc("@info", "Application setting");
    }
    readonly property var presetFontFamilies: [{family: "", label: KI18n.i18nc("@item:inlistbox", "Follow application setting")}].concat(
        root.appSettings.fixedWidthFonts.map(family => ({family: family, label: family})))

    objectName: "presetsSettings"
    title: KI18n.i18nc("@title:window", "Presets")

    function performAction(action: string, name: string): void {
        switch (action) {
        case "select":
            root.editor.load(name);
            break;
        case "duplicate":
            root.editor.newCopy();
            openEditor();
            break;
        case "import":
            importDialog.open();
            break;
        case "export":
            transferReview.openExport(root.editor.selectedName);
            break;
        case "remove":
            removeDialog.open();
            break;
        }
    }

    function requestAction(action: string, name: string): void {
        if (root.editor.dirty) {
            unsavedDialog.pendingAction = action;
            unsavedDialog.pendingName = name;
            unsavedDialog.open();
        } else {
            performAction(action, name);
        }
    }

    function select(name: string): void {
        if (name !== root.editor.selectedName)
            requestAction("select", name);
    }

    function openEditor(): void {
        presetName.forceActiveFocus(Qt.OtherFocusReason);
    }

    function newCopy(): void {
        requestAction("duplicate", "");
    }

    function editVariable(index: int): void {
        environmentDialog.entryIndex = index;
        environmentDialog.acceptedIndex = -1;
        const entry = index < 0 ? {name: "", value: ""} : root.editor.environmentEntries[index];
        variableName.text = entry.name;
        variableValue.text = entry.value;
        environmentDialog.open();
    }

    function focusVariable(index: int): void {
        const entry = environmentRows.itemAt(index) as EnvironmentRow;

        if (entry)
            entry.focusEditor();
        else
            addVariableButton.forceActiveFocus(Qt.OtherFocusReason);
    }

    header: Kirigami.InlineMessage {
        visible: text.length > 0
        text: TextFormatting.plainTextToHtml(root.editor.errorString || root.terminalPresets.errorString)
        Accessible.role: Accessible.StatusBar
        Accessible.name: root.editor.errorString || root.terminalPresets.errorString
        onTextChanged: if (visible && this.text.length > 0) Accessible.announce(root.editor.errorString || root.terminalPresets.errorString, Accessible.Polite)
        type: Kirigami.MessageType.Error
    }

    footer: Controls.ToolBar {
        padding: 0

        contentItem: Controls.DialogButtonBox {
            id: presetButtons

            objectName: "presetEditorButtons"
            padding: Kirigami.Units.largeSpacing

            Controls.Button {
                objectName: "savePresetButton"
                text: KI18n.i18nc("@action:button", "Save")
                icon.name: "document-save"
                enabled: root.editor.dirty && root.editor.name.trim().length > 0
                Accessible.description: !root.editor.dirty
                    ? KI18n.i18nc("@info:accessibility", "There are no unsaved preset changes.")
                    : root.editor.name.trim().length === 0
                        ? KI18n.i18nc("@info:accessibility", "Enter a preset name to save these changes.")
                        : ""
                Controls.DialogButtonBox.buttonRole: Controls.DialogButtonBox.AcceptRole

                onClicked: root.editor.save()
            }

            Controls.Button {
                objectName: "resetPresetButton"
                text: KI18n.i18nc("@action:button", "Reset")
                icon.name: "edit-undo"
                enabled: root.editor.dirty
                Accessible.description: root.editor.dirty
                    ? KI18n.i18nc("@info:accessibility", "Discard the unsaved preset changes.")
                    : KI18n.i18nc("@info:accessibility", "There are no unsaved preset changes to reset.")
                Controls.DialogButtonBox.buttonRole: Controls.DialogButtonBox.ResetRole

                onClicked: root.editor.discard()
            }
        }
    }

    Forms.Form {
        Forms.FormGroup {
            title: KI18n.i18nc("@title:group", "New Sessions")

            Forms.FormEntry {
                title: KI18n.i18nc("@label:listbox", "Default preset:") + root.lockSuffix(root.appSettings.isDefaultPresetImmutable)

                contentItem: Controls.ComboBox {
                    objectName: "defaultPresetSelector"
                    enabled: !root.appSettings.isDefaultPresetImmutable
                    Accessible.description: root.lockedSettingDescription(root.appSettings.isDefaultPresetImmutable)
                    Layout.fillWidth: true
                    textRole: "label"
                    valueRole: "name"
                    model: root.terminalPresets.entries
                    currentIndex: root.terminalPresets.names.indexOf(root.terminalPresets.defaultPresetName)

                    onActivated: index => root.terminalPresets.setDefaultPreset(model[index].name)
                }
            }
        }

        Forms.FormGroup {
            title: KI18n.i18nc("@title:group", "Manage Presets")

            Forms.FormEntry {
                title: KI18n.i18nc("@label:listbox", "Preset:")

                contentItem: RowLayout {
                    Kirigami.FormData.buddyFor: presetSelector
                    spacing: Kirigami.Units.smallSpacing

                    Controls.ComboBox {
                        id: presetSelector

                        objectName: "presetSelector"
                        Layout.fillWidth: true
                        Layout.minimumWidth: 0
                        textRole: "label"
                        valueRole: "name"
                        model: root.terminalPresets.entries
                        currentIndex: root.terminalPresets.names.indexOf(root.editor.selectedName)

                        onActivated: index => {
                            root.select(model[index].name);
                            currentIndex = Qt.binding(() => root.terminalPresets.names.indexOf(root.editor.selectedName));
                        }
                    }

                    Controls.Button {
                        objectName: "editPresetButton"
                        text: KI18n.i18nc("@action:button", "Edit Preset")
                        icon.name: "document-edit"
                        display: Controls.AbstractButton.IconOnly
                        Controls.ToolTip.text: text
                        Controls.ToolTip.visible: hovered || activeFocus
                        Controls.ToolTip.delay: Kirigami.Units.toolTipDelay

                        onClicked: root.openEditor()
                    }

                    SettingsMenuButton {
                        objectName: "presetActionsButton"
                        text: KI18n.i18nc("@action:button", "More Preset Actions")

                        menu: Controls.Menu {
                            objectName: "presetActionsMenu"

                            Controls.MenuItem {
                                text: KI18n.i18nc("@action:inmenu", "Duplicate…")
                                icon.name: "edit-copy"

                                onTriggered: root.newCopy()
                            }

                            Controls.MenuItem {
                                text: KI18n.i18nc("@action:inmenu", "Import…")
                                icon.name: "document-import"

                                onTriggered: root.requestAction("import", "")
                            }

                            Controls.MenuItem {
                                text: KI18n.i18nc("@action:inmenu", "Export reviewed copy…")
                                icon.name: "document-export"
                                enabled: root.editor.selectedName !== "System Shell"
                                Accessible.description: !enabled
                                    ? KI18n.i18nc("@info:accessibility", "The built-in System Shell preset cannot be exported.")
                                    : ""
                                onTriggered: root.requestAction("export", "")
                            }

                            Controls.MenuSeparator {}

                            Controls.MenuItem {
                                text: KI18n.i18nc("@action:inmenu", "Remove")
                                icon.name: "edit-delete"
                                enabled: root.editor.canRemove
                                Accessible.description: !enabled
                                    ? KI18n.i18nc("@info:accessibility", "The selected preset cannot be removed.")
                                    : ""

                                onTriggered: root.requestAction("remove", "")
                            }
                        }
                    }
                }
            }

            Forms.FormEntry {
                title: KI18n.i18nc("@label:textbox", "Name:")

                contentItem: Controls.TextField {
                    id: presetName

                    objectName: "presetName"
                    Layout.fillWidth: true
                    maximumLength: 80
                    text: root.editor.name

                    onTextEdited: root.editor.name = text
                }
            }

            Forms.FormEntry {
                title: KI18n.i18nc("@label:textbox", "Command:")

                contentItem: Controls.TextField {
                    objectName: "presetCommand"
                    Layout.fillWidth: true
                    text: root.editor.command
                    placeholderText: KI18n.i18nc("@info:placeholder", "System shell")

                    onTextEdited: root.editor.command = text
                }
            }

            Forms.FormEntry {
                title: KI18n.i18nc("@label:textbox", "Container:")

                contentItem: Controls.TextField {
                    Layout.fillWidth: true
                    text: root.editor.container
                    placeholderText: KI18n.i18nc("@info:placeholder", "distrobox:my-container")
                    onTextEdited: root.editor.container = text
                }
            }

            Forms.FormEntry {
                contentItem: Controls.CheckBox {
                    text: KI18n.i18nc("@option:check", "Inherit the current container when opening a tab, pane or window")
                    checked: root.editor.inheritContainerContext
                    onToggled: root.editor.inheritContainerContext = checked
                }
            }

            Forms.FormEntry {
                title: KI18n.i18nc("@label:listbox", "Starting folder:")

                contentItem: Controls.ComboBox {
                    objectName: "presetDirectoryMode"
                    Layout.fillWidth: true
                    model: [KI18n.i18nc("@item:inlistbox", "Current folder"), KI18n.i18nc("@item:inlistbox", "Home folder"), KI18n.i18nc("@item:inlistbox", "Custom folder")]
                    currentIndex: root.editor.directoryMode

                    onActivated: index => root.editor.directoryMode = index
                }
            }

            Forms.FormEntry {
                title: KI18n.i18nc("@label:textbox", "Folder:")
                visible: root.editor.directoryMode === 2

                contentItem: RowLayout {
                    Kirigami.FormData.buddyFor: presetDirectory

                    Controls.TextField {
                        id: presetDirectory

                        objectName: "presetDirectory"
                        Layout.fillWidth: true
                        text: root.editor.directory

                        onTextEdited: root.editor.directory = text
                    }

                    Controls.Button {
                        icon.name: "document-open-folder"
                        text: KI18n.i18nc("@action:button", "Choose…")
                        display: Controls.AbstractButton.IconOnly
                        Controls.ToolTip.text: KI18n.i18nc("@info:tooltip", "Choose starting folder")
                        Controls.ToolTip.visible: hovered || activeFocus
                        Controls.ToolTip.delay: Kirigami.Units.toolTipDelay

                        onClicked: folderDialog.open()
                    }
                }
            }

            Forms.FormEntry {
                title: KI18n.i18nc("@label:listbox", "Terminal color scheme:")

                contentItem: Controls.ComboBox {
                    objectName: "presetColorScheme"
                    Layout.fillWidth: true
                    textRole: "name"
                    valueRole: "id"
                    model: root.presetColorSchemes
                    currentIndex: {
                        const index = root.presetColorSchemes.findIndex(entry => entry.id === root.editor.colorScheme);
                        return index;
                    }
                    onActivated: index => root.editor.colorScheme = model[index].id
                }
            }

            Forms.FormEntry {
                title: KI18n.i18nc("@label:listbox", "Light appearance scheme:")

                contentItem: Controls.ComboBox {
                    objectName: "presetLightColorScheme"
                    Layout.fillWidth: true
                    textRole: "name"
                    valueRole: "id"
                    model: root.presetColorSchemes
                    currentIndex: {
                        const index = root.presetColorSchemes.findIndex(entry => entry.id === root.editor.lightColorScheme);
                        return index >= 0 ? index : 0;
                    }
                    onActivated: index => root.editor.lightColorScheme = model[index].id
                }
            }

            Forms.FormEntry {
                title: KI18n.i18nc("@label:listbox", "Dark appearance scheme:")

                contentItem: Controls.ComboBox {
                    objectName: "presetDarkColorScheme"
                    Layout.fillWidth: true
                    textRole: "name"
                    valueRole: "id"
                    model: root.presetColorSchemes
                    currentIndex: {
                        const index = root.presetColorSchemes.findIndex(entry => entry.id === root.editor.darkColorScheme);
                        return index >= 0 ? index : 0;
                    }
                    onActivated: index => root.editor.darkColorScheme = model[index].id
                }
            }

            Forms.FormEntry {
                title: KI18n.i18nc("@label:listbox", "Terminal font:")

                contentItem: Controls.ComboBox {
                    objectName: "presetFontFamily"
                    Layout.fillWidth: true
                    textRole: "label"
                    valueRole: "family"
                    model: root.presetFontFamilies
                    currentIndex: root.presetFontFamilies.findIndex(entry => entry.family === root.editor.fontFamily)
                    onActivated: index => root.editor.fontFamily = model[index].family
                }
            }

            Forms.FormEntry {
                title: KI18n.i18nc("@label:spinbox", "Terminal font size (pt):")
                contentItem: Controls.SpinBox {
                    id: presetFontSize
                    objectName: "presetFontPointSize"
                    Layout.fillWidth: true
                    editable: true
                    from: 0
                    to: 480
                    stepSize: 5
                    value: Math.round(root.editor.fontPointSize * 10)
                    textFromValue: (value, locale) => value === 0 ? KI18n.i18nc("@item", "Application default") : Number(value / 10).toLocaleString(locale, "f", 1)
                    valueFromText: (text, locale) => text === KI18n.i18nc("@item", "Application default") ? 0 : Math.round(Number.fromLocaleString(locale, text) * 10)
                    validator: DoubleValidator { bottom: 0; top: 48; decimals: 1; notation: DoubleValidator.StandardNotation; locale: presetFontSize.locale.name }
                    onValueModified: {
                        if (value > 0 && value < 60)
                            value = 60;
                        root.editor.fontPointSize = value / 10;
                    }
                }
            }

            Forms.FormEntry {
                title: KI18n.i18nc("@label:slider", "Background opacity:")

                contentItem: ColumnLayout {
                    Controls.CheckBox {
                        id: presetOpacityOverride
                        objectName: "presetOpacityOverride"
                        text: KI18n.i18nc("@option:check", "Override the application setting")
                        checked: root.editor.backgroundOpacity >= 0
                        onToggled: root.editor.backgroundOpacity = checked ? presetOpacity.value / 100 : -1
                    }

                    RowLayout {
                        Controls.Slider {
                            id: presetOpacity
                            objectName: "presetBackgroundOpacity"
                            Layout.fillWidth: true
                            enabled: presetOpacityOverride.checked
                            from: 0
                            to: 100
                            stepSize: 1
                            value: root.editor.backgroundOpacity >= 0 ? Math.round(root.editor.backgroundOpacity * 100)
                                : Math.round(root.appSettings.backgroundOpacity * 100)
                            onMoved: root.editor.backgroundOpacity = value / 100
                        }

                        Controls.Label {
                            text: KI18n.i18nc("@label", "%1%", Math.round(presetOpacity.value))
                        }
                    }
                }
            }

            Forms.FormEntry {
                title: KI18n.i18nc("@label:listbox", "Cursor shape:")
                contentItem: Controls.ComboBox {
                    objectName: "presetCursorStyle"
                    Layout.fillWidth: true
                    textRole: "label"
                    valueRole: "value"
                    model: [
                        { label: KI18n.i18nc("@item", "Application setting"), value: "" },
                        { label: KI18n.i18nc("@item", "Block"), value: "block" },
                        { label: KI18n.i18nc("@item", "Underline"), value: "underline" },
                        { label: KI18n.i18nc("@item", "Beam"), value: "beam" }
                    ]
                    currentIndex: Math.max(0, model.findIndex(entry => entry.value === root.editor.cursorStyle))
                    onActivated: index => root.editor.cursorStyle = model[index].value
                }
            }

            Forms.FormEntry {
                title: KI18n.i18nc("@label:listbox", "Cursor blinking:")
                contentItem: Controls.ComboBox {
                    objectName: "presetCursorBlinking"
                    Layout.fillWidth: true
                    textRole: "label"
                    valueRole: "value"
                    model: [
                        { label: KI18n.i18nc("@item", "Application setting"), value: -1 },
                        { label: KI18n.i18nc("@item", "On"), value: 1 },
                        { label: KI18n.i18nc("@item", "Off"), value: 0 }
                    ]
                    currentIndex: Math.max(0, model.findIndex(entry => entry.value === root.editor.cursorBlinking))
                    onActivated: index => root.editor.cursorBlinking = model[index].value
                }
            }

            Forms.FormEntry {
                title: KI18n.i18nc("@label:listbox", "Application title changes:")
                contentItem: Controls.ComboBox {
                    objectName: "presetApplicationTitleChanges"
                    Layout.fillWidth: true
                    textRole: "label"
                    valueRole: "value"
                    model: [
                        { label: KI18n.i18nc("@item", "Application default"), value: -1 },
                        { label: KI18n.i18nc("@item", "Allow"), value: 1 },
                        { label: KI18n.i18nc("@item", "Ignore"), value: 0 }
                    ]
                    currentIndex: Math.max(0, model.findIndex(entry => entry.value === root.editor.applicationTitleChanges))
                    onActivated: index => root.editor.applicationTitleChanges = model[index].value
                }
            }

            Forms.FormEntry {
                title: KI18n.i18nc("@label:listbox", "Report window title to applications:")
                contentItem: Controls.ComboBox {
                    objectName: "presetTitleReporting"
                    Layout.fillWidth: true
                    textRole: "label"
                    valueRole: "value"
                    model: [
                        { label: KI18n.i18nc("@item", "Default (disabled)"), value: -1 },
                        { label: KI18n.i18nc("@item", "Allow reports"), value: 1 },
                        { label: KI18n.i18nc("@item", "Suppress reports"), value: 0 }
                    ]
                    currentIndex: Math.max(0, model.findIndex(entry => entry.value === root.editor.titleReporting))
                    onActivated: index => root.editor.titleReporting = model[index].value
                }
            }

            Forms.FormEntry {
                title: KI18n.i18nc("@label:listbox", "Application mouse reporting:")
                contentItem: Controls.ComboBox {
                    objectName: "presetMouseReporting"
                    Layout.fillWidth: true
                    textRole: "label"
                    valueRole: "value"
                    model: [
                        { label: KI18n.i18nc("@item", "Application default"), value: -1 },
                        { label: KI18n.i18nc("@item", "Allow"), value: 1 },
                        { label: KI18n.i18nc("@item", "Suppress"), value: 0 }
                    ]
                    currentIndex: Math.max(0, model.findIndex(entry => entry.value === root.editor.mouseReporting))
                    onActivated: index => root.editor.mouseReporting = model[index].value
                }
            }

            Forms.FormEntry {
                title: KI18n.i18nc("@label:listbox", "Mouse wheel reports:")
                contentItem: Controls.ComboBox {
                    objectName: "presetMouseWheelReporting"
                    Layout.fillWidth: true
                    textRole: "label"
                    valueRole: "value"
                    model: [
                        { label: KI18n.i18nc("@item", "Application default"), value: -1 },
                        { label: KI18n.i18nc("@item", "Allow"), value: 1 },
                        { label: KI18n.i18nc("@item", "Suppress"), value: 0 }
                    ]
                    currentIndex: Math.max(0, model.findIndex(entry => entry.value === root.editor.mouseWheelReporting))
                    onActivated: index => root.editor.mouseWheelReporting = model[index].value
                }
            }

            Forms.FormEntry {
                title: KI18n.i18nc("@label:listbox", "Mouse clicks and drags:")
                contentItem: Controls.ComboBox {
                    objectName: "presetMouseClickReporting"
                    Layout.fillWidth: true
                    textRole: "label"
                    valueRole: "value"
                    model: [
                        { label: KI18n.i18nc("@item", "Application default"), value: -1 },
                        { label: KI18n.i18nc("@item", "Allow"), value: 1 },
                        { label: KI18n.i18nc("@item", "Suppress"), value: 0 }
                    ]
                    currentIndex: Math.max(0, model.findIndex(entry => entry.value === root.editor.mouseClickReporting))
                    onActivated: index => root.editor.mouseClickReporting = model[index].value
                }
            }

            Forms.FormEntry {
                title: KI18n.i18nc("@label:listbox", "Mouse reporting screen:")
                contentItem: Controls.ComboBox {
                    objectName: "presetMouseAlternateScreenOnly"
                    Layout.fillWidth: true
                    textRole: "label"
                    valueRole: "value"
                    model: [
                        { label: KI18n.i18nc("@item", "Application default"), value: -1 },
                        { label: KI18n.i18nc("@item", "Any screen"), value: 0 },
                        { label: KI18n.i18nc("@item", "Alternate screen only"), value: 1 }
                    ]
                    currentIndex: Math.max(0, model.findIndex(entry => entry.value === root.editor.mouseAlternateScreenOnly))
                    onActivated: index => root.editor.mouseAlternateScreenOnly = model[index].value
                }
            }

            Forms.FormEntry {
                title: KI18n.i18nc("@label:listbox", "Application alternate scrolling:")
                contentItem: Controls.ComboBox {
                    objectName: "presetAlternateScroll"
                    Layout.fillWidth: true
                    textRole: "label"
                    valueRole: "value"
                    model: [
                        { label: KI18n.i18nc("@item", "Application default"), value: -1 },
                        { label: KI18n.i18nc("@item", "Allow"), value: 1 },
                        { label: KI18n.i18nc("@item", "Suppress"), value: 0 }
                    ]
                    currentIndex: Math.max(0, model.findIndex(entry => entry.value === root.editor.alternateScroll))
                    onActivated: index => root.editor.alternateScroll = model[index].value
                }
            }

            Forms.FormEntry {
                title: KI18n.i18nc("@label:listbox", "Automatic alternate scrolling:")
                contentItem: Controls.ComboBox {
                    objectName: "presetAutomaticAlternateScroll"
                    Layout.fillWidth: true
                    textRole: "label"
                    valueRole: "value"
                    model: [
                        { label: KI18n.i18nc("@item", "Off"), value: -1 },
                        { label: KI18n.i18nc("@item", "On in alternate-screen apps"), value: 1 }
                    ]
                    currentIndex: Math.max(0, model.findIndex(entry => entry.value === root.editor.automaticAlternateScroll))
                    onActivated: index => root.editor.automaticAlternateScroll = model[index].value
                }
            }

            Forms.FormEntry {
                title: KI18n.i18nc("@label:listbox", "Alternate scroll directions:")
                contentItem: Controls.ComboBox {
                    objectName: "presetAlternateScrollVerticalOnly"
                    Layout.fillWidth: true
                    textRole: "label"
                    valueRole: "value"
                    model: [
                        { label: KI18n.i18nc("@item", "Vertical only"), value: -1 },
                        { label: KI18n.i18nc("@item", "Vertical and horizontal"), value: 0 }
                    ]
                    currentIndex: Math.max(0, model.findIndex(entry => entry.value === root.editor.restrictAlternateScrollToVertical))
                    onActivated: index => root.editor.restrictAlternateScrollToVertical = model[index].value
                }
            }

            Forms.FormEntry {
                title: KI18n.i18nc("@label:listbox", "Drag selection in alternate-screen apps:")
                contentItem: Controls.ComboBox {
                    objectName: "presetDisableAlternateScreenDragAutoscroll"
                    Layout.fillWidth: true
                    textRole: "label"
                    valueRole: "value"
                    model: [
                        { label: KI18n.i18nc("@item", "Application default"), value: -1 },
                        { label: KI18n.i18nc("@item", "Allow edge autoscroll"), value: 0 },
                        { label: KI18n.i18nc("@item", "Disable edge autoscroll"), value: 1 }
                    ]
                    currentIndex: Math.max(0, model.findIndex(entry => entry.value === root.editor.disableAlternateScreenDragAutoscroll))
                    onActivated: index => root.editor.disableAlternateScreenDragAutoscroll = model[index].value
                }
            }

            Forms.FormEntry {
                title: KI18n.i18nc("@label:listbox", "Scrollbar visibility:")
                contentItem: Controls.ComboBox {
                    objectName: "presetShowScrollbar"
                    Layout.fillWidth: true
                    textRole: "label"
                    valueRole: "value"
                    model: [
                        { label: KI18n.i18nc("@item", "Application setting"), value: -1 },
                        { label: KI18n.i18nc("@item", "Show"), value: 1 },
                        { label: KI18n.i18nc("@item", "Hide"), value: 0 }
                    ]
                    currentIndex: Math.max(0, model.findIndex(entry => entry.value === root.editor.showScrollbar))
                    onActivated: index => root.editor.showScrollbar = model[index].value
                }
            }

            Forms.FormEntry {
                title: KI18n.i18nc("@label:listbox", "Scrollbar auto-hide:")
                contentItem: Controls.ComboBox {
                    objectName: "presetAutoHideScrollbar"
                    Layout.fillWidth: true
                    textRole: "label"
                    valueRole: "value"
                    model: [
                        { label: KI18n.i18nc("@item", "Application setting"), value: -1 },
                        { label: KI18n.i18nc("@item", "Auto-hide"), value: 1 },
                        { label: KI18n.i18nc("@item", "Always show"), value: 0 }
                    ]
                    currentIndex: Math.max(0, model.findIndex(entry => entry.value === root.editor.autoHideScrollbar))
                    onActivated: index => root.editor.autoHideScrollbar = model[index].value
                }
            }

            Forms.FormEntry {
                title: KI18n.i18nc("@label:listbox", "Visual bell:")
                contentItem: Controls.ComboBox {
                    objectName: "presetVisualBell"
                    Layout.fillWidth: true
                    textRole: "label"
                    valueRole: "value"
                    model: [
                        { label: KI18n.i18nc("@item", "Application setting"), value: -1 },
                        { label: KI18n.i18nc("@item", "On"), value: 1 },
                        { label: KI18n.i18nc("@item", "Off"), value: 0 }
                    ]
                    currentIndex: Math.max(0, model.findIndex(entry => entry.value === root.editor.visualBell))
                    onActivated: index => root.editor.visualBell = model[index].value
                }
            }

            Forms.FormEntry {
                title: KI18n.i18nc("@label:listbox", "Bold text font:")
                contentItem: Controls.ComboBox {
                    objectName: "presetBoldFont"
                    Layout.fillWidth: true
                    textRole: "label"
                    valueRole: "value"
                    model: [
                        { label: KI18n.i18nc("@item", "Application setting"), value: -1 },
                        { label: KI18n.i18nc("@item", "Use bold font"), value: 1 },
                        { label: KI18n.i18nc("@item", "Use regular font"), value: 0 }
                    ]
                    currentIndex: Math.max(0, model.findIndex(entry => entry.value === root.editor.boldFont))
                    onActivated: index => root.editor.boldFont = model[index].value
                }
            }

            Forms.FormEntry {
                title: KI18n.i18nc("@label:listbox", "Bright colors for bold text:")
                contentItem: Controls.ComboBox {
                    objectName: "presetBoldBrightColors"
                    Layout.fillWidth: true
                    textRole: "label"
                    valueRole: "value"
                    model: [
                        { label: KI18n.i18nc("@item", "Application setting"), value: -1 },
                        { label: KI18n.i18nc("@item", "Use bright colors"), value: 1 },
                        { label: KI18n.i18nc("@item", "Use normal colors"), value: 0 }
                    ]
                    currentIndex: Math.max(0, model.findIndex(entry => entry.value === root.editor.boldBrightColors))
                    onActivated: index => root.editor.boldBrightColors = model[index].value
                }
            }

            Forms.FormEntry {
                title: KI18n.i18nc("@label:listbox", "Sixel images:")
                contentItem: Controls.ComboBox {
                    objectName: "presetSixelScrollsRight"
                    Layout.fillWidth: true
                    textRole: "label"
                    valueRole: "value"
                    model: [
                        { label: KI18n.i18nc("@item", "Application setting"), value: -1 },
                        { label: KI18n.i18nc("@item", "Advance cursor to the right"), value: 1 },
                        { label: KI18n.i18nc("@item", "Keep cursor in place"), value: 0 }
                    ]
                    currentIndex: Math.max(0, model.findIndex(entry => entry.value === root.editor.sixelScrollsRight))
                    onActivated: index => root.editor.sixelScrollsRight = model[index].value
                }
            }

            Forms.FormEntry {
                title: KI18n.i18nc("@label:listbox", "Multiline paste confirmation:")
                contentItem: Controls.ComboBox {
                    objectName: "presetConfirmMultilinePaste"
                    Layout.fillWidth: true
                    textRole: "label"
                    valueRole: "value"
                    model: [
                        { label: KI18n.i18nc("@item", "Application setting"), value: -1 },
                        { label: KI18n.i18nc("@item", "Confirm"), value: 1 },
                        { label: KI18n.i18nc("@item", "Do not confirm"), value: 0 }
                    ]
                    currentIndex: Math.max(0, model.findIndex(entry => entry.value === root.editor.confirmMultilinePaste))
                    onActivated: index => root.editor.confirmMultilinePaste = model[index].value
                }
            }

            Forms.FormEntry {
                title: KI18n.i18nc("@label:listbox", "Control code paste confirmation:")
                contentItem: Controls.ComboBox {
                    objectName: "presetConfirmControlCodePaste"
                    Layout.fillWidth: true
                    textRole: "label"
                    valueRole: "value"
                    model: [
                        { label: KI18n.i18nc("@item", "Application setting"), value: -1 },
                        { label: KI18n.i18nc("@item", "Confirm"), value: 1 },
                        { label: KI18n.i18nc("@item", "Do not confirm"), value: 0 }
                    ]
                    currentIndex: Math.max(0, model.findIndex(entry => entry.value === root.editor.confirmControlCodePaste))
                    onActivated: index => root.editor.confirmControlCodePaste = model[index].value
                }
            }

            Forms.FormEntry {
                title: KI18n.i18nc("@label:listbox", "Large paste confirmation:")
                contentItem: Controls.ComboBox {
                    objectName: "presetConfirmLargePaste"
                    Layout.fillWidth: true
                    textRole: "label"
                    valueRole: "value"
                    model: [
                        { label: KI18n.i18nc("@item", "Application setting"), value: -1 },
                        { label: KI18n.i18nc("@item", "Confirm"), value: 1 },
                        { label: KI18n.i18nc("@item", "Do not confirm"), value: 0 }
                    ]
                    currentIndex: Math.max(0, model.findIndex(entry => entry.value === root.editor.confirmLargePaste))
                    onActivated: index => root.editor.confirmLargePaste = model[index].value
                }
            }

            Forms.FormEntry {
                title: KI18n.i18nc("@label:listbox", "Copy on selection:")
                contentItem: Controls.ComboBox {
                    objectName: "presetCopyOnSelect"
                    Layout.fillWidth: true
                    textRole: "label"
                    valueRole: "value"
                    model: [
                        { label: KI18n.i18nc("@item", "Application setting"), value: -1 },
                        { label: KI18n.i18nc("@item", "Copy selection"), value: 1 },
                        { label: KI18n.i18nc("@item", "Do not copy"), value: 0 }
                    ]
                    currentIndex: Math.max(0, model.findIndex(entry => entry.value === root.editor.copyOnSelect))
                    onActivated: index => root.editor.copyOnSelect = model[index].value
                }
            }

            Forms.FormEntry {
                title: KI18n.i18nc("@label:listbox", "Open links:")
                contentItem: Controls.ComboBox {
                    objectName: "presetRequireCtrlForLinks"
                    Layout.fillWidth: true
                    textRole: "label"
                    valueRole: "value"
                    model: [
                        { label: KI18n.i18nc("@item", "Application setting"), value: -1 },
                        { label: KI18n.i18nc("@item", "Require Ctrl-click"), value: 1 },
                        { label: KI18n.i18nc("@item", "Open on click"), value: 0 }
                    ]
                    currentIndex: Math.max(0, model.findIndex(entry => entry.value === root.editor.requireCtrlForLinks))
                    onActivated: index => root.editor.requireCtrlForLinks = model[index].value
                }
            }

            Forms.FormEntry {
                title: KI18n.i18nc("@label:listbox", "Application-controlled bracketed paste:")
                contentItem: Controls.ComboBox {
                    objectName: "presetAllowBracketedPaste"
                    Layout.fillWidth: true
                    textRole: "label"
                    valueRole: "value"
                    model: [
                        { label: KI18n.i18nc("@item", "Follow application mode"), value: -1 },
                        { label: KI18n.i18nc("@item", "Allow bracketed paste"), value: 1 },
                        { label: KI18n.i18nc("@item", "Disable bracketed paste"), value: 0 }
                    ]
                    currentIndex: Math.max(0, model.findIndex(entry => entry.value === root.editor.allowBracketedPaste))
                    onActivated: index => root.editor.allowBracketedPaste = model[index].value
                }
            }

            Forms.FormEntry {
                title: KI18n.i18nc("@label:listbox", "Terminal clipboard writes:")
                contentItem: Controls.ComboBox {
                    objectName: "presetAllowTerminalClipboardWrites"
                    Layout.fillWidth: true
                    textRole: "label"
                    valueRole: "value"
                    model: [
                        { label: KI18n.i18nc("@item", "Application default"), value: -1 },
                        { label: KI18n.i18nc("@item", "Allow terminal writes"), value: 1 },
                        { label: KI18n.i18nc("@item", "Deny terminal writes"), value: 0 }
                    ]
                    currentIndex: Math.max(0, model.findIndex(entry => entry.value === root.editor.allowTerminalClipboardWrites))
                    onActivated: index => root.editor.allowTerminalClipboardWrites = model[index].value
                }
            }

            Forms.FormEntry {
                title: KI18n.i18nc("@label:listbox", "Terminal clipboard reads:")
                contentItem: Controls.ComboBox {
                    objectName: "presetAllowTerminalClipboardReads"
                    Layout.fillWidth: true
                    textRole: "label"
                    valueRole: "value"
                    model: [
                        { label: KI18n.i18nc("@item", "Ask before reading"), value: -1 },
                        { label: KI18n.i18nc("@item", "Allow terminal reads"), value: 1 },
                        { label: KI18n.i18nc("@item", "Deny terminal reads"), value: 0 }
                    ]
                    currentIndex: Math.max(0, model.findIndex(entry => entry.value === root.editor.allowTerminalClipboardReads))
                    onActivated: index => root.editor.allowTerminalClipboardReads = model[index].value
                }
            }

            Forms.FormEntry {
                title: KI18n.i18nc("@label:listbox", "Terminal primary-selection reads:")
                contentItem: Controls.ComboBox {
                    objectName: "presetAllowTerminalPrimaryReads"
                    Layout.fillWidth: true
                    textRole: "label"
                    valueRole: "value"
                    model: [
                        { label: KI18n.i18nc("@item", "Ask before reading"), value: -1 },
                        { label: KI18n.i18nc("@item", "Allow primary reads"), value: 1 },
                        { label: KI18n.i18nc("@item", "Deny primary reads"), value: 0 }
                    ]
                    currentIndex: Math.max(0, model.findIndex(entry => entry.value === root.editor.allowTerminalPrimaryReads))
                    onActivated: index => root.editor.allowTerminalPrimaryReads = model[index].value
                }
            }

            Forms.FormEntry {
                title: KI18n.i18nc("@label:listbox", "Scrollback retention:")
                contentItem: ColumnLayout {
                    Controls.ComboBox {
                        id: presetScrollbackMode
                        objectName: "presetScrollbackMode"
                        Layout.fillWidth: true
                        textRole: "label"
                        valueRole: "value"
                        model: [
                            { label: KI18n.i18nc("@item", "Application setting"), value: -2 },
                            { label: KI18n.i18nc("@item", "Disabled"), value: 0 },
                            { label: KI18n.i18nc("@item", "Unlimited"), value: -1 },
                            { label: KI18n.i18nc("@item", "Limited"), value: 1 }
                        ]
                        currentIndex: root.editor.scrollbackLines > 0 ? 3 : Math.max(0, model.findIndex(entry => entry.value === root.editor.scrollbackLines))
                        onActivated: index => {
                            if (index === 3)
                                root.editor.scrollbackLines = root.editor.scrollbackLines > 0 ? root.editor.scrollbackLines
                                    : root.appSettings.scrollbackLines > 0 ? root.appSettings.scrollbackLines : 10000;
                            else
                                root.editor.scrollbackLines = model[index].value;
                        }
                    }
                    Controls.SpinBox {
                        id: presetScrollbackLines
                        objectName: "presetScrollbackLines"
                        Layout.fillWidth: true
                        visible: root.editor.scrollbackLines > 0
                        editable: true
                        from: 1
                        to: 100000
                        stepSize: 1000
                        value: root.editor.scrollbackLines > 0 ? root.editor.scrollbackLines : 10000
                        Accessible.name: KI18n.i18nc("@label:spinbox", "Retained lines")
                        onValueModified: root.editor.scrollbackLines = value
                    }
                }
            }

            Controls.Label {
                Layout.fillWidth: true
                text: KI18n.i18nc("@info", "Leave appearance, mouse reporting, interaction, application title and scrollback settings at their application defaults to inherit. Presets can separately allow or suppress mouse tracking, wheel events, clicks and drags, and alternate scrolling. They can auto-enable alternate scrolling in full-screen apps, allow horizontal arrow keys, disable edge autoscroll while selecting in the alternate screen, and set scrollbar, bell, bold text, Sixel, paste framing, terminal clipboard writes, copy and link behavior. Output Watch per-pane settings take precedence where available. Privilege-boundary panes always require multiline paste confirmation. Scrollback can be disabled, unlimited, or capped at 100,000 lines. Font sizes are 6–48 pt, or 0 to follow the application. Missing fonts or color schemes use platform fallback.")
                wrapMode: Text.WordWrap
            }

            Forms.FormEntry {
                title: KI18n.i18nc("@label", "Environment:")

                contentItem: ColumnLayout {
                    Controls.Label {
                        Layout.fillWidth: true
                        visible: root.editor.environmentEntries.length === 0
                        text: KI18n.i18nc("@info", "No additional variables.")
                        wrapMode: Text.Wrap
                    }

                    Repeater {
                        id: environmentRows

                        model: root.editor.environmentEntries

                        delegate: EnvironmentRow {}

                        component EnvironmentRow: RowLayout {
                            id: variableEntry

                            required property int index
                            required property var modelData

                            function focusEditor(): void {
                                editVariableButton.forceActiveFocus(Qt.OtherFocusReason);
                            }

                            Layout.fillWidth: true

                            Controls.Label {
                                Layout.fillWidth: true
                                Layout.minimumWidth: 0
                                Layout.preferredWidth: Kirigami.Units.gridUnit * 8
                                text: variableEntry.modelData.name
                                textFormat: Text.PlainText
                                font.bold: true
                                elide: Text.ElideRight
                            }

                            Controls.Label {
                                Layout.fillWidth: true
                                Layout.minimumWidth: 0
                                Layout.preferredWidth: Kirigami.Units.gridUnit * 12
                                text: variableEntry.modelData.value || KI18n.i18nc("@item environment variable value", "(empty)")
                                elide: Text.ElideRight
                                textFormat: Text.PlainText
                            }

                            Controls.ToolButton {
                                id: editVariableButton

                                objectName: "editEnvironmentVariable" + variableEntry.index
                                text: KI18n.i18nc("@action:button", "Edit %1", variableEntry.modelData.name)
                                icon.name: "document-edit"
                                display: Controls.AbstractButton.IconOnly
                                Controls.ToolTip.text: text
                                Controls.ToolTip.visible: hovered || activeFocus
                                Controls.ToolTip.delay: Kirigami.Units.toolTipDelay

                                onClicked: root.editVariable(variableEntry.index)
                            }

                            Controls.ToolButton {
                                objectName: "removeEnvironmentVariable" + variableEntry.index
                                text: KI18n.i18nc("@action:button", "Remove %1", variableEntry.modelData.name)
                                icon.name: "list-remove"
                                display: Controls.AbstractButton.IconOnly
                                Controls.ToolTip.text: text
                                Controls.ToolTip.visible: hovered || activeFocus
                                Controls.ToolTip.delay: Kirigami.Units.toolTipDelay

                                onClicked: {
                                    const row = variableEntry.index;
                                    root.editor.removeEnvironmentVariable(row);
                                    root.focusVariable(Math.min(row, environmentRows.count - 1));
                                }
                            }
                        }
                    }

                    Controls.Button {
                        id: addVariableButton

                        objectName: "addEnvironmentVariable"
                        text: KI18n.i18nc("@action:button", "Add Variable…")
                        icon.name: "list-add"

                        onClicked: root.editVariable(-1)
                    }
                }
            }
        }
    }

    Kirigami.PromptDialog {
        id: unsavedDialog

        objectName: "unsavedPresetDialog"
        parent: Controls.Overlay.overlay
        title: KI18n.i18nc("@title:window", "Unsaved Preset Changes")
        subtitle: KI18n.i18nc("@info", "Save changes before continuing?")
        dialogType: Kirigami.PromptDialog.Warning
        preferredWidth: Kirigami.Units.gridUnit * 24
        standardButtons: Controls.Dialog.Save | Controls.Dialog.Discard | Controls.Dialog.Cancel
        closePolicy: Controls.Popup.CloseOnEscape
        focus: true

        property string pendingAction
        property string pendingName

        onAccepted: {
            if (root.editor.save())
                root.performAction(pendingAction, pendingName);
        }

        onDiscarded: {
            close();
            root.editor.discard();
            root.performAction(pendingAction, pendingName);
        }

        onOpened: standardButton(Controls.Dialog.Cancel).forceActiveFocus(Qt.PopupFocusReason)
    }

    Kirigami.PromptDialog {
        id: environmentDialog

        objectName: "environmentVariableDialog"
        parent: Controls.Overlay.overlay
        title: entryIndex < 0 ? KI18n.i18nc("@title:window", "Add Environment Variable") : KI18n.i18nc("@title:window", "Edit Environment Variable")
        preferredWidth: Kirigami.Units.gridUnit * 24
        closePolicy: Controls.Popup.CloseOnEscape
        focus: true

        footer: PromptDialogFooter {
            onRejected: environmentDialog.reject()

            action: Kirigami.Action {
                objectName: "saveEnvironmentVariableAction"
                text: environmentDialog.entryIndex < 0 ? KI18n.i18nc("@action:button", "Add") : KI18n.i18nc("@action:button", "Save")
                icon.name: environmentDialog.entryIndex < 0 ? "list-add" : "document-save"
                enabled: environmentDialog.inputError.length === 0

                onTriggered: environmentDialog.saveVariable()
            }
        }

        property int entryIndex: -1
        property int acceptedIndex: -1
        readonly property string inputError: root.editor.environmentVariableError(entryIndex, variableName.text, variableValue.text)

        function saveVariable(): void {
            const row = entryIndex < 0 ? root.editor.environmentEntries.length : entryIndex;

            if (inputError.length === 0 && root.editor.setEnvironmentVariable(entryIndex, variableName.text, variableValue.text)) {
                acceptedIndex = row;
                accept();
            }
        }

        ColumnLayout {
            Kirigami.FormLayout {
                Layout.fillWidth: true

                Controls.TextField {
                    id: variableName

                    objectName: "environmentVariableName"
                    Kirigami.FormData.label: KI18n.i18nc("@label:textbox environment variable name", "Name:")
                    Layout.fillWidth: true
                    maximumLength: 65536

                    onAccepted: variableValue.forceActiveFocus(Qt.TabFocusReason)
                }

                Controls.TextField {
                    id: variableValue

                    objectName: "environmentVariableValue"
                    Kirigami.FormData.label: KI18n.i18nc("@label:textbox environment variable value", "Value:")
                    Layout.fillWidth: true
                    maximumLength: 65536

                    onAccepted: environmentDialog.saveVariable()
                }
            }

            Kirigami.InlineMessage {
                Layout.fillWidth: true
                visible: variableName.text.length > 0 && text.length > 0
                text: TextFormatting.plainTextToHtml(environmentDialog.inputError)
                type: Kirigami.MessageType.Error
            }
        }

        onOpened: variableName.forceActiveFocus(Qt.PopupFocusReason)
        onClosed: {
            if (acceptedIndex >= 0)
                root.focusVariable(acceptedIndex);
        }
    }

    Kirigami.PromptDialog {
        id: removeDialog

        objectName: "removePresetDialog"
        parent: Controls.Overlay.overlay
        title: KI18n.i18nc("@title:window", "Remove Preset")
        dialogType: Kirigami.PromptDialog.Warning
        preferredWidth: Kirigami.Units.gridUnit * 24
        closePolicy: Controls.Popup.CloseOnEscape
        focus: true

        footer: PromptDialogFooter {
            id: removeDialogFooter

            actionRole: Controls.DialogButtonBox.DestructiveRole
            onRejected: removeDialog.reject()

            action: Kirigami.Action {
                objectName: "removePresetAction"
                text: KI18n.i18nc("@action:button", "Remove")
                icon.name: "edit-delete"

                onTriggered: {
                    if (root.editor.removeCurrent())
                        removeDialog.accept();
                }
            }
        }

        ColumnLayout {
            Controls.Label {
                Layout.fillWidth: true
                text: root.editor.selectedName === root.terminalPresets.defaultPresetName
                    ? KI18n.i18nc("@info", "Remove preset “%1”? New sessions will use System Shell.", root.editor.selectedName)
                    : KI18n.i18nc("@info", "Remove preset “%1”?", root.editor.selectedName)
                textFormat: Text.PlainText
                wrapMode: Text.Wrap
            }

            Kirigami.InlineMessage {
                Layout.fillWidth: true
                visible: text.length > 0
                text: TextFormatting.plainTextToHtml(root.editor.errorString)
                Accessible.role: Accessible.StatusBar
                Accessible.name: root.editor.errorString
                onTextChanged: if (visible && this.text.length > 0) Accessible.announce(root.editor.errorString, Accessible.Polite)
                type: Kirigami.MessageType.Error
            }
        }

        onOpened: removeDialogFooter.focusCancel()
    }

    Dialogs.FileDialog {
        id: importDialog

        title: KI18n.i18nc("@title:window", "Import Terminal Preset")
        nameFilters: [KI18n.i18nc("@item:inlistbox", "kwiNG Launch Presets (*.preset *.kwipreset.json *.json)")]

        onAccepted: transferReview.openImport(selectedFile)
    }

    Dialogs.FileDialog {
        id: exportDialog
        title: KI18n.i18nc("@title:window", "Export Reviewed Terminal Preset")
        fileMode: Dialogs.FileDialog.SaveFile
        defaultSuffix: "kwipreset.json"
        nameFilters: [KI18n.i18nc("@item:inlistbox", "Portable kwiNG Preset (*.kwipreset.json)")]
        onAccepted: {
            if (root.terminalPresets.exportPreset(transferReview.sourceName, selectedFile, transferReview.exportRevision,
                                                 includeCommand.checked, includeDirectory.checked, includeContainer.checked, includeAppearance.checked))
                transferReview.close();
            else transferReview.message = root.terminalPresets.errorString;
        }
    }

    Controls.Dialog {
        id: transferReview
        objectName: "presetTransferReview"
        parent: Controls.Overlay.overlay
        anchors.centerIn: parent
        modal: true
        width: Math.min(parent.width - Kirigami.Units.largeSpacing * 2, Kirigami.Units.gridUnit * 35)
        height: Math.min(parent.height - Kirigami.Units.largeSpacing * 2, Kirigami.Units.gridUnit * 29)
        property bool importing: true
        property url sourceFile
        property string sourceName: ""
        property string exportRevision: ""
        property var review: ({valid: false, command: []})
        property string message: ""
        focus: true
        closePolicy: Controls.Popup.CloseOnEscape
        title: importing ? KI18n.i18nc("@title:window", "Review Preset Import") : KI18n.i18nc("@title:window", "Review Preset Export")
        function resetChoices(): void {
            includeCommand.checked = false;
            includeDirectory.checked = false;
            includeContainer.checked = false;
            includeAppearance.checked = false;
            message = "";
        }
        function openImport(file: url): void {
            importing = true;
            sourceFile = file;
            review = root.terminalPresets.reviewPresetImport(file);
            resetChoices();
            nameField.text = review.name ?? "";
            open();
        }
        function openExport(name: string): void {
            importing = false;
            sourceName = name;
            review = root.terminalPresets.reviewPresetExport(name, true, true, true, true);
            resetChoices();
            nameField.text = name;
            open();
        }
        function commit(): void {
            if (!review.valid) return;
            if (importing) {
                if (root.terminalPresets.importReviewedPreset(sourceFile, review.revision, nameField.text.trim(),
                    includeCommand.checked, includeDirectory.checked, includeContainer.checked, includeAppearance.checked)) {
                    root.editor.load(nameField.text.trim());
                    close();
                } else message = root.terminalPresets.errorString;
            } else {
                const plan = root.terminalPresets.reviewPresetExport(sourceName, includeCommand.checked, includeDirectory.checked,
                    includeContainer.checked, includeAppearance.checked);
                if (!plan.valid) { message = KI18n.i18nc("@info", "The preset is no longer available."); return; }
                const current = root.terminalPresets.reviewPresetExport(sourceName, true, true, true, true);
                if (current.revision !== review.revision) {
                    review = current;
                    resetChoices();
                    message = KI18n.i18nc("@info", "The source changed. Review all fields again.");
                    return;
                }
                exportRevision = plan.revision;
                exportDialog.open();
            }
        }
        onClosed: {
            sourceName = "";
            sourceFile = "";
            review = ({valid: false, command: []});
            exportRevision = "";
            nameField.clear();
            resetChoices();
        }
        onOpened: {
            if (importing || !includeCommand.enabled)
                nameField.forceActiveFocus(Qt.PopupFocusReason);
            else
                includeCommand.forceActiveFocus(Qt.PopupFocusReason);
        }
        contentItem: Controls.ScrollView {
            id: reviewScroll
            contentWidth: availableWidth
            ColumnLayout {
                width: reviewScroll.availableWidth
                Controls.Label {
                    Layout.fillWidth: true
                    text: transferReview.importing
                        ? KI18n.i18nc("@info", "Import creates a new preset, never launches it or changes the default. By default only its name is kept. Include executable, context, or appearance fields only after reviewing them.")
                        : KI18n.i18nc("@info", "Export a portable copy. By default only the name is included. Commands and paths can contain secrets; share them only deliberately.")
                    wrapMode: Text.WordWrap
                }
                Controls.Label {
                    Layout.fillWidth: true
                    visible: !transferReview.review.valid
                    text: KI18n.i18nc("@info", "Cannot read this preset file.")
                    color: Kirigami.Theme.negativeTextColor
                    wrapMode: Text.WordWrap
                }
                Controls.TextField {
                    id: nameField
                    Layout.fillWidth: true
                    readOnly: !transferReview.importing
                    placeholderText: KI18n.i18nc("@info:placeholder", "Unique preset name")
                    Accessible.name: placeholderText
                    Accessible.description: readOnly
                        ? KI18n.i18nc("@info:accessibility", "The exported preset name is read-only.")
                        : KI18n.i18nc("@info:accessibility", "Choose a unique name for the imported preset.")
                    maximumLength: 80
                }
                Controls.Label {
                    Layout.fillWidth: true
                    visible: transferReview.importing && root.terminalPresets.names.includes(nameField.text.trim())
                    text: KI18n.i18nc("@info", "This name already exists. Choose another name; no replacement is allowed.")
                    color: Kirigami.Theme.negativeTextColor
                    wrapMode: Text.WordWrap
                }
                Controls.CheckBox {
                    id: includeCommand
                    text: KI18n.i18nc("@option:check", "Include executable and arguments")
                    enabled: transferReview.review.valid && (transferReview.review.command?.length ?? 0) > 0
                    Accessible.description: !transferReview.review.valid
                        ? KI18n.i18nc("@info:accessibility", "The source preset could not be read.")
                        : !enabled
                            ? KI18n.i18nc("@info:accessibility", "This preset has no executable or arguments to include.")
                            : KI18n.i18nc("@info:accessibility", "Review the command before including it. It may contain sensitive information.")
                }
                WorkspaceTextArea {
                    Layout.fillWidth: true
                    Accessible.name: KI18n.i18nc("@label", "Preset executable and arguments preview")
                    Accessible.description: KI18n.i18nc("@info:accessibility", "Read-only preview. Select text to copy it.")
                    text: JSON.stringify(transferReview.review.command ?? [], null, 2)
                    textFormat: TextEdit.PlainText
                    readOnly: true
                    selectByMouse: true
                    wrapMode: TextEdit.WrapAnywhere
                }
                Controls.CheckBox {
                    id: includeDirectory
                    text: KI18n.i18nc("@option:check", "Include starting directory policy")
                    enabled: transferReview.review.valid
                    Accessible.description: !enabled ? KI18n.i18nc("@info:accessibility", "The source preset could not be read.") : ""
                }
                Controls.Label {
                    Layout.fillWidth: true
                    textFormat: Text.PlainText
                    text: transferReview.review.directoryMode === 2 ? transferReview.review.directory
                        : transferReview.review.directoryMode === 1 ? KI18n.i18nc("@info", "Home directory") : KI18n.i18nc("@info", "Current directory")
                    wrapMode: Text.WrapAnywhere
                }
                Controls.CheckBox {
                    id: includeContainer
                    text: KI18n.i18nc("@option:check", "Include container context")
                    enabled: transferReview.review.valid && (!!transferReview.review.container || !!transferReview.review.inheritContainer)
                    Accessible.description: !transferReview.review.valid
                        ? KI18n.i18nc("@info:accessibility", "The source preset could not be read.")
                        : !enabled
                            ? KI18n.i18nc("@info:accessibility", "This preset has no container context to include.")
                            : ""
                }
                Controls.Label {
                    Layout.fillWidth: true
                    text: (transferReview.review.container || KI18n.i18nc("@info", "Host")) + (transferReview.review.inheritContainer ? KI18n.i18nc("@info", " · Inherit active container") : "")
                    textFormat: Text.PlainText
                    wrapMode: Text.WrapAnywhere
                }
                Controls.CheckBox {
                    id: includeAppearance
                    text: KI18n.i18nc("@option:check", "Include terminal appearance and interaction settings")
                    enabled: transferReview.review.valid && transferReview.review.hasAppearance
                    Accessible.description: !transferReview.review.valid
                        ? KI18n.i18nc("@info:accessibility", "The source preset could not be read.")
                        : !enabled
                            ? KI18n.i18nc("@info:accessibility", "This preset inherits all terminal appearance and interaction settings from the application.")
                            : KI18n.i18nc("@info:accessibility", "Review color, font, cursor, mouse, scrolling, title, paste, copy, link and scrollback settings before including them.")
                }
                Controls.Label {
                    Layout.fillWidth: true
                    visible: transferReview.review.hasAppearance
                    text: [transferReview.review.colorScheme || KI18n.i18nc("@info", "Application color scheme"),
                           transferReview.review.lightColorScheme
                               ? KI18n.i18nc("@info", "Light: %1", root.presetColorSchemeName(transferReview.review.lightColorScheme))
                               : KI18n.i18nc("@info", "Application light scheme"),
                           transferReview.review.darkColorScheme
                               ? KI18n.i18nc("@info", "Dark: %1", root.presetColorSchemeName(transferReview.review.darkColorScheme))
                               : KI18n.i18nc("@info", "Application dark scheme"),
                           transferReview.review.fontFamily || KI18n.i18nc("@info", "Application font"),
                           transferReview.review.fontPointSize > 0 ? KI18n.i18nc("@info", "%1 pt", transferReview.review.fontPointSize) : KI18n.i18nc("@info", "Application font size"),
                           transferReview.review.backgroundOpacity >= 0 ? KI18n.i18nc("@info", "%1% background opacity", Math.round(transferReview.review.backgroundOpacity * 100)) : KI18n.i18nc("@info", "Application background opacity"),
                           transferReview.review.cursorStyle || KI18n.i18nc("@info", "Application cursor shape"),
                           transferReview.review.cursorBlinking >= 0 ? (transferReview.review.cursorBlinking === 1
                               ? KI18n.i18nc("@info", "Cursor blinking on") : KI18n.i18nc("@info", "Cursor blinking off"))
                               : KI18n.i18nc("@info", "Application cursor blinking"),
                           transferReview.review.scrollbackLines > 0
                               ? KI18n.i18nc("@info", "%1 retained lines", transferReview.review.scrollbackLines)
                               : transferReview.review.scrollbackLines === -1 ? KI18n.i18nc("@info", "Unlimited scrollback")
                               : transferReview.review.scrollbackLines === 0 ? KI18n.i18nc("@info", "Scrollback disabled")
                               : KI18n.i18nc("@info", "Application scrollback setting"),
                           transferReview.review.applicationTitleChanges === 1 ? KI18n.i18nc("@info", "Application title changes allowed")
                               : transferReview.review.applicationTitleChanges === 0 ? KI18n.i18nc("@info", "Application title changes ignored")
                               : KI18n.i18nc("@info", "Application title behavior inherited"),
                           transferReview.review.titleReporting === 1 ? KI18n.i18nc("@info", "Title reports allowed")
                               : transferReview.review.titleReporting === 0 ? KI18n.i18nc("@info", "Title reports suppressed")
                               : KI18n.i18nc("@info", "Title reports disabled by default"),
                           transferReview.review.mouseReporting === 1 ? KI18n.i18nc("@info", "Mouse tracking allowed")
                               : transferReview.review.mouseReporting === 0 ? KI18n.i18nc("@info", "Mouse tracking suppressed")
                               : KI18n.i18nc("@info", "Mouse tracking inherited"),
                           transferReview.review.mouseWheelReporting === 1 ? KI18n.i18nc("@info", "Mouse wheel reports allowed")
                               : transferReview.review.mouseWheelReporting === 0 ? KI18n.i18nc("@info", "Mouse wheel reports suppressed")
                               : KI18n.i18nc("@info", "Mouse wheel behavior inherited"),
                           transferReview.review.mouseClickReporting === 1 ? KI18n.i18nc("@info", "Mouse clicks and drags allowed")
                               : transferReview.review.mouseClickReporting === 0 ? KI18n.i18nc("@info", "Mouse clicks and drags suppressed")
                               : KI18n.i18nc("@info", "Mouse click behavior inherited"),
                           transferReview.review.mouseAlternateScreenOnly === 1 ? KI18n.i18nc("@info", "Mouse reporting restricted to alternate screen")
                               : transferReview.review.mouseAlternateScreenOnly === 0 ? KI18n.i18nc("@info", "Mouse reporting allowed on any screen")
                               : KI18n.i18nc("@info", "Mouse screen restriction inherited"),
                           transferReview.review.alternateScroll === 1 ? KI18n.i18nc("@info", "Application alternate scrolling allowed")
                               : transferReview.review.alternateScroll === 0 ? KI18n.i18nc("@info", "Application alternate scrolling suppressed")
                               : KI18n.i18nc("@info", "Application alternate scrolling inherited"),
                           transferReview.review.automaticAlternateScroll === 1 ? KI18n.i18nc("@info", "Automatic alternate scrolling on")
                               : KI18n.i18nc("@info", "Automatic alternate scrolling off"),
                           transferReview.review.restrictAlternateScrollToVertical === 0 ? KI18n.i18nc("@info", "Horizontal and vertical alternate scrolling")
                               : KI18n.i18nc("@info", "Vertical alternate scrolling only"),
                           transferReview.review.disableAlternateScreenDragAutoscroll === 1 ? KI18n.i18nc("@info", "Alternate-screen drag autoscroll disabled")
                               : transferReview.review.disableAlternateScreenDragAutoscroll === 0 ? KI18n.i18nc("@info", "Alternate-screen drag autoscroll enabled")
                               : KI18n.i18nc("@info", "Alternate-screen drag autoscroll inherited"),
                           root.interactionPolicySummary(transferReview.review.showScrollbar,
                               KI18n.i18nc("@info", "Scrollbar shown"), KI18n.i18nc("@info", "Scrollbar hidden")),
                           root.interactionPolicySummary(transferReview.review.autoHideScrollbar,
                               KI18n.i18nc("@info", "Scrollbar auto-hides"), KI18n.i18nc("@info", "Scrollbar stays visible")),
                           root.interactionPolicySummary(transferReview.review.visualBell,
                               KI18n.i18nc("@info", "Visual bell on"), KI18n.i18nc("@info", "Visual bell off")),
                           root.interactionPolicySummary(transferReview.review.boldFont,
                               KI18n.i18nc("@info", "Bold font on"), KI18n.i18nc("@info", "Bold font off")),
                           root.interactionPolicySummary(transferReview.review.boldBrightColors,
                               KI18n.i18nc("@info", "Bright colors for bold text"), KI18n.i18nc("@info", "Normal colors for bold text")),
                           root.interactionPolicySummary(transferReview.review.sixelScrollsRight,
                               KI18n.i18nc("@info", "Sixel advances cursor"), KI18n.i18nc("@info", "Sixel keeps cursor")),
                           root.interactionPolicySummary(transferReview.review.confirmMultilinePaste,
                               KI18n.i18nc("@info", "Multiline paste confirmation on"), KI18n.i18nc("@info", "Multiline paste confirmation off")),
                           root.interactionPolicySummary(transferReview.review.copyOnSelect,
                               KI18n.i18nc("@info", "Copy on selection on"), KI18n.i18nc("@info", "Copy on selection off")),
                           root.interactionPolicySummary(transferReview.review.requireCtrlForLinks,
                               KI18n.i18nc("@info", "Ctrl required for links"), KI18n.i18nc("@info", "Links open on click")),
                           root.interactionPolicySummary(transferReview.review.allowBracketedPaste,
                               KI18n.i18nc("@info", "Bracketed paste allowed"), KI18n.i18nc("@info", "Bracketed paste disabled")),
                           root.interactionPolicySummary(transferReview.review.allowTerminalClipboardWrites,
                               KI18n.i18nc("@info", "Terminal clipboard writes allowed"), KI18n.i18nc("@info", "Terminal clipboard writes denied")),
                           transferReview.review.allowTerminalClipboardReads === -1 ? KI18n.i18nc("@info", "Ask before clipboard reads")
                               : root.interactionPolicySummary(transferReview.review.allowTerminalClipboardReads,
                                   KI18n.i18nc("@info", "Terminal clipboard reads allowed"), KI18n.i18nc("@info", "Terminal clipboard reads denied")),
                           transferReview.review.allowTerminalPrimaryReads === -1 ? KI18n.i18nc("@info", "Ask before primary-selection reads")
                               : root.interactionPolicySummary(transferReview.review.allowTerminalPrimaryReads,
                                   KI18n.i18nc("@info", "Terminal primary-selection reads allowed"), KI18n.i18nc("@info", "Terminal primary-selection reads denied")),
                           root.interactionPolicySummary(transferReview.review.confirmControlCodePaste,
                               KI18n.i18nc("@info", "Control code paste confirmation on"), KI18n.i18nc("@info", "Control code paste confirmation off")),
                           root.interactionPolicySummary(transferReview.review.confirmLargePaste,
                               KI18n.i18nc("@info", "Large paste confirmation on"), KI18n.i18nc("@info", "Large paste confirmation off"))].join(" · ")
                    textFormat: Text.PlainText
                    wrapMode: Text.WrapAnywhere
                }
                Controls.Label {
                    Layout.fillWidth: true
                    text: KI18n.i18nc("@info", "%1 environment entries omitted. Environment values are never included in portable presets.", transferReview.review.omittedEnvironment ?? 0)
                    wrapMode: Text.WordWrap
                }
                Controls.Label {
                    Layout.fillWidth: true
                    text: transferReview.message
                    visible: text.length > 0
                    wrapMode: Text.WordWrap
                    Accessible.role: Accessible.StatusBar
                    Accessible.name: text
                    onTextChanged: if (visible && this.text.length > 0) Accessible.announce(this.text, Accessible.Polite)
                }
            }
        }
        footer: Controls.DialogButtonBox {
            Controls.Button {
                text: transferReview.importing ? KI18n.i18nc("@action:button", "Import selected fields") : KI18n.i18nc("@action:button", "Choose export file…")
                enabled: transferReview.review.valid && (!transferReview.importing
                    || (nameField.text.trim().length > 0 && !root.terminalPresets.names.includes(nameField.text.trim())))
                Accessible.description: !transferReview.review.valid
                    ? KI18n.i18nc("@info:accessibility", "The source preset could not be read.")
                    : transferReview.importing && nameField.text.trim().length === 0
                        ? KI18n.i18nc("@info:accessibility", "Enter a unique preset name to continue.")
                        : transferReview.importing && root.terminalPresets.names.includes(nameField.text.trim())
                            ? KI18n.i18nc("@info:accessibility", "Choose another name. Existing presets cannot be replaced.")
                            : ""
                onClicked: transferReview.commit()
            }
            Controls.Button { text: KI18n.i18nc("@action:button", "Cancel"); onClicked: transferReview.close() }
        }
    }

    Dialogs.FolderDialog {
        id: folderDialog

        title: KI18n.i18nc("@title:window", "Choose Starting Folder")

        onAccepted: root.editor.setDirectoryUrl(selectedFolder)
    }
}
