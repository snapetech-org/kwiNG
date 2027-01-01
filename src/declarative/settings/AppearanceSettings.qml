// SPDX-FileCopyrightText: 2026 Eike Hein <hein@kde.org>
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL

pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls as Controls
import QtQuick.Dialogs
import QtQuick.Layouts
import org.kde.ki18n
import org.kde.kirigami as Kirigami
import org.kde.kirigami.forms as Forms
import io.github.snapetech_org.kwing

SettingsPage {
    id: root

    required property AppSettings appSettings
    preferences: appSettings
    required property ColorSchemeModel terminalPalettes
    property bool showWindowSettings: true
    readonly property bool fontSaveFailed: root.appSettings.saveFailed
    property bool desktopWallpaperAvailable: false
    property bool desktopWallpaperReady: false
    property Kirigami.Action autoHideTabBarAction: null
    property string schemeExportId: ""
    readonly property var pairedColorSchemes: [{
        id: "",
        name: KI18n.i18nc("@item:inlistbox", "Follow Terminal setting")
    }].concat(root.terminalPalettes.entries)

    function storeFontSize(points: real): void {
        root.appSettings.saveFontSize(points);
    }

    function reviewThemeImport(files: var): void {
        root.showThemeImportReview(root.terminalPalettes.reviewSchemeImports(files));
    }

    function showThemeImportReview(result: var): void {
        themeImportReview.revision = result.revision ?? "";
        themeImportReview.items = result.entries ?? [];
        themeImportReview.message = result.valid ? "" : (result.error ?? KI18n.i18nc("@info", "The selected color schemes could not be reviewed."));
        themeImportReview.open();
    }

    function browseOnlineSchemes(): void {
        schemeCatalogLoader.active = true;
        (schemeCatalogLoader.item as ColorSchemeCatalog).open();
    }

    objectName: "appearanceSettings"
    title: KI18n.i18nc("@title:window", "Appearance")
    defaultsVisible: true
    defaultsEnabled: root.appSettings.canResetAppearance || (root.showWindowSettings && WindowColorSchemes.currentIndex > 0)

    onRestoreDefaultsRequested: {
        root.appSettings.resetAppearanceDefaults();
        root.appSettings.saveChanges();

        if (root.showWindowSettings) {
            WindowColorSchemes.currentIndex = 0;
        }
    }

    header: Kirigami.InlineMessage {
        visible: text.length > 0
        readonly property string message: root.fontSaveFailed
            ? KI18n.i18nc("@info", "Could not save appearance settings. Check that your configuration file is writable.")
            : root.terminalPalettes.errorString
        text: TextFormatting.plainTextToHtml(message)
        Accessible.role: Accessible.StatusBar
        Accessible.name: message
        onTextChanged: if (visible && this.text.length > 0) Accessible.announce(message, Accessible.Polite)
        type: Kirigami.MessageType.Error
    }

    Forms.Form {
        Forms.FormGroup {
            title: KI18n.i18nc("@title:group", "Text")

            Forms.FormEntry {
                id: sizeEntry

                title: KI18n.i18nc("@label:spinbox", "Default font size (pt):") + root.lockSuffix(root.appSettings.fontSizeLocked)
                subtitle: root.appSettings.followsSystemFontSize
                    ? KI18n.i18nc("@info", "Following the system size. Enter a size for new windows, tabs and panes.")
                    : KI18n.i18nc("@info", "Applies to new windows, tabs and panes. Reset Zoom returns to this size.")

                contentItem: RowLayout {
                    Kirigami.FormData.buddyFor: fontSize
                    spacing: Kirigami.Units.smallSpacing

                    Controls.SpinBox {
                        id: fontSize

                        objectName: "fontSizeSetting"
                        enabled: !root.appSettings.fontSizeLocked
                        Accessible.name: KI18n.i18nc("@label:spinbox", "Default font size in points")
                        Accessible.description: enabled ? sizeEntry.subtitle : root.lockedSettingDescription(true)
                        editable: true
                        from: 60
                        to: 720
                        stepSize: 5
                        value: Math.round(root.appSettings.fontPointSize * 10)
                        textFromValue: (value, locale) => Number(value / 10).toLocaleString(locale, 'f', 1)
                        valueFromText: (text, locale) => {
                            const points = Number.fromLocaleString(locale, text);
                            return Number.isFinite(points) ? Math.round(points * 10) : fontSize.value;
                        }

                        validator: DoubleValidator {
                            bottom: fontSize.from / 10
                            top: fontSize.to / 10
                            decimals: 1
                            notation: DoubleValidator.StandardNotation
                            locale: fontSize.locale.name
                        }

                        onValueModified: root.storeFontSize(value / 10)
                    }

                    Controls.Button {
                        objectName: "resetFontSizeButton"
                        text: KI18n.i18nc("@action:button", "Use System Size")
                        enabled: !root.appSettings.fontSizeLocked && !root.appSettings.followsSystemFontSize
                        Accessible.description: KI18n.i18nc("@info:accessibility", "Follow the desktop font size without changing the font family.")
                        onClicked: root.storeFontSize(0)
                    }
                }
            }

            Forms.FormEntry {
                contentItem: Controls.CheckBox {
                    objectName: "systemFontSetting"
                    Layout.fillWidth: true
                    text: KI18n.i18nc("@option:check", "Use system fixed-width font family") + root.lockSuffix(root.appSettings.isUseSystemFontImmutable)
                    enabled: !root.appSettings.isUseSystemFontImmutable
                    Accessible.description: root.lockedSettingDescription(root.appSettings.isUseSystemFontImmutable)
                    checked: root.appSettings.useSystemFont

                    onToggled: {
                        root.appSettings.useSystemFont = checked;
                        root.appSettings.saveChanges();
                    }
                }
            }

            Forms.FormEntry {
                title: KI18n.i18nc("@label:listbox", "Font family:") + root.lockSuffix(root.appSettings.isFontFamilyImmutable)

                contentItem: RowLayout {
                    Kirigami.FormData.buddyFor: fontSelector
                    spacing: Kirigami.Units.smallSpacing

                    Controls.ComboBox {
                        id: fontSelector

                        objectName: "fontFamilySetting"
                        Layout.fillWidth: true
                        Layout.minimumWidth: 0
                        enabled: !root.appSettings.useSystemFont && !root.appSettings.isFontFamilyImmutable
                        Accessible.description: root.appSettings.isFontFamilyImmutable
                            ? root.lockedSettingDescription(true)
                            : root.appSettings.useSystemFont
                                ? root.appSettings.isUseSystemFontImmutable
                                    ? root.lockedSettingDescription(true)
                                    : KI18n.i18nc("@info:accessibility", "Turn off the system fixed-width font option to choose a font family.")
                                : ""
                        model: root.appSettings.fixedWidthFonts
                        currentIndex: {
                            const families = root.appSettings.fixedWidthFonts;
                            const index = families.indexOf(root.appSettings.fontFamily);
                            return index >= 0 ? index : families.indexOf(terminalFontInfo.family);
                        }

                        onActivated: index => {
                            root.appSettings.fontFamily = root.appSettings.fixedWidthFonts[index];
                            root.appSettings.saveChanges();
                        }

                        FontInfo {
                            id: terminalFontInfo
                            font: root.appSettings.terminalFont
                        }
                    }

                    SettingsMenuButton {
                        objectName: "fontActionsButton"
                        text: KI18n.i18nc("@action:button", "More Font Actions") + root.lockSuffix(root.appSettings.isFontOptionsImmutable)
                        enabled: !root.appSettings.isFontOptionsImmutable
                        Accessible.description: root.lockedSettingDescription(root.appSettings.isFontOptionsImmutable)

                        menu: Controls.Menu {
                            Controls.MenuItem {
                                text: KI18n.i18nc("@action:inmenu", "Specify font options…")
                                onTriggered: fontOptionsDialog.open()
                            }
                        }
                    }
                }
            }

            Forms.FormEntry {
                title: KI18n.i18nc("@label:listbox", "Bold text:") + root.lockSuffix(root.appSettings.isBoldTextStyleImmutable)

                contentItem: Controls.ComboBox {
                    objectName: "boldTextStyleSetting"
                    enabled: !root.appSettings.isBoldTextStyleImmutable
                    Accessible.description: root.lockedSettingDescription(root.appSettings.isBoldTextStyleImmutable)
                    model: [KI18n.i18nc("@item:inlistbox bold text style", "Bold font"),
                            KI18n.i18nc("@item:inlistbox bold text style", "Bright colors"),
                            KI18n.i18nc("@item:inlistbox bold text style", "Bold font and bright colors")]
                    currentIndex: root.appSettings.boldTextStyle

                    onActivated: index => {
                        root.appSettings.boldTextStyle = index;
                        root.appSettings.saveChanges();
                    }
                }
            }

            Forms.FormEntry {
                fullWidth: true

                contentItem: Controls.Label {
                    Layout.fillWidth: true
                    Layout.preferredWidth: Kirigami.Units.gridUnit * 24
                    Layout.minimumWidth: 0
                    text: KI18n.i18nc("@info font preview. Include letters, digits and shell punctuation.", "Aa Bb 0123456789 — ~/Documents $")
                    font: root.appSettings.terminalFont
                    horizontalAlignment: Text.AlignHCenter
                    elide: Text.ElideRight
                    Accessible.name: KI18n.i18nc("@info:accessibility", "Terminal font preview")
                }
            }
        }

        Forms.FormGroup {
            title: KI18n.i18nc("@title:group", "Colors")

            Forms.FormEntry {
                title: KI18n.i18nc("@label:listbox", "Window:")
                visible: root.showWindowSettings

                contentItem: Controls.ComboBox {
                    objectName: "windowColorSchemeSelector"
                    Layout.fillWidth: true
                    Layout.minimumWidth: 0
                    Layout.maximumWidth: colorSchemeSelector.width
                    textRole: "display"
                    model: root.showWindowSettings ? WindowColorSchemes.model : null
                    currentIndex: root.showWindowSettings ? WindowColorSchemes.currentIndex : -1
                    onActivated: index => WindowColorSchemes.currentIndex = index
                }
            }

            Forms.FormEntry {
                title: KI18n.i18nc("@label:listbox", "Terminal:") + root.lockSuffix(root.appSettings.isColorSchemeImmutable)
                enabled: !root.appSettings.isColorSchemeImmutable

                contentItem: RowLayout {
                    Kirigami.FormData.buddyFor: colorSchemeSelector
                    spacing: Kirigami.Units.smallSpacing

                    Controls.ComboBox {
                        id: colorSchemeSelector

                        objectName: "colorSchemeSelector"
                        Accessible.description: root.lockedSettingDescription(root.appSettings.isColorSchemeImmutable)
                        Layout.fillWidth: true
                        Layout.minimumWidth: 0
                        textRole: "name"
                        valueRole: "id"
                        model: root.terminalPalettes.entries
                        currentIndex: root.terminalPalettes.currentIndex

                        onActivated: index => {
                            root.appSettings.colorScheme = model[index].id;
                            root.appSettings.saveChanges();
                            root.terminalPalettes.clearError();
                        }
                    }

                    Controls.Button {
                        objectName: "editColorSchemeButton"
                        text: KI18n.i18nc("@action:button", "Edit Color Scheme…")
                        icon.name: "document-edit"
                        display: Controls.AbstractButton.IconOnly
                        enabled: root.terminalPalettes.canEditCurrent
                        Accessible.description: root.terminalPalettes.canEditCurrent
                            ? ""
                            : KI18n.i18nc("@info:accessibility", "The selected color scheme cannot be edited.")
                        Controls.ToolTip.text: text
                        Controls.ToolTip.visible: hovered || activeFocus
                        Controls.ToolTip.delay: Kirigami.Units.toolTipDelay

                        onClicked: root.editScheme(false)
                    }

                    SettingsMenuButton {
                        objectName: "colorSchemeActionsButton"
                        text: KI18n.i18nc("@action:button", "More Color Scheme Actions")

                        menu: Controls.Menu {
                            objectName: "colorSchemeActionsMenu"

                            Controls.MenuItem {
                                text: KI18n.i18nc("@action:inmenu", "Browse and Preview…")
                                icon.name: "view-preview"
                                enabled: root.appSettings.canApplyColorSchemePreview
                                Accessible.description: enabled ? "" : root.lockedSettingDescription(true)

                                onTriggered: root.browseSchemes()
                            }

                            Controls.MenuSeparator {}

                            Controls.MenuItem {
                                text: KI18n.i18nc("@action:inmenu", "Duplicate…")
                                icon.name: "edit-copy"

                                onTriggered: root.editScheme(true)
                            }

                            Controls.MenuItem {
                                text: KI18n.i18nc("@action:inmenu", "Import…")
                                icon.name: "document-import"

                                onTriggered: paletteFile.open()
                            }

                            Controls.MenuItem {
                                text: KI18n.i18nc("@action:inmenu", "Export…")
                                icon.name: "document-export"

                                onTriggered: {
                                    root.schemeExportId = root.appSettings.colorScheme;
                                    exportPaletteFile.open();
                                }
                            }

                            Controls.MenuSeparator {}

                            Controls.MenuItem {
                                text: KI18n.i18nc("@action:inmenu", "Remove")
                                icon.name: "edit-delete"
                                enabled: root.terminalPalettes.canRemoveCurrent

                                onTriggered: root.terminalPalettes.removeScheme(root.appSettings.colorScheme)
                            }
                        }
                    }
                }
            }

            Forms.FormEntry {
                title: KI18n.i18nc("@label:listbox", "Light appearance:")

                contentItem: Controls.ComboBox {
                    objectName: "lightColorSchemeSetting"
                    Layout.fillWidth: true
                    Layout.minimumWidth: 0
                    enabled: !root.appSettings.isLightColorSchemeImmutable && !root.appSettings.isColorSchemeImmutable
                    Accessible.description: root.appSettings.isLightColorSchemeImmutable || root.appSettings.isColorSchemeImmutable
                        ? root.lockedSettingDescription(true)
                        : KI18n.i18nc("@info:accessibility", "Used when the system reports a light appearance. Follow Terminal setting uses the scheme above.")
                    textRole: "name"
                    valueRole: "id"
                    model: root.pairedColorSchemes
                    currentIndex: {
                        const schemes = root.pairedColorSchemes;
                        const index = schemes.findIndex(entry => entry.id === root.appSettings.lightColorScheme);
                        return index >= 0 ? index : 0;
                    }

                    onActivated: index => {
                        root.appSettings.lightColorScheme = root.pairedColorSchemes[index].id;
                        root.appSettings.saveChanges();
                    }
                }
            }

            Forms.FormEntry {
                title: KI18n.i18nc("@label:listbox", "Dark appearance:")

                contentItem: Controls.ComboBox {
                    objectName: "darkColorSchemeSetting"
                    Layout.fillWidth: true
                    Layout.minimumWidth: 0
                    enabled: !root.appSettings.isDarkColorSchemeImmutable && !root.appSettings.isColorSchemeImmutable
                    Accessible.description: root.appSettings.isDarkColorSchemeImmutable || root.appSettings.isColorSchemeImmutable
                        ? root.lockedSettingDescription(true)
                        : KI18n.i18nc("@info:accessibility", "Used when the system reports a dark appearance. Follow Terminal setting uses the scheme above.")
                    textRole: "name"
                    valueRole: "id"
                    model: root.pairedColorSchemes
                    currentIndex: {
                        const schemes = root.pairedColorSchemes;
                        const index = schemes.findIndex(entry => entry.id === root.appSettings.darkColorScheme);
                        return index >= 0 ? index : 0;
                    }

                    onActivated: index => {
                        root.appSettings.darkColorScheme = root.pairedColorSchemes[index].id;
                        root.appSettings.saveChanges();
                    }
                }
            }

            Forms.FormEntry {
                title: KI18n.i18nc("@label:slider", "Background opacity:") + root.lockSuffix(root.appSettings.isBackgroundOpacityImmutable)

                contentItem: RowLayout {
                    Kirigami.FormData.buddyFor: opacitySlider

                    Controls.Slider {
                        id: opacitySlider

                        objectName: "backgroundOpacitySetting"
                        Layout.fillWidth: true
                        enabled: !root.appSettings.isBackgroundOpacityImmutable
                        Accessible.description: root.lockedSettingDescription(root.appSettings.isBackgroundOpacityImmutable)
                        from: 0
                        to: 100
                        stepSize: 1
                        Kirigami.StyleHints.tickMarkStepSize: 10
                        value: Math.round(root.appSettings.backgroundOpacity * 100)

                        onMoved: {
                            root.appSettings.backgroundOpacity = value / 100;
                            root.appSettings.saveChanges();
                        }
                    }

                    Controls.Label {
                        id: opacityLabel

                        Layout.preferredWidth: Math.ceil(opacityLabelMetrics.advanceWidth)
                        text: KI18n.i18nc("@label", "%1%", Math.round(opacitySlider.value))
                        horizontalAlignment: Text.AlignRight

                        TextMetrics {
                            id: opacityLabelMetrics

                            font: opacityLabel.font
                            renderType: opacityLabel.renderType
                            text: KI18n.i18nc("@label", "%1%", 999)
                        }
                    }

                    Controls.CheckBox {
                        id: blurSetting

                        objectName: "backgroundBlurSetting"
                        text: KI18n.i18nc("@option:check", "Blur") + root.lockSuffix(root.appSettings.isBackgroundBlurImmutable)
                        enabled: !root.appSettings.isBackgroundBlurImmutable
                        Accessible.description: root.lockedSettingDescription(root.appSettings.isBackgroundBlurImmutable)
                        checked: root.appSettings.backgroundBlur

                        onToggled: {
                            root.appSettings.backgroundBlur = checked;
                            root.appSettings.saveChanges();
                        }
                    }
                }
            }

            Forms.FormEntry {
                title: KI18n.i18nc("@label:slider", "Inactive pane dimming:") + root.lockSuffix(root.appSettings.isInactivePaneDimImmutable)
                subtitle: KI18n.i18nc("@info", "Blend the terminal background over unfocused panes so the active split stands out.")

                contentItem: RowLayout {
                    Kirigami.FormData.buddyFor: inactivePaneDimSlider

                    Controls.Slider {
                        id: inactivePaneDimSlider

                        objectName: "inactivePaneDimSetting"
                        Layout.fillWidth: true
                        enabled: !root.appSettings.isInactivePaneDimImmutable
                        Accessible.description: root.lockedSettingDescription(root.appSettings.isInactivePaneDimImmutable)
                        from: 0
                        to: 50
                        stepSize: 5
                        value: root.appSettings.inactivePaneDim

                        onMoved: {
                            root.appSettings.inactivePaneDim = Math.round(value / stepSize) * stepSize;
                            root.appSettings.saveChanges();
                        }
                    }

                    Controls.Label {
                        Layout.preferredWidth: Kirigami.Units.gridUnit * 3
                        text: KI18n.i18nc("@label", "%1%", Math.round(inactivePaneDimSlider.value))
                        horizontalAlignment: Text.AlignRight
                    }
                }
            }

            Forms.FormEntry {
                visible: root.showWindowSettings && (root.desktopWallpaperAvailable || root.appSettings.useDesktopWallpaper)

                contentItem: Controls.CheckBox {
                    objectName: "desktopWallpaperSetting"
                    text: KI18n.i18nc("@option:check", "Use desktop background image underneath window") + root.lockSuffix(root.appSettings.isUseDesktopWallpaperImmutable)
                    enabled: !root.appSettings.isUseDesktopWallpaperImmutable && (checked || root.desktopWallpaperReady)
                    Accessible.description: root.appSettings.isUseDesktopWallpaperImmutable
                        ? root.lockedSettingDescription(true)
                        : !checked && !root.desktopWallpaperReady
                            ? KI18n.i18nc("@info:accessibility", "A desktop background image is unavailable. Choose a wallpaper in System Settings first.")
                            : ""
                    checked: root.appSettings.useDesktopWallpaper

                    onToggled: {
                        root.appSettings.useDesktopWallpaper = checked;
                        root.appSettings.saveChanges();
                    }
                }
            }
        }

        Forms.FormGroup {
            title: KI18n.i18nc("@title:group", "Layout")

            Forms.FormEntry {
                title: KI18n.i18nc("@label:spinbox", "Padding (px):") + root.lockSuffix(root.appSettings.isPaddingImmutable)
                enabled: !root.appSettings.isPaddingImmutable

                contentItem: Controls.SpinBox {
                    objectName: "paddingSetting"
                    Accessible.description: root.lockedSettingDescription(root.appSettings.isPaddingImmutable)
                    editable: true
                    from: 0
                    to: 64
                    value: root.appSettings.padding

                    onValueModified: {
                        root.appSettings.padding = value;
                        root.appSettings.saveChanges();
                    }
                }
            }
        }

        Forms.FormGroup {
            title: KI18n.i18nc("@title:group", "Scrollbar")

            Forms.FormEntry {
                contentItem: Controls.CheckBox {
                    objectName: "showScrollBarSetting"
                    Layout.fillWidth: true
                    text: KI18n.i18nc("@option:check", "Show scrollbar") + root.lockSuffix(root.appSettings.isShowScrollBarImmutable)
                    enabled: !root.appSettings.isShowScrollBarImmutable
                    Accessible.description: root.lockedSettingDescription(root.appSettings.isShowScrollBarImmutable)
                    checked: root.appSettings.showScrollBar

                    onToggled: {
                        root.appSettings.showScrollBar = checked;
                        root.appSettings.saveChanges();
                    }
                }
            }

            Forms.FormEntry {
                contentItem: Controls.CheckBox {
                    objectName: "autoHideScrollBarSetting"
                    Layout.fillWidth: true
                    text: KI18n.i18nc("@option:check", "Hide when no scrollback buffer") + root.lockSuffix(root.appSettings.isAutoHideScrollBarImmutable)
                    enabled: root.appSettings.showScrollBar && !root.appSettings.isAutoHideScrollBarImmutable
                    Accessible.description: root.appSettings.isAutoHideScrollBarImmutable
                        ? root.lockedSettingDescription(true)
                        : !root.appSettings.showScrollBar
                            ? KI18n.i18nc("@info:accessibility", "Show the scrollbar to change when it is hidden.")
                            : ""
                    checked: root.appSettings.autoHideScrollBar

                    onToggled: {
                        root.appSettings.autoHideScrollBar = checked;
                        root.appSettings.saveChanges();
                    }
                }
            }

        }

        Forms.FormGroup {
            title: KI18n.i18nc("@title:group", "Tab Bar")

            Forms.FormEntry {
                visible: !Kirigami.Settings.hasPlatformMenuBar
                contentItem: Controls.CheckBox {
                    text: KI18n.i18nc("@option:check", "Show traditional menu bar with Alt") + root.lockSuffix(root.appSettings.isShowMenuBarImmutable)
                    enabled: !root.appSettings.isShowMenuBarImmutable
                    Accessible.description: root.lockedSettingDescription(root.appSettings.isShowMenuBarImmutable)
                    checked: root.appSettings.showMenuBar

                    onToggled: {
                        root.appSettings.showMenuBar = checked;
                        root.appSettings.saveChanges();
                    }
                }
            }

            Forms.FormEntry {
                title: KI18n.i18nc("@label:listbox", "Position:") + root.lockSuffix(root.appSettings.isTabBarPositionImmutable)

                contentItem: Controls.ComboBox {
                    objectName: "tabBarPositionSetting"
                    enabled: !root.appSettings.isTabBarPositionImmutable
                    Accessible.description: root.lockedSettingDescription(root.appSettings.isTabBarPositionImmutable)
                    model: [KI18n.i18nc("@item:inlistbox tab bar position", "Top"), KI18n.i18nc("@item:inlistbox tab bar position", "Bottom"), KI18n.i18nc("@item:inlistbox tab bar position", "Left")]
                    currentIndex: root.appSettings.tabBarPosition

                    onActivated: index => {
                        root.appSettings.tabBarPosition = index;
                        root.appSettings.saveChanges();
                    }
                }
            }

            Forms.FormEntry {
                title: KI18n.i18nc("@label:spinbox", "Tab sidebar width:") + root.lockSuffix(root.appSettings.isTabRailWidthImmutable)
                contentItem: Controls.SpinBox {
                    objectName: "tabRailWidthSetting"
                    from: 5
                    to: 24
                    value: root.appSettings.tabRailWidth
                    enabled: !root.appSettings.isTabRailWidthImmutable
                    Accessible.description: root.appSettings.isTabRailWidthImmutable
                        ? root.lockedSettingDescription(true)
                        : KI18n.i18nc("@info", "Width in grid units when tabs are on the left. Drag the sidebar edge to resize it.")
                    onValueModified: {
                        root.appSettings.tabRailWidth = value;
                        root.appSettings.saveChanges();
                    }
                }
            }

            Forms.FormEntry {
                contentItem: Controls.CheckBox {
                    objectName: "autoHideTabBarSetting"
                    Layout.fillWidth: true
                    text: KI18n.i18nc("@option:check", "Hide for single tabs") + root.lockSuffix(root.appSettings.isAutoHideTabBarImmutable)
                    enabled: !root.appSettings.isAutoHideTabBarImmutable
                    Accessible.description: root.lockedSettingDescription(root.appSettings.isAutoHideTabBarImmutable)
                    checked: root.appSettings.autoHideTabBar

                    onToggled: {
                        root.appSettings.autoHideTabBar = checked;
                        root.appSettings.saveChanges();
                    }
                }
            }

            Forms.FormEntry {
                contentItem: Controls.CheckBox {
                    objectName: "startInFocusModeSetting"
                    Layout.fillWidth: true
                    text: KI18n.i18nc("@option:check", "Start new windows in Focus Mode")
                    enabled: !root.appSettings.isStartInFocusModeImmutable
                    Accessible.description: root.lockedSettingDescription(root.appSettings.isStartInFocusModeImmutable)
                    checked: root.appSettings.startInFocusMode

                    onToggled: {
                        root.appSettings.startInFocusMode = checked;
                        root.appSettings.saveChanges();
                    }
                }
            }

            Forms.FormEntry {
                visible: root.appSettings.autoHideTabBar

                contentItem: Kirigami.InlineMessage {
                    objectName: "hiddenTabBarMessage"
                    Layout.fillWidth: true
                    visible: true
                    type: Kirigami.MessageType.Information
                    readonly property string shortcut: root.autoHideTabBarAction ? root.autoHideTabBarAction.shortcut : ""
                    text: shortcut.length > 0 ? KI18n.i18nc("@info", "A hidden tab bar can be brought back with %1, or you can access application settings from the context menu.", shortcut) : KI18n.i18nc("@info", "You can access application settings from the context menu.")
                }
            }

            Forms.FormEntry {
                contentItem: Controls.CheckBox {
                    objectName: "showTabStatusIconsSetting"
                    Layout.fillWidth: true
                    text: KI18n.i18nc("@option:check", "Show status icons") + root.lockSuffix(root.appSettings.isShowTabStatusIconsImmutable)
                    enabled: !root.appSettings.isShowTabStatusIconsImmutable
                    Accessible.description: root.lockedSettingDescription(root.appSettings.isShowTabStatusIconsImmutable)
                    checked: root.appSettings.showTabStatusIcons

                    onToggled: {
                        root.appSettings.showTabStatusIcons = checked;
                        root.appSettings.saveChanges();
                    }
                }
            }
        }

        Forms.FormGroup {
            title: KI18n.i18nc("@title:group", "Quick Select")

            Forms.FormEntry {
                fullWidth: true
                contentItem: ColumnLayout {
                    Controls.Label {
                        Layout.fillWidth: true
                        wrapMode: Text.WordWrap
                        text: KI18n.i18nc("@info", "Add up to 16 regular expressions, one per line, each at most 128 characters, with 4096 characters total. Name a target capture group to select only that part; other named groups can fill reviewed actions. Captures are limited to 16 groups and 8 KiB per match; matches over those limits are omitted. Without a target group, the full match becomes a Quick Select target.")
                    }

                    Controls.TextArea {
                        id: quickSelectPatternField
                        objectName: "quickSelectPatternsSetting"
                        Layout.fillWidth: true
                        Layout.preferredHeight: Kirigami.Units.gridUnit * 6
                        enabled: !root.appSettings.isQuickSelectPatternsImmutable
                        Accessible.name: KI18n.i18nc("@label", "Custom Quick Select patterns")
                        Accessible.description: root.lockedSettingDescription(root.appSettings.isQuickSelectPatternsImmutable)
                        text: root.appSettings.quickSelectPatterns
                        placeholderText: KI18n.i18nc("@info:placeholder", "issue=(?<target>[A-Z]+-[A-Z]+)")
                        textFormat: TextEdit.PlainText
                        wrapMode: TextEdit.WrapAnywhere
                    }

                    Controls.Label {
                        Layout.fillWidth: true
                        visible: root.appSettings.quickSelectPatternsError(quickSelectPatternField.text).length > 0
                        text: root.appSettings.quickSelectPatternsError(quickSelectPatternField.text)
                        wrapMode: Text.WordWrap
                        Accessible.role: Accessible.StatusBar
                    }

                    RowLayout {
                        Layout.fillWidth: true
                        Item { Layout.fillWidth: true }
                        Controls.Button {
                            objectName: "saveQuickSelectPatternsButton"
                            text: KI18n.i18nc("@action:button", "Save Patterns")
                            enabled: !root.appSettings.isQuickSelectPatternsImmutable
                                && quickSelectPatternField.text !== root.appSettings.quickSelectPatterns
                                && root.appSettings.quickSelectPatternsError(quickSelectPatternField.text).length === 0
                            onClicked: {
                                root.appSettings.quickSelectPatterns = quickSelectPatternField.text;
                                root.appSettings.saveChanges();
                            }
                        }
                    }
                }
            }

            Forms.FormEntry {
                title: KI18n.i18nc("@label:textbox", "Custom matcher command:")
                fullWidth: true
                contentItem: ColumnLayout {
                    Controls.Label {
                        Layout.fillWidth: true
                        wrapMode: Text.WordWrap
                        text: KI18n.i18nc("@info", "Runs this executable when Quick Select opens. It receives the visible screen text as version 1 JSON on stdin and returns match ranges and optional JSON metadata on stdout. The command is launched directly without a shell and is unavailable in private or privileged panes.")
                    }

                    Controls.TextField {
                        id: quickSelectMatcherField
                        objectName: "quickSelectMatcherSetting"
                        Layout.fillWidth: true
                        enabled: !root.appSettings.isQuickSelectMatcherImmutable
                        Accessible.name: KI18n.i18nc("@label", "Custom Quick Select matcher command")
                        Accessible.description: root.lockedSettingDescription(root.appSettings.isQuickSelectMatcherImmutable)
                        text: root.appSettings.quickSelectMatcher
                        placeholderText: KI18n.i18nc("@info:placeholder", "python3 /absolute/path/quick-select-matcher.py")
                    }

                    Controls.Label {
                        Layout.fillWidth: true
                        visible: root.appSettings.quickSelectMatcherError(quickSelectMatcherField.text).length > 0
                        text: root.appSettings.quickSelectMatcherError(quickSelectMatcherField.text)
                        wrapMode: Text.WordWrap
                        Accessible.role: Accessible.StatusBar
                    }

                    RowLayout {
                        Layout.fillWidth: true
                        Item { Layout.fillWidth: true }
                        Controls.Button {
                            objectName: "saveQuickSelectMatcherButton"
                            text: KI18n.i18nc("@action:button", "Save Matcher")
                            enabled: !root.appSettings.isQuickSelectMatcherImmutable
                                && quickSelectMatcherField.text !== root.appSettings.quickSelectMatcher
                                && root.appSettings.quickSelectMatcherError(quickSelectMatcherField.text).length === 0
                            onClicked: {
                                root.appSettings.quickSelectMatcher = quickSelectMatcherField.text;
                                root.appSettings.saveChanges();
                            }
                        }
                    }
                }
            }

            Forms.FormEntry {
                fullWidth: true
                contentItem: ColumnLayout {
                    Controls.Label {
                        Layout.fillWidth: true
                        wrapMode: Text.WordWrap
                        text: KI18n.i18nc("@info", "Create up to 16 named Quick Select actions, one per line. Use an HTTP(S) URL with {{target}}, command:PROGRAM ARGUMENT {{target}}, handler:PROGRAM [ARGUMENT…], clipboard:primary, clipboard:standard, or buffer:NAME. Custom regex actions may also use {{group:name}} for a named capture. A handler receives one bounded JSON document on standard input with every selected target and its captures; the exact payload is reviewed before launch. Use only trusted programs. Handlers are disabled in private or privileged panes. Select Use Multiple Actions to review and run several destinations for one target or a batch in settings order. Named buffers stay in memory and can be pasted through the normal terminal paste review. Command and handler arguments are passed directly without shell expansion.")
                    }

                    Controls.TextArea {
                        id: quickSelectActionsField
                        objectName: "quickSelectActionsSetting"
                        Layout.fillWidth: true
                        Layout.preferredHeight: Kirigami.Units.gridUnit * 6
                        enabled: !root.appSettings.isQuickSelectActionsImmutable
                        Accessible.name: KI18n.i18nc("@label", "Quick Select actions")
                        Accessible.description: root.lockedSettingDescription(root.appSettings.isQuickSelectActionsImmutable)
                        text: root.appSettings.quickSelectActions
                        placeholderText: "Issue tracker = https://issues.example/browse/{{target}}\nWeb search = https://search.example/?q={{target}}\nOpen in editor = command:code --goto {{target}}\nOpen issue owner = command:issue-tool show {{target}} --owner {{group:owner}}\nAnalyze selected targets = handler:target-tool --mode explain\nCopy to primary = clipboard:primary\nSave build label = buffer:build-label"
                        textFormat: TextEdit.PlainText
                        wrapMode: TextEdit.WrapAnywhere
                    }

                    Controls.Label {
                        Layout.fillWidth: true
                        visible: root.appSettings.quickSelectActionsError(quickSelectActionsField.text).length > 0
                        text: root.appSettings.quickSelectActionsError(quickSelectActionsField.text)
                        wrapMode: Text.WordWrap
                        Accessible.role: Accessible.StatusBar
                    }

                    RowLayout {
                        Layout.fillWidth: true
                        Item { Layout.fillWidth: true }
                        Controls.Button {
                            objectName: "saveQuickSelectActionsButton"
                            text: KI18n.i18nc("@action:button", "Save Quick Select Actions")
                            enabled: !root.appSettings.isQuickSelectActionsImmutable
                                && quickSelectActionsField.text !== root.appSettings.quickSelectActions
                                && root.appSettings.quickSelectActionsError(quickSelectActionsField.text).length === 0
                            onClicked: {
                                root.appSettings.quickSelectActions = quickSelectActionsField.text;
                                root.appSettings.saveChanges();
                            }
                        }
                    }
                }
            }

            Forms.FormEntry {
                fullWidth: true
                contentItem: ColumnLayout {
                    Controls.Label {
                        Layout.fillWidth: true
                        wrapMode: Text.WordWrap
                        text: KI18n.i18nc("@info", "Choose 2 to 64 unique visible ASCII characters for keyboard hints. When more targets are visible than characters, each hint uses the same number of characters so one hint cannot be a prefix of another.")
                    }

                    Controls.TextField {
                        id: quickSelectAlphabetField
                        objectName: "quickSelectAlphabetSetting"
                        Layout.fillWidth: true
                        enabled: !root.appSettings.isQuickSelectAlphabetImmutable
                        Accessible.name: KI18n.i18nc("@label", "Quick Select hint alphabet")
                        Accessible.description: root.lockedSettingDescription(root.appSettings.isQuickSelectAlphabetImmutable)
                        text: root.appSettings.quickSelectAlphabet
                    }

                    Controls.Label {
                        Layout.fillWidth: true
                        visible: root.appSettings.quickSelectAlphabetError(quickSelectAlphabetField.text).length > 0
                        text: root.appSettings.quickSelectAlphabetError(quickSelectAlphabetField.text)
                        wrapMode: Text.WordWrap
                        Accessible.role: Accessible.StatusBar
                    }

                    RowLayout {
                        Layout.fillWidth: true
                        Item { Layout.fillWidth: true }
                        Controls.Button {
                            objectName: "saveQuickSelectAlphabetButton"
                            text: KI18n.i18nc("@action:button", "Save Hint Alphabet")
                            enabled: !root.appSettings.isQuickSelectAlphabetImmutable
                                && quickSelectAlphabetField.text !== root.appSettings.quickSelectAlphabet
                                && root.appSettings.quickSelectAlphabetError(quickSelectAlphabetField.text).length === 0
                            onClicked: {
                                root.appSettings.quickSelectAlphabet = quickSelectAlphabetField.text;
                                root.appSettings.saveChanges();
                            }
                        }
                    }
                }
            }

            Forms.FormEntry {
                fullWidth: true
                contentItem: ColumnLayout {
                    Controls.Label {
                        Layout.fillWidth: true
                        wrapMode: Text.WordWrap
                        text: KI18n.i18nc("@info", "Start labels at a zero-based offset in the hint alphabet. Labels stay fixed-width and unambiguous when the range crosses an alphabet boundary.")
                    }

                    Controls.SpinBox {
                        id: quickSelectHintOffsetField
                        objectName: "quickSelectHintOffsetSetting"
                        Layout.fillWidth: true
                        from: 0
                        to: 999999
                        editable: true
                        enabled: !root.appSettings.isQuickSelectHintOffsetImmutable
                        value: root.appSettings.quickSelectHintOffset
                        Accessible.name: KI18n.i18nc("@label", "Quick Select hint offset")
                        Accessible.description: root.lockedSettingDescription(root.appSettings.isQuickSelectHintOffsetImmutable)
                    }

                    RowLayout {
                        Layout.fillWidth: true
                        Item { Layout.fillWidth: true }
                        Controls.Button {
                            objectName: "saveQuickSelectHintOffsetButton"
                            text: KI18n.i18nc("@action:button", "Save Hint Offset")
                            enabled: !root.appSettings.isQuickSelectHintOffsetImmutable
                                && quickSelectHintOffsetField.value !== root.appSettings.quickSelectHintOffset
                            onClicked: {
                                root.appSettings.quickSelectHintOffset = quickSelectHintOffsetField.value;
                                root.appSettings.saveChanges();
                            }
                        }
                    }
                }
            }
        }

        Forms.FormGroup {
            title: KI18n.i18nc("@title:group", "Panes")

            Forms.FormEntry {
                contentItem: Controls.CheckBox {
                    objectName: "showPaneHeadersSetting"
                    Layout.fillWidth: true
                    text: KI18n.i18nc("@option:check", "Show pane headers") + root.lockSuffix(root.appSettings.isShowPaneHeadersImmutable)
                    enabled: !root.appSettings.isShowPaneHeadersImmutable
                    Accessible.description: root.lockedSettingDescription(root.appSettings.isShowPaneHeadersImmutable)
                    checked: root.appSettings.showPaneHeaders

                    onToggled: {
                        root.appSettings.showPaneHeaders = checked;
                        root.appSettings.saveChanges();
                    }
                }
            }
        }

        Forms.FormGroup {
            title: KI18n.i18nc("@title:group", "On-screen keys")

            Forms.FormEntry {
                contentItem: Controls.CheckBox {
                    objectName: "showKeyToolBarSetting"
                    Layout.fillWidth: true
                    text: KI18n.i18nc("@option:check", "Always show the on-screen keys") + root.lockSuffix(root.appSettings.isShowKeyToolBarImmutable)
                    enabled: !root.appSettings.isShowKeyToolBarImmutable
                    Accessible.description: root.lockedSettingDescription(root.appSettings.isShowKeyToolBarImmutable)
                    checked: root.appSettings.showKeyToolBar

                    onToggled: {
                        root.appSettings.showKeyToolBar = checked;
                        root.appSettings.saveChanges();
                    }
                }
            }
        }

    }

    Kirigami.PromptDialog {
        id: fontOptionsDialog

        parent: Controls.Overlay.overlay
        title: KI18n.i18nc("@title:window", "Specify Font Options")
        preferredWidth: Kirigami.Units.gridUnit * 20
        closePolicy: Controls.Popup.CloseOnEscape
        focus: true

        Controls.TextField {
            id: fontOptionsField

            objectName: "fontOptionsField"
            Layout.fillWidth: true
            placeholderText: KI18n.i18nc("@info:placeholder %1 is a list of OpenType font features", "e.g. %1", "ss01, calt=0")
            Accessible.name: KI18n.i18nc("@label:textbox", "Font options")

            onAccepted: if (saveOptions.enabled) saveOptions.trigger()
        }

        Kirigami.InlineMessage {
            Layout.fillWidth: true
            visible: !saveOptions.enabled
            type: Kirigami.MessageType.Error
            text: KI18n.i18nc("@info", "Use four-character OpenType tags separated by commas, such as liga=0, ss01.")
        }

        footer: PromptDialogFooter {
            onRejected: fontOptionsDialog.reject()

            action: Kirigami.Action {
                id: saveOptions

                text: KI18n.i18nc("@action:button", "Save")
                icon.name: "document-save"
                enabled: root.appSettings.validFontOptions(fontOptionsField.text)

                onTriggered: fontOptionsDialog.accept()
            }
        }

        onAboutToShow: fontOptionsField.text = root.appSettings.fontOptions
        onOpened: {
            fontOptionsField.forceActiveFocus(Qt.PopupFocusReason);
            fontOptionsField.selectAll();
        }

        onAccepted: {
            root.appSettings.fontOptions = fontOptionsField.text.trim();
            root.appSettings.saveChanges();
        }
    }

    function editScheme(createCopy: bool): void {
        schemeEditorLoader.active = true;
        (schemeEditorLoader.item as ColorSchemeEditor).edit(root.appSettings.colorScheme, createCopy);
    }

    function browseSchemes(): void {
        if (!root.appSettings.canApplyColorSchemePreview) return;
        schemeBrowserLoader.active = true;
        (schemeBrowserLoader.item as ColorSchemeBrowser).open();
    }

    Loader {
        id: schemeBrowserLoader

        active: false

        sourceComponent: ColorSchemeBrowser {
            appSettings: root.appSettings
            terminalPalettes: root.terminalPalettes

            onClosed: schemeBrowserLoader.active = false
            onBrowseOnlineRequested: root.browseOnlineSchemes()
        }
    }

    Loader {
        id: schemeCatalogLoader

        active: false

        sourceComponent: ColorSchemeCatalog {
            terminalPalettes: root.terminalPalettes

            onClosed: schemeCatalogLoader.active = false
        }
    }

    Connections {
        target: root.terminalPalettes

        function onRemoteThemeReviewReady(result: var): void {
            root.showThemeImportReview(result);
            if (schemeCatalogLoader.item) (schemeCatalogLoader.item as ColorSchemeCatalog).close();
        }
    }

    Loader {
        id: schemeEditorLoader

        active: false

        sourceComponent: ColorSchemeEditor {
            appSettings: root.appSettings
            terminalPalettes: root.terminalPalettes

            onClosed: schemeEditorLoader.active = false
        }
    }

    FileDialog {
        id: paletteFile

        objectName: "importPaletteDialog"
        title: KI18n.i18nc("@title:window", "Import Color Schemes")
        nameFilters: [KI18n.i18nc("@item:inlistbox", "Terminal Color Themes (*.colorscheme *.conf *.itermcolors *.json)")]
        fileMode: FileDialog.OpenFiles

        onAccepted: root.reviewThemeImport(selectedFiles)
    }

    Controls.Dialog {
        id: themeImportReview
        objectName: "themeImportReview"
        parent: Controls.Overlay.overlay
        anchors.centerIn: parent
        modal: true
        focus: true
        closePolicy: Controls.Popup.CloseOnEscape
        width: Math.min(parent.width - 2 * Kirigami.Units.largeSpacing, Kirigami.Units.gridUnit * 38)
        height: Math.min(parent.height - 2 * Kirigami.Units.largeSpacing, Kirigami.Units.gridUnit * 32)
        title: KI18n.i18nc("@title:window", "Review Color Scheme Import")
        property string revision: ""
        property var items: []
        property string message: ""
        readonly property bool firstThemeHasAppearancePair: {
            if (!items.length) return false;
            const firstSource = items[0].sourceGroup;
            return items.some(item => item.sourceGroup === firstSource && item.appearanceVariant === "light")
                && items.some(item => item.sourceGroup === firstSource && item.appearanceVariant === "dark");
        }

        function commit(): void {
            if (!revision || !items.length) return;
            if (root.terminalPalettes.importReviewedSchemes(revision, applyFirstScheme.checked)) {
                if (applyFirstScheme.checked) root.appSettings.rememberColorScheme(root.appSettings.colorScheme);
                close();
            } else {
                message = root.terminalPalettes.errorString;
            }
        }

        onAccepted: commit()
        onRejected: {
            root.terminalPalettes.discardReviewedSchemeImports(revision);
            root.terminalPalettes.clearError();
        }
        onClosed: {
            root.terminalPalettes.discardReviewedSchemeImports(revision);
            revision = "";
            items = [];
            message = "";
            applyFirstScheme.checked = false;
        }

        footer: Controls.ToolBar {
            position: Controls.ToolBar.Footer
            padding: 0
            background: Item {
                Kirigami.Separator {
                    width: parent.width
                    anchors.top: parent.top
                }
            }
            contentItem: Controls.DialogButtonBox {
                background: null
                standardButtons: Controls.DialogButtonBox.Cancel
                onAccepted: themeImportReview.commit()
                onRejected: themeImportReview.reject()
                Controls.Button {
                    text: KI18n.i18nc("@action:button", "Import Reviewed Schemes")
                    icon.name: "document-import"
                    enabled: themeImportReview.revision.length > 0 && themeImportReview.items.length > 0
                    Accessible.description: enabled
                        ? KI18n.i18nc("@info:accessibility", "Import the reviewed color-only schemes without running source configuration.")
                        : KI18n.i18nc("@info:accessibility", "Select valid local color scheme files to review first.")
                    Controls.DialogButtonBox.buttonRole: Controls.DialogButtonBox.AcceptRole
                }
            }
        }

        contentItem: Controls.ScrollView {
            id: themeImportScroll
            contentWidth: availableWidth
            ColumnLayout {
                width: themeImportScroll.availableWidth
                spacing: Kirigami.Units.largeSpacing
                Controls.Label {
                    Layout.fillWidth: true
                    text: KI18n.i18nc("@info", "Review colors read from each local file. Only allowlisted terminal colors and ANSI colors 0–15 are imported; commands, includes, fonts, images, and other settings are ignored. iTerm2 light/dark variants appear as separate schemes and are paired automatically when you apply them together. Extended palette entries are reported when they cannot be represented. Source files are checked again before saving.")
                    wrapMode: Text.WordWrap
                }
                Repeater {
                    model: themeImportReview.items
                    delegate: ColumnLayout {
                        required property var modelData
                        Layout.fillWidth: true
                        spacing: Kirigami.Units.smallSpacing
                        Controls.Label {
                            Layout.fillWidth: true
                            text: modelData.name + " · " + modelData.source + " · "
                                + KI18n.i18ncp("@info", "%1 color setting", "%1 color settings", modelData.explicitColors)
                                + (modelData.ignoredPaletteEntries > 0
                                    ? " · " + KI18n.i18ncp("@info", "%1 extended color omitted", "%1 extended colors omitted", modelData.ignoredPaletteEntries)
                                    : "")
                                + (modelData.omittedVariants > 0
                                    ? " · " + KI18n.i18ncp("@info", "%1 appearance variant omitted", "%1 appearance variants omitted", modelData.omittedVariants)
                                    : "")
                            font.weight: Font.DemiBold
                            wrapMode: Text.WordWrap
                            Accessible.name: text
                        }
                        RowLayout {
                            Layout.fillWidth: true
                            spacing: Kirigami.Units.smallSpacing
                            Rectangle {
                                Layout.preferredWidth: Kirigami.Units.gridUnit * 2
                                Layout.preferredHeight: Kirigami.Units.gridUnit
                                color: modelData.background
                                border.color: Kirigami.Theme.disabledTextColor
                                Controls.Label {
                                    anchors.centerIn: parent
                                    text: "Aa"
                                    color: modelData.foreground
                                }
                                Accessible.name: KI18n.i18nc("@info:accessibility", "%1 background with %2 text", modelData.background.name, modelData.foreground.name)
                            }
                            Row {
                                spacing: 1
                                Repeater {
                                    model: modelData.ansi
                                    Rectangle {
                                        required property color modelData
                                        width: Kirigami.Units.gridUnit * 0.65
                                        height: Kirigami.Units.gridUnit
                                        color: modelData
                                        border.color: Kirigami.Theme.disabledTextColor
                                        Accessible.ignored: true
                                    }
                                }
                            }
                        }
                        Kirigami.Separator { Layout.fillWidth: true }
                    }
                }
                Controls.CheckBox {
                    id: applyFirstScheme
                    text: themeImportReview.firstThemeHasAppearancePair
                        ? KI18n.i18nc("@option:check", "Apply the first theme and pair its light/dark variants")
                        : KI18n.i18nc("@option:check", "Apply the first imported scheme now")
                    enabled: !root.appSettings.colorSchemeLocked
                    Accessible.description: enabled
                        ? themeImportReview.firstThemeHasAppearancePair
                            ? KI18n.i18nc("@info:accessibility", "Apply the first theme as the fallback and automatically switch between its imported light and dark variants.")
                            : KI18n.i18nc("@info:accessibility", "Leave unchecked to keep the current appearance and import schemes for later selection.")
                        : root.lockedSettingDescription(true)
                }
                Kirigami.InlineMessage {
                    Layout.fillWidth: true
                    visible: themeImportReview.message.length > 0
                    text: themeImportReview.message
                    type: Kirigami.MessageType.Error
                }
            }
        }
    }

    FileDialog {
        id: exportPaletteFile

        objectName: "exportPaletteDialog"
        title: KI18n.i18nc("@title:window", "Export Color Scheme")
        fileMode: FileDialog.SaveFile
        defaultSuffix: "colorscheme"
        nameFilters: [KI18n.i18nc("@item:inlistbox", "Konsole Color Schemes (*.colorscheme)")]

        onAccepted: root.terminalPalettes.exportScheme(root.schemeExportId, selectedFile)
    }
}
