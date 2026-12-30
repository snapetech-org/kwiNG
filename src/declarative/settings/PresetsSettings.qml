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
    property var sessionModel: null

    property string menuFolderSettingsSelection: ""
    property string newMenuFolderPath: ""

    readonly property var presetColorSchemes: [{id: "", name: KI18n.i18nc("@item:inlistbox", "Follow application setting")}].concat(root.terminalPalettes.entries)

    function presetColorSchemeName(id: string): string {
        const entry = root.presetColorSchemes.find(item => item.id === id);
        return entry ? entry.name : id;
    }

    function presetMenuFolder(name: string): string {
        const entry = root.terminalPresets.entries.find(item => item.name === name);
        return entry ? entry.menuFolder : "";
    }

    function menuFolderIcon(path: string): string {
        const entry = root.terminalPresets.menuFolderEntries.find(item => item.path === path);
        return entry ? entry.icon : "";
    }

    function menuFolderOption(path: string, option: string, fallback: bool): bool {
        const entry = root.terminalPresets.menuFolderEntries.find(item => item.path === path);
        return entry ? entry[option] : fallback;
    }

    function activeMenuFolderPath(): string {
        const folders = root.terminalPresets.menuFolders;
        if (folders.includes(root.menuFolderSettingsSelection))
            return root.menuFolderSettingsSelection;
        const assigned = root.presetMenuFolder(root.editor.selectedName);
        return folders.includes(assigned) ? assigned : (folders.length > 0 ? folders[0] : "");
    }

    function canRemoveMenuFolder(path: string): bool {
        if (path.length === 0 || root.terminalPresets.menuFolders.some(item => item.startsWith(path + "/")))
            return false;
        return !root.terminalPresets.entries.some(item => item.menuFolder === path || item.menuFolder.startsWith(path + "/"));
    }

    function presetMenuSeparatorBefore(name: string): bool {
        const entry = root.terminalPresets.entries.find(item => item.name === name);
        return entry ? entry.menuSeparatorBefore : false;
    }

    function presetMenuIcon(name: string): string {
        const entry = root.terminalPresets.entries.find(item => item.name === name);
        return entry ? entry.menuIcon : "";
    }

    function presetMenuIndex(name: string): int {
        return root.terminalPresets.visibleEntries.findIndex(item => item.name === name);
    }

    function acrylicMaterialLabel(value: int, inheritedLabel: string): string {
        if (value === 1)
            return KI18n.i18nc("@info", "Acrylic blur");
        if (value === 0)
            return KI18n.i18nc("@info", "Plain transparency");
        return inheritedLabel;
    }

    function retroEffectLabel(value: int, inheritedLabel: string): string {
        if (value === 1)
            return KI18n.i18nc("@info", "CRT scanlines on");
        if (value === 0)
            return KI18n.i18nc("@info", "CRT scanlines off");
        return inheritedLabel;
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
        onTextChanged: if (visible && text.length > 0) Accessible.announce(root.editor.errorString || root.terminalPresets.errorString, Accessible.Polite)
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
                title: KI18n.i18nc("@label:listbox", "Default preset:")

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
                title: KI18n.i18nc("@label:textbox", "New tab menu folder:")

                contentItem: Controls.TextField {
                    objectName: "presetMenuFolder"
                    Layout.fillWidth: true
                    enabled: !root.terminalPresets.hasImportedWindowsTerminalMenu
                    maximumLength: 64
                    text: root.presetMenuFolder(root.editor.selectedName)
                    placeholderText: KI18n.i18nc("@info:placeholder", "Top level, or a path such as Work/Build")
                    Accessible.description: KI18n.i18nc("@info:accessibility", "Groups this preset in nested folders in the New Tab with Preset menu. Separate folder names with slashes. Clear the field to show it at the top level.")

                    onEditingFinished: {
                        if (root.editor.selectedName.length > 0) {
                            root.terminalPresets.setMenuFolderForPreset(root.editor.selectedName, text);
                            text = root.presetMenuFolder(root.editor.selectedName);
                        }
                    }
                }
            }

            Forms.FormEntry {
                title: KI18n.i18nc("@label:textbox", "Menu folders:")

                contentItem: ColumnLayout {
                    RowLayout {
                        Controls.TextField {
                            id: newMenuFolderPathField
                            objectName: "presetNewMenuFolderPath"
                            Layout.fillWidth: true
                            enabled: !root.terminalPresets.hasImportedWindowsTerminalMenu
                            maximumLength: 64
                            text: root.newMenuFolderPath
                            placeholderText: KI18n.i18nc("@info:placeholder", "Create an empty folder or nested path")
                            Accessible.description: KI18n.i18nc("@info:accessibility", "Creates a persistent New Tab menu folder independently of any preset.")
                            onTextEdited: root.newMenuFolderPath = text
                        }

                        Controls.Button {
                            objectName: "presetCreateMenuFolder"
                            text: KI18n.i18nc("@action:button", "Add")
                            icon.name: "list-add"
                            enabled: !root.terminalPresets.hasImportedWindowsTerminalMenu && root.newMenuFolderPath.trim().length > 0
                            onClicked: {
                                const path = root.newMenuFolderPath.trim();
                                if (root.terminalPresets.addMenuFolder(path)) {
                                    root.menuFolderSettingsSelection = path;
                                    root.newMenuFolderPath = "";
                                    newMenuFolderPathField.clear();
                                }
                            }
                        }
                    }

                    RowLayout {
                        Controls.ComboBox {
                            id: menuFolderSettingsSelector
                            objectName: "presetMenuFolderSettingsPath"
                            Layout.fillWidth: true
                            enabled: !root.terminalPresets.hasImportedWindowsTerminalMenu
                            model: root.terminalPresets.menuFolders
                            currentIndex: root.terminalPresets.menuFolders.indexOf(root.activeMenuFolderPath())
                            Accessible.name: KI18n.i18nc("@label", "Folder settings")
                            onActivated: index => root.menuFolderSettingsSelection = root.terminalPresets.menuFolders[index]
                        }

                        Controls.Button {
                            objectName: "presetRemoveMenuFolder"
                            text: KI18n.i18nc("@action:button", "Remove empty folder")
                            icon.name: "list-remove"
                            enabled: !root.terminalPresets.hasImportedWindowsTerminalMenu && root.canRemoveMenuFolder(root.activeMenuFolderPath())
                            onClicked: {
                                const path = root.activeMenuFolderPath();
                                if (root.terminalPresets.removeMenuFolder(path))
                                    root.menuFolderSettingsSelection = "";
                            }
                        }
                    }
                }
            }

            Forms.FormEntry {
                title: KI18n.i18nc("@label", "Windows Terminal menu:")
                contentItem: RowLayout {
                    Controls.Button {
                        objectName: "windowsTerminalMenuImportButton"
                        text: KI18n.i18nc("@action:button", "Review import…")
                        icon.name: "document-import"
                        onClicked: windowsTerminalMenuImportDialog.open()
                    }
                    Controls.Button {
                        objectName: "windowsTerminalMenuClearButton"
                        visible: root.terminalPresets.hasImportedWindowsTerminalMenu
                        text: KI18n.i18nc("@action:button", "Use kwiNG menu layout")
                        icon.name: "edit-undo"
                        onClicked: root.terminalPresets.clearImportedWindowsTerminalMenu()
                    }
                    Controls.Label {
                        Layout.fillWidth: true
                        visible: root.terminalPresets.hasImportedWindowsTerminalMenu
                        text: KI18n.i18nc("@info", "An imported menu layout is active. Clear it to use kwiNG folder and ordering controls.")
                        wrapMode: Text.WordWrap
                    }
                }
            }

            Forms.FormEntry {
                title: KI18n.i18nc("@label", "New tab menu order:")

                contentItem: RowLayout {
                    spacing: Kirigami.Units.smallSpacing

                    Controls.Button {
                        objectName: "presetMenuMoveUp"
                        text: KI18n.i18nc("@action:button", "Move up")
                        icon.name: "go-up"
                        enabled: !root.terminalPresets.hasImportedWindowsTerminalMenu && root.presetMenuIndex(root.editor.selectedName) > 0
                        Accessible.description: KI18n.i18nc("@info:accessibility", "Move this preset earlier in the New Tab with Preset menu.")

                        onClicked: root.terminalPresets.movePresetMenuEntry(root.editor.selectedName, -1)
                    }

                    Controls.Button {
                        objectName: "presetMenuMoveDown"
                        text: KI18n.i18nc("@action:button", "Move down")
                        icon.name: "go-down"
                        enabled: {
                            const index = root.presetMenuIndex(root.editor.selectedName);
                            return !root.terminalPresets.hasImportedWindowsTerminalMenu && index >= 0 && index < root.terminalPresets.visibleEntries.length - 1;
                        }
                        Accessible.description: KI18n.i18nc("@info:accessibility", "Move this preset later in the New Tab with Preset menu.")

                        onClicked: root.terminalPresets.movePresetMenuEntry(root.editor.selectedName, 1)
                    }
                }
            }

            Forms.FormEntry {
                title: KI18n.i18nc("@label:textbox", "Folder icon:")

                contentItem: Controls.TextField {
                    objectName: "presetMenuFolderIcon"
                    Layout.fillWidth: true
                    maximumLength: 4096
                    enabled: !root.terminalPresets.hasImportedWindowsTerminalMenu && root.activeMenuFolderPath().length > 0
                    text: root.menuFolderIcon(root.activeMenuFolderPath())
                    placeholderText: KI18n.i18nc("@info:placeholder", "Use the default folder icon")
                    Accessible.description: KI18n.i18nc("@info:accessibility", "Sets the icon for the selected New Tab menu folder. Clear the field to use the default folder icon.")

                    onEditingFinished: {
                        const path = root.activeMenuFolderPath();
                        if (path.length > 0) {
                            root.terminalPresets.setMenuFolderIcon(path, text);
                            text = root.menuFolderIcon(path);
                        }
                    }
                }
            }

            Forms.FormEntry {
                title: KI18n.i18nc("@label", "Folder behavior:")

                contentItem: RowLayout {
                    Controls.CheckBox {
                        objectName: "presetMenuFolderAllowEmpty"
                        enabled: !root.terminalPresets.hasImportedWindowsTerminalMenu && root.activeMenuFolderPath().length > 0
                        text: KI18n.i18nc("@option:check", "Keep empty folder")
                        checked: root.menuFolderOption(root.activeMenuFolderPath(), "allowEmpty", true)
                        Accessible.description: KI18n.i18nc("@info:accessibility", "Keep this folder in the New Tab menu when it has no visible presets.")

                        onToggled: {
                            const path = root.activeMenuFolderPath();
                            root.terminalPresets.setMenuFolderOptions(path, checked,
                                root.menuFolderOption(path, "inlineSingleEntry", false));
                            checked = root.menuFolderOption(path, "allowEmpty", true);
                        }
                    }

                    Controls.CheckBox {
                        objectName: "presetMenuFolderInline"
                        enabled: !root.terminalPresets.hasImportedWindowsTerminalMenu && root.activeMenuFolderPath().length > 0
                        text: KI18n.i18nc("@option:check", "Inline one entry")
                        checked: root.menuFolderOption(root.activeMenuFolderPath(), "inlineSingleEntry", false)
                        Accessible.description: KI18n.i18nc("@info:accessibility", "When the folder has exactly one visible entry, show that entry in the parent menu without the folder submenu.")

                        onToggled: {
                            const path = root.activeMenuFolderPath();
                            root.terminalPresets.setMenuFolderOptions(path,
                                root.menuFolderOption(path, "allowEmpty", true), checked);
                            checked = root.menuFolderOption(path, "inlineSingleEntry", false);
                        }
                    }
                }
            }

            Forms.FormEntry {
                title: KI18n.i18nc("@label", "Separator before preset:")

                contentItem: Controls.CheckBox {
                    objectName: "presetMenuSeparatorBefore"
                    enabled: !root.terminalPresets.hasImportedWindowsTerminalMenu && root.editor.selectedName.length > 0
                    text: KI18n.i18nc("@option:check", "Show a divider before this entry")
                    checked: root.presetMenuSeparatorBefore(root.editor.selectedName)
                    Accessible.description: KI18n.i18nc("@info:accessibility", "Adds a separator before this preset in its New Tab menu position.")

                    onToggled: {
                        root.terminalPresets.setMenuSeparatorBeforePreset(root.editor.selectedName, checked);
                        checked = root.presetMenuSeparatorBefore(root.editor.selectedName);
                    }
                }
            }

            Forms.FormEntry {
                title: KI18n.i18nc("@label:textbox", "New tab menu icon override:")

                contentItem: Controls.TextField {
                    objectName: "presetMenuIcon"
                    Layout.fillWidth: true
                    enabled: !root.terminalPresets.hasImportedWindowsTerminalMenu
                    maximumLength: 4096
                    text: root.presetMenuIcon(root.editor.selectedName)
                    placeholderText: KI18n.i18nc("@info:placeholder", "Use the preset icon")
                    Accessible.description: KI18n.i18nc("@info:accessibility", "Overrides the icon shown for this preset in the New Tab menu only. Clear the field to use the preset icon.")

                    onEditingFinished: {
                        if (root.editor.selectedName.length > 0) {
                            root.terminalPresets.setMenuIconForPreset(root.editor.selectedName, text);
                            text = root.presetMenuIcon(root.editor.selectedName);
                        }
                    }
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
                title: KI18n.i18nc("@label:listbox", "Unfocused terminal scheme:")

                contentItem: Controls.ComboBox {
                    objectName: "presetUnfocusedColorScheme"
                    Layout.fillWidth: true
                    textRole: "name"
                    valueRole: "id"
                    model: root.presetColorSchemes
                    currentIndex: root.presetColorSchemes.findIndex(entry => entry.id === root.editor.unfocusedColorScheme)
                    onActivated: index => root.editor.unfocusedColorScheme = model[index].id
                }
            }

            Forms.FormEntry {
                title: KI18n.i18nc("@label:listbox", "Unfocused light scheme:")

                contentItem: Controls.ComboBox {
                    objectName: "presetUnfocusedLightColorScheme"
                    Layout.fillWidth: true
                    textRole: "name"
                    valueRole: "id"
                    model: root.presetColorSchemes
                    currentIndex: root.presetColorSchemes.findIndex(entry => entry.id === root.editor.unfocusedLightColorScheme)
                    onActivated: index => root.editor.unfocusedLightColorScheme = model[index].id
                }
            }

            Forms.FormEntry {
                title: KI18n.i18nc("@label:listbox", "Unfocused dark scheme:")

                contentItem: Controls.ComboBox {
                    objectName: "presetUnfocusedDarkColorScheme"
                    Layout.fillWidth: true
                    textRole: "name"
                    valueRole: "id"
                    model: root.presetColorSchemes
                    currentIndex: root.presetColorSchemes.findIndex(entry => entry.id === root.editor.unfocusedDarkColorScheme)
                    onActivated: index => root.editor.unfocusedDarkColorScheme = model[index].id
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
                title: KI18n.i18nc("@label:spinbox", "Terminal font weight:")

                contentItem: Controls.SpinBox {
                    objectName: "presetFontWeight"
                    Layout.fillWidth: true
                    editable: true
                    from: 0
                    to: 1000
                    stepSize: 50
                    value: root.editor.fontWeight
                    textFromValue: (value, locale) => value === 0 ? KI18n.i18nc("@item", "Application default") : Number(value).toLocaleString(locale)
                    valueFromText: (text, locale) => text === KI18n.i18nc("@item", "Application default") ? 0 : Math.round(Number.fromLocaleString(locale, text))
                    validator: IntValidator { bottom: 0; top: 1000; locale: Qt.locale().name }
                    onValueModified: root.editor.fontWeight = value
                }
            }

            Forms.FormEntry {
                title: KI18n.i18nc("@label", "OpenType font features:")

                contentItem: Controls.TextField {
                    objectName: "presetFontFeatures"
                    Layout.fillWidth: true
                    text: JSON.stringify(root.editor.fontFeatures)
                    placeholderText: KI18n.i18nc("@info:placeholder", "{\"liga\": 0, \"ss01\": 1}")
                    onEditingFinished: {
                        try {
                            const value = JSON.parse(text);
                            if (value && typeof value === "object" && !Array.isArray(value)) root.editor.fontFeatures = value;
                            else text = JSON.stringify(root.editor.fontFeatures);
                        } catch (error) {
                            text = JSON.stringify(root.editor.fontFeatures);
                        }
                    }
                }
            }

            Forms.FormEntry {
                title: KI18n.i18nc("@label", "Variable font axes:")

                contentItem: Controls.TextField {
                    objectName: "presetFontAxes"
                    Layout.fillWidth: true
                    text: JSON.stringify(root.editor.fontAxes)
                    placeholderText: KI18n.i18nc("@info:placeholder", "{\"wght\": 650, \"wdth\": 95}")
                    onEditingFinished: {
                        try {
                            const value = JSON.parse(text);
                            if (value && typeof value === "object" && !Array.isArray(value)) root.editor.fontAxes = value;
                            else text = JSON.stringify(root.editor.fontAxes);
                        } catch (error) {
                            text = JSON.stringify(root.editor.fontAxes);
                        }
                    }
                }
            }

            Forms.FormEntry {
                title: KI18n.i18nc("@label:textbox", "Tab color:")

                contentItem: Controls.TextField {
                    objectName: "presetTabColor"
                    Layout.fillWidth: true
                    text: root.editor.tabColor
                    placeholderText: KI18n.i18nc("@info:placeholder", "#rgb or #rrggbb")
                    onTextEdited: root.editor.tabColor = text
                }
            }

            Forms.FormEntry {
                title: KI18n.i18nc("@label:textbox", "Initial tab title:")

                contentItem: Controls.TextField {
                    objectName: "presetTabTitle"
                    Layout.fillWidth: true
                    text: root.editor.tabTitle
                    placeholderText: KI18n.i18nc("@info:placeholder", "Follow the terminal title")
                    onTextEdited: root.editor.tabTitle = text
                }
            }

            Forms.FormEntry {
                title: KI18n.i18nc("@label:textbox", "Profile icon:")

                contentItem: Controls.TextField {
                    objectName: "presetProfileIcon"
                    Layout.fillWidth: true
                    text: root.editor.icon
                    placeholderText: KI18n.i18nc("@info:placeholder", "Image path or emoji")
                    onTextEdited: root.editor.icon = text
                }
            }

            Forms.FormEntry {
                contentItem: Controls.CheckBox {
                    objectName: "presetSuppressApplicationTitle"
                    text: KI18n.i18nc("@option:check", "Keep the profile title when the terminal program changes it")
                    checked: root.editor.suppressApplicationTitle
                    onToggled: root.editor.suppressApplicationTitle = checked
                }
            }

            Forms.FormEntry {
                contentItem: Controls.CheckBox {
                    objectName: "presetHidden"
                    text: KI18n.i18nc("@option:check", "Hide this preset from new session menus")
                    checked: root.editor.hidden
                    onToggled: root.editor.hidden = checked
                }
            }

            Forms.FormEntry {
                title: KI18n.i18nc("@label:listbox", "Intense text:")

                contentItem: Controls.ComboBox {
                    objectName: "presetIntenseTextStyle"
                    Layout.fillWidth: true
                    textRole: "label"
                    valueRole: "value"
                    model: [
                        {label: KI18n.i18nc("@item", "Application default"), value: ""},
                        {label: KI18n.i18nc("@item", "None"), value: "none"},
                        {label: KI18n.i18nc("@item", "Bold"), value: "bold"},
                        {label: KI18n.i18nc("@item", "Bright color"), value: "bright"},
                        {label: KI18n.i18nc("@item", "Bold and bright"), value: "all"}
                    ]
                    currentIndex: Math.max(0, model.findIndex(entry => entry.value === root.editor.intenseTextStyle))
                    onActivated: index => root.editor.intenseTextStyle = model[index].value
                }
            }

            Forms.FormEntry {
                title: KI18n.i18nc("@label:listbox", "Cursor shape:")

                contentItem: Controls.ComboBox {
                    objectName: "presetCursorShape"
                    Layout.fillWidth: true
                    textRole: "label"
                    valueRole: "value"
                    model: [
                        {label: KI18n.i18nc("@item", "Application default"), value: ""},
                        {label: KI18n.i18nc("@item", "Bar"), value: "bar"},
                        {label: KI18n.i18nc("@item", "Vintage"), value: "vintage"},
                        {label: KI18n.i18nc("@item", "Underscore"), value: "underscore"},
                        {label: KI18n.i18nc("@item", "Filled box"), value: "filledBox"},
                        {label: KI18n.i18nc("@item", "Empty box"), value: "emptyBox"},
                        {label: KI18n.i18nc("@item", "Double underscore"), value: "doubleUnderscore"}
                    ]
                    currentIndex: Math.max(0, model.findIndex(entry => entry.value === root.editor.cursorShape))
                    onActivated: index => root.editor.cursorShape = model[index].value
                }
            }

            Forms.FormEntry {
                title: KI18n.i18nc("@label:spinbox", "Cursor height (vintage only):")

                contentItem: Controls.SpinBox {
                    objectName: "presetCursorHeight"
                    Layout.fillWidth: true
                    from: 0
                    to: 100
                    value: root.editor.cursorHeight
                    textFromValue: value => value === 0 ? KI18n.i18nc("@item", "Default 25%") : KI18n.i18nc("@label", "%1%", value)
                    valueFromText: text => text === KI18n.i18nc("@item", "Default 25%") ? 0 : Number.parseInt(text)
                    onValueModified: root.editor.cursorHeight = value
                }
            }

            Forms.FormEntry {
                title: KI18n.i18nc("@label:listbox", "Unfocused cursor shape:")

                contentItem: Controls.ComboBox {
                    objectName: "presetUnfocusedCursorShape"
                    Layout.fillWidth: true
                    textRole: "label"
                    valueRole: "value"
                    model: [
                        {label: KI18n.i18nc("@item", "Follow focused shape"), value: ""},
                        {label: KI18n.i18nc("@item", "Bar"), value: "bar"},
                        {label: KI18n.i18nc("@item", "Vintage"), value: "vintage"},
                        {label: KI18n.i18nc("@item", "Underscore"), value: "underscore"},
                        {label: KI18n.i18nc("@item", "Filled box"), value: "filledBox"},
                        {label: KI18n.i18nc("@item", "Empty box"), value: "emptyBox"},
                        {label: KI18n.i18nc("@item", "Double underscore"), value: "doubleUnderscore"}
                    ]
                    currentIndex: Math.max(0, model.findIndex(entry => entry.value === root.editor.unfocusedCursorShape))
                    onActivated: index => root.editor.unfocusedCursorShape = model[index].value
                }
            }

            Forms.FormEntry {
                title: KI18n.i18nc("@label:spinbox", "Unfocused cursor height:")

                contentItem: Controls.SpinBox {
                    objectName: "presetUnfocusedCursorHeight"
                    Layout.fillWidth: true
                    from: 0
                    to: 100
                    value: root.editor.unfocusedCursorHeight
                    textFromValue: value => value === 0 ? KI18n.i18nc("@item", "Follow focused height") : KI18n.i18nc("@label", "%1%", value)
                    valueFromText: text => text === KI18n.i18nc("@item", "Follow focused height") ? 0 : Number.parseInt(text)
                    onValueModified: root.editor.unfocusedCursorHeight = value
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
                title: KI18n.i18nc("@label:combo", "Background material:")

                contentItem: Controls.ComboBox {
                    objectName: "presetAcrylicMaterial"
                    Layout.fillWidth: true
                    textRole: "label"
                    valueRole: "value"
                    model: [
                        { label: KI18n.i18nc("@item:inlistbox", "Follow application"), value: -1 },
                        { label: KI18n.i18nc("@item:inlistbox", "Acrylic blur"), value: 1 },
                        { label: KI18n.i18nc("@item:inlistbox", "Plain transparency"), value: 0 }
                    ]
                    currentIndex: indexOfValue(root.editor.useAcrylic)
                    onActivated: index => root.editor.useAcrylic = model[index].value
                }
            }

            Forms.FormEntry {
                title: KI18n.i18nc("@label:combo", "CRT scanlines:")

                contentItem: Controls.ComboBox {
                    objectName: "presetRetroTerminalEffect"
                    Layout.fillWidth: true
                    textRole: "label"
                    valueRole: "value"
                    model: [
                        { label: KI18n.i18nc("@item:inlistbox", "Follow application"), value: -1 },
                        { label: KI18n.i18nc("@item:inlistbox", "On"), value: 1 },
                        { label: KI18n.i18nc("@item:inlistbox", "Off"), value: 0 }
                    ]
                    currentIndex: indexOfValue(root.editor.retroTerminalEffect)
                    onActivated: index => root.editor.retroTerminalEffect = model[index].value
                }
            }

            Forms.FormEntry {
                title: KI18n.i18nc("@label:slider", "Unfocused opacity:")

                contentItem: ColumnLayout {
                    Controls.CheckBox {
                        id: presetUnfocusedOpacityOverride
                        objectName: "presetUnfocusedOpacityOverride"
                        text: KI18n.i18nc("@option:check", "Override focused opacity")
                        checked: root.editor.unfocusedBackgroundOpacity >= 0
                        onToggled: root.editor.unfocusedBackgroundOpacity = checked ? presetUnfocusedOpacity.value / 100 : -1
                    }

                    RowLayout {
                        Controls.Slider {
                            id: presetUnfocusedOpacity
                            objectName: "presetUnfocusedBackgroundOpacity"
                            Layout.fillWidth: true
                            enabled: presetUnfocusedOpacityOverride.checked
                            from: 0
                            to: 100
                            stepSize: 1
                            value: root.editor.unfocusedBackgroundOpacity >= 0 ? Math.round(root.editor.unfocusedBackgroundOpacity * 100)
                                : root.editor.backgroundOpacity >= 0 ? Math.round(root.editor.backgroundOpacity * 100)
                                : Math.round(root.appSettings.backgroundOpacity * 100)
                            onMoved: root.editor.unfocusedBackgroundOpacity = value / 100
                        }

                        Controls.Label {
                            text: KI18n.i18nc("@label", "%1%", Math.round(presetUnfocusedOpacity.value))
                        }
                    }
                }
            }

            Forms.FormEntry {
                title: KI18n.i18nc("@label:combo", "Unfocused background material:")

                contentItem: Controls.ComboBox {
                    objectName: "presetUnfocusedAcrylicMaterial"
                    Layout.fillWidth: true
                    textRole: "label"
                    valueRole: "value"
                    model: [
                        { label: KI18n.i18nc("@item:inlistbox", "Follow focused pane"), value: -1 },
                        { label: KI18n.i18nc("@item:inlistbox", "Acrylic blur"), value: 1 },
                        { label: KI18n.i18nc("@item:inlistbox", "Plain transparency"), value: 0 }
                    ]
                    currentIndex: indexOfValue(root.editor.unfocusedUseAcrylic)
                    onActivated: index => root.editor.unfocusedUseAcrylic = model[index].value
                }
            }

            Forms.FormEntry {
                title: KI18n.i18nc("@label:combo", "Unfocused CRT scanlines:")

                contentItem: Controls.ComboBox {
                    objectName: "presetUnfocusedRetroTerminalEffect"
                    Layout.fillWidth: true
                    textRole: "label"
                    valueRole: "value"
                    model: [
                        { label: KI18n.i18nc("@item:inlistbox", "Follow focused pane"), value: -1 },
                        { label: KI18n.i18nc("@item:inlistbox", "On"), value: 1 },
                        { label: KI18n.i18nc("@item:inlistbox", "Off"), value: 0 }
                    ]
                    currentIndex: indexOfValue(root.editor.unfocusedRetroTerminalEffect)
                    onActivated: index => root.editor.unfocusedRetroTerminalEffect = model[index].value
                }
            }

            Forms.FormEntry {
                title: KI18n.i18nc("@label", "Window padding:")

                contentItem: Controls.TextField {
                    objectName: "presetPadding"
                    Layout.fillWidth: true
                    text: root.editor.padding
                    placeholderText: KI18n.i18nc("@info:placeholder", "Application default or 8, 8, 8, 8")
                    onTextEdited: root.editor.padding = text
                }
            }

            Forms.FormEntry {
                title: KI18n.i18nc("@label:listbox", "Scrollbar visibility:")

                contentItem: Controls.ComboBox {
                    objectName: "presetScrollbarState"
                    Layout.fillWidth: true
                    textRole: "label"
                    valueRole: "value"
                    model: [
                        {label: KI18n.i18nc("@item", "Application default"), value: ""},
                        {label: KI18n.i18nc("@item", "Visible"), value: "visible"},
                        {label: KI18n.i18nc("@item", "Hidden"), value: "hidden"},
                        {label: KI18n.i18nc("@item", "Always"), value: "always"}
                    ]
                    currentIndex: Math.max(0, model.findIndex(entry => entry.value === root.editor.scrollbarState))
                    onActivated: index => root.editor.scrollbarState = model[index].value
                }
            }

            Forms.FormEntry {
                title: KI18n.i18nc("@label", "Background image:")

                contentItem: Controls.TextField {
                    objectName: "presetBackgroundImageSource"
                    Layout.fillWidth: true
                    text: root.editor.backgroundImageSource
                    placeholderText: KI18n.i18nc("@info:placeholder", "Absolute path to a local image")
                    onTextEdited: root.editor.backgroundImageSource = text
                }
            }

            Forms.FormEntry {
                title: KI18n.i18nc("@label:slider", "Background image opacity:")

                contentItem: RowLayout {
                    Controls.Slider {
                        objectName: "presetBackgroundImageOpacity"
                        Layout.fillWidth: true
                        from: 0
                        to: 100
                        stepSize: 1
                        value: Math.round(root.editor.backgroundImageOpacity * 100)
                        onMoved: root.editor.backgroundImageOpacity = value / 100
                    }

                    Controls.Label {
                        text: KI18n.i18nc("@label", "%1%", Math.round(root.editor.backgroundImageOpacity * 100))
                    }
                }
            }

            Forms.FormEntry {
                title: KI18n.i18nc("@label:listbox", "Image scaling:")

                contentItem: Controls.ComboBox {
                    objectName: "presetBackgroundImageStretchMode"
                    Layout.fillWidth: true
                    textRole: "label"
                    valueRole: "value"
                    model: [
                        {label: KI18n.i18nc("@item", "Fill"), value: "fill"},
                        {label: KI18n.i18nc("@item", "Uniform"), value: "uniform"},
                        {label: KI18n.i18nc("@item", "Uniform to fill"), value: "uniformToFill"},
                        {label: KI18n.i18nc("@item", "Original size"), value: "none"}
                    ]
                    currentIndex: Math.max(0, model.findIndex(entry => entry.value === root.editor.backgroundImageStretchMode))
                    onActivated: index => root.editor.backgroundImageStretchMode = model[index].value
                }
            }

            Forms.FormEntry {
                title: KI18n.i18nc("@label:listbox", "Image alignment:")

                contentItem: Controls.ComboBox {
                    objectName: "presetBackgroundImageAlignment"
                    Layout.fillWidth: true
                    textRole: "label"
                    valueRole: "value"
                    model: [
                        {label: KI18n.i18nc("@item", "Center"), value: "center"},
                        {label: KI18n.i18nc("@item", "Top left"), value: "topLeft"},
                        {label: KI18n.i18nc("@item", "Top"), value: "top"},
                        {label: KI18n.i18nc("@item", "Top right"), value: "topRight"},
                        {label: KI18n.i18nc("@item", "Left"), value: "left"},
                        {label: KI18n.i18nc("@item", "Right"), value: "right"},
                        {label: KI18n.i18nc("@item", "Bottom left"), value: "bottomLeft"},
                        {label: KI18n.i18nc("@item", "Bottom"), value: "bottom"},
                        {label: KI18n.i18nc("@item", "Bottom right"), value: "bottomRight"}
                    ]
                    currentIndex: Math.max(0, model.findIndex(entry => entry.value === root.editor.backgroundImageAlignment))
                    onActivated: index => root.editor.backgroundImageAlignment = model[index].value
                }
            }

            Forms.FormEntry {
                title: KI18n.i18nc("@label", "Unfocused image override:")

                contentItem: Controls.CheckBox {
                    objectName: "presetUnfocusedBackgroundImageOverride"
                    text: KI18n.i18nc("@option", "Use different image settings when this pane is inactive")
                    checked: root.editor.unfocusedBackgroundImageOverride
                    onToggled: root.editor.unfocusedBackgroundImageOverride = checked
                }
            }

            Forms.FormEntry {
                visible: root.editor.unfocusedBackgroundImageOverride
                title: KI18n.i18nc("@label", "Unfocused background image:")

                contentItem: Controls.TextField {
                    objectName: "presetUnfocusedBackgroundImageSource"
                    Layout.fillWidth: true
                    text: root.editor.unfocusedBackgroundImageSource
                    placeholderText: KI18n.i18nc("@info:placeholder", "Absolute path to a local image")
                    onTextEdited: root.editor.unfocusedBackgroundImageSource = text
                }
            }

            Forms.FormEntry {
                visible: root.editor.unfocusedBackgroundImageOverride
                title: KI18n.i18nc("@label:slider", "Unfocused image opacity:")

                contentItem: RowLayout {
                    Controls.Slider {
                        objectName: "presetUnfocusedBackgroundImageOpacity"
                        Layout.fillWidth: true
                        from: 0
                        to: 100
                        stepSize: 1
                        value: Math.round(root.editor.unfocusedBackgroundImageOpacity * 100)
                        onMoved: root.editor.unfocusedBackgroundImageOpacity = value / 100
                    }
                    Controls.Label {
                        text: KI18n.i18nc("@label", "%1%", Math.round(root.editor.unfocusedBackgroundImageOpacity * 100))
                    }
                }
            }

            Forms.FormEntry {
                visible: root.editor.unfocusedBackgroundImageOverride
                title: KI18n.i18nc("@label:listbox", "Unfocused image scaling:")

                contentItem: Controls.ComboBox {
                    objectName: "presetUnfocusedBackgroundImageStretchMode"
                    Layout.fillWidth: true
                    textRole: "label"
                    valueRole: "value"
                    model: [
                        {label: KI18n.i18nc("@item", "Fill"), value: "fill"},
                        {label: KI18n.i18nc("@item", "Uniform"), value: "uniform"},
                        {label: KI18n.i18nc("@item", "Uniform to fill"), value: "uniformToFill"},
                        {label: KI18n.i18nc("@item", "Original size"), value: "none"}
                    ]
                    currentIndex: Math.max(0, model.findIndex(entry => entry.value === root.editor.unfocusedBackgroundImageStretchMode))
                    onActivated: index => root.editor.unfocusedBackgroundImageStretchMode = model[index].value
                }
            }

            Forms.FormEntry {
                visible: root.editor.unfocusedBackgroundImageOverride
                title: KI18n.i18nc("@label:listbox", "Unfocused image alignment:")

                contentItem: Controls.ComboBox {
                    objectName: "presetUnfocusedBackgroundImageAlignment"
                    Layout.fillWidth: true
                    textRole: "label"
                    valueRole: "value"
                    model: [
                        {label: KI18n.i18nc("@item", "Center"), value: "center"},
                        {label: KI18n.i18nc("@item", "Top left"), value: "topLeft"},
                        {label: KI18n.i18nc("@item", "Top"), value: "top"},
                        {label: KI18n.i18nc("@item", "Top right"), value: "topRight"},
                        {label: KI18n.i18nc("@item", "Left"), value: "left"},
                        {label: KI18n.i18nc("@item", "Right"), value: "right"},
                        {label: KI18n.i18nc("@item", "Bottom left"), value: "bottomLeft"},
                        {label: KI18n.i18nc("@item", "Bottom"), value: "bottom"},
                        {label: KI18n.i18nc("@item", "Bottom right"), value: "bottomRight"}
                    ]
                    currentIndex: Math.max(0, model.findIndex(entry => entry.value === root.editor.unfocusedBackgroundImageAlignment))
                    onActivated: index => root.editor.unfocusedBackgroundImageAlignment = model[index].value
                }
            }

            Controls.Label {
                Layout.fillWidth: true
                text: KI18n.i18nc("@info", "Leave color schemes, font family and size, weight, features, axes, opacity, padding, and scrollbar visibility at Application default to follow application settings. Padding accepts one value, horizontal and vertical values, or left, top, right, bottom values (0–64). Font sizes are 6–48 pt, or 0 to follow the application. Background images use local paths; every device needs access to the image file for preset sync. Missing fonts, images, or color schemes use platform fallback.")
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
                onTextChanged: if (visible && text.length > 0) Accessible.announce(root.editor.errorString, Accessible.Polite)
                type: Kirigami.MessageType.Error
            }
        }

        onOpened: removeDialogFooter.focusCancel()
    }

    Dialogs.FileDialog {
        id: importDialog

        title: KI18n.i18nc("@title:window", "Import Terminal Preset")
        nameFilters: [KI18n.i18nc("@item:inlistbox", "Terminal presets and profile imports (*.preset *.kwipreset.json *.json *.conf *.yaml *.yml *.csv *.sshconfig config)")]

        onAccepted: transferReview.openImport(selectedFile, "")
    }

    Dialogs.FileDialog {
        id: exportDialog
        title: KI18n.i18nc("@title:window", "Export Reviewed Terminal Preset")
        fileMode: Dialogs.FileDialog.SaveFile
        defaultSuffix: "kwipreset.json"
        nameFilters: [KI18n.i18nc("@item:inlistbox", "Portable kwiNG Preset (*.kwipreset.json)")]
        onAccepted: {
            if (root.terminalPresets.exportPreset(transferReview.sourceName, selectedFile, transferReview.exportRevision,
                                                 includeCommand.checked, includeDirectory.checked, includeContainer.checked,
                                                 includeAppearance.checked, includeKeyboardMappings.checked))
                transferReview.close();
            else transferReview.message = root.terminalPresets.errorString;
        }
    }

    Dialogs.FileDialog {
        id: windowsTerminalMenuImportDialog
        title: KI18n.i18nc("@title:window", "Import Windows Terminal New Tab Menu")
        nameFilters: [KI18n.i18nc("@item:inlistbox", "Windows Terminal settings (*.json)")]
        onAccepted: {
            windowsTerminalMenuReview.sourceFile = selectedFile;
            windowsTerminalMenuReview.review = root.terminalPresets.reviewWindowsTerminalMenu(selectedFile);
            windowsTerminalMenuReview.profileMappings = windowsTerminalMenuReview.review.profileMappings ?? ({});
            windowsTerminalMenuReview.actionMappings = windowsTerminalMenuReview.review.actionMappings ?? ({});
            windowsTerminalMenuReview.message = "";
            windowsTerminalMenuReview.open();
        }
    }

    Controls.Dialog {
        id: windowsTerminalMenuReview
        objectName: "windowsTerminalMenuReview"
        parent: Controls.Overlay.overlay
        anchors.centerIn: parent
        modal: true
        width: Math.min(parent.width - Kirigami.Units.largeSpacing * 2, Kirigami.Units.gridUnit * 40)
        height: Math.min(parent.height - Kirigami.Units.largeSpacing * 2, Kirigami.Units.gridUnit * 32)
        title: KI18n.i18nc("@title:window", "Review Windows Terminal New Tab Menu")
        property url sourceFile
        property var review: ({valid: false, importable: false, entries: [], issues: []})
        property var profileMappings: ({})
        property var actionMappings: ({})
        property string message: ""
        focus: true
        closePolicy: Controls.Popup.CloseOnEscape

        contentItem: Controls.ScrollView {
            ColumnLayout {
                width: windowsTerminalMenuReview.width - Kirigami.Units.largeSpacing * 2
                Controls.Label {
                    Layout.fillWidth: true
                    text: KI18n.i18nc("@info", "Review the menu tree and every profile or action mapping. Import saves menu definitions only; mapped actions run only when you choose them from the menu.")
                    wrapMode: Text.WordWrap
                }
                Controls.Label {
                    Layout.fillWidth: true
                    visible: !windowsTerminalMenuReview.review.valid
                    text: KI18n.i18nc("@info", "The settings file has no valid Windows Terminal profiles list or New Tab menu.")
                    color: Kirigami.Theme.negativeTextColor
                    wrapMode: Text.WordWrap
                }
                Controls.Label {
                    Layout.fillWidth: true
                    visible: (windowsTerminalMenuReview.review.issues?.length ?? 0) > 0
                    text: (windowsTerminalMenuReview.review.issues ?? []).join("\n")
                    color: Kirigami.Theme.negativeTextColor
                    textFormat: Text.PlainText
                    wrapMode: Text.WordWrap
                }
                Controls.Label {
                    Layout.fillWidth: true
                    visible: (windowsTerminalMenuReview.review.profileReferences?.length ?? 0) > 0
                    text: KI18n.i18nc("@info", "Map each Windows Terminal profile to a visible kwiNG preset. Matching names are selected automatically.")
                    wrapMode: Text.WordWrap
                }
                Repeater {
                    model: windowsTerminalMenuReview.review.profileReferences ?? []

                    delegate: RowLayout {
                        required property var modelData
                        Layout.fillWidth: true
                        Controls.Label {
                            Layout.fillWidth: true
                            text: modelData.sourceName
                            textFormat: Text.PlainText
                            elide: Text.ElideRight
                        }
                        Controls.ComboBox {
                            objectName: "windowsTerminalMenuPresetMapping"
                            Layout.fillWidth: true
                            model: windowsTerminalMenuReview.review.availablePresets ?? []
                            textRole: "name"
                            valueRole: "id"
                            currentIndex: {
                                const selectedId = windowsTerminalMenuReview.profileMappings[modelData.id] ?? modelData.presetId;
                                return model.findIndex(item => item.id === selectedId);
                            }
                            Accessible.name: KI18n.i18nc("@label", "Preset for %1", modelData.sourceName)
                            onActivated: index => {
                                const mappings = Object.assign({}, windowsTerminalMenuReview.profileMappings);
                                mappings[modelData.id] = model[index].id;
                                windowsTerminalMenuReview.profileMappings = mappings;
                                windowsTerminalMenuReview.review = root.terminalPresets.reviewWindowsTerminalMenu(
                                    windowsTerminalMenuReview.sourceFile, windowsTerminalMenuReview.profileMappings,
                                    windowsTerminalMenuReview.actionMappings);
                                windowsTerminalMenuReview.message = "";
                            }
                        }
                    }
                }
                Controls.Label {
                    Layout.fillWidth: true
                    visible: (windowsTerminalMenuReview.review.actionReferences?.length ?? 0) > 0
                    text: KI18n.i18nc("@info", "Map each Windows Terminal action to a kwiNG action. Imported command text stays inert; only the selected kwiNG action runs from the menu.")
                    wrapMode: Text.WordWrap
                }
                Repeater {
                    model: windowsTerminalMenuReview.review.actionReferences ?? []

                    delegate: RowLayout {
                        required property var modelData
                        Layout.fillWidth: true
                        Controls.Label {
                            Layout.fillWidth: true
                            text: modelData.sourceName
                            textFormat: Text.PlainText
                            elide: Text.ElideRight
                        }
                        Controls.ComboBox {
                            objectName: "windowsTerminalMenuActionMapping"
                            Layout.fillWidth: true
                            model: windowsTerminalMenuReview.review.availableActions ?? []
                            textRole: "name"
                            valueRole: "id"
                            currentIndex: {
                                const selectedId = windowsTerminalMenuReview.actionMappings[modelData.id] ?? modelData.appAction;
                                return model.findIndex(item => item.id === selectedId);
                            }
                            Accessible.name: KI18n.i18nc("@label", "kwiNG action for %1", modelData.sourceName)
                            onActivated: index => {
                                const mappings = Object.assign({}, windowsTerminalMenuReview.actionMappings);
                                mappings[modelData.id] = model[index].id;
                                windowsTerminalMenuReview.actionMappings = mappings;
                                windowsTerminalMenuReview.review = root.terminalPresets.reviewWindowsTerminalMenu(
                                    windowsTerminalMenuReview.sourceFile, windowsTerminalMenuReview.profileMappings,
                                    windowsTerminalMenuReview.actionMappings);
                                windowsTerminalMenuReview.message = "";
                            }
                        }
                    }
                }
                Controls.TextArea {
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    text: JSON.stringify(windowsTerminalMenuReview.review.entries ?? [], null, 2)
                    textFormat: TextEdit.PlainText
                    readOnly: true
                    selectByMouse: true
                    wrapMode: TextEdit.WrapAnywhere
                    Accessible.name: KI18n.i18nc("@label", "Reviewed New Tab menu tree")
                }
                Controls.Label {
                    Layout.fillWidth: true
                    visible: windowsTerminalMenuReview.message.length > 0
                    text: windowsTerminalMenuReview.message
                    color: Kirigami.Theme.negativeTextColor
                    wrapMode: Text.WordWrap
                }
                RowLayout {
                    Layout.alignment: Qt.AlignRight
                    Controls.Button {
                        text: KI18n.i18nc("@action:button", "Cancel")
                        onClicked: windowsTerminalMenuReview.close()
                    }
                    Controls.Button {
                        objectName: "windowsTerminalMenuImportConfirm"
                        text: KI18n.i18nc("@action:button", "Import menu")
                        icon.name: "document-import"
                        enabled: windowsTerminalMenuReview.review.valid && windowsTerminalMenuReview.review.importable
                        onClicked: {
                            if (root.terminalPresets.importReviewedWindowsTerminalMenu(
                                    windowsTerminalMenuReview.sourceFile, windowsTerminalMenuReview.review.revision,
                                    windowsTerminalMenuReview.profileMappings, windowsTerminalMenuReview.actionMappings)) {
                                windowsTerminalMenuReview.close();
                            } else {
                                windowsTerminalMenuReview.message = root.terminalPresets.errorString;
                            }
                        }
                    }
                }
            }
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
        property string sourceProfileId: ""
        property string sourceName: ""
        property string exportRevision: ""
        property var review: ({valid: false, command: []})
        property string message: ""
        focus: true
        closePolicy: Controls.Popup.CloseOnEscape
        title: importing ? KI18n.i18nc("@title:window", "Review Preset Import") : KI18n.i18nc("@title:window", "Review Preset Export")
        function resetChoices(): void {
            saveAsTermiusHost.checked = false;
            includeCommand.checked = false;
            includeDirectory.checked = false;
            includeContainer.checked = false;
            includeAppearance.checked = false;
            includeKeyboardMappings.checked = false;
            includeKittyModes.checked = false;
            includeWindowImage.checked = false;
            includeTabWidthMode.checked = false;
            includeNewTabPosition.checked = false;
            includeShowTabsFullscreen.checked = false;
            includeShowTerminalTitleInTitlebar.checked = false;
            includeUseAcrylicInTabRow.checked = false;
            includeAlwaysShowTabs.checked = false;
            includeConfirmCloseAllTabs.checked = false;
            includeAlwaysOnTop.checked = false;
            message = "";
        }
        function hostNameConflict(): bool {
            return saveAsTermiusHost.checked && !!root.sessionModel
                && root.sessionModel.sshHosts().some(record => record.name === nameField.text.trim());
        }
        function visibleOmissions() {
            const fields = (review.omittedFields ?? []).slice();
            return saveAsTermiusHost.checked
                ? fields.filter(field => !field.startsWith("host tags (not represented by terminal presets;"))
                : fields;
        }
        function openImport(file: url, profileId: string): void {
            importing = true;
            sourceFile = file;
            sourceProfileId = profileId;
            const sourceReview = root.terminalPresets.reviewPresetImport(file);
            review = profileId.length === 0 ? sourceReview
                : sourceReview.sourceFormat === "Tabby" ? root.terminalPresets.reviewTabbyProfile(file, profileId)
                : sourceReview.sourceFormat === "Termius" ? root.terminalPresets.reviewTermiusHost(file, profileId)
                : sourceReview.sourceFormat === "OpenSSH" ? root.terminalPresets.reviewOpenSshHost(file, profileId)
                : root.terminalPresets.reviewWindowsTerminalProfile(file, profileId);
            if (review.valid && review.sourceFormat === "Windows Terminal") resolveWindowsTerminalSchemeNames();
            resetChoices();
            nameField.text = review.name ?? "";
            open();
        }
        function resolveWindowsTerminalSchemeNames(): void {
            const names = review.windowsTerminalSchemeNames ?? ({});
            const palettes = review.windowsTerminalPalettes ?? ({});
            const entries = root.terminalPalettes.entries ?? [];
            const roles = [["default", "colorScheme", "colorScheme ("], ["light", "lightColorScheme", "colorScheme.light ("],
                ["dark", "darkColorScheme", "colorScheme.dark ("], ["unfocused", "unfocusedColorScheme", "unfocusedAppearance.colorScheme ("],
                ["unfocusedLight", "unfocusedLightColorScheme", "unfocusedAppearance.colorScheme.light ("],
                ["unfocusedDark", "unfocusedDarkColorScheme", "unfocusedAppearance.colorScheme.dark ("]];
            const resolved = {};
            const overrides = review.windowsTerminalPaletteOverrides ?? ({});
            const labels = Object.values(palettes).map(item => item.name);
            for (let index = 0; index < roles.length; ++index) {
                const role = roles[index][0];
                const sourceName = names[role];
                if (!sourceName || palettes[role]) continue;
                const preferred = "Windows Terminal: " + sourceName;
                const matches = entries.filter(entry => entry.name.toLocaleLowerCase() === preferred.toLocaleLowerCase());
                if (matches.length === 1) {
                    resolved[role] = matches[0].id;
                    labels.push(sourceName + (overrides[role] ? " · profile overrides" : ""));
                }
            }
            const omitted = (review.omittedFields ?? []).filter(field => {
                for (let index = 0; index < roles.length; ++index) {
                    if (resolved[roles[index][0]] && field.startsWith(roles[index][2])) return false;
                }
                return true;
            });
            review = Object.assign({}, review, {
                windowsTerminalResolvedSchemes: resolved,
                windowsTerminalPaletteNames: labels.filter((name, index) => labels.indexOf(name) === index),
                omittedFields: omitted
            });
        }
        function kittyPaletteSummary(): string {
            const palette = review.kittyPalette ?? ({});
            const ansi = Array.from({length: 16}, (_, index) => palette["color" + index] ?? "").filter(Boolean).join(" ");
            const extended = Object.keys(palette).filter(key => /^color([1-9][0-9]{1,2})$/.test(key) && Number(key.slice(5)) >= 16).length;
            return [palette.foreground ? KI18n.i18nc("@info", "Foreground %1", palette.foreground) : "",
                    palette.background ? KI18n.i18nc("@info", "Background %1", palette.background) : "",
                    palette.selection_foreground ? KI18n.i18nc("@info", "Selection text %1", palette.selection_foreground) : "",
                    palette.selection_background ? KI18n.i18nc("@info", "Selection background %1", palette.selection_background) : "",
                    palette.cursor ? KI18n.i18nc("@info", "Cursor %1", palette.cursor) : "",
                    ansi ? KI18n.i18nc("@info", "ANSI 0–15 %1", ansi) : "",
                    extended ? KI18n.i18nc("@info", "%1 additional ANSI colors", extended) : ""].filter(Boolean).join(" · ");
        }
        function colorString(value): string {
            if (typeof value === "string") return value;
            if (value && typeof value.name === "function") return value.name();
            return value ? value.toString() : "";
        }
        function deriveWindowsTerminalPalette(baseId: string, role: string, overrides: var): string {
            const base = root.terminalPalettes.schemeData(baseId);
            if (!base || !base.ansi || base.ansi.length < 16) return "";
            const data = {
                name: (base.name ?? "Windows Terminal palette") + " · " + review.name + " overrides",
                foreground: colorString(base.foreground),
                background: colorString(base.background),
                ansi: base.ansi.map(colorString)
            };
            if (base.selectionBackground) data.selectionBackground = colorString(base.selectionBackground);
            if (base.cursor) data.cursorColor = colorString(base.cursor);
            Object.assign(data, overrides);
            return root.terminalPalettes.importWindowsTerminalScheme(data);
        }
        function windowsTerminalOverrideSummary(): string {
            const overrides = review.windowsTerminalPaletteOverrides ?? ({});
            const focused = ["default", "light", "dark"];
            const unfocused = ["unfocused", "unfocusedLight", "unfocusedDark"];
            const describe = roles => {
                const values = [];
                for (const role of roles) {
                    for (const [key, value] of Object.entries(overrides[role] ?? {}))
                        values.push(key + " " + value);
                }
                return values;
            };
            const focusedValues = describe(focused);
            const unfocusedValues = describe(unfocused);
            return [focusedValues.length ? KI18n.i18nc("@info", "Focused overrides: %1", focusedValues.join(" · ")) : "",
                unfocusedValues.length ? KI18n.i18nc("@info", "Unfocused overrides: %1", unfocusedValues.join(" · ")) : ""].filter(Boolean).join(" · ");
        }
        function chooseWindowsTerminalProfile(): void {
            if (profileSelector.currentIndex < 0 || profileSelector.currentIndex >= profileSelector.profileList.length) return;
            const selected = profileSelector.profileList[profileSelector.currentIndex];
            openImport(sourceFile, selected.id);
        }
        function createWindowsTerminalPalettes() {
            const references = {colorScheme: "", lightColorScheme: "", darkColorScheme: "", unfocusedColorScheme: "",
                unfocusedLightColorScheme: "", unfocusedDarkColorScheme: ""};
            const created = [];
            const source = review.windowsTerminalPalettes ?? ({});
            const resolved = review.windowsTerminalResolvedSchemes ?? ({});
            const overrides = review.windowsTerminalPaletteOverrides ?? ({});
            const roles = [["default", "colorScheme"], ["light", "lightColorScheme"], ["dark", "darkColorScheme"],
                ["unfocused", "unfocusedColorScheme"], ["unfocusedLight", "unfocusedLightColorScheme"],
                ["unfocusedDark", "unfocusedDarkColorScheme"]];
            for (let index = 0; index < roles.length; ++index) {
                const role = roles[index][0];
                const reference = roles[index][1];
                const data = source[role];
                if (!data) {
                    const baseId = resolved[role] ?? "";
                    if (baseId && overrides[role]) {
                        const derivedId = deriveWindowsTerminalPalette(baseId, role, overrides[role]);
                        if (!derivedId) {
                            created.forEach(paletteId => root.terminalPalettes.removeScheme(paletteId));
                            return null;
                        }
                        created.push(derivedId);
                        references[reference] = derivedId;
                    } else {
                        references[reference] = baseId;
                    }
                    continue;
                }
                const id = root.terminalPalettes.importWindowsTerminalScheme(data);
                if (!id) {
                    created.forEach(paletteId => root.terminalPalettes.removeScheme(paletteId));
                    return null;
                }
                created.push(id);
                references[reference] = id;
            }
            return {references: references, created: created};
        }
        function openExport(name: string): void {
            importing = false;
            sourceName = name;
            review = root.terminalPresets.reviewPresetExport(name, true, true, true, true, true);
            resetChoices();
            nameField.text = name;
            open();
        }
        function commit(): void {
            if (!review.valid) return;
            if (importing) {
                let paletteImport = {references: {colorScheme: "", lightColorScheme: "", darkColorScheme: ""}, created: []};
                if (review.sourceFormat === "Windows Terminal" && includeAppearance.checked) {
                    paletteImport = createWindowsTerminalPalettes();
                    if (!paletteImport) { message = root.terminalPalettes.errorString; return; }
                } else if (review.sourceFormat === "kitty" && review.kittyPaletteAvailable && includeAppearance.checked) {
                    const id = root.terminalPalettes.importKittyPaletteForPreset(review.kittyPalette, sourceFile);
                    if (!id) { message = root.terminalPalettes.errorString; return; }
                    paletteImport.references.colorScheme = id;
                    paletteImport.created.push(id);
                }
                const imported = review.sourceFormat === "Windows Terminal"
                    ? root.terminalPresets.importReviewedWindowsTerminalProfile(sourceFile, review.revision, sourceProfileId,
                        nameField.text.trim(), includeCommand.checked, includeDirectory.checked, includeAppearance.checked,
                        paletteImport.references.colorScheme, paletteImport.references.lightColorScheme,
                        paletteImport.references.darkColorScheme, paletteImport.references.unfocusedColorScheme,
                        paletteImport.references.unfocusedLightColorScheme, paletteImport.references.unfocusedDarkColorScheme)
                    : review.sourceFormat === "Tabby SSH"
                    ? root.terminalPresets.importReviewedTabbyProfile(sourceFile, review.revision, sourceProfileId,
                        nameField.text.trim(), includeCommand.checked)
                    : review.sourceFormat === "Termius Host"
                    ? root.terminalPresets.importReviewedTermiusHost(sourceFile, review.revision, sourceProfileId,
                        nameField.text.trim(), includeCommand.checked, saveAsTermiusHost.checked)
                    : review.sourceFormat === "OpenSSH"
                    ? root.terminalPresets.importReviewedOpenSshHost(sourceFile, review.revision, sourceProfileId,
                        nameField.text.trim(), includeCommand.checked)
                    : root.terminalPresets.importReviewedPreset(sourceFile, review.revision, nameField.text.trim(),
                        includeCommand.checked, includeDirectory.checked, includeContainer.checked, includeAppearance.checked,
                        includeKeyboardMappings.checked, paletteImport.references.colorScheme, includeKittyModes.checked);
                if (imported) {
                    if (includeWindowImage.checked || includeTabWidthMode.checked || includeNewTabPosition.checked || includeShowTabsFullscreen.checked || includeShowTerminalTitleInTitlebar.checked || includeUseAcrylicInTabRow.checked || includeAlwaysShowTabs.checked || includeConfirmCloseAllTabs.checked || includeAlwaysOnTop.checked) {
                        if (includeWindowImage.checked)
                            root.appSettings.profileBackgroundImageAcrossWindow = review.profileBackgroundImageAcrossWindow === 1;
                        if (includeTabWidthMode.checked)
                            root.appSettings.tabWidthMode = review.tabWidthMode;
                        if (includeNewTabPosition.checked)
                            root.appSettings.newTabPosition = review.newTabPosition;
                        if (includeShowTabsFullscreen.checked)
                            root.appSettings.showTabsFullscreen = review.showTabsFullscreen === 1;
                        if (includeShowTerminalTitleInTitlebar.checked)
                            root.appSettings.showTerminalTitleInTitlebar = review.showTerminalTitleInTitlebar === 1;
                        if (includeUseAcrylicInTabRow.checked)
                            root.appSettings.useAcrylicInTabRow = review.useAcrylicInTabRow === 1;
                        if (includeAlwaysShowTabs.checked)
                            root.appSettings.autoHideTabBar = review.alwaysShowTabs === 0;
                        if (includeConfirmCloseAllTabs.checked)
                            root.appSettings.confirmCloseAllTabs = review.confirmCloseAllTabs === 1;
                        if (includeAlwaysOnTop.checked)
                            root.appSettings.alwaysOnTop = review.alwaysOnTop === 1;
                        root.appSettings.save();
                    }
                    root.editor.load(nameField.text.trim());
                    close();
                } else {
                    paletteImport.created.forEach(paletteId => root.terminalPalettes.removeScheme(paletteId));
                    message = root.terminalPresets.errorString;
                }
            } else {
                const plan = root.terminalPresets.reviewPresetExport(sourceName, includeCommand.checked, includeDirectory.checked,
                    includeContainer.checked, includeAppearance.checked, includeKeyboardMappings.checked);
                if (!plan.valid) { message = KI18n.i18nc("@info", "The preset is no longer available."); return; }
                const current = root.terminalPresets.reviewPresetExport(sourceName, true, true, true, true, true);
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
            sourceProfileId = "";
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
                    text: (transferReview.review.profiles?.length ?? 0) > 0
                        ? transferReview.review.sourceFormat === "Tabby"
                            ? KI18n.i18nc("@info", "Choose a Tabby SSH profile to review.")
                            : transferReview.review.sourceFormat === "Termius"
                            ? KI18n.i18nc("@info", "Choose a Termius host to review.")
                            : transferReview.review.sourceFormat === "OpenSSH"
                            ? KI18n.i18nc("@info", "Choose an OpenSSH host alias to review.")
                            : KI18n.i18nc("@info", "Choose a Windows Terminal profile to review.")
                        : KI18n.i18nc("@info", "Cannot read this preset file.")
                    color: Kirigami.Theme.negativeTextColor
                    wrapMode: Text.WordWrap
                }
                Controls.ComboBox {
                    id: profileSelector
                    objectName: transferReview.review.sourceFormat === "Tabby" ? "tabbyProfileSelector"
                        : transferReview.review.sourceFormat === "Termius" ? "termiusHostSelector"
                        : transferReview.review.sourceFormat === "OpenSSH" ? "openSshHostSelector" : "windowsTerminalProfileSelector"
                    property var profileList: transferReview.review.profiles ?? []
                    Layout.fillWidth: true
                    visible: transferReview.importing && profileList.length > 0
                    model: profileList
                    textRole: "name"
                    valueRole: "id"
                    currentIndex: {
                        for (let index = 0; index < profileList.length; ++index)
                            if (profileList[index].id === transferReview.sourceProfileId) return index;
                        return -1;
                    }
                    Accessible.name: transferReview.review.sourceFormat === "Tabby"
                        ? KI18n.i18nc("@label", "Tabby SSH profile to import")
                        : transferReview.review.sourceFormat === "Termius"
                        ? KI18n.i18nc("@label", "Termius host to import")
                        : transferReview.review.sourceFormat === "OpenSSH"
                        ? KI18n.i18nc("@label", "OpenSSH host alias to import")
                        : KI18n.i18nc("@label", "Windows Terminal profile to import")
                    onActivated: transferReview.chooseWindowsTerminalProfile()
                }
                Controls.TextField {
                    id: nameField
                    objectName: "presetTransferName"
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
                    id: saveAsTermiusHost
                    objectName: "saveTermiusHostConnection"
                    visible: transferReview.importing && transferReview.review.valid
                        && transferReview.review.sourceFormat === "Termius Host"
                        && transferReview.review.hostProtocol === "ssh" && !!root.sessionModel
                    text: KI18n.i18nc("@option:check", "Also add this route to saved SSH connections")
                    Accessible.description: KI18n.i18nc("@info:accessibility", "Saves the reviewed address, username, port, group and supported tags in the Connections list. Key files and passwords are not copied.")
                    onToggled: transferReview.message = ""
                }
                Controls.Label {
                    Layout.fillWidth: true
                    visible: saveAsTermiusHost.checked
                    text: KI18n.i18nc("@info", "Connection: %1 · port %2 · group %3 · tags %4",
                        transferReview.review.hostDestination ?? "", transferReview.review.hostPort ?? 22,
                        transferReview.review.hostGroup || KI18n.i18nc("@info", "none"),
                        (transferReview.review.hostTags ?? []).join(", ") || KI18n.i18nc("@info", "none"))
                    textFormat: Text.PlainText
                    wrapMode: Text.WordWrap
                }
                Controls.Label {
                    Layout.fillWidth: true
                    visible: transferReview.hostNameConflict()
                    text: KI18n.i18nc("@info", "A saved SSH connection already uses this name. Choose a different name; existing connections are never replaced by migration.")
                    color: Kirigami.Theme.negativeTextColor
                    wrapMode: Text.WordWrap
                }
                Controls.CheckBox {
                    id: includeCommand
                    objectName: "presetImportCommand"
                    text: transferReview.review.sourceFormat === "Tabby SSH"
                        ? KI18n.i18nc("@option:check", "Include SSH launch and transport options")
                        : transferReview.review.sourceFormat === "Termius Host"
                        ? KI18n.i18nc("@option:check", "Include host launch options")
                        : transferReview.review.sourceFormat === "OpenSSH"
                        ? KI18n.i18nc("@option:check", "Include SSH launch and transport options")
                        : KI18n.i18nc("@option:check", "Include executable and arguments")
                    enabled: transferReview.review.valid && (transferReview.review.command?.length ?? 0) > 0
                    Accessible.description: !transferReview.review.valid
                        ? KI18n.i18nc("@info:accessibility", "The source preset could not be read.")
                        : !enabled
                            ? KI18n.i18nc("@info:accessibility", "This preset has no executable or arguments to include.")
                            : KI18n.i18nc("@info:accessibility", "Review the command before including it. It may contain sensitive information.")
                }
                Controls.TextArea {
                    Layout.fillWidth: true
                    Accessible.name: KI18n.i18nc("@label", "Preset executable and arguments preview")
                    Accessible.description: KI18n.i18nc("@info:accessibility", "Read-only preview. Select text to copy it.")
                    text: JSON.stringify(transferReview.review.command ?? [], null, 2)
                    textFormat: TextEdit.PlainText
                    readOnly: true
                    selectByMouse: true
                    wrapMode: TextEdit.WrapAnywhere
                }
                ColumnLayout {
                    objectName: "openSshRouteDetails"
                    Layout.fillWidth: true
                    visible: transferReview.importing && transferReview.review.valid
                        && transferReview.review.sourceFormat === "OpenSSH"
                    spacing: Kirigami.Units.smallSpacing
                    Controls.Label {
                        Layout.fillWidth: true
                        text: KI18n.i18nc("@title", "Resolved SSH route")
                        font.bold: true
                    }
                    Controls.Label {
                        objectName: "openSshRouteLimitations"
                        Layout.fillWidth: true
                        text: (transferReview.review.routeLimitations ?? []).join(" ")
                        textFormat: Text.PlainText
                        wrapMode: Text.WordWrap
                    }
                    Repeater {
                        model: transferReview.review.routeDetails ?? []
                        delegate: ColumnLayout {
                            Layout.fillWidth: true
                            spacing: 0
                            Controls.Label {
                                Layout.fillWidth: true
                                text: KI18n.i18nc("@info", "%1: %2", modelData.name, modelData.value)
                                textFormat: Text.PlainText
                                wrapMode: Text.WrapAnywhere
                            }
                            Controls.Label {
                                Layout.fillWidth: true
                                visible: (modelData.source ?? "").length > 0
                                text: KI18n.i18nc("@info", "From %1", modelData.source ?? "")
                                textFormat: Text.PlainText
                                font: Kirigami.Theme.smallFont
                                wrapMode: Text.WrapAnywhere
                            }
                        }
                    }
                }
                Controls.CheckBox {
                    id: includeDirectory
                    objectName: "presetImportDirectory"
                    text: KI18n.i18nc("@option:check", "Include starting directory policy")
                    enabled: transferReview.review.valid && transferReview.review.sourceFormat !== "Tabby SSH"
                        && transferReview.review.sourceFormat !== "Termius Host" && transferReview.review.sourceFormat !== "OpenSSH"
                    Accessible.description: !enabled ? KI18n.i18nc("@info:accessibility", "The source preset could not be read.") : ""
                }
                Controls.Label {
                    Layout.fillWidth: true
                    textFormat: Text.PlainText
                    text: transferReview.review.sourceFormat === "Tabby SSH" || transferReview.review.sourceFormat === "Termius Host"
                        || transferReview.review.sourceFormat === "OpenSSH"
                        ? KI18n.i18nc("@info", "No local starting directory is imported; the SSH server controls remote working directories.")
                        : transferReview.review.directoryMode === 2 ? transferReview.review.directory
                        : transferReview.review.directoryMode === 1 ? KI18n.i18nc("@info", "Home directory") : KI18n.i18nc("@info", "Current directory")
                    wrapMode: Text.WrapAnywhere
                }
                Controls.Label {
                    Layout.fillWidth: true
                    visible: !!transferReview.review.sourceDirectory && transferReview.review.directoryMode !== 2
                    text: KI18n.i18nc("@info", "Source directory not imported for this platform: %1", transferReview.review.sourceDirectory)
                    textFormat: Text.PlainText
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
                    objectName: "presetImportAppearance"
                    text: KI18n.i18nc("@option:check", "Include terminal appearance overrides")
                    enabled: transferReview.review.valid && transferReview.review.hasAppearance
                    Accessible.description: !transferReview.review.valid
                        ? KI18n.i18nc("@info:accessibility", "The source preset could not be read.")
                        : !enabled
                            ? KI18n.i18nc("@info:accessibility", "This preset follows the application appearance and has no overrides to include.")
                            : KI18n.i18nc("@info:accessibility", "Review the color scheme and font settings before including them.")
                }
                Controls.Label {
                    objectName: "portablePresetPaletteReview"
                    Layout.fillWidth: true
                    visible: transferReview.review.valid
                        && ((transferReview.review.portablePaletteCount ?? 0) > 0
                            || (transferReview.review.missingPortablePaletteIds?.length ?? 0) > 0)
                    text: {
                        const names = transferReview.review.portablePaletteNames ?? [];
                        const missing = transferReview.review.missingPortablePaletteIds ?? [];
                        return [names.length
                            ? KI18n.i18nc("@info", "Portable custom color schemes: %1", names.join(" · ") + " (" + names.length + ")") : "",
                            missing.length
                            ? KI18n.i18nc("@info", "Custom color schemes unavailable for export: %1", missing.join(" · ")) : ""]
                            .filter(Boolean).join("\n");
                    }
                    textFormat: Text.PlainText
                    wrapMode: Text.WrapAnywhere
                    Accessible.name: text
                }
                Controls.CheckBox {
                    id: includeKeyboardMappings
                    objectName: "presetTransferKeyboardMappings"
                    visible: transferReview.review.valid && !!transferReview.review.hasProfileKeyboardMappings
                    text: KI18n.i18nc("@option:check", "Include profile key mappings (%1)", transferReview.review.profileKeyboardMappingCount ?? 0)
                    Accessible.description: KI18n.i18nc("@info:accessibility", "Includes shortcut sequences, physical key identifiers, and mapped text or forwarded terminal keys for this profile. Review the values below before sharing or importing them.")
                }
                Controls.Label {
                    objectName: "presetTransferKeyboardMappingsReview"
                    Layout.fillWidth: true
                    visible: includeKeyboardMappings.checked
                    text: (transferReview.review.profileKeyboardMappings ?? []).map(mapping => {
                        const action = mapping.actionId === "terminal_send_text"
                            ? KI18n.i18nc("@info", "insert text: %1", mapping.text ?? "")
                            : mapping.actionId === "terminal_send_key"
                                ? KI18n.i18nc("@info", "forward keys: %1", mapping.forwardKey ?? "")
                                : KI18n.i18nc("@info", "ignore key");
                        const identity = mapping.matchMode === "physical"
                            ? KI18n.i18nc("@info", "%1, physical scan code 0x%2", mapping.shortcut ?? "", Number(mapping.nativeScanCode).toString(16).toUpperCase())
                            : mapping.shortcut ?? "";
                        const timeout = mapping.timeoutMs === undefined || !String(mapping.shortcut ?? "").includes(",") ? ""
                            : Number(mapping.timeoutMs) === 0 ? KI18n.i18nc("@info", " · multi-key timeout disabled")
                            : KI18n.i18nc("@info", " · %1 ms multi-key timeout", mapping.timeoutMs);
                        return identity + timeout + " → " + action;
                    }).join("\n")
                    textFormat: Text.PlainText
                    wrapMode: Text.WrapAnywhere
                    Accessible.name: text
                }
                Controls.CheckBox {
                    id: includeKittyModes
                    objectName: "presetTransferKittyModes"
                    visible: transferReview.review.valid && transferReview.review.sourceFormat === "kitty"
                        && Number(transferReview.review.kittyCustomModeCount ?? 0) > 0
                    text: KI18n.i18nc("@option:check", "Include kitty keyboard modes (%1)", transferReview.review.kittyCustomModeCount ?? 0)
                    Accessible.description: KI18n.i18nc("@info:accessibility", "Imports supported named modes, entry shortcuts, safe terminal and pane actions, and timeout rules. Modes apply only to the new preset.")
                }
                Controls.Label {
                    objectName: "presetTransferKittyModesReview"
                    Layout.fillWidth: true
                    visible: includeKittyModes.checked
                    text: (transferReview.review.kittyCustomModes ?? []).map(mode => {
                        const timeout = Number(mode.timeoutMs) === 0
                            ? KI18n.i18nc("@info", "timeout disabled")
                            : KI18n.i18nc("@info", "%1 ms timeout", mode.timeoutMs);
                        const unknown = mode.unknownKeyPolicy === "beep" ? KI18n.i18nc("@info", "unknown keys beep")
                            : mode.unknownKeyPolicy === "ignore" ? KI18n.i18nc("@info", "unknown keys are ignored")
                            : mode.unknownKeyPolicy === "end" ? KI18n.i18nc("@info", "unknown keys beep and exit")
                            : mode.unknownKeyPolicy === "passthrough_and_end" ? KI18n.i18nc("@info", "unknown keys pass through and exit")
                            : KI18n.i18nc("@info", "unknown keys pass through");
                        return mode.name + " · " + mode.entryShortcut + " · " + timeout + " · " + (mode.bindings ?? []).length + " "
                            + KI18n.i18nc("@info", "bindings") + " · " + unknown
                            + (mode.exitAfterAction ? " · " + KI18n.i18nc("@info", "exit after action") : "");
                    }).join("\n")
                    textFormat: Text.PlainText
                    wrapMode: Text.WrapAnywhere
                    Accessible.name: text
                }
                Controls.CheckBox {
                    id: includeWindowImage
                    objectName: "presetImportWindowImageAcrossPanes"
                    visible: transferReview.importing && transferReview.review.sourceFormat === "Windows Terminal"
                        && transferReview.review.profileBackgroundImageAcrossWindow >= 0
                    text: KI18n.i18nc("@option:check", "Also apply the app-wide image-across-panes setting")
                    Accessible.description: transferReview.review.profileBackgroundImageAcrossWindow === 1
                        ? KI18n.i18nc("@info:accessibility", "The source setting is enabled. Applying it affects all kwiNG windows.")
                        : KI18n.i18nc("@info:accessibility", "The source setting is disabled. Applying it affects all kwiNG windows.")
                }
                Controls.Label {
                    Layout.fillWidth: true
                    visible: transferReview.importing && transferReview.review.sourceFormat === "Windows Terminal"
                        && transferReview.review.profileBackgroundImageAcrossWindow >= 0
                    text: transferReview.review.profileBackgroundImageAcrossWindow === 1
                        ? KI18n.i18nc("@info", "Windows Terminal image-across-panes setting: enabled")
                        : KI18n.i18nc("@info", "Windows Terminal image-across-panes setting: disabled")
                }
                Controls.CheckBox {
                    id: includeTabWidthMode
                    objectName: "presetImportTabWidthMode"
                    visible: transferReview.importing && transferReview.review.sourceFormat === "Windows Terminal"
                        && transferReview.review.tabWidthMode >= 0
                    text: KI18n.i18nc("@option:check", "Also apply the app-wide tab width mode")
                    Accessible.description: transferReview.review.tabWidthMode === 0
                        ? KI18n.i18nc("@info:accessibility", "The source setting uses equal-width tabs. Applying it affects all kwiNG windows.")
                        : transferReview.review.tabWidthMode === 1
                            ? KI18n.i18nc("@info:accessibility", "The source setting sizes tabs by title length. Applying it affects all kwiNG windows.")
                            : KI18n.i18nc("@info:accessibility", "The source setting compacts inactive tabs. Applying it affects all kwiNG windows.")
                }
                Controls.Label {
                    Layout.fillWidth: true
                    visible: transferReview.importing && transferReview.review.sourceFormat === "Windows Terminal"
                        && transferReview.review.tabWidthMode >= 0
                    text: transferReview.review.tabWidthMode === 0
                        ? KI18n.i18nc("@info", "Windows Terminal tab width mode: equal")
                        : transferReview.review.tabWidthMode === 1
                            ? KI18n.i18nc("@info", "Windows Terminal tab width mode: title length")
                            : KI18n.i18nc("@info", "Windows Terminal tab width mode: compact")
                }
                Controls.CheckBox {
                    id: includeNewTabPosition
                    objectName: "presetImportNewTabPosition"
                    visible: transferReview.importing && transferReview.review.sourceFormat === "Windows Terminal"
                        && transferReview.review.newTabPosition >= 0
                    text: KI18n.i18nc("@option:check", "Also apply the app-wide new tab position")
                    Accessible.description: transferReview.review.newTabPosition === 0
                        ? KI18n.i18nc("@info:accessibility", "The source places new tabs after the current tab. Applying it affects all kwiNG windows.")
                        : KI18n.i18nc("@info:accessibility", "The source places new tabs at the end of the tab row. Applying it affects all kwiNG windows.")
                }
                Controls.Label {
                    Layout.fillWidth: true
                    visible: transferReview.importing && transferReview.review.sourceFormat === "Windows Terminal"
                        && transferReview.review.newTabPosition >= 0
                    text: transferReview.review.newTabPosition === 0
                        ? KI18n.i18nc("@info", "Windows Terminal new tab position: after current tab")
                        : KI18n.i18nc("@info", "Windows Terminal new tab position: after last tab")
                }
                Controls.CheckBox {
                    id: includeShowTabsFullscreen
                    objectName: "presetImportShowTabsFullscreen"
                    visible: transferReview.importing && transferReview.review.sourceFormat === "Windows Terminal"
                        && transferReview.review.showTabsFullscreen >= 0
                    text: KI18n.i18nc("@option:check", "Also apply the app-wide full-screen tab visibility")
                    Accessible.description: transferReview.review.showTabsFullscreen === 1
                        ? KI18n.i18nc("@info:accessibility", "The source keeps tabs visible in full screen. Applying it affects all kwiNG windows.")
                        : KI18n.i18nc("@info:accessibility", "The source hides tabs in full screen. Applying it affects all kwiNG windows.")
                }
                Controls.Label {
                    Layout.fillWidth: true
                    visible: transferReview.importing && transferReview.review.sourceFormat === "Windows Terminal"
                        && transferReview.review.showTabsFullscreen >= 0
                    text: transferReview.review.showTabsFullscreen === 1
                        ? KI18n.i18nc("@info", "Windows Terminal tabs remain visible in full screen")
                        : KI18n.i18nc("@info", "Windows Terminal tabs hide in full screen")
                }
                Controls.CheckBox {
                    id: includeShowTerminalTitleInTitlebar
                    objectName: "presetImportShowTerminalTitleInTitlebar"
                    visible: transferReview.importing && transferReview.review.sourceFormat === "Windows Terminal"
                        && transferReview.review.showTerminalTitleInTitlebar >= 0
                    text: KI18n.i18nc("@option:check", "Also apply the app-wide active terminal title")
                    Accessible.description: transferReview.review.showTerminalTitleInTitlebar === 1
                        ? KI18n.i18nc("@info:accessibility", "The source shows the selected terminal title in the window title bar. Applying it affects all kwiNG windows.")
                        : KI18n.i18nc("@info:accessibility", "The source shows the application name in the window title bar. Applying it affects all kwiNG windows.")
                }
                Controls.Label {
                    Layout.fillWidth: true
                    visible: transferReview.importing && transferReview.review.sourceFormat === "Windows Terminal"
                        && transferReview.review.showTerminalTitleInTitlebar >= 0
                    text: transferReview.review.showTerminalTitleInTitlebar === 1
                        ? KI18n.i18nc("@info", "Windows Terminal uses the selected terminal title")
                        : KI18n.i18nc("@info", "Windows Terminal uses its application name")
                }
                Controls.CheckBox {
                    id: includeUseAcrylicInTabRow
                    objectName: "presetImportUseAcrylicInTabRow"
                    visible: transferReview.importing && transferReview.review.sourceFormat === "Windows Terminal"
                        && transferReview.review.useAcrylicInTabRow >= 0
                    text: KI18n.i18nc("@option:check", "Also apply the app-wide acrylic tab row")
                    Accessible.description: transferReview.review.useAcrylicInTabRow === 1
                        ? KI18n.i18nc("@info:accessibility", "The source uses a translucent acrylic tab row. Applying it affects all kwiNG windows.")
                        : KI18n.i18nc("@info:accessibility", "The source uses an opaque tab row. Applying it affects all kwiNG windows.")
                }
                Controls.Label {
                    Layout.fillWidth: true
                    visible: transferReview.importing && transferReview.review.sourceFormat === "Windows Terminal"
                        && transferReview.review.useAcrylicInTabRow >= 0
                    text: transferReview.review.useAcrylicInTabRow === 1
                        ? KI18n.i18nc("@info", "Windows Terminal uses acrylic in the tab row")
                        : KI18n.i18nc("@info", "Windows Terminal uses an opaque tab row")
                }
                Controls.CheckBox {
                    id: includeAlwaysShowTabs
                    objectName: "presetImportAlwaysShowTabs"
                    visible: transferReview.importing && transferReview.review.sourceFormat === "Windows Terminal"
                        && transferReview.review.showTabsInTitlebar === 0 && transferReview.review.alwaysShowTabs >= 0
                    text: KI18n.i18nc("@option:check", "Also apply the app-wide single-tab visibility preference")
                    Accessible.description: transferReview.review.alwaysShowTabs === 1
                        ? KI18n.i18nc("@info:accessibility", "Keep the tab row visible when only one tab is open. Applying it affects all kwiNG windows.")
                        : KI18n.i18nc("@info:accessibility", "Hide the tab row when only one tab is open. Applying it affects all kwiNG windows.")
                }
                Controls.Label {
                    objectName: "presetImportShowTabsInTitlebarUnsupported"
                    Layout.fillWidth: true
                    visible: transferReview.importing && transferReview.review.sourceFormat === "Windows Terminal"
                        && transferReview.review.showTabsInTitlebar >= 0
                    text: transferReview.review.showTabsInTitlebar === 1
                        ? KI18n.i18nc("@info", "Windows Terminal merges tabs into its title bar; kwiNG keeps its desktop title bar and tab row separate")
                        : KI18n.i18nc("@info", "Windows Terminal keeps a separate title bar above its tab row")
                }
                Controls.Label {
                    objectName: "presetImportAlwaysShowTabsReview"
                    Layout.fillWidth: true
                    visible: transferReview.importing && transferReview.review.sourceFormat === "Windows Terminal"
                        && transferReview.review.showTabsInTitlebar >= 0 && transferReview.review.alwaysShowTabs >= 0
                    text: transferReview.review.showTabsInTitlebar === 1
                        ? KI18n.i18nc("@info", "Windows Terminal ignores this setting while tabs are in its title bar")
                        : (transferReview.review.alwaysShowTabs === 1
                            ? KI18n.i18nc("@info", "Windows Terminal keeps tabs visible with one tab")
                            : KI18n.i18nc("@info", "Windows Terminal hides tabs when only one tab is open"))
                }
                Controls.CheckBox {
                    id: includeConfirmCloseAllTabs
                    objectName: "presetImportConfirmCloseAllTabs"
                    visible: transferReview.importing && transferReview.review.sourceFormat === "Windows Terminal"
                        && transferReview.review.confirmCloseAllTabs >= 0
                    text: KI18n.i18nc("@option:check", "Also apply the app-wide multi-tab close confirmation")
                    Accessible.description: transferReview.review.confirmCloseAllTabs === 1
                        ? KI18n.i18nc("@info:accessibility", "The source confirms before closing a window with multiple tabs. Applying it affects all kwiNG windows.")
                        : KI18n.i18nc("@info:accessibility", "The source does not confirm before closing a window with multiple tabs. Applying it affects all kwiNG windows.")
                }
                Controls.Label {
                    Layout.fillWidth: true
                    visible: transferReview.importing && transferReview.review.sourceFormat === "Windows Terminal"
                        && transferReview.review.confirmCloseAllTabs >= 0
                    text: transferReview.review.confirmCloseAllTabs === 1
                        ? KI18n.i18nc("@info", "Windows Terminal confirms when closing a window with multiple tabs")
                        : KI18n.i18nc("@info", "Windows Terminal does not confirm when closing a window with multiple tabs")
                }
                Controls.CheckBox {
                    id: includeAlwaysOnTop
                    objectName: "presetImportAlwaysOnTop"
                    visible: transferReview.importing && transferReview.review.sourceFormat === "Windows Terminal"
                        && transferReview.review.alwaysOnTop >= 0
                    text: KI18n.i18nc("@option:check", "Also apply the app-wide always-on-top mode")
                    Accessible.description: transferReview.review.alwaysOnTop === 1
                        ? KI18n.i18nc("@info:accessibility", "The source keeps terminal windows above other windows. Applying it affects all kwiNG windows.")
                        : KI18n.i18nc("@info:accessibility", "The source does not keep terminal windows above other windows. Applying it affects all kwiNG windows.")
                }
                Controls.Label {
                    Layout.fillWidth: true
                    visible: transferReview.importing && transferReview.review.sourceFormat === "Windows Terminal"
                        && transferReview.review.alwaysOnTop >= 0
                    text: transferReview.review.alwaysOnTop === 1
                        ? KI18n.i18nc("@info", "Windows Terminal windows stay on top")
                        : KI18n.i18nc("@info", "Windows Terminal windows use normal stacking order")
                }
                Controls.Label {
                    objectName: "kittyPresetAppearanceReview"
                    Layout.fillWidth: true
                    visible: transferReview.review.sourceFormat === "kitty" && !!transferReview.review.hasAppearance
                    text: [transferReview.review.kittyPaletteAvailable ? KI18n.i18nc("@info", "Inline kitty palette will be saved with the preset") : "",
                           transferReview.kittyPaletteSummary(),
                           transferReview.review.fontFamily || "",
                           transferReview.review.fontPointSize > 0 ? KI18n.i18nc("@info", "%1 pt", transferReview.review.fontPointSize) : "",
                           transferReview.review.backgroundOpacity >= 0 ? KI18n.i18nc("@info", "%1% opacity", Math.round(transferReview.review.backgroundOpacity * 100)) : "",
                           transferReview.review.padding ? KI18n.i18nc("@info", "Padding: %1", transferReview.review.padding) : "",
                           transferReview.review.cursorShape ? KI18n.i18nc("@info", "Cursor: %1", transferReview.review.cursorShape) : "",
                           transferReview.review.scrollbarState ? KI18n.i18nc("@info", "Scrollbar: %1", transferReview.review.scrollbarState) : ""].filter(Boolean).join(" · ")
                    textFormat: Text.PlainText
                    wrapMode: Text.WrapAnywhere
                }
                Controls.Label {
                    Layout.fillWidth: true
                    visible: !!transferReview.review.hasAppearance && transferReview.review.sourceFormat !== "kitty"
                    text: transferReview.review.sourceFormat === "Windows Terminal"
                        && (transferReview.review.windowsTerminalPaletteNames?.length ?? 0) > 0
                        ? [KI18n.i18nc("@info", "Color schemes: %1", transferReview.review.windowsTerminalPaletteNames.join(" · ")),
                           transferReview.windowsTerminalOverrideSummary(),
                           transferReview.review.fontFamily || KI18n.i18nc("@info", "Application font"),
                           transferReview.review.fontPointSize > 0 ? KI18n.i18nc("@info", "%1 pt", transferReview.review.fontPointSize) : KI18n.i18nc("@info", "Application font size"),
                           transferReview.review.fontWeight > 0 ? KI18n.i18nc("@info", "Weight %1", transferReview.review.fontWeight) : KI18n.i18nc("@info", "Application font weight"),
                           transferReview.review.intenseTextStyle ? KI18n.i18nc("@info", "Intense text: %1", transferReview.review.intenseTextStyle) : KI18n.i18nc("@info", "Application intense text style"),
                           transferReview.review.cursorShape ? KI18n.i18nc("@info", "Cursor: %1", transferReview.review.cursorShape) : KI18n.i18nc("@info", "Application cursor shape"),
                           transferReview.review.cursorHeight > 0 ? KI18n.i18nc("@info", "%1% vintage cursor height", transferReview.review.cursorHeight) : KI18n.i18nc("@info", "Default cursor height"),
                           transferReview.review.unfocusedCursorShape ? KI18n.i18nc("@info", "Unfocused cursor: %1", transferReview.review.unfocusedCursorShape) : KI18n.i18nc("@info", "Unfocused cursor shape follows focused"),
                           transferReview.review.unfocusedCursorHeight > 0 ? KI18n.i18nc("@info", "%1% unfocused cursor height", transferReview.review.unfocusedCursorHeight) : KI18n.i18nc("@info", "Unfocused cursor height follows focused"),
                           transferReview.review.tabColor ? KI18n.i18nc("@info", "Tab color: %1", transferReview.review.tabColor) : KI18n.i18nc("@info", "Application tab color"),
                           transferReview.review.tabTitle ? KI18n.i18nc("@info", "Initial tab title: %1", transferReview.review.tabTitle) : KI18n.i18nc("@info", "Initial tab title follows the terminal"),
                           transferReview.review.suppressApplicationTitle ? KI18n.i18nc("@info", "Profile title stays fixed") : KI18n.i18nc("@info", "Terminal title changes are allowed"),
                           transferReview.review.hidden ? KI18n.i18nc("@info", "Hidden from new session menus") : KI18n.i18nc("@info", "Shown in new session menus"),
                           transferReview.review.icon ? KI18n.i18nc("@info", "Profile icon: %1", transferReview.review.icon) : KI18n.i18nc("@info", "No profile icon"),
                           root.acrylicMaterialLabel(transferReview.review.useAcrylic, KI18n.i18nc("@info", "Application background material")),
                           root.acrylicMaterialLabel(transferReview.review.unfocusedUseAcrylic, KI18n.i18nc("@info", "Unfocused material follows focused")),
                           root.retroEffectLabel(transferReview.review.retroTerminalEffect, KI18n.i18nc("@info", "Application CRT effect")),
                           root.retroEffectLabel(transferReview.review.unfocusedRetroTerminalEffect, KI18n.i18nc("@info", "Unfocused CRT effect follows focused")),
                           Object.keys(transferReview.review.fontFeatures ?? {}).length > 0 ? KI18n.i18nc("@info", "Features %1", JSON.stringify(transferReview.review.fontFeatures)) : KI18n.i18nc("@info", "No font feature overrides"),
                           Object.keys(transferReview.review.fontAxes ?? {}).length > 0 ? KI18n.i18nc("@info", "Axes %1", JSON.stringify(transferReview.review.fontAxes)) : KI18n.i18nc("@info", "No variable font axes"),
                           transferReview.review.backgroundOpacity >= 0 ? KI18n.i18nc("@info", "%1% focused opacity", Math.round(transferReview.review.backgroundOpacity * 100)) : KI18n.i18nc("@info", "Application background opacity"),
                           transferReview.review.unfocusedBackgroundOpacity >= 0 ? KI18n.i18nc("@info", "%1% unfocused opacity", Math.round(transferReview.review.unfocusedBackgroundOpacity * 100)) : KI18n.i18nc("@info", "Unfocused opacity follows focused"),
                           transferReview.review.padding || KI18n.i18nc("@info", "Application padding"),
                           transferReview.review.scrollbarState || KI18n.i18nc("@info", "Application scrollbar visibility"),
                           transferReview.review.backgroundImageSource || KI18n.i18nc("@info", "No background image"),
                           KI18n.i18nc("@info", "%1% image opacity", Math.round(transferReview.review.backgroundImageOpacity * 100)),
                           transferReview.review.backgroundImageStretchMode,
                           transferReview.review.backgroundImageAlignment,
                           transferReview.review.unfocusedBackgroundImageOverride
                               ? KI18n.i18nc("@info", "Unfocused image: %1, %2% opacity, %3, %4", transferReview.review.unfocusedBackgroundImageSource || KI18n.i18nc("@info", "None"), Math.round(transferReview.review.unfocusedBackgroundImageOpacity * 100), transferReview.review.unfocusedBackgroundImageStretchMode, transferReview.review.unfocusedBackgroundImageAlignment)
                               : KI18n.i18nc("@info", "Unfocused image follows focused")].join(" · ")
                        : [transferReview.review.colorScheme || KI18n.i18nc("@info", "Application color scheme"),
                           transferReview.review.lightColorScheme
                               ? KI18n.i18nc("@info", "Light: %1", root.presetColorSchemeName(transferReview.review.lightColorScheme))
                               : KI18n.i18nc("@info", "Application light scheme"),
                           transferReview.review.darkColorScheme
                               ? KI18n.i18nc("@info", "Dark: %1", root.presetColorSchemeName(transferReview.review.darkColorScheme))
                               : KI18n.i18nc("@info", "Application dark scheme"),
                           transferReview.review.fontFamily || KI18n.i18nc("@info", "Application font"),
                           transferReview.review.fontPointSize > 0 ? KI18n.i18nc("@info", "%1 pt", transferReview.review.fontPointSize) : KI18n.i18nc("@info", "Application font size"),
                           transferReview.review.fontWeight > 0 ? KI18n.i18nc("@info", "Weight %1", transferReview.review.fontWeight) : KI18n.i18nc("@info", "Application font weight"),
                           transferReview.review.intenseTextStyle ? KI18n.i18nc("@info", "Intense text: %1", transferReview.review.intenseTextStyle) : KI18n.i18nc("@info", "Application intense text style"),
                           transferReview.review.cursorShape ? KI18n.i18nc("@info", "Cursor: %1", transferReview.review.cursorShape) : KI18n.i18nc("@info", "Application cursor shape"),
                           transferReview.review.cursorHeight > 0 ? KI18n.i18nc("@info", "%1% vintage cursor height", transferReview.review.cursorHeight) : KI18n.i18nc("@info", "Default cursor height"),
                           transferReview.review.unfocusedCursorShape ? KI18n.i18nc("@info", "Unfocused cursor: %1", transferReview.review.unfocusedCursorShape) : KI18n.i18nc("@info", "Unfocused cursor shape follows focused"),
                           transferReview.review.unfocusedCursorHeight > 0 ? KI18n.i18nc("@info", "%1% unfocused cursor height", transferReview.review.unfocusedCursorHeight) : KI18n.i18nc("@info", "Unfocused cursor height follows focused"),
                           transferReview.review.tabColor ? KI18n.i18nc("@info", "Tab color: %1", transferReview.review.tabColor) : KI18n.i18nc("@info", "Application tab color"),
                           transferReview.review.tabTitle ? KI18n.i18nc("@info", "Initial tab title: %1", transferReview.review.tabTitle) : KI18n.i18nc("@info", "Initial tab title follows the terminal"),
                           transferReview.review.suppressApplicationTitle ? KI18n.i18nc("@info", "Profile title stays fixed") : KI18n.i18nc("@info", "Terminal title changes are allowed"),
                           transferReview.review.hidden ? KI18n.i18nc("@info", "Hidden from new session menus") : KI18n.i18nc("@info", "Shown in new session menus"),
                           transferReview.review.icon ? KI18n.i18nc("@info", "Profile icon: %1", transferReview.review.icon) : KI18n.i18nc("@info", "No profile icon"),
                           root.acrylicMaterialLabel(transferReview.review.useAcrylic, KI18n.i18nc("@info", "Application background material")),
                           root.acrylicMaterialLabel(transferReview.review.unfocusedUseAcrylic, KI18n.i18nc("@info", "Unfocused material follows focused")),
                           root.retroEffectLabel(transferReview.review.retroTerminalEffect, KI18n.i18nc("@info", "Application CRT effect")),
                           root.retroEffectLabel(transferReview.review.unfocusedRetroTerminalEffect, KI18n.i18nc("@info", "Unfocused CRT effect follows focused")),
                           Object.keys(transferReview.review.fontFeatures ?? {}).length > 0 ? KI18n.i18nc("@info", "Features %1", JSON.stringify(transferReview.review.fontFeatures)) : KI18n.i18nc("@info", "No font feature overrides"),
                           Object.keys(transferReview.review.fontAxes ?? {}).length > 0 ? KI18n.i18nc("@info", "Axes %1", JSON.stringify(transferReview.review.fontAxes)) : KI18n.i18nc("@info", "No variable font axes"),
                           transferReview.review.backgroundOpacity >= 0 ? KI18n.i18nc("@info", "%1% focused opacity", Math.round(transferReview.review.backgroundOpacity * 100)) : KI18n.i18nc("@info", "Application background opacity"),
                           transferReview.review.unfocusedBackgroundOpacity >= 0 ? KI18n.i18nc("@info", "%1% unfocused opacity", Math.round(transferReview.review.unfocusedBackgroundOpacity * 100)) : KI18n.i18nc("@info", "Unfocused opacity follows focused"),
                           transferReview.review.padding || KI18n.i18nc("@info", "Application padding"),
                           transferReview.review.scrollbarState || KI18n.i18nc("@info", "Application scrollbar visibility"),
                           transferReview.review.backgroundImageSource || KI18n.i18nc("@info", "No background image"),
                           KI18n.i18nc("@info", "%1% image opacity", Math.round(transferReview.review.backgroundImageOpacity * 100)),
                           transferReview.review.backgroundImageStretchMode,
                           transferReview.review.backgroundImageAlignment,
                           transferReview.review.unfocusedBackgroundImageOverride
                               ? KI18n.i18nc("@info", "Unfocused image: %1, %2% opacity, %3, %4", transferReview.review.unfocusedBackgroundImageSource || KI18n.i18nc("@info", "None"), Math.round(transferReview.review.unfocusedBackgroundImageOpacity * 100), transferReview.review.unfocusedBackgroundImageStretchMode, transferReview.review.unfocusedBackgroundImageAlignment)
                               : KI18n.i18nc("@info", "Unfocused image follows focused")].join(" · ")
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
                    visible: transferReview.visibleOmissions().length > 0
                    text: KI18n.i18nc("@info", "Not imported: %1", transferReview.visibleOmissions().join(", "))
                    textFormat: Text.PlainText
                    wrapMode: Text.WrapAnywhere
                }
                Controls.Label {
                    Layout.fillWidth: true
                    text: transferReview.message
                    visible: text.length > 0
                    wrapMode: Text.WordWrap
                    Accessible.role: Accessible.StatusBar
                    Accessible.name: text
                    onTextChanged: if (visible && text.length > 0) Accessible.announce(text, Accessible.Polite)
                }
            }
        }
        footer: Controls.DialogButtonBox {
            Controls.Button {
                text: transferReview.importing ? KI18n.i18nc("@action:button", "Import selected fields") : KI18n.i18nc("@action:button", "Choose export file…")
                enabled: transferReview.review.valid && (!transferReview.importing
                    || (nameField.text.trim().length > 0 && !root.terminalPresets.names.includes(nameField.text.trim())
                        && !transferReview.hostNameConflict()))
                Accessible.description: !transferReview.review.valid
                    ? KI18n.i18nc("@info:accessibility", "The source preset could not be read.")
                    : transferReview.importing && nameField.text.trim().length === 0
                        ? KI18n.i18nc("@info:accessibility", "Enter a unique preset name to continue.")
                        : transferReview.importing && root.terminalPresets.names.includes(nameField.text.trim())
                            ? KI18n.i18nc("@info:accessibility", "Choose another name. Existing presets cannot be replaced.")
                        : transferReview.hostNameConflict()
                            ? KI18n.i18nc("@info:accessibility", "Choose another name. Existing SSH connections cannot be replaced by migration.")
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
