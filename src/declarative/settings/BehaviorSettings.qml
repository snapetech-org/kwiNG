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
    required property WindowManager windowManager
    property bool showWindowSettings: true
    property bool shortcutSettingsUnavailable: false

    objectName: "behaviorSettings"
    title: KI18n.i18nc("@title:window", "Behavior")
    defaultsVisible: true
    defaultsEnabled: root.appSettings.canResetBehavior

    onRestoreDefaultsRequested: {
        root.appSettings.resetBehaviorDefaults();
        root.appSettings.save();
    }

    Forms.Form {
        Forms.FormGroup {
            title: KI18n.i18nc("@title:group", "Windows")
            visible: root.showWindowSettings

            Forms.FormEntry {
                title: KI18n.i18nc("@label:listbox", "When opened by other applications:")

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
                        root.appSettings.save();
                    }
                }
            }

            Forms.FormEntry {
                contentItem: Controls.CheckBox {
                    objectName: "restoreLastLayoutOnStartupSetting"
                    Layout.fillWidth: true
                    text: KI18n.i18nc("@option:check", "Restore last saved workspace when kwiNG starts")
                    enabled: !root.appSettings.isRestoreLastLayoutOnStartupImmutable
                    Accessible.description: root.appSettings.isRestoreLastLayoutOnStartupImmutable
                        ? root.lockedSettingDescription(true)
                        : KI18n.i18nc("@info:accessibility", "Restores saved tabs and pane layout as fresh shells. Running processes and output are not resumed. If a saved folder or profile is unavailable, kwiNG starts the default shell.")
                    checked: root.appSettings.restoreLastLayoutOnStartup

                    onToggled: {
                        root.appSettings.restoreLastLayoutOnStartup = checked;
                        root.appSettings.save();
                    }
                }
            }

            Forms.FormEntry {
                contentItem: Controls.CheckBox {
                    objectName: "useCustomWindowSizeSetting"
                    Layout.fillWidth: true
                    text: KI18n.i18nc("@option:check", "Use custom size for new windows")
                    enabled: !root.appSettings.isUseCustomWindowSizeImmutable
                    Accessible.description: root.lockedSettingDescription(root.appSettings.isUseCustomWindowSizeImmutable)
                    checked: root.appSettings.useCustomWindowSize

                    onToggled: {
                        root.appSettings.useCustomWindowSize = checked;
                        root.appSettings.save();
                    }
                }
            }

            Forms.FormEntry {
                title: KI18n.i18nc("@label:spinbox", "Columns:")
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
                        root.appSettings.save();
                    }
                }
            }

            Forms.FormEntry {
                title: KI18n.i18nc("@label:spinbox", "Rows:")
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
                        root.appSettings.save();
                    }
                }
            }
        }

        Forms.FormGroup {
            title: KI18n.i18nc("@title:group", "Quick terminal")
            visible: root.showWindowSettings

            Forms.FormEntry {
                title: KI18n.i18nc("@label:listbox", "Open on display:")
                subtitle: KI18n.i18nc("@info", "Choose the screen used when a new quick terminal window is created. Wayland compositors control final placement.")

                contentItem: Controls.ComboBox {
                    objectName: "quickTerminalScreenSetting"
                    Layout.fillWidth: true
                    Layout.minimumWidth: 0
                    enabled: !root.appSettings.isQuickTerminalScreenImmutable
                    Accessible.description: root.lockedSettingDescription(root.appSettings.isQuickTerminalScreenImmutable)
                    model: [KI18n.i18nc("@item:inlistbox", "Active window's display"), KI18n.i18nc("@item:inlistbox", "Display under pointer"), KI18n.i18nc("@item:inlistbox", "Primary display")]
                    currentIndex: ["active", "pointer", "primary"].indexOf(root.appSettings.quickTerminalScreen)

                    onActivated: index => {
                        root.appSettings.quickTerminalScreen = ["active", "pointer", "primary"][index];
                        root.appSettings.save();
                    }
                }
            }

            Forms.FormEntry {
                title: KI18n.i18nc("@label:spinbox", "Width (% of display):")
                contentItem: Controls.SpinBox {
                    objectName: "quickTerminalWidthPercentSetting"
                    Layout.fillWidth: true
                    enabled: !root.appSettings.isQuickTerminalWidthPercentImmutable
                    Accessible.description: root.lockedSettingDescription(root.appSettings.isQuickTerminalWidthPercentImmutable)
                    from: 30
                    to: 100
                    value: root.appSettings.quickTerminalWidthPercent
                    textFromValue: value => KI18n.i18nc("@item", "%1%", value)

                    onValueModified: {
                        root.appSettings.quickTerminalWidthPercent = value;
                        root.appSettings.save();
                    }
                }
            }

            Forms.FormEntry {
                title: KI18n.i18nc("@label:spinbox", "Height (% of display):")
                contentItem: Controls.SpinBox {
                    objectName: "quickTerminalHeightPercentSetting"
                    Layout.fillWidth: true
                    enabled: !root.appSettings.isQuickTerminalHeightPercentImmutable
                    Accessible.description: root.lockedSettingDescription(root.appSettings.isQuickTerminalHeightPercentImmutable)
                    from: 20
                    to: 100
                    value: root.appSettings.quickTerminalHeightPercent
                    textFromValue: value => KI18n.i18nc("@item", "%1%", value)

                    onValueModified: {
                        root.appSettings.quickTerminalHeightPercent = value;
                        root.appSettings.save();
                    }
                }
            }

            Forms.FormEntry {
                contentItem: Controls.CheckBox {
                    objectName: "quickTerminalHideOnFocusLossSetting"
                    Layout.fillWidth: true
                    text: KI18n.i18nc("@option:check", "Hide when focus leaves the quick terminal")
                    enabled: !root.appSettings.isQuickTerminalHideOnFocusLossImmutable
                    Accessible.description: root.lockedSettingDescription(root.appSettings.isQuickTerminalHideOnFocusLossImmutable)
                    checked: root.appSettings.quickTerminalHideOnFocusLoss

                    onToggled: {
                        root.appSettings.quickTerminalHideOnFocusLoss = checked;
                        root.appSettings.save();
                    }
                }
            }

            Forms.FormEntry {
                title: KI18n.i18nc("@label", "Global shortcut")
                subtitle: root.windowManager.quickTerminalGlobalShortcutSupported
                    ? (root.windowManager.quickTerminalGlobalShortcut.length > 0
                        ? KI18n.i18nc("@info", "Current shortcut: %1. It works while kwiNG is running; use kwing --summon in a desktop shortcut to launch it when closed.", root.windowManager.quickTerminalGlobalShortcut)
                        : KI18n.i18nc("@info", "No shortcut is assigned. Configure one in KDE System Settings, or use kwing --summon in a desktop shortcut to launch kwiNG when closed."))
                    : KI18n.i18nc("@info", "Assign kwing --summon in your desktop's global keyboard shortcut settings.")

                contentItem: Controls.Button {
                    objectName: "configureQuickTerminalGlobalShortcutButton"
                    visible: root.windowManager.quickTerminalGlobalShortcutSupported
                    text: KI18n.i18nc("@action:button", "Configure shortcut…")
                    onClicked: root.shortcutSettingsUnavailable = !root.windowManager.configureQuickTerminalGlobalShortcut()
                }
            }

            Forms.FormEntry {
                visible: root.shortcutSettingsUnavailable
                subtitle: KI18n.i18nc("@info", "Open System Settings → Keyboard → Shortcuts and search for kwiNG. You can also assign kwing --summon as a desktop shortcut.")
            }
        }

        Forms.FormGroup {
            title: KI18n.i18nc("@title:group", "Confirmations")

            Forms.FormEntry {
                contentItem: Controls.CheckBox {
                    Layout.fillWidth: true
                    objectName: "confirmCloseRunningSetting"
                    text: KI18n.i18nc("@option:check", "Confirm quit when a command is running")
                    enabled: !root.appSettings.isConfirmCloseRunningImmutable
                    Accessible.description: root.lockedSettingDescription(root.appSettings.isConfirmCloseRunningImmutable)
                    checked: root.appSettings.confirmCloseRunning

                    onToggled: {
                        root.appSettings.confirmCloseRunning = checked;
                        root.appSettings.save();
                    }
                }
            }

            Forms.FormEntry {
                contentItem: Controls.CheckBox {
                    Layout.fillWidth: true
                    objectName: "confirmCloseAllTabsSetting"
                    text: KI18n.i18nc("@option:check", "Confirm closing a window with multiple tabs")
                    enabled: !root.appSettings.isConfirmCloseAllTabsImmutable
                    Accessible.description: root.lockedSettingDescription(root.appSettings.isConfirmCloseAllTabsImmutable)
                    checked: root.appSettings.confirmCloseAllTabs

                    onToggled: {
                        root.appSettings.confirmCloseAllTabs = checked;
                        root.appSettings.save();
                    }
                }
            }

            Forms.FormEntry {
                contentItem: Controls.CheckBox {
                    Layout.fillWidth: true
                    objectName: "confirmMultilinePasteSetting"
                    text: KI18n.i18nc("@option:check", "Confirm pasting multiple lines")
                    enabled: !root.appSettings.isConfirmMultilinePasteImmutable
                    Accessible.description: root.lockedSettingDescription(root.appSettings.isConfirmMultilinePasteImmutable)
                    checked: root.appSettings.confirmMultilinePaste

                    onToggled: {
                        root.appSettings.confirmMultilinePaste = checked;
                        root.appSettings.save();
                    }
                }
            }

            Forms.FormEntry {
                contentItem: Controls.CheckBox {
                    Layout.fillWidth: true
                    objectName: "promptConvertTabsToSpacesSetting"
                    text: KI18n.i18nc("@option:check", "Prompt to convert tabs to spaces when pasting")
                    enabled: !root.appSettings.isPromptConvertTabsToSpacesImmutable
                    Accessible.description: root.lockedSettingDescription(root.appSettings.isPromptConvertTabsToSpacesImmutable)
                    checked: root.appSettings.promptConvertTabsToSpaces

                    onToggled: {
                        root.appSettings.promptConvertTabsToSpaces = checked;
                        root.appSettings.save();
                    }
                }
            }
        }

        Forms.FormGroup {
            title: KI18n.i18nc("@title:group", "Paste pacing")

            Forms.FormEntry {
                title: KI18n.i18nc("@label:spinbox", "Regular paste chunk size (bytes)")
                subtitle: KI18n.i18nc("@info", "Default: 1,024 bytes. Applies to existing and new sessions.")

                contentItem: Controls.SpinBox {
                    objectName: "quickPasteChunkBytesSetting"
                    Layout.fillWidth: true
                    enabled: !root.appSettings.isQuickPasteChunkBytesImmutable
                    Accessible.description: root.lockedSettingDescription(root.appSettings.isQuickPasteChunkBytesImmutable)
                    from: 64
                    to: 16384
                    editable: true
                    value: root.appSettings.quickPasteChunkBytes

                    onValueModified: {
                        root.appSettings.quickPasteChunkBytes = value;
                        root.appSettings.save();
                    }
                }
            }

            Forms.FormEntry {
                title: KI18n.i18nc("@label:spinbox", "Regular paste delay (milliseconds)")
                subtitle: KI18n.i18nc("@info", "Default: 10 ms. Applies between chunks.")

                contentItem: Controls.SpinBox {
                    objectName: "quickPasteDelayMsSetting"
                    Layout.fillWidth: true
                    enabled: !root.appSettings.isQuickPasteDelayMsImmutable
                    Accessible.description: root.lockedSettingDescription(root.appSettings.isQuickPasteDelayMsImmutable)
                    from: 1
                    to: 250
                    editable: true
                    value: root.appSettings.quickPasteDelayMs

                    onValueModified: {
                        root.appSettings.quickPasteDelayMs = value;
                        root.appSettings.save();
                    }
                }
            }

            Forms.FormEntry {
                title: KI18n.i18nc("@label:spinbox", "Slow paste chunk size (bytes)")
                subtitle: KI18n.i18nc("@info", "Default: 16 bytes. Use slower chunks for fragile or slow-reading programs.")

                contentItem: Controls.SpinBox {
                    objectName: "slowPasteChunkBytesSetting"
                    Layout.fillWidth: true
                    enabled: !root.appSettings.isSlowPasteChunkBytesImmutable
                    Accessible.description: root.lockedSettingDescription(root.appSettings.isSlowPasteChunkBytesImmutable)
                    from: 1
                    to: 256
                    editable: true
                    value: root.appSettings.slowPasteChunkBytes

                    onValueModified: {
                        root.appSettings.slowPasteChunkBytes = value;
                        root.appSettings.save();
                    }
                }
            }

            Forms.FormEntry {
                title: KI18n.i18nc("@label:spinbox", "Slow paste delay (milliseconds)")
                subtitle: KI18n.i18nc("@info", "Default: 125 ms. Applies between chunks.")

                contentItem: Controls.SpinBox {
                    objectName: "slowPasteDelayMsSetting"
                    Layout.fillWidth: true
                    enabled: !root.appSettings.isSlowPasteDelayMsImmutable
                    Accessible.description: root.lockedSettingDescription(root.appSettings.isSlowPasteDelayMsImmutable)
                    from: 1
                    to: 1000
                    editable: true
                    value: root.appSettings.slowPasteDelayMs

                    onValueModified: {
                        root.appSettings.slowPasteDelayMs = value;
                        root.appSettings.save();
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
                    text: KI18n.i18nc("@option:check", "Copy mouse-selected text to clipboard")
                    enabled: !root.appSettings.isCopyOnSelectImmutable
                    Accessible.description: root.lockedSettingDescription(root.appSettings.isCopyOnSelectImmutable)
                    checked: root.appSettings.copyOnSelect

                    onToggled: {
                        root.appSettings.copyOnSelect = checked;
                        root.appSettings.save();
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
                    text: KI18n.i18nc("@option:check", "Require Ctrl when clicking links")
                    enabled: !root.appSettings.isRequireCtrlForLinksImmutable
                    Accessible.description: root.lockedSettingDescription(root.appSettings.isRequireCtrlForLinksImmutable)
                    checked: root.appSettings.requireCtrlForLinks

                    onToggled: {
                        root.appSettings.requireCtrlForLinks = checked;
                        root.appSettings.save();
                    }
                }
            }
        }

        Forms.FormGroup {
            title: KI18n.i18nc("@title:group", "Bell")

            Forms.FormEntry {
                subtitle: KI18n.i18nc("@info", "The visual flash and desktop notification are controlled separately.")

                contentItem: Controls.CheckBox {
                    objectName: "visualBellSetting"
                    Layout.fillWidth: true
                    text: KI18n.i18nc("@option:check", "Flash the terminal border on bell")
                    enabled: !root.appSettings.isVisualBellImmutable
                    Accessible.description: root.lockedSettingDescription(root.appSettings.isVisualBellImmutable)
                    checked: root.appSettings.visualBell

                    onToggled: {
                        root.appSettings.visualBell = checked;
                        root.appSettings.save();
                    }
                }
            }

            Forms.FormEntry {
                contentItem: Controls.CheckBox {
                    objectName: "notifyOnBellSetting"
                    Layout.fillWidth: true
                    text: KI18n.i18nc("@option:check", "Send a desktop notification on bell")
                    enabled: !root.appSettings.isNotifyOnBellImmutable
                    Accessible.description: root.lockedSettingDescription(root.appSettings.isNotifyOnBellImmutable)
                    checked: root.appSettings.notifyOnBell
                    onToggled: {
                        root.appSettings.notifyOnBell = checked;
                        root.appSettings.save();
                    }
                }
            }
        }

        Forms.FormGroup {
            title: KI18n.i18nc("@title:group", "Desktop notifications")

            Forms.FormEntry {
                subtitle: KI18n.i18nc("@info", "Event filters affect desktop notifications. Attention History and pane indicators still record events.")
                contentItem: Controls.CheckBox {
                    objectName: "notifyOnActivitySetting"
                    Layout.fillWidth: true
                    text: KI18n.i18nc("@option:check", "Notify when an unfocused pane becomes active")
                    enabled: !root.appSettings.isNotifyOnActivityImmutable
                    Accessible.description: root.lockedSettingDescription(root.appSettings.isNotifyOnActivityImmutable)
                    checked: root.appSettings.notifyOnActivity
                    onToggled: { root.appSettings.notifyOnActivity = checked; root.appSettings.save(); }
                }
            }

            Forms.FormEntry {
                contentItem: Controls.CheckBox {
                    objectName: "notifyOnSilenceSetting"
                    Layout.fillWidth: true
                    text: KI18n.i18nc("@option:check", "Notify when a monitored pane becomes silent")
                    enabled: !root.appSettings.isNotifyOnSilenceImmutable
                    Accessible.description: root.lockedSettingDescription(root.appSettings.isNotifyOnSilenceImmutable)
                    checked: root.appSettings.notifyOnSilence
                    onToggled: { root.appSettings.notifyOnSilence = checked; root.appSettings.save(); }
                }
            }

            Forms.FormEntry {
                contentItem: Controls.CheckBox {
                    objectName: "notifyOnOutputWatchSetting"
                    Layout.fillWidth: true
                    text: KI18n.i18nc("@option:check", "Notify when an output watch matches")
                    enabled: !root.appSettings.isNotifyOnOutputWatchImmutable
                    Accessible.description: root.lockedSettingDescription(root.appSettings.isNotifyOnOutputWatchImmutable)
                    checked: root.appSettings.notifyOnOutputWatch
                    onToggled: { root.appSettings.notifyOnOutputWatch = checked; root.appSettings.save(); }
                }
            }

            Forms.FormEntry {
                contentItem: Controls.CheckBox {
                    objectName: "notifyOnProcessExitSetting"
                    Layout.fillWidth: true
                    text: KI18n.i18nc("@option:check", "Notify when a watched process exits")
                    enabled: !root.appSettings.isNotifyOnProcessExitImmutable
                    Accessible.description: root.lockedSettingDescription(root.appSettings.isNotifyOnProcessExitImmutable)
                    checked: root.appSettings.notifyOnProcessExit
                    onToggled: { root.appSettings.notifyOnProcessExit = checked; root.appSettings.save(); }
                }
            }

            Forms.FormEntry {
                contentItem: Controls.CheckBox {
                    objectName: "notifyOnCommandFailureSetting"
                    Layout.fillWidth: true
                    text: KI18n.i18nc("@option:check", "Notify on a watched command failure")
                    enabled: !root.appSettings.isNotifyOnCommandFailureImmutable
                    Accessible.description: root.lockedSettingDescription(root.appSettings.isNotifyOnCommandFailureImmutable)
                    checked: root.appSettings.notifyOnCommandFailure
                    onToggled: { root.appSettings.notifyOnCommandFailure = checked; root.appSettings.save(); }
                }
            }

            Forms.FormEntry {
                contentItem: Controls.CheckBox {
                    objectName: "notifyOnCommandCompletionSetting"
                    Layout.fillWidth: true
                    text: KI18n.i18nc("@option:check", "Notify when a watched command finishes")
                    enabled: !root.appSettings.isNotifyOnCommandCompletionImmutable
                    Accessible.description: root.lockedSettingDescription(root.appSettings.isNotifyOnCommandCompletionImmutable)
                    checked: root.appSettings.notifyOnCommandCompletion
                    onToggled: { root.appSettings.notifyOnCommandCompletion = checked; root.appSettings.save(); }
                }
            }

            Forms.FormEntry {
                contentItem: Controls.CheckBox {
                    objectName: "notifyWhileFocusedSetting"
                    Layout.fillWidth: true
                    text: KI18n.i18nc("@option:check", "Allow notifications while the pane is focused")
                    enabled: !root.appSettings.isNotifyWhileFocusedImmutable
                    Accessible.description: root.lockedSettingDescription(root.appSettings.isNotifyWhileFocusedImmutable)
                    checked: root.appSettings.notifyWhileFocused
                    onToggled: { root.appSettings.notifyWhileFocused = checked; root.appSettings.save(); }
                }
            }
        }
    }
}
