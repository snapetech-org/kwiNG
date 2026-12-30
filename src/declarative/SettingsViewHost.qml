// SPDX-FileCopyrightText: 2026 Eike Hein <hein@kde.org>
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL

pragma ComponentBehavior: Bound

import QtQuick
import org.kde.ki18n
import org.kde.kirigami as Kirigami
import org.kde.kirigamiaddons.settings as Settings

Settings.ConfigurationView {
    id: root

    required property var appWindow
    required property var wallpaperLoader
    property var cachedSettingsWindow: null

    function openWindow(defaultModule: string): void {
        if (configViewItem) {
            if (typeof configViewItem.requestActivate === "function")
                Qt.callLater(configViewItem.requestActivate);
            return;
        }

        if (cachedSettingsWindow) {
            const module = cachedSettingsWindow.getModuleByName(defaultModule);
            if (module)
                cachedSettingsWindow.openModule(module);
            cachedSettingsWindow.show();
            configViewItem = cachedSettingsWindow;
            if (typeof cachedSettingsWindow.requestActivate === "function")
                Qt.callLater(() => cachedSettingsWindow.requestActivate());
            return;
        }

        const component = Qt.createComponent("org.kde.kirigamiaddons.settings.private", "ConfigWindow");
        if (component.status === Component.Failed) {
            console.error(component.errorString());
            return;
        }

        const options = {
            defaultModule: defaultModule,
            modules: modules,
            title: title
        };
        if (Kirigami.Settings.isMobile) {
            options.width = appWindow.width;
            options.height = appWindow.height;
        } else {
            options.width = Kirigami.Units.gridUnit * 50;
            options.height = Kirigami.Units.gridUnit * 30;
            options.minimumWidth = Kirigami.Units.gridUnit * 50;
            options.minimumHeight = Kirigami.Units.gridUnit * 30;
        }

        const settingsWindow = component.createObject(appWindow, options);
        if (!settingsWindow)
            return;

        configViewItem = settingsWindow;
        settingsWindow.closing.connect(event => {
            if (!event.accepted || configViewItem !== settingsWindow)
                return;
            // Keep Kirigami's page tree alive; destroying it from closing emits null-binding warnings.
            cachedSettingsWindow = settingsWindow;
            configViewItem = null;
        });
    }

    onConfigViewItemChanged: if (!configViewItem) {
        appWindow.settingsTarget = "";
        if (!appWindow.settingsInvoker) return;
        const previous = appWindow.settingsInvoker;
        appWindow.settingsInvoker = null;
        Qt.callLater(() => {
            if (!appWindow.terminalActionsEnabled) return;
            if (previous?.visible && previous.enabled && previous.Window.window === appWindow && appWindow.settingsSource === appWindow.currentSession)
                previous.forceActiveFocus(Qt.PopupFocusReason);
            else appWindow.focusTerminal();
        });
    }

    // ConfigurationView's open() requires Kirigami.ApplicationWindow.pageStack.
    // This window uses AbstractApplicationWindow, so its desktop settings dialog is created directly.
    modules: [
        Settings.ConfigurationModule {
            moduleId: "appearance"
            text: KI18n.i18nc("@title", "Appearance")
            icon.name: "preferences-desktop-theme-global"
            page: () => Qt.createComponent("io.github.snapetech_org.kwing", "AppearanceSettings")
            initialProperties: () => ({
                appSettings: root.appWindow.appSettings,
                focusSetting: root.appWindow.settingsPage === "appearance" ? root.appWindow.settingsTarget : "",
                terminalPalettes: root.appWindow.terminalPalettes,
                autoHideTabBarAction: root.appWindow.windowActions?.autoHideTabBarAction ?? null,
                desktopWallpaperAvailable: Qt.binding(() => !!root.wallpaperLoader.item?.available),
                desktopWallpaperReady: Qt.binding(() => !!root.wallpaperLoader.item?.ready)
            })
        },

        Settings.ConfigurationModule {
            moduleId: "behavior"
            text: KI18n.i18nc("@title", "Behavior")
            icon.name: "preferences-system"
            page: () => Qt.createComponent("io.github.snapetech_org.kwing", "BehaviorSettings")
            initialProperties: () => ({
                appSettings: root.appWindow.appSettings,
                windowManager: root.appWindow.windowManager,
                focusSetting: root.appWindow.settingsPage === "behavior" ? root.appWindow.settingsTarget : "",
                currentGrid: Qt.binding(() => root.appWindow.currentSession?.gridSize ?? Qt.size(0, 0))
            })
        },

        Settings.ConfigurationModule {
            moduleId: "terminal"
            text: KI18n.i18nc("@title", "Terminal")
            icon.name: "utilities-terminal"
            page: () => Qt.createComponent("io.github.snapetech_org.kwing", "TerminalSettings")
            initialProperties: () => ({ appSettings: root.appWindow.appSettings, focusSetting: root.appWindow.settingsPage === "terminal" ? root.appWindow.settingsTarget : "" })
        },

        Settings.ConfigurationModule {
            moduleId: "presets"
            text: KI18n.i18nc("@title", "Presets")
            icon.name: "view-list-details"
            page: () => Qt.createComponent("io.github.snapetech_org.kwing", "PresetsSettings")
            initialProperties: () => {
                root.appWindow.loadedPresetEditor = root.appWindow.windowManager.presetEditorFor(root.appWindow.sessionModel);
                return { appSettings: root.appWindow.appSettings, terminalPresets: root.appWindow.terminalPresets,
                    terminalPalettes: root.appWindow.terminalPalettes, editor: root.appWindow.loadedPresetEditor };
            }
        },

        Settings.ConfigurationModule {
            moduleId: "keyboard"
            text: KI18n.i18nc("@title", "Keyboard")
            icon.name: "input-keyboard"
            page: () => Qt.createComponent("io.github.snapetech_org.kwing", "KeyboardSettings")
            initialProperties: () => ({ windowManager: root.appWindow.windowManager })
        }
    ]
}
