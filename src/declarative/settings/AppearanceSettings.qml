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
    required property ColorSchemeModel terminalPalettes
    property bool showWindowSettings: true
    property bool desktopWallpaperAvailable: false
    property bool desktopWallpaperReady: false
    property Kirigami.Action autoHideTabBarAction: null
    property string schemeExportId: ""
    readonly property var pairedColorSchemes: [{
        id: "",
        name: KI18n.i18nc("@item:inlistbox", "Follow Terminal setting")
    }].concat(root.terminalPalettes.entries)

    objectName: "appearanceSettings"
    title: KI18n.i18nc("@title:window", "Appearance")
    defaultsVisible: true
    defaultsEnabled: root.appSettings.canResetAppearance || (root.showWindowSettings && WindowColorSchemes.currentIndex > 0)

    onRestoreDefaultsRequested: {
        root.appSettings.resetAppearanceDefaults();
        root.appSettings.save();

        if (root.showWindowSettings) {
            WindowColorSchemes.currentIndex = 0;
        }
    }

    header: Kirigami.InlineMessage {
        visible: text.length > 0
        text: TextFormatting.plainTextToHtml(root.terminalPalettes.errorString)
        Accessible.role: Accessible.StatusBar
        Accessible.name: root.terminalPalettes.errorString
        onTextChanged: if (visible && text.length > 0) Accessible.announce(root.terminalPalettes.errorString, Accessible.Polite)
        type: Kirigami.MessageType.Error
    }

    Forms.Form {
        Forms.FormGroup {
            title: KI18n.i18nc("@title:group", "Text")

            Forms.FormEntry {
                contentItem: Controls.CheckBox {
                    objectName: "systemFontSetting"
                    Layout.fillWidth: true
                    text: KI18n.i18nc("@option:check", "Use system fixed-width font")
                    enabled: !root.appSettings.isUseSystemFontImmutable
                    Accessible.description: root.lockedSettingDescription(root.appSettings.isUseSystemFontImmutable)
                    checked: root.appSettings.useSystemFont

                    onToggled: {
                        root.appSettings.useSystemFont = checked;
                        root.appSettings.save();
                    }
                }
            }

            Forms.FormEntry {
                title: KI18n.i18nc("@label:listbox", "Font:")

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
                            root.appSettings.save();
                        }

                        FontInfo {
                            id: terminalFontInfo
                            font: root.appSettings.terminalFont
                        }
                    }

                    SettingsMenuButton {
                        objectName: "fontActionsButton"
                        text: KI18n.i18nc("@action:button", "More Font Actions")
                        enabled: !root.appSettings.isFontOptionsImmutable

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
                title: KI18n.i18nc("@label:listbox", "Bold text:")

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
                        root.appSettings.save();
                    }
                }
            }

            Forms.FormEntry {
                title: KI18n.i18nc("@label:spinbox", "Size (pt):")
                enabled: !root.appSettings.useSystemFont && !root.appSettings.isFontPointSizeImmutable

                contentItem: Controls.SpinBox {
                    id: fontSize

                    objectName: "fontSizeSetting"
                    Accessible.description: root.appSettings.isFontPointSizeImmutable
                        ? root.lockedSettingDescription(true)
                        : root.appSettings.useSystemFont
                            ? root.appSettings.isUseSystemFontImmutable
                                ? root.lockedSettingDescription(true)
                                : KI18n.i18nc("@info:accessibility", "Turn off the system fixed-width font option to change the font size.")
                            : ""
                    editable: true
                    from: 60
                    to: 480
                    stepSize: 5
                    value: Math.round(root.appSettings.fontPointSize * 10)
                    textFromValue: (value, locale) => Number(value / 10).toLocaleString(locale, 'f', 1)
                    valueFromText: (text, locale) => Math.round(Number.fromLocaleString(locale, text) * 10)

                    validator: DoubleValidator {
                        bottom: 6
                        top: 48
                        decimals: 1
                        notation: DoubleValidator.StandardNotation
                        locale: fontSize.locale.name
                    }

                    onValueModified: {
                        root.appSettings.fontPointSize = value / 10;
                        root.appSettings.save();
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
                title: KI18n.i18nc("@label:listbox", "Terminal:")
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
                            root.appSettings.save();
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
                        root.appSettings.save();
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
                        root.appSettings.save();
                    }
                }
            }

            Forms.FormEntry {
                title: KI18n.i18nc("@label:slider", "Background opacity:")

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
                            root.appSettings.save();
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
                        text: KI18n.i18nc("@option:check", "Blur")
                        enabled: !root.appSettings.isBackgroundBlurImmutable
                        Accessible.description: root.lockedSettingDescription(root.appSettings.isBackgroundBlurImmutable)
                        checked: root.appSettings.backgroundBlur

                        onToggled: {
                            root.appSettings.backgroundBlur = checked;
                            root.appSettings.save();
                        }
                    }
                }
            }

            Forms.FormEntry {
                visible: root.showWindowSettings && (root.desktopWallpaperAvailable || root.appSettings.useDesktopWallpaper)

                contentItem: Controls.CheckBox {
                    objectName: "desktopWallpaperSetting"
                    text: KI18n.i18nc("@option:check", "Use desktop background image underneath window")
                    enabled: !root.appSettings.isUseDesktopWallpaperImmutable && (checked || root.desktopWallpaperReady)
                    Accessible.description: root.appSettings.isUseDesktopWallpaperImmutable
                        ? root.lockedSettingDescription(true)
                        : !checked && !root.desktopWallpaperReady
                            ? KI18n.i18nc("@info:accessibility", "A desktop background image is unavailable. Choose a wallpaper in System Settings first.")
                            : ""
                    checked: root.appSettings.useDesktopWallpaper

                    onToggled: {
                        root.appSettings.useDesktopWallpaper = checked;
                        root.appSettings.save();
                    }
                }
            }

            Forms.FormEntry {
                visible: root.showWindowSettings

                contentItem: Controls.CheckBox {
                    objectName: "profileBackgroundImageAcrossWindowSetting"
                    text: KI18n.i18nc("@option:check", "Expand the focused profile image across all panes")
                    Accessible.description: KI18n.i18nc("@info:accessibility", "Uses the focused pane's profile image as the shared window background while this option is enabled.")
                    checked: root.appSettings.profileBackgroundImageAcrossWindow

                    onToggled: {
                        root.appSettings.profileBackgroundImageAcrossWindow = checked;
                        root.appSettings.save();
                    }
                }
            }
        }

        Forms.FormGroup {
            title: KI18n.i18nc("@title:group", "Layout")

            Forms.FormEntry {
                title: KI18n.i18nc("@label:spinbox", "Padding (px):")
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
                        root.appSettings.save();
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
                    text: KI18n.i18nc("@option:check", "Show scrollbar")
                    enabled: !root.appSettings.isShowScrollBarImmutable
                    Accessible.description: root.lockedSettingDescription(root.appSettings.isShowScrollBarImmutable)
                    checked: root.appSettings.showScrollBar

                    onToggled: {
                        root.appSettings.showScrollBar = checked;
                        root.appSettings.save();
                    }
                }
            }

            Forms.FormEntry {
                contentItem: Controls.CheckBox {
                    objectName: "autoHideScrollBarSetting"
                    Layout.fillWidth: true
                    text: KI18n.i18nc("@option:check", "Hide when no scrollback buffer")
                    enabled: root.appSettings.showScrollBar
                    Accessible.description: !root.appSettings.showScrollBar
                        ? KI18n.i18nc("@info:accessibility", "Show the scrollbar to change when it is hidden.")
                        : ""
                    checked: root.appSettings.autoHideScrollBar

                    onToggled: {
                        root.appSettings.autoHideScrollBar = checked;
                        root.appSettings.save();
                    }
                }
            }

        }

        Forms.FormGroup {
            title: KI18n.i18nc("@title:group", "Tab Bar")

            Forms.FormEntry {
                visible: !Kirigami.Settings.hasPlatformMenuBar
                contentItem: Controls.CheckBox {
                    text: KI18n.i18nc("@option:check", "Show traditional menu bar with Alt")
                    enabled: !root.appSettings.isShowMenuBarImmutable
                    Accessible.description: root.lockedSettingDescription(root.appSettings.isShowMenuBarImmutable)
                    checked: root.appSettings.showMenuBar

                    onToggled: {
                        root.appSettings.showMenuBar = checked;
                        root.appSettings.save();
                    }
                }
            }

            Forms.FormEntry {
                title: KI18n.i18nc("@label:listbox", "Position:")

                contentItem: Controls.ComboBox {
                    objectName: "tabBarPositionSetting"
                    enabled: !root.appSettings.isTabBarPositionImmutable
                    Accessible.description: root.lockedSettingDescription(root.appSettings.isTabBarPositionImmutable)
                    model: [KI18n.i18nc("@item:inlistbox tab bar position", "Top"), KI18n.i18nc("@item:inlistbox tab bar position", "Bottom"), KI18n.i18nc("@item:inlistbox tab bar position", "Left")]
                    currentIndex: root.appSettings.tabBarPosition

                    onActivated: index => {
                        root.appSettings.tabBarPosition = index;
                        root.appSettings.save();
                    }
                }
            }

            Forms.FormEntry {
                title: KI18n.i18nc("@label:listbox", "Tab width:")

                contentItem: Controls.ComboBox {
                    objectName: "tabWidthModeSetting"
                    enabled: !root.appSettings.isTabWidthModeImmutable && root.appSettings.tabBarPosition !== AppSettings.Left
                    Accessible.description: root.appSettings.tabBarPosition === AppSettings.Left
                        ? KI18n.i18nc("@info:accessibility", "Tab width modes apply when tabs are across the top or bottom of the window.")
                        : root.lockedSettingDescription(root.appSettings.isTabWidthModeImmutable)
                    model: [KI18n.i18nc("@item:inlistbox tab width mode", "Equal"), KI18n.i18nc("@item:inlistbox tab width mode", "Title length"), KI18n.i18nc("@item:inlistbox tab width mode", "Compact")]
                    currentIndex: root.appSettings.tabWidthMode

                    onActivated: index => {
                        root.appSettings.tabWidthMode = index;
                        root.appSettings.save();
                    }
                }
            }

            Forms.FormEntry {
                title: KI18n.i18nc("@label:listbox", "New tab position:")

                contentItem: Controls.ComboBox {
                    objectName: "newTabPositionSetting"
                    enabled: !root.appSettings.isNewTabPositionImmutable
                    Accessible.description: root.lockedSettingDescription(root.appSettings.isNewTabPositionImmutable)
                    model: [KI18n.i18nc("@item:inlistbox new tab position", "After current tab"), KI18n.i18nc("@item:inlistbox new tab position", "At end of tab row")]
                    currentIndex: root.appSettings.newTabPosition

                    onActivated: index => {
                        root.appSettings.newTabPosition = index;
                        root.appSettings.save();
                    }
                }
            }

            Forms.FormEntry {
                contentItem: Controls.CheckBox {
                    objectName: "autoHideTabBarSetting"
                    Layout.fillWidth: true
                    text: KI18n.i18nc("@option:check", "Hide for single tabs")
                    enabled: !root.appSettings.isAutoHideTabBarImmutable
                    Accessible.description: root.lockedSettingDescription(root.appSettings.isAutoHideTabBarImmutable)
                    checked: root.appSettings.autoHideTabBar

                    onToggled: {
                        root.appSettings.autoHideTabBar = checked;
                        root.appSettings.save();
                    }
                }
            }

            Forms.FormEntry {
                contentItem: Controls.CheckBox {
                    objectName: "showTabsFullscreenSetting"
                    Layout.fillWidth: true
                    text: KI18n.i18nc("@option:check", "Keep tabs visible in full screen")
                    enabled: !root.appSettings.isShowTabsFullscreenImmutable
                    Accessible.description: root.lockedSettingDescription(root.appSettings.isShowTabsFullscreenImmutable)
                    checked: root.appSettings.showTabsFullscreen

                    onToggled: {
                        root.appSettings.showTabsFullscreen = checked;
                        root.appSettings.save();
                    }
                }
            }

            Forms.FormEntry {
                contentItem: Controls.CheckBox {
                    objectName: "showTerminalTitleInTitlebarSetting"
                    Layout.fillWidth: true
                    text: KI18n.i18nc("@option:check", "Show the terminal title in the window title bar")
                    enabled: !root.appSettings.isShowTerminalTitleInTitlebarImmutable
                    Accessible.description: root.lockedSettingDescription(root.appSettings.isShowTerminalTitleInTitlebarImmutable)
                    checked: root.appSettings.showTerminalTitleInTitlebar

                    onToggled: {
                        root.appSettings.showTerminalTitleInTitlebar = checked;
                        root.appSettings.save();
                    }
                }
            }

            Forms.FormEntry {
                contentItem: Controls.CheckBox {
                    objectName: "useAcrylicInTabRowSetting"
                    Layout.fillWidth: true
                    text: KI18n.i18nc("@option:check", "Use acrylic material in the tab row")
                    enabled: !root.appSettings.isUseAcrylicInTabRowImmutable
                    Accessible.description: root.lockedSettingDescription(root.appSettings.isUseAcrylicInTabRowImmutable)
                    checked: root.appSettings.useAcrylicInTabRow

                    onToggled: {
                        root.appSettings.useAcrylicInTabRow = checked;
                        root.appSettings.save();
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
                        root.appSettings.save();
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
                    text: KI18n.i18nc("@option:check", "Show status icons")
                    enabled: !root.appSettings.isShowTabStatusIconsImmutable
                    Accessible.description: root.lockedSettingDescription(root.appSettings.isShowTabStatusIconsImmutable)
                    checked: root.appSettings.showTabStatusIcons

                    onToggled: {
                        root.appSettings.showTabStatusIcons = checked;
                        root.appSettings.save();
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
                        text: KI18n.i18nc("@info", "Add up to 16 regular expressions, one per line, each at most 128 characters, with 4096 characters total. Each full match in visible terminal output becomes a Quick Select target.")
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
                        placeholderText: KI18n.i18nc("@info:placeholder", "\\bBUG-[0-9]{4}\\b")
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
                                root.appSettings.save();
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
                    text: KI18n.i18nc("@option:check", "Show pane headers")
                    enabled: !root.appSettings.isShowPaneHeadersImmutable
                    Accessible.description: root.lockedSettingDescription(root.appSettings.isShowPaneHeadersImmutable)
                    checked: root.appSettings.showPaneHeaders

                    onToggled: {
                        root.appSettings.showPaneHeaders = checked;
                        root.appSettings.save();
                    }
                }
            }
        }

        Forms.FormGroup {
            title: KI18n.i18nc("@title:group", "KeyToolBar")

            Forms.FormEntry {
                contentItem: Controls.CheckBox {
                    objectName: "showKeyToolBarSetting"
                    Layout.fillWidth: true
                    text: KI18n.i18nc("@option:check", "Always show KeyToolBar")
                    enabled: !root.appSettings.isShowKeyToolBarSettingImmutable
                    Accessible.description: root.lockedSettingDescription(root.appSettings.isShowKeyToolBarSettingImmutable)
                    checked: root.appSettings.showKeyToolBar

                    onToggled: {
                        root.appSettings.showKeyToolBar = checked;
                        root.appSettings.save();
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

            onAccepted: saveOptions.trigger()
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
            root.appSettings.save();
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
        title: KI18n.i18nc("@title:window", "Import Color Scheme")
        nameFilters: [KI18n.i18nc("@item:inlistbox", "Terminal Color Schemes (*.colorscheme *.itermcolors *.conf *.toml)"),
                      KI18n.i18nc("@item:inlistbox", "All Files (*)")]
        fileMode: FileDialog.OpenFile

        onAccepted: root.terminalPalettes.importScheme(selectedFile)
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
