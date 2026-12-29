// SPDX-FileCopyrightText: 2026 Eike Hein <hein@kde.org>
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL

import QtQuick
import QtQuick.Layouts
import QtQuick.Controls as Controls
import org.kde.ki18n
import org.kde.kirigami.forms as Forms
import io.github.snapetech_org.kwing

SettingsPage {
    id: root

    required property AppSettings appSettings
    preferences: appSettings
    property bool showWindowSettings: true
    property size currentGrid: Qt.size(0, 0)
    property bool gridSaveFailed: false
    readonly property bool gridLocked: appSettings.isWindowColumnsImmutable || appSettings.isWindowRowsImmutable
        || (!appSettings.useCustomWindowSize && appSettings.isUseCustomWindowSizeImmutable)

    objectName: "behaviorSettings"
    title: KI18n.i18nc("@title:window", "Behavior")
    defaultsVisible: true
    defaultsEnabled: root.appSettings.canResetBehavior

    onRestoreDefaultsRequested: {
        root.appSettings.resetBehaviorDefaults();
        root.gridSaveFailed = !root.appSettings.saveChanges();
    }

    Forms.Form {
        Forms.FormGroup {
            title: KI18n.i18nc("@title:group", "Windows")
            visible: root.showWindowSettings

            Forms.FormEntry {
                title: KI18n.i18nc("@label:listbox", "When opened by other applications:") + root.lockSuffix(root.appSettings.isOpenNewInstancesInTabsImmutable)

                contentItem: Controls.ComboBox {
                    objectName: "openNewInstancesInTabsSetting"
                    Layout.fillWidth: true
                    Layout.minimumWidth: 0
                    enabled: !root.appSettings.isOpenNewInstancesInTabsImmutable
                    Accessible.description: root.lockedSettingDescription(root.appSettings.isOpenNewInstancesInTabsImmutable)
                    model: [KI18n.i18nc("@item:inlistbox", "Open a new window"), KI18n.i18nc("@item:inlistbox", "Open a new tab")]
                    currentIndex: root.appSettings.openNewInstancesInTabs ? 1 : 0

                    onActivated: index => {
                        root.appSettings.openNewInstancesInTabs = index === 1;
                        root.appSettings.saveChanges();
                    }
                }
            }

            Forms.FormEntry {
                subtitle: root.appSettings.useCustomWindowSize
                    ? KI18n.i18nc("@info", "New windows use the default font and this grid, within the available screen space.")
                    : KI18n.i18nc("@info", "New windows remember the last window size.")

                contentItem: Controls.CheckBox {
                    objectName: "useCustomWindowSizeSetting"
                    Layout.fillWidth: true
                    text: KI18n.i18nc("@option:check", "Use custom size for new windows") + root.lockSuffix(root.appSettings.isUseCustomWindowSizeImmutable)
                    enabled: !root.appSettings.isUseCustomWindowSizeImmutable
                    Accessible.description: root.lockedSettingDescription(root.appSettings.isUseCustomWindowSizeImmutable)
                    checked: root.appSettings.useCustomWindowSize

                    onToggled: {
                        root.appSettings.useCustomWindowSize = checked;
                        root.gridSaveFailed = !root.appSettings.saveChanges();
                    }
                }
            }

            Forms.FormEntry {
                title: KI18n.i18nc("@label:spinbox", "Columns:") + root.lockSuffix(root.appSettings.isWindowColumnsImmutable)
                enabled: root.appSettings.useCustomWindowSize && !root.appSettings.isWindowColumnsImmutable

                contentItem: Controls.SpinBox {
                    objectName: "windowColumnsSetting"
                    Accessible.description: root.appSettings.isWindowColumnsImmutable
                        ? root.lockedSettingDescription(true)
                        : !root.appSettings.useCustomWindowSize
                            ? KI18n.i18nc("@info:accessibility", "Enable custom window size to change the number of columns.")
                            : ""
                    editable: true
                    from: 2
                    to: 999
                    value: root.appSettings.windowColumns

                    onValueModified: {
                        root.appSettings.windowColumns = value;
                        root.gridSaveFailed = !root.appSettings.saveChanges();
                    }
                }
            }

            Forms.FormEntry {
                title: KI18n.i18nc("@label:spinbox", "Rows:") + root.lockSuffix(root.appSettings.isWindowRowsImmutable)
                enabled: root.appSettings.useCustomWindowSize && !root.appSettings.isWindowRowsImmutable

                contentItem: Controls.SpinBox {
                    objectName: "windowRowsSetting"
                    Accessible.description: root.appSettings.isWindowRowsImmutable
                        ? root.lockedSettingDescription(true)
                        : !root.appSettings.useCustomWindowSize
                            ? KI18n.i18nc("@info:accessibility", "Enable custom window size to change the number of rows.")
                            : ""
                    editable: true
                    from: 1
                    to: 999
                    value: root.appSettings.windowRows

                    onValueModified: {
                        root.appSettings.windowRows = value;
                        root.gridSaveFailed = !root.appSettings.saveChanges();
                    }
                }
            }

            Forms.FormEntry {
                visible: root.currentGrid.width >= 2 && root.currentGrid.height >= 1
                title: KI18n.i18nc("@label", "Active pane: %1 × %2", root.currentGrid.width, root.currentGrid.height)
                subtitle: root.gridLocked ? root.lockedSettingDescription(true)
                    : root.currentGrid.width > 999 || root.currentGrid.height > 999
                        ? KI18n.i18nc("@info", "The maximum is 999 columns and 999 rows.")
                        : KI18n.i18nc("@info", "Use this pane’s columns and rows for new windows.")

                contentItem: Controls.Button {
                    objectName: "useCurrentGridButton"
                    text: KI18n.i18nc("@action:button", "Use Current Grid")
                    enabled: !root.gridLocked && root.currentGrid.width <= 999 && root.currentGrid.height <= 999
                    Accessible.description: KI18n.i18nc("@info:accessibility", "Start new windows with %1 columns and %2 rows.", root.currentGrid.width, root.currentGrid.height)
                    onClicked: root.gridSaveFailed = !root.appSettings.saveWindowGrid(root.currentGrid.width, root.currentGrid.height)
                }
            }

            Forms.FormEntry {
                fullWidth: true
                visible: root.gridSaveFailed
                contentItem: Controls.Label {
                    text: KI18n.i18nc("@info", "Could not save the window size. Check that your configuration file is writable.")
                    wrapMode: Text.WordWrap
                    Accessible.role: Accessible.AlertMessage
                }
            }
        }

        Forms.FormGroup {
            title: KI18n.i18nc("@title:group", "Keyboard input")
            Forms.FormEntry {
                title: KI18n.i18nc("@label:listbox", "When the terminal has focus") + root.lockSuffix(root.appSettings.isShortcutModeImmutable)
                subtitle: mode.currentIndex === 0
                    ? KI18n.i18nc("@info", "Send typing, Ctrl keys, Alt combinations, function keys, navigation and close shortcuts to the program. Keep Copy, Paste, Find, New Tab and keyboard access to the toolbar.")
                    : mode.currentIndex === 1
                    ? KI18n.i18nc("@info", "Send application shortcuts to the terminal too. Copy and the context menu stay available. Tap Alt or use the menu button to reach application actions.")
                    : KI18n.i18nc("@info", "Allow tab, pane, zoom and history shortcuts, including close, quit and reset. Ctrl+C and Alt letters stay protected.")

                contentItem: Controls.ComboBox {
                    id: mode
                    objectName: "terminalShortcutModeSetting"
                    Layout.fillWidth: true
                    enabled: !root.appSettings.isShortcutModeImmutable
                    Accessible.description: root.lockedSettingDescription(root.appSettings.isShortcutModeImmutable)
                    model: [KI18n.i18nc("@item:inlistbox", "Prefer terminal input"),
                            KI18n.i18nc("@item:inlistbox", "Pass through application shortcuts"),
                            KI18n.i18nc("@item:inlistbox", "Prefer application shortcuts")]
                    currentIndex: root.appSettings.shortcutMode
                    onActivated: index => {
                        root.appSettings.shortcutMode = index;
                        root.appSettings.saveChanges();
                    }
                }
            }
        }

        Forms.FormGroup {
            title: KI18n.i18nc("@title:group", "Confirmations")

            Forms.FormEntry {
                contentItem: Controls.CheckBox {
                    Layout.fillWidth: true
                    objectName: "confirmCloseRunningSetting"
                    text: KI18n.i18nc("@option:check", "Confirm quit when a command is running") + root.lockSuffix(root.appSettings.isConfirmCloseRunningImmutable)
                    enabled: !root.appSettings.isConfirmCloseRunningImmutable
                    Accessible.description: root.lockedSettingDescription(root.appSettings.isConfirmCloseRunningImmutable)
                    checked: root.appSettings.confirmCloseRunning

                    onToggled: {
                        root.appSettings.confirmCloseRunning = checked;
                        root.appSettings.saveChanges();
                    }
                }
            }

            Forms.FormEntry {
                contentItem: Controls.CheckBox {
                    Layout.fillWidth: true
                    objectName: "confirmMultilinePasteSetting"
                    text: KI18n.i18nc("@option:check", "Confirm pasting multiple lines") + root.lockSuffix(root.appSettings.isConfirmMultilinePasteImmutable)
                    enabled: !root.appSettings.isConfirmMultilinePasteImmutable
                    Accessible.description: root.lockedSettingDescription(root.appSettings.isConfirmMultilinePasteImmutable)
                    checked: root.appSettings.confirmMultilinePaste

                    onToggled: {
                        root.appSettings.confirmMultilinePaste = checked;
                        root.appSettings.saveChanges();
                    }
                }
            }
        }

        Forms.FormGroup {
            title: KI18n.i18nc("@title:group", "Action palette")
            visible: root.showWindowSettings

            Forms.FormEntry {
                title: KI18n.i18nc("@label", "Pinned actions")
                subtitle: KI18n.i18ncp("@info", "%1 pinned action. Pin or unpin in the action picker.", "%1 pinned actions. Pin or unpin in the action picker.", root.appSettings.palettePins.length)

                contentItem: Controls.Button {
                    text: KI18n.i18nc("@action:button", "Clear pinned actions")
                    enabled: root.appSettings.palettePins.length > 0
                    onClicked: root.appSettings.clearPalettePins()
                }
            }
        }

        Forms.FormGroup {
            title: KI18n.i18nc("@title:group", "Clipboard")

            Forms.FormEntry {
                subtitle: KI18n.i18nc("@info", "Middle-click paste also works with this option off.")

                contentItem: Controls.CheckBox {
                    Layout.fillWidth: true
                    objectName: "copyOnSelectSetting"
                    text: KI18n.i18nc("@option:check", "Copy mouse-selected text to clipboard") + root.lockSuffix(root.appSettings.isCopyOnSelectImmutable)
                    enabled: !root.appSettings.isCopyOnSelectImmutable
                    Accessible.description: root.lockedSettingDescription(root.appSettings.isCopyOnSelectImmutable)
                    checked: root.appSettings.copyOnSelect

                    onToggled: {
                        root.appSettings.copyOnSelect = checked;
                        root.appSettings.saveChanges();
                    }
                }
            }
        }

        Forms.FormGroup {
            title: KI18n.i18nc("@title:group", "Links")

            Forms.FormEntry {
                contentItem: Controls.CheckBox {
                    objectName: "requireCtrlForLinksSetting"
                    Layout.fillWidth: true
                    text: KI18n.i18nc("@option:check", "Require Ctrl when clicking links") + root.lockSuffix(root.appSettings.isRequireCtrlForLinksImmutable)
                    enabled: !root.appSettings.isRequireCtrlForLinksImmutable
                    Accessible.description: root.lockedSettingDescription(root.appSettings.isRequireCtrlForLinksImmutable)
                    checked: root.appSettings.requireCtrlForLinks

                    onToggled: {
                        root.appSettings.requireCtrlForLinks = checked;
                        root.appSettings.saveChanges();
                    }
                }
            }
        }

        Forms.FormGroup {
            title: KI18n.i18nc("@title:group", "Bell")

            Forms.FormEntry {
                subtitle: KI18n.i18nc("@info", "A bell in an unfocused terminal marks its tab until you focus the ringing pane. System Settings controls desktop notifications.")

                contentItem: Controls.CheckBox {
                    objectName: "visualBellSetting"
                    Layout.fillWidth: true
                    text: KI18n.i18nc("@option:check", "Flash the terminal border on bell") + root.lockSuffix(root.appSettings.isVisualBellImmutable)
                    enabled: !root.appSettings.isVisualBellImmutable
                    Accessible.description: root.lockedSettingDescription(root.appSettings.isVisualBellImmutable)
                    checked: root.appSettings.visualBell

                    onToggled: {
                        root.appSettings.visualBell = checked;
                        root.appSettings.saveChanges();
                    }
                }
            }
        }
    }
}
