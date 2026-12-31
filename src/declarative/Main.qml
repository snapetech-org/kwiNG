// SPDX-FileCopyrightText: 2026 Eike Hein <hein@kde.org>
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL

pragma ComponentBehavior: Bound

import QtQuick
import QtQml.Models
import QtQuick.Window
import QtQuick.Controls as Controls
import QtQuick.Templates as T
import QtQuick.Layouts
import QtQuick.Dialogs as Dialogs
import Qt.labs.platform as Platform
import org.kde.ki18n
import org.kde.coreaddons as KCoreAddons
import org.kde.notification as KNotification
import org.kde.kirigami as Kirigami
import org.kde.kirigami.dialogs as KirigamiDialogs
import org.kde.kirigami.actioncollection as AC
import org.kde.kirigami.delegates as KirigamiDelegates
import org.kde.kirigamiaddons.settings as Settings
import io.github.snapetech_org.kwing
import io.github.snapetech_org.kwing.terminal as TerminalComponents

Kirigami.ApplicationWindow {
    id: root

    required property AppSettings appSettings
    required property PresetCatalog terminalPresets
    required property ColorSchemeModel terminalPalettes
    required property TabModel sessionModel
    required property DesktopIntegration desktopIntegration

    objectName: "mainWindow"

    width: 1000
    height: 650
    minimumWidth: Math.max(480, workspace.minimumWidth + (tabsOnLeft && tabBarVisible ? sideTabRail.width : 0))
    minimumHeight: Math.max(320, workspace.minimumHeight + terminalMessages.height + terminalToolBar.height)
    visible: false

    // Keep the surface alpha-capable for runtime opacity changes.
    color: "transparent"

    background: Item {
        Loader {
            id: wallpaperLoader

            anchors.fill: parent
            active: root.appSettings.useDesktopWallpaper || !!settingsView.configViewItem
            visible: root.appSettings.useDesktopWallpaper
            sourceComponent: WallpaperBackground {
                blur: root.appSettings.backgroundBlur && root.appSettings.backgroundOpacity < 1
                fallbackColor: root.terminal?.backgroundColor ?? Kirigami.Theme.backgroundColor
            }
        }

        Image {
            objectName: "windowProfileBackgroundImage"
            anchors.fill: parent
            source: root.profileBackgroundImageSource
            visible: root.appSettings.profileBackgroundImageAcrossWindow && source.toString().length > 0
            opacity: root.currentSession ? root.currentSession.presetBackgroundImageOpacity : 1
            asynchronous: true
            cache: true
            fillMode: root.currentSession?.presetBackgroundImageStretchMode === "none" ? Image.Pad
                : root.currentSession?.presetBackgroundImageStretchMode === "fill" ? Image.Stretch
                : root.currentSession?.presetBackgroundImageStretchMode === "uniform" ? Image.PreserveAspectFit : Image.PreserveAspectCrop
            horizontalAlignment: root.currentSession?.presetBackgroundImageAlignment.endsWith("Left")
                || root.currentSession?.presetBackgroundImageAlignment === "left" ? Image.AlignLeft
                : root.currentSession?.presetBackgroundImageAlignment.endsWith("Right")
                    || root.currentSession?.presetBackgroundImageAlignment === "right" ? Image.AlignRight : Image.AlignHCenter
            verticalAlignment: root.currentSession?.presetBackgroundImageAlignment.startsWith("top")
                || root.currentSession?.presetBackgroundImageAlignment === "top" ? Image.AlignTop
                : root.currentSession?.presetBackgroundImageAlignment.startsWith("bottom")
                    || root.currentSession?.presetBackgroundImageAlignment === "bottom" ? Image.AlignBottom : Image.AlignVCenter
            Accessible.ignored: true
        }
    }

    readonly property url profileDesktopWallpaperSource: {
        if (!root.sessionModel.desktopWallpaperRequired || !root.screen)
            return "";
        const source = WallpaperCatalog.wallpapers[root.screen.name]?.source ?? "";
        return source.length > 0 ? Qt.resolvedUrl(source) : "";
    }
    readonly property url profileBackgroundImageSource: {
        const session = root.currentSession;
        if (!session || session.backgroundTransparencySuppressed)
            return "";
        return session.presetBackgroundImageUsesDesktopWallpaper
            ? root.profileDesktopWallpaperSource : session.presetBackgroundImageSource;
    }
    readonly property bool profileBackgroundImageAcrossWindowActive: root.appSettings.profileBackgroundImageAcrossWindow
        && root.profileBackgroundImageSource.toString().length > 0

    // Kwi provides its own configurable Quit action.
    quitAction.enabled: false

    title: root.currentTab && root.currentSession
        ? (!root.appSettings.showTerminalTitleInTitlebar
            ? KI18n.i18nc("@title:window", "kwiNG")
            : (!root.currentSession.suppressApplicationTitle && root.appSettings.windowTitleFromApplication
                ? (root.currentSession.applicationTitle || root.currentTab.title) : root.currentTab.title))
        : ""

    required property WindowManager windowManager
    readonly property bool findVisible: workspace.activeContent && workspace.activeContent.searchVisible
    readonly property TerminalComponents.TerminalView terminal: workspace.terminal

    readonly property var profileBlurState: {
        const state = { overrideActive: false, rectangles: [] };
        const tab = root.sessionModel.currentTab;
        if (!tab)
            return state;
        const windowBlur = root.appSettings.backgroundBlur;
        for (let index = 0; index < tab.paneCount; ++index) {
            const session = tab.sessionAt(index);
            if (!session)
                continue;
            const focused = session === tab.currentSession;
            const focusedChoice = session.presetUseAcrylic;
            const unfocusedChoice = session.presetUnfocusedUseAcrylic;
            state.overrideActive = state.overrideActive || focusedChoice >= 0 || unfocusedChoice >= 0;
            let choice = focusedChoice;
            if (!focused && unfocusedChoice >= 0)
                choice = unfocusedChoice;
            const opacity = session.backgroundTransparencySuppressed ? 1
                : !focused && session.presetUnfocusedBackgroundOpacity >= 0 ? session.presetUnfocusedBackgroundOpacity
                : session.presetBackgroundOpacity >= 0 ? session.presetBackgroundOpacity : root.appSettings.backgroundOpacity;
            const usesAcrylic = choice < 0 ? windowBlur : choice === 1;
            if (!usesAcrylic || opacity >= 1 || (tab.maximized && !focused) || session.backgroundTransparencySuppressed)
                continue;
            const pane = tab.paneForSession(session);
            const content = pane ? root.windowManager.paneContent(pane) : null;
            const terminalPane = content ? content.terminalPane : null;
            if (!terminalPane || !terminalPane.visible)
                continue;
            const origin = terminalPane.mapToItem(null, 0, 0);
            state.rectangles.push({ x: origin.x, y: origin.y, width: terminalPane.width, height: terminalPane.height });
        }
        if (root.appSettings.useAcrylicInTabRow && root.tabBarVisible && terminalToolBar.height > 0) {
            const origin = terminalToolBar.mapToItem(null, 0, 0);
            state.overrideActive = true;
            state.rectangles.push({ x: origin.x, y: origin.y, width: terminalToolBar.width, height: terminalToolBar.height });
        }
        return state;
    }

    function applyProfileBlurState(): void {
        root.windowManager.setProfileBlurRegions(root, profileBlurState.rectangles, profileBlurState.overrideActive);
    }

    onProfileBlurStateChanged: applyProfileBlurState()

    Connections {
        target: workspace

        function onProfileBlurRegionChanged(): void {
            root.applyProfileBlurState();
        }
    }

    // Qt 6.11 Action shortcuts in unopened MenuItems can trigger through modal dialogs.
    // Remove when Qt blocks these shortcuts while a modal dialog is open.
    property bool quickTerminalWindow: false
    property bool focusMode: false
    property bool gettingStartedHintEligible: false
    property var terminalDownloads: []
    property int terminalDownloadSerial: 0
    property var lastInlineDocument: null
    property string activeKeyboardMode: ""
    property var keyboardModeStack: []
    readonly property var customKeyboardModes: root.readCustomKeyboardModes()
    readonly property var profileKeyboardMappings: root.readProfileKeyboardMappings()
    readonly property var activeCustomKeyboardMode: root.activeKeyboardMode.startsWith("custom:")
        ? root.customKeyboardModes.find(mode => mode.id === root.activeKeyboardMode.slice(7)) ?? null : null
    readonly property bool terminalActionsEnabled: root.terminal !== null && !root.desktopIntegration.windowBlocked && !closeLoader.showing && !pasteLoader.showing && !pasteTabsLoader.showing && !markdownSelectionLoader.showing && !terminalDownloadsLoader.showing && !advancedPasteLoader.showing && !clipboardHistoryLoader.showing && !renameLoader.showing && !chooserLoader.showing && !quickSelectLoader.showing && !quickSelectFileLoader.showing && !actionPickerLoader.showing && !panePickerLoader.showing && !detailsDialog.showing && !draftDialog.showing && !sshDialog.showing && !workspacesDialog.showing && !paneHistoryDialog.showing && !groupInputDialog.showing && !redactedOutputDialog.showing && !consoleToolsDialog.showing && !recordingDialog.showing && !marksDialog.showing && !localFilesDialog.showing && !outputWatchesDialog.showing && !workflowTransferDialog.showing && !localSystemDialog.showing && !workflowHelpDialog.showing && !gettingStartedDialog.showing && !tabOrganizer.showing && !managedTunnelDialog.showing && !remoteFilesDialog.showing && !commandTimelineDialog.showing && !attentionHistoryDialog.showing && !remoteSystemDialog.showing && !sshAgentDialog.showing && !credentialVaultDialog.showing && !teamTransferDialog.showing && !projectToolsDialog.showing && !sessionShareDialog.showing && !root.saveDialog?.visible && !layoutErrorLoader.showing && !settingsView.configViewItem
    readonly property var savedPaneLayoutTemplates: {
        try {
            const templates = JSON.parse(root.appSettings.paneLayoutTemplates || "[]");
            return Array.isArray(templates) ? templates : [];
        } catch (error) {
            return [];
        }
    }
    readonly property bool historyScrollActionsEnabled: root.terminalActionsEnabled && root.currentSession && root.terminal.activeFocus && !root.currentSession.alternateScreen && !root.terminal.keyboardSelectionMode
    readonly property bool tabBarVisible: !root.focusMode
        && (root.visibility === Window.FullScreen
                ? root.appSettings.showTabsFullscreen
                : (!root.appSettings.autoHideTabBar || root.sessionModel.count > 1))
    readonly property bool tabsOnLeft: root.appSettings.tabBarPosition === AppSettings.Left
    readonly property bool useLocalMenuBar: root.appSettings.showMenuBar && !Kirigami.Settings.hasPlatformMenuBar && !root.focusMode
    property bool menuBarRevealed: false
    property Item menuReturnFocus: null

    Component.onCompleted: {
        root.focusMode = root.appSettings.startInFocusMode;
        root.applyProfileBlurState();
        root.updateCustomKeyboardModeRoutes();
    }
    Component.onDestruction: root.windowManager.configureCustomKeyboardModeRoutes(root, [], "", [], "", [], false)

    Connections {
        target: root.windowManager

        function onCustomKeyboardShortcutActivated(window, modeId: string, actionId: string, entersMode: bool, payload: var): void {
            if (window !== root || !root.terminalActionsEnabled)
                return;
            if (entersMode)
                root.enterCustomKeyboardMode(modeId, String(payload.activationPolicy ?? "replace"));
            else if (payload.profileInputMapping)
                root.dispatchProfileKeyboardMapping(payload);
            else if (root.activeKeyboardMode === "custom:" + modeId)
                root.dispatchCustomKeyboardAction(actionId, payload);
        }
    }

    Timer {
        id: keyboardModeTimer
        interval: root.appSettings.keyModeTimeoutMs
        repeat: false
        onTriggered: root.leaveKeyboardMode()
    }

    onActiveChanged: {
        if (!active)
            clearKeyboardModeStack();
        if (!active && menuBarRevealed)
            dismissTraditionalMenu();
    }
    onTerminalActionsEnabledChanged: {
        if (!terminalActionsEnabled)
            clearKeyboardModeStack();
        updateCustomKeyboardModeRoutes();
    }
    onActiveKeyboardModeChanged: updateCustomKeyboardModeRoutes()
    onCustomKeyboardModesChanged: updateCustomKeyboardModeRoutes()
    onProfileKeyboardMappingsChanged: updateCustomKeyboardModeRoutes()
    onCurrentTabChanged: clearKeyboardModeStack()
    onCurrentSessionChanged: {
        clearKeyboardModeStack();
        updateCustomKeyboardModeRoutes();
    }
    onUseLocalMenuBarChanged: {
        if (!useLocalMenuBar && menuBarRevealed)
            dismissTraditionalMenu();
    }
    Connections {
        target: root.desktopIntegration

        function onBareAltReleased(): void {
            // Finish delivering Alt to the current focus item before moving focus.
            Qt.callLater(root.toggleTraditionalMenu);
        }
    }
    Connections {
        target: root.currentSession
        function onCurrentPresetChanged(): void {
            root.clearKeyboardModeStack();
            root.updateCustomKeyboardModeRoutes();
        }
    }

    TapHandler {
        parent: root.contentItem
        acceptedButtons: Qt.AllButtons
        enabled: root.menuBarRevealed

        onTapped: point => {
            const position = traditionalMenuLoader.mapFromItem(parent, point.position);
            if (!traditionalMenuLoader.contains(position))
                Qt.callLater(root.dismissTraditionalMenuIfClosed);
        }
    }

    readonly property TerminalTab currentTab: root.sessionModel.currentTab
    readonly property TerminalSession currentSession: currentTab ? currentTab.currentSession : null
    readonly property TerminalSession slowPasteSession: findSlowPasteSession()
    function findSlowPasteSession(): TerminalSession {
        if (root.currentSession?.slowPasteInProgress)
            return root.currentSession;
        for (let tabIndex = 0; tabIndex < root.sessionModel.count; ++tabIndex) {
            const tab = root.sessionModel.tabAt(tabIndex);
            if (!tab)
                continue;
            for (let paneIndex = 0; paneIndex < tab.paneCount; ++paneIndex) {
                const session = tab.sessionAt(paneIndex);
                if (session && session.slowPasteInProgress)
                    return session;
            }
        }
        return null;
    }
    function adjustPasteRate(slow: bool, direction: int): void {
        const session = root.currentSession;
        if (!session)
            return;
        const adjusted = slow ? session.adjustSlowPasteSpeed(direction) : session.adjustQuickPasteSpeed(direction);
        if (!adjusted)
            return;
        const bytes = slow ? session.slowPasteChunkBytes : session.quickPasteChunkBytes;
        const delay = slow ? session.slowPasteDelayMs : session.quickPasteDelayMs;
        root.showPassiveNotification(slow
            ? KI18n.i18nc("@info", "Slow paste rate: %1 bytes every %2 ms.", bytes, delay)
            : KI18n.i18nc("@info", "Quick paste rate: %1 bytes every %2 ms.", bytes, delay));
    }
    function buildPresetMenuEntries(presets: var): var {
        if (root.terminalPresets.hasImportedWindowsTerminalMenu) {
            const expandImported = entries => {
                const expanded = [];
                for (const entry of entries) {
                    if (entry.kind === "preset") {
                        const preset = presets.find(item => item.id === entry.id);
                        if (preset) {
                            const resolved = Object.assign({}, entry);
                            resolved.name = preset.name;
                            expanded.push(resolved);
                        }
                        continue;
                    }
                    if (entry.kind === "folder") {
                        const children = expandImported(entry.entries ?? []);
                        if (children.length === 0 && !entry.allowEmpty)
                            continue;
                        if (entry.inline && children.length === 1)
                            expanded.push(children[0]);
                        else {
                            const resolved = Object.assign({}, entry);
                            resolved.entries = children;
                            expanded.push(resolved);
                        }
                        continue;
                    }
                    expanded.push(entry);
                }
                return expanded;
            };
            return expandImported(root.terminalPresets.importedWindowsTerminalMenu);
        }

        const roots = [];
        const folderDefinitions = root.terminalPresets.menuFolderEntries;
        const folderDefinition = path => folderDefinitions.find(item => item.path === path) ?? null;
        for (const preset of presets) {
            const segments = preset.menuFolder.length > 0 ? preset.menuFolder.split("/") : [];
            if (segments.length === 0) {
                if (preset.menuSeparatorBefore)
                    roots.push({kind: "separator", id: preset.id});
                roots.push({kind: "preset", id: preset.id, name: preset.name});
                continue;
            }

            let siblings = roots;
            let separatorInserted = false;
            let folder = null;
            for (let index = 0; index < segments.length; ++index) {
                const segment = segments[index];
                folder = siblings.find(item => item.kind === "folder" && item.name === segment) ?? null;
                if (!folder) {
                    if (preset.menuSeparatorBefore && !separatorInserted) {
                        siblings.push({kind: "separator", id: preset.id});
                        separatorInserted = true;
                    }
                    const folderPath = segments.slice(0, index + 1).join("/");
                    const definition = folderDefinition(folderPath);
                    folder = {kind: "folder", name: segment, path: folderPath, icon: definition?.icon ?? "",
                        iconIsImage: definition?.iconIsImage ?? false,
                        allowEmpty: definition?.allowEmpty ?? true,
                        inline: definition?.inlineSingleEntry ?? false, entries: []};
                    siblings.push(folder);
                }
                siblings = folder.entries;
            }

            if (preset.menuSeparatorBefore && !separatorInserted && siblings.length > 0)
                siblings.push({kind: "separator", id: preset.id});
            siblings.push({kind: "preset", id: preset.id, name: preset.name});
        }

        for (const definition of folderDefinitions) {
            const segments = definition.path.split("/");
            let siblings = roots;
            for (let index = 0; index < segments.length; ++index) {
                const path = segments.slice(0, index + 1).join("/");
                let folder = siblings.find(item => item.kind === "folder" && item.path === path) ?? null;
                if (!folder) {
                    const prefixDefinition = folderDefinition(path);
                    folder = {kind: "folder", name: segments[index], path: path,
                        icon: prefixDefinition?.icon ?? "", iconIsImage: prefixDefinition?.iconIsImage ?? false,
                        allowEmpty: prefixDefinition?.allowEmpty ?? true,
                        inline: prefixDefinition?.inlineSingleEntry ?? false, entries: []};
                    siblings.push(folder);
                }
                siblings = folder.entries;
            }
        }

        const normalize = entries => {
            const normalized = [];
            for (const entry of entries) {
                if (entry.kind !== "folder") {
                    normalized.push(entry);
                    continue;
                }
                entry.entries = normalize(entry.entries);
                if (entry.entries.length === 0 && !entry.allowEmpty)
                    continue;
                if (entry.inline && entry.entries.length === 1)
                    normalized.push(entry.entries[0]);
                else
                    normalized.push(entry);
            }
            return normalized;
        };
        return normalize(roots);
    }

    function windowsTerminalMenuAction(name: string): var {
        const actions = {
            newTabAction: newTabAction,
            newWindowAction: newWindowAction,
            closeTabAction: closeTabAction,
            duplicateTabAction: duplicateTabAction,
            closeOtherTabsAction: closeOtherTabsAction,
            closeTabsAfterAction: closeTabsAfterAction,
            quickTerminalAction: quickTerminalAction,
            organizeTabsAction: organizeTabsAction,
            renameTabAction: renameTabAction,
            nextTabAction: nextTabAction,
            previousTabAction: previousTabAction,
            lastUsedTabAction: lastUsedTabAction,
            moveTabLeftAction: moveTabLeftAction,
            moveTabRightAction: moveTabRightAction,
            detachTabAction: detachTabAction,
            searchTabsAction: searchTabsAction,
            actionPickerAction: actionPickerAction,
            searchPanesAction: searchPanesAction,
            sendInputReviewAction: sendInputReviewAction,
            splitRightAction: paneActions.splitRight,
            splitDownAction: paneActions.splitBelow,
            splitLeftAction: paneActions.splitLeft,
            splitUpAction: paneActions.splitAbove,
            splitAutomaticallyAction: paneActions.splitAutomatically,
            duplicatePaneAction: paneActions.duplicate,
            duplicatePaneRightAction: paneActions.duplicateRight,
            duplicatePaneDownAction: paneActions.duplicateBelow,
            duplicatePaneLeftAction: paneActions.duplicateLeft,
            duplicatePaneUpAction: paneActions.duplicateAbove,
            closePaneAction: paneActions.close,
            maximizePaneAction: paneActions.maximize,
            equalizePanesAction: paneActions.equalize,
            stackPanesAction: paneActions.stack,
            floatPaneAction: paneActions.floatPane,
            toggleFloatingPanesAction: paneActions.toggleFloatingPanes,
            pinFloatingPaneAction: paneActions.pinFloatingPane,
            moveFloatingPaneLeftAction: paneActions.moveFloatingLeft,
            moveFloatingPaneRightAction: paneActions.moveFloatingRight,
            moveFloatingPaneUpAction: paneActions.moveFloatingUp,
            moveFloatingPaneDownAction: paneActions.moveFloatingDown,
            resizeFloatingPaneLeftAction: paneActions.resizeFloatingLeft,
            resizeFloatingPaneRightAction: paneActions.resizeFloatingRight,
            resizeFloatingPaneUpAction: paneActions.resizeFloatingUp,
            resizeFloatingPaneDownAction: paneActions.resizeFloatingDown,
            detachPaneAction: paneActions.detach,
            movePaneToTabAction: paneActions.moveToTab,
            nextPaneAction: paneActions.next,
            previousPaneAction: paneActions.previous,
            focusPaneLeftAction: paneActions.focusLeft,
            focusPaneRightAction: paneActions.focusRight,
            focusPaneUpAction: paneActions.focusUp,
            focusPaneDownAction: paneActions.focusDown,
            focusPaneDividerAction: paneActions.focusDivider,
            resizePaneLeftAction: paneActions.resizeLeft,
            resizePaneRightAction: paneActions.resizeRight,
            resizePaneUpAction: paneActions.resizeUp,
            resizePaneDownAction: paneActions.resizeDown,
            copyAction: copyAction,
            pasteAction: pasteAction,
            pasteSelectionAction: pasteSelectionAction,
            pasteHistoryAction: pasteHistoryAction,
            selectAllAction: selectAllAction,
            selectionModeAction: selectionModeAction,
            saveOutputAction: saveOutputAction,
            saveSelectedOutputAction: saveSelectedOutputAction,
            saveRedactedOutputAction: saveRedactedOutputAction,
            printSelectionAction: printSelectionAction,
            clearHistoryAction: clearHistoryAction,
            resetTerminalAction: resetTerminalAction,
            findAction: findAction,
            findNextAction: findNextAction,
            findPreviousAction: findPreviousAction,
            scrollLineUpAction: scrollLineUpAction,
            scrollLineDownAction: scrollLineDownAction,
            scrollPageUpAction: scrollPageUpAction,
            scrollPageDownAction: scrollPageDownAction,
            previousPromptAction: previousPromptAction,
            nextPromptAction: nextPromptAction,
            copyCommandOutputAction: copyCommandOutputAction,
            openDirectoryAction: openDirectoryAction,
            openLinkChooserAction: openLinkChooserAction,
            quickSelectAction: quickSelectAction,
            quickSelectWordsAction: quickSelectWordsAction,
            readOnlyAction: readOnlyAction,
            fullscreenAction: fullscreenAction,
            monitorActivityAction: monitorActivityAction,
            monitorSilenceAction: monitorSilenceAction,
            alwaysOnTopAction: alwaysOnTopAction,
            focusModeAction: focusModeAction,
            settingsAction: settingsAction,
            notificationsAction: notificationsAction,
            applicationQuitAction: applicationQuitAction,
            zoomInAction: zoomInAction,
            zoomOutAction: zoomOutAction,
            resetZoomAction: resetZoomAction,
            autoHideTabBarAction: autoHideTabBarAction,
            toggleBackgroundOpacityAction: toggleBackgroundOpacityAction,
            toggleRetroEffectAction: toggleRetroEffectAction,
        };
        return actions[name] ?? null;
    }

    function reviewImportedMenuInput(name: string, input: string): void {
        windowsTerminalMenuInputReview.actionName = name;
        windowsTerminalMenuInputReview.inputText = input;
        windowsTerminalMenuInputReview.paneId = root.sessionModel.currentPaneId();
        windowsTerminalMenuInputReview.message = "";
        windowsTerminalMenuInputReview.open();
    }

    readonly property var presetMenuRoots: root.buildPresetMenuEntries(root.terminalPresets.visibleEntries)
    readonly property real configuredBackgroundOpacity: !currentSession ? 1
        : currentSession.presetBackgroundOpacity >= 0 ? currentSession.presetBackgroundOpacity
        : currentSession.settings.backgroundOpacity

    function presetFolderIndex(entries: var, path: string): int {
        return entries.findIndex(item => item.kind === "folder" && item.path === path);
    }

    Instantiator {
        id: presetActions

        readonly property list<Kirigami.Action> actions: Array.from({length: count}, (_, index) => objectAt(index))

        model: root.terminalPresets.visibleEntries

        delegate: Kirigami.Action {
            required property var modelData

            objectName: "launchPreset_" + modelData.name
            readonly property string displayIcon: modelData.menuIcon.length > 0 ? modelData.menuIcon : modelData.icon
            readonly property bool displayIconIsImage: modelData.menuIcon.length > 0 ? modelData.menuIconIsImage : modelData.iconIsImage
            text: displayIcon && !displayIconIsImage ? displayIcon + " " + modelData.name : modelData.name
            icon.source: displayIconIsImage ? displayIcon : ""
            readonly property string menuFolder: modelData.menuFolder
            readonly property bool menuSeparatorBefore: modelData.menuSeparatorBefore
            readonly property string paletteId: "preset:" + modelData.id
            AC.ActionCollection.collection: "io.github.snapetech_org.kwing.presets." + modelData.id
            AC.ActionCollection.action: "new_tab_with_preset"
            enabled: root.terminalActionsEnabled

            onTriggered: {
                if (root.sessionModel.newTabWithPreset(modelData.name))
                    root.focusTerminal();
                else
                    root.showPassiveNotification(KI18n.i18nc("@info", "The terminal preset is no longer available."));
            }
        }
    }

    Instantiator {
        id: customKeyboardModeActions
        readonly property list<Kirigami.Action> actions: Array.from({length: count}, (_, index) => objectAt(index))
        model: root.customKeyboardModes

        delegate: Kirigami.Action {
            required property var modelData
            objectName: "enterCustomKeyboardMode_" + modelData.id
            AC.ActionCollection.collection: "io.github.snapetech_org.kwing.keyboard_modes.custom"
            AC.ActionCollection.action: "enter_" + modelData.id
            text: modelData.entryMatchMode === "physical"
                ? KI18n.i18nc("@action", "Enter %1 Mode (physical %2)", modelData.name, modelData.entryShortcut)
                : KI18n.i18nc("@action", "Enter %1 Mode (%2)", modelData.name, modelData.entryShortcut)
            icon.name: "input-keyboard"
            enabled: root.terminalActionsEnabled && root.customKeyboardModeAppliesToCurrentProfile(modelData)
            onTriggered: root.enterCustomKeyboardMode(modelData.id, String(modelData.activationPolicy ?? "replace"))
        }
    }

    component PopupLoader: Loader {
        active: false

        property var initialProperties: ({})
        property var beforeOpen: null

        function load(): var {
            if (!active) {
                if (source.toString().length > 0)
                    setSource(source, initialProperties);
                active = true;
            }

            if (item && beforeOpen)
                beforeOpen(item);

            return item as T.Popup;
        }
    }

    component DialogLoader: PopupLoader {
        id: loader

        readonly property T.Dialog dialog: item as T.Dialog
        readonly property bool showing: dialog?.visible ?? false
        property bool returnFocusOnClose: false

        function reject(): void {
            if (showing)
                dialog.reject();
        }

        Connections {
            target: loader.returnFocusOnClose ? loader.item : null
            ignoreUnknownSignals: true

            function onClosed(): void {
                root.focusTerminal();
            }
        }
    }

    component MenuButton: Controls.ToolButton {
        id: button

        required property Component menuComponent
        property Controls.Menu menu

        focusPolicy: Qt.TabFocus
        Kirigami.MnemonicData.enabled: false
        display: Controls.AbstractButton.IconOnly
        icon.width: Kirigami.Units.iconSizes.small
        icon.height: Kirigami.Units.iconSizes.small
        down: pressed || !!menu?.visible
        onClicked: openMenu()

        Controls.ToolTip.visible: (hovered || activeFocus) && !menu?.visible
        Controls.ToolTip.delay: Kirigami.Units.toolTipDelay

        function openMenu(): void {
            if (!menu)
                menu = menuComponent.createObject(button) as Controls.Menu;
            menu.open();
        }
    }

    Component {
        id: presetFolderMenuComponent

        Controls.Menu {
            id: presetFolderMenu

            required property var menuEntry
            property int rootMenuIndex: -1
            property var createdSubmenus: []

            objectName: "newTabPresetFolder_" + menuEntry.path.replace(/\//g, "_")
            title: menuEntry.name
            icon.name: menuEntry.iconIsImage ? "" : menuEntry.icon
            icon.source: menuEntry.iconIsImage ? menuEntry.icon : ""

            Instantiator {
                model: presetFolderMenu.menuEntry.entries.filter(item => item.kind === "preset")

                delegate: Controls.MenuItem {
                    required property var modelData

                    readonly property int rootMenuIndex: presetFolderMenu.menuEntry.entries
                        .findIndex(item => item.kind === "preset" && item.id === modelData.id)
                    readonly property var presetAction: presetActions.actions.find(item => item.paletteId === "preset:" + modelData.id)

                    objectName: "launchPreset_" + modelData.name
                    action: presetAction
                    icon.name: modelData.icon ? (modelData.iconIsImage ? "" : modelData.icon) : presetAction?.icon.name ?? ""
                    icon.source: modelData.icon ? (modelData.iconIsImage ? modelData.icon : "") : presetAction?.icon.source ?? ""
                }

                onObjectAdded: (index, object) => presetFolderMenu.insertItem(object.rootMenuIndex, object)
                onObjectRemoved: (index, object) => presetFolderMenu.removeItem(object)
            }

            Instantiator {
                model: presetFolderMenu.menuEntry.entries.filter(item => item.kind === "action")

                delegate: Controls.MenuItem {
                    required property var modelData
                    readonly property int rootMenuIndex: presetFolderMenu.menuEntry.entries
                        .findIndex(item => item.kind === "action" && item.id === modelData.id)
                    objectName: "windowsTerminalAction_" + modelData.actionId
                    action: root.windowsTerminalMenuAction(modelData.appAction)
                    text: modelData.name
                    enabled: action !== null && action.enabled
                    icon.name: modelData.icon ? (modelData.iconIsImage ? "" : modelData.icon) : action?.icon.name ?? ""
                    icon.source: modelData.icon ? (modelData.iconIsImage ? modelData.icon : "") : action?.icon.source ?? ""
                    onTriggered: {
                        if (modelData.appAction === "sendInputReviewAction")
                            root.reviewImportedMenuInput(modelData.name, modelData.inputText);
                    }
                }

                onObjectAdded: (index, object) => presetFolderMenu.insertItem(object.rootMenuIndex, object)
                onObjectRemoved: (index, object) => presetFolderMenu.removeItem(object)
            }

            Instantiator {
                model: presetFolderMenu.menuEntry.entries.filter(item => item.kind === "separator")

                delegate: Controls.MenuSeparator {
                    required property var modelData

                    readonly property int rootMenuIndex: presetFolderMenu.menuEntry.entries
                        .findIndex(item => item.kind === "separator" && item.id === modelData.id)

                    objectName: "newTabPresetSeparator_" + modelData.id
                }

                onObjectAdded: (index, object) => presetFolderMenu.insertItem(object.rootMenuIndex, object)
                onObjectRemoved: (index, object) => presetFolderMenu.removeItem(object)
            }

            Instantiator {
                model: presetFolderMenu.menuEntry.entries.filter(item => item.kind === "folder")

                delegate: QtObject {
                    required property var modelData
                    property var createdMenu: null
                }

                onObjectAdded: (index, entry) => Qt.callLater(() => {
                    if (entry.createdMenu || !presetFolderMenu.menuEntry.entries.some(item => item.kind === "folder" && item.path === entry.modelData.path))
                        return;
                    const menu = presetFolderMenuComponent.createObject(presetFolderMenu, {
                        menuEntry: entry.modelData,
                        rootMenuIndex: presetFolderMenu.menuEntry.entries.findIndex(item => item.kind === "folder" && item.path === entry.modelData.path)
                    });
                    if (menu) {
                        entry.createdMenu = menu;
                        const children = presetFolderMenu.createdSubmenus.slice();
                        children.push(menu);
                        presetFolderMenu.createdSubmenus = children;
                        presetFolderMenu.insertMenu(menu.rootMenuIndex, menu);
                    }
                })
                onObjectRemoved: (index, entry) => {
                    if (entry.createdMenu) {
                        presetFolderMenu.removeMenu(entry.createdMenu);
                            presetFolderMenu.createdSubmenus = presetFolderMenu.createdSubmenus.filter(menu => menu !== entry.createdMenu);
                        entry.createdMenu.destroy();
                    }
                }
            }
        }
    }

    component NewTabPresetMenu: Controls.Menu {
        id: presetMenu

        objectName: "newTabPresetMenu"
        onAboutToShow: root.sessionModel.refreshContainers()

        title: KI18n.i18nc("@title:menu", "New Tab with Preset")

        Instantiator {
            model: root.presetMenuRoots.filter(item => item.kind === "preset")

            delegate: Controls.MenuItem {
                required property var modelData

                readonly property int rootMenuIndex: root.presetMenuRoots.findIndex(item => item.kind === "preset" && item.id === modelData.id)
                readonly property var presetAction: presetActions.actions.find(item => item.paletteId === "preset:" + modelData.id)

                objectName: "launchPreset_" + modelData.name
                action: presetAction
                icon.name: modelData.icon ? (modelData.iconIsImage ? "" : modelData.icon) : presetAction?.icon.name ?? ""
                icon.source: modelData.icon ? (modelData.iconIsImage ? modelData.icon : "") : presetAction?.icon.source ?? ""
            }

            onObjectAdded: (index, object) => presetMenu.insertItem(object.rootMenuIndex, object)
            onObjectRemoved: (index, object) => presetMenu.removeItem(object)
        }

        Instantiator {
            model: root.presetMenuRoots.filter(item => item.kind === "action")

            delegate: Controls.MenuItem {
                required property var modelData
                readonly property int rootMenuIndex: root.presetMenuRoots.findIndex(item => item.kind === "action" && item.id === modelData.id)
                objectName: "windowsTerminalAction_" + modelData.actionId
                action: root.windowsTerminalMenuAction(modelData.appAction)
                text: modelData.name
                enabled: action !== null && action.enabled
                icon.name: modelData.icon ? (modelData.iconIsImage ? "" : modelData.icon) : action?.icon.name ?? ""
                icon.source: modelData.icon ? (modelData.iconIsImage ? modelData.icon : "") : action?.icon.source ?? ""
                onTriggered: {
                    if (modelData.appAction === "sendInputReviewAction")
                        root.reviewImportedMenuInput(modelData.name, modelData.inputText);
                }
            }

            onObjectAdded: (index, object) => presetMenu.insertItem(object.rootMenuIndex, object)
            onObjectRemoved: (index, object) => presetMenu.removeItem(object)
        }

        Instantiator {
            model: root.presetMenuRoots.filter(item => item.kind === "separator")

            delegate: Controls.MenuSeparator {
                required property var modelData

                readonly property int rootMenuIndex: root.presetMenuRoots.findIndex(item => item.kind === "separator" && item.id === modelData.id)

                objectName: "newTabPresetSeparator_" + modelData.id
            }

            onObjectAdded: (index, object) => presetMenu.insertItem(object.rootMenuIndex, object)
            onObjectRemoved: (index, object) => presetMenu.removeItem(object)
        }

        Instantiator {
            id: presetFolderMenus

            model: root.presetMenuRoots.filter(item => item.kind === "folder")

            delegate: Controls.Menu {
                id: presetRootFolderMenu
                required property var modelData

                readonly property int rootMenuIndex: root.presetFolderIndex(root.presetMenuRoots, modelData.path)
                property var createdSubmenus: []

                objectName: "newTabPresetFolder_" + modelData.path.replace(/\//g, "_")
                title: modelData.name

                Instantiator {
                    model: presetRootFolderMenu.modelData.entries.filter(item => item.kind === "preset")

                    delegate: Controls.MenuItem {
                        required property var modelData

                        readonly property int rootMenuIndex: presetRootFolderMenu.modelData.entries
                            .findIndex(item => item.kind === "preset" && item.id === modelData.id)
                        readonly property var presetAction: presetActions.actions.find(item => item.paletteId === "preset:" + modelData.id)

                        objectName: "launchPreset_" + modelData.name
                        action: presetAction
                        icon.name: modelData.icon ? (modelData.iconIsImage ? "" : modelData.icon) : presetAction?.icon.name ?? ""
                        icon.source: modelData.icon ? (modelData.iconIsImage ? modelData.icon : "") : presetAction?.icon.source ?? ""
                    }

                    onObjectAdded: (index, object) => presetRootFolderMenu.insertItem(object.rootMenuIndex, object)
                    onObjectRemoved: (index, object) => presetRootFolderMenu.removeItem(object)
                }

                Instantiator {
                    model: presetRootFolderMenu.modelData.entries.filter(item => item.kind === "action")

                    delegate: Controls.MenuItem {
                        required property var modelData
                        readonly property int rootMenuIndex: presetRootFolderMenu.modelData.entries
                            .findIndex(item => item.kind === "action" && item.id === modelData.id)
                        objectName: "windowsTerminalAction_" + modelData.actionId
                        action: root.windowsTerminalMenuAction(modelData.appAction)
                        text: modelData.name
                        enabled: action !== null && action.enabled
                        icon.name: modelData.icon ? (modelData.iconIsImage ? "" : modelData.icon) : action?.icon.name ?? ""
                        icon.source: modelData.icon ? (modelData.iconIsImage ? modelData.icon : "") : action?.icon.source ?? ""
                        onTriggered: {
                            if (modelData.appAction === "sendInputReviewAction")
                                root.reviewImportedMenuInput(modelData.name, modelData.inputText);
                        }
                    }

                    onObjectAdded: (index, object) => presetRootFolderMenu.insertItem(object.rootMenuIndex, object)
                    onObjectRemoved: (index, object) => presetRootFolderMenu.removeItem(object)
                }

                Instantiator {
                    model: presetRootFolderMenu.modelData.entries.filter(item => item.kind === "separator")

                    delegate: Controls.MenuSeparator {
                        required property var modelData

                        readonly property int rootMenuIndex: presetRootFolderMenu.modelData.entries
                            .findIndex(item => item.kind === "separator" && item.id === modelData.id)

                        objectName: "newTabPresetSeparator_" + modelData.id
                    }

                    onObjectAdded: (index, object) => presetRootFolderMenu.insertItem(object.rootMenuIndex, object)
                    onObjectRemoved: (index, object) => presetRootFolderMenu.removeItem(object)
                }

                Instantiator {
                    model: presetRootFolderMenu.modelData.entries.filter(item => item.kind === "folder")

                    delegate: QtObject {
                        required property var modelData
                        property var createdMenu: null
                    }

                    onObjectAdded: (index, entry) => Qt.callLater(() => {
                        if (entry.createdMenu || !presetRootFolderMenu.modelData.entries.some(item => item.kind === "folder" && item.path === entry.modelData.path))
                            return;
                        const menu = presetFolderMenuComponent.createObject(presetRootFolderMenu, {
                            menuEntry: entry.modelData,
                            rootMenuIndex: presetRootFolderMenu.modelData.entries.findIndex(item => item.kind === "folder" && item.path === entry.modelData.path)
                        });
                        if (menu) {
                            entry.createdMenu = menu;
                            const children = presetRootFolderMenu.createdSubmenus.slice();
                            children.push(menu);
                            presetRootFolderMenu.createdSubmenus = children;
                            presetRootFolderMenu.insertMenu(menu.rootMenuIndex, menu);
                        }
                    })
                    onObjectRemoved: (index, entry) => {
                        if (entry.createdMenu) {
                            presetRootFolderMenu.removeMenu(entry.createdMenu);
                            presetRootFolderMenu.createdSubmenus = presetRootFolderMenu.createdSubmenus.filter(menu => menu !== entry.createdMenu);
                            entry.createdMenu.destroy();
                        }
                    }
                }
            }

            onObjectAdded: (index, object) => presetMenu.insertMenu(object.rootMenuIndex, object)
            onObjectRemoved: (index, entry) => {
                presetMenu.removeMenu(entry)
            }
        }

        Instantiator {
            model: root.sessionModel.availableContainers.length > 0 ? 1 : 0
            delegate: Controls.Menu {
                id: containerMenu

                title: KI18n.i18nc("@title:menu", "New Tab in Container")

                Instantiator {
                    model: root.sessionModel.availableContainers
                    delegate: Controls.MenuItem {
                        required property var modelData
                        text: modelData.label.replace(/&/g, "&&")
                        icon.name: modelData.iconName ?? ""
                        enabled: modelData.kind === "container"
                        onTriggered: root.sessionModel.newTabInContainer(modelData.type, modelData.name)
                    }
                    onObjectAdded: (index, item) => containerMenu.insertItem(index, item)
                    onObjectRemoved: (index, item) => containerMenu.removeItem(item)
                }
            }
            onObjectAdded: (index, menu) => presetMenu.insertMenu(root.presetMenuRoots.length + index, menu)
            onObjectRemoved: (index, menu) => presetMenu.removeMenu(menu)
        }

        Controls.MenuItem {
            visible: root.sessionModel.containersRefreshing
            enabled: false
            text: KI18n.i18nc("@info", "Checking local containers…")
        }
        Controls.MenuSeparator {}

        Controls.MenuItem {
            text: KI18n.i18nc("@action:inmenu", "Manage Presets…")
            icon.name: "configure"

            onTriggered: settingsView.open("presets")
        }
    }

    function search(forward: bool): void {
        findBar.search(forward);
    }

    function showRename(tab: TerminalTab): void {
        const dialog = renameLoader.load() as RenameDialog;
        dialog.targetTab = tab;
        dialog.open();
    }

    function showClipboardHistoryForAdvancedPaste(): void {
        const advancedDialog = advancedPasteLoader.dialog as AdvancedPasteDialog;
        const targetSession = advancedDialog?.targetSession;
        if (!advancedDialog?.visible || targetSession !== root.currentSession || targetSession?.privatePane) {
            root.showPassiveNotification(KI18n.i18nc("@info", "Paste history is unavailable for this pane."));
            return;
        }

        const historyDialog = clipboardHistoryLoader.load() as ClipboardHistoryDialog;
        historyDialog.targetSession = targetSession;
        historyDialog.selectForAdvancedPaste = true;
        historyDialog.entries = root.visibleClipboardHistoryEntries();
        historyDialog.open();
    }

    function showChooser(links: bool): void {
        const chooserDialog = chooserLoader.load() as ChooserDialog;
        chooserDialog.choosingLinks = links;
        chooserDialog.entries = links ? terminal.links() : root.sessionModel.entries();
        chooserDialog.open();
    }

    function chooseEntry(entry): void {
        const chooserDialog = chooserLoader.dialog as ChooserDialog;
        chooserDialog.close();

        if (chooserDialog.choosingLinks) {
            root.desktopIntegration.openUrl(entry.url);
        } else {
            root.sessionModel.currentIndex = root.sessionModel.indexOfTab(entry.tab);
        }
    }

    function showQuickSelect(includeWords: bool): void {
        const matches = root.terminal.quickSelectHints(includeWords, root.appSettings.quickSelectPatterns);
        if (matches.length === 0) {
            root.showPassiveNotification(KI18n.i18nc("@info", "No quick-select targets are visible."));
            return;
        }

        const alphabet = "ASDFGHJKLQWERTYUIOPZXCVBNM";
        const usePairs = matches.length > alphabet.length;
        const entries = matches.map((match, index) => {
            const hint = usePairs ? alphabet[Math.floor(index / alphabet.length)] + alphabet[index % alphabet.length] : alphabet[index];
            return Object.assign({}, match, { hint: hint });
        });

        const dialog = quickSelectLoader.load() as QuickSelectDialog;
        dialog.targetSession = root.currentSession;
        dialog.selectedEntries = [];
        dialog.selectedJoiner = "newline";
        dialog.entries = entries;
        dialog.open();
    }

    function chooseQuickSelectHint(entry): void {
        const dialog = quickSelectLoader.dialog as QuickSelectDialog;
        const targetSession = dialog.targetSession;
        dialog.close();

        if (targetSession !== root.currentSession || !root.terminal.selectTextHint(entry)) {
            root.showPassiveNotification(KI18n.i18nc("@info", "Terminal output changed. Open Quick Select again."));
            return;
        }

        root.terminal.copy();
        root.showPassiveNotification(KI18n.i18nc("@info", "Selected text copied to the clipboard."));
    }

    function insertQuickSelectHint(entry): void {
        const dialog = quickSelectLoader.dialog as QuickSelectDialog;
        const targetSession = dialog.targetSession;
        dialog.close();

        if (targetSession !== root.currentSession || !root.terminal.selectTextHint(entry)) {
            root.showPassiveNotification(KI18n.i18nc("@info", "Terminal output changed. Open Quick Select again."));
            return;
        }

        root.terminal.requestPaste(entry.text);
    }

    function openQuickSelectHint(entry): void {
        const dialog = quickSelectLoader.dialog as QuickSelectDialog;
        const targetSession = dialog.targetSession;
        dialog.close();

        if (targetSession !== root.currentSession || entry.kind !== "url" || !entry.url || !root.terminal.selectTextHint(entry)) {
            root.showPassiveNotification(KI18n.i18nc("@info", "Terminal output changed. Open Quick Select again."));
            return;
        }

        root.desktopIntegration.openUrl(entry.url);
    }

    function reviewQuickSelectFile(entry): void {
        const quickSelectDialog = quickSelectLoader.dialog as QuickSelectDialog;
        const targetSession = quickSelectDialog.targetSession;
        if (targetSession !== root.currentSession || !root.terminal.selectTextHint(entry)) {
            quickSelectDialog.close();
            root.showPassiveNotification(KI18n.i18nc("@info", "Terminal output changed. Open Quick Select again."));
            return;
        }

        const review = root.desktopIntegration.reviewQuickSelectFile(targetSession, entry.text);
        if (!review.valid) {
            root.showPassiveNotification(review.error);
            return;
        }

        quickSelectDialog.close();
        const dialog = quickSelectFileLoader.load() as QuickSelectFileDialog;
        dialog.targetSession = targetSession;
        dialog.entry = entry;
        dialog.review = review;
        dialog.open();
    }

    function openQuickSelectFileReview(dialog): void {
        const targetSession = dialog.targetSession;
        const entry = dialog.entry;
        if (targetSession !== root.currentSession || !root.terminal.selectTextHint(entry)) {
            dialog.close();
            root.showPassiveNotification(KI18n.i18nc("@info", "Terminal output changed. Open Quick Select again."));
            return;
        }

        if (root.desktopIntegration.openQuickSelectFile(targetSession, entry.text, dialog.review.path, dialog.editorPicker.currentValue))
            dialog.accept();
    }

    function copyQuickSelectBatch(dialog): void {
        const targetSession = dialog.targetSession;
        const selected = dialog.selectedEntries;
        if (targetSession !== root.currentSession || selected.length === 0 || selected.some(entry => !root.terminal.selectTextHint(entry))) {
            root.showPassiveNotification(KI18n.i18nc("@info", "Terminal output changed. Select the targets again."));
            return;
        }

        if (!root.terminal.copyText(dialog.selectedText())) {
            root.showPassiveNotification(KI18n.i18nc("@info", "The selected targets are empty or exceed the 1 MiB copy limit."));
            return;
        }

        dialog.close();
        root.showPassiveNotification(KI18n.i18nc("@info", "Selected targets copied to the clipboard."));
    }

    function insertQuickSelectBatch(dialog): void {
        const targetSession = dialog.targetSession;
        const selected = dialog.selectedEntries;
        if (targetSession !== root.currentSession || targetSession?.readOnly || selected.length === 0 || selected.some(entry => !root.terminal.selectTextHint(entry))) {
            root.showPassiveNotification(KI18n.i18nc("@info", "Terminal output changed or input is disabled. Select the targets again."));
            return;
        }

        const text = dialog.selectedText();
        if (text.length > 256 * 1024) {
            root.showPassiveNotification(KI18n.i18nc("@info", "The selected targets exceed the 1 MiB insert limit."));
            return;
        }
        root.terminal.requestPaste(text);
        dialog.close();
    }

    property var clipboardHistory: []
    property bool clipboardHistoryEnabled: false

    function rememberClipboardHistory(text: string): void {
        if (root.currentSession?.privatePane || text.length === 0 || text.length > 32768)
            return;

        if (clipboardHistoryEnabled) {
            const entries = root.clipboardHistory.filter(entry => entry !== text);
            entries.unshift(text);
            while (entries.length > 20)
                entries.pop();
            root.clipboardHistory = entries;
        }

        if (root.windowManager.clipboardHistoryStore.persistentEnabled)
            root.windowManager.clipboardHistoryStore.addEntry(text);
    }

    function clearClipboardHistory(stopRemembering: bool): void {
        root.clipboardHistory = [];
        if (stopRemembering)
            root.clipboardHistoryEnabled = false;
        const dialog = clipboardHistoryLoader.dialog as ClipboardHistoryDialog;
        if (dialog?.visible)
            dialog.reject();
    }

    function visibleClipboardHistoryEntries(): var {
        const store = root.windowManager.clipboardHistoryStore;
        const entries = store.persistentEnabled ? store.entries.slice() : [];
        for (const entry of root.clipboardHistory) {
            if (!entries.includes(entry))
                entries.push(entry);
        }
        return entries;
    }

    function refreshClipboardHistoryDialog(): void {
        const dialog = clipboardHistoryLoader.dialog as ClipboardHistoryDialog;
        if (dialog?.visible)
            dialog.entries = root.visibleClipboardHistoryEntries();
    }

    function clearAllClipboardHistory(): void {
        root.clipboardHistory = [];
        root.windowManager.clipboardHistoryStore.clear();
        const dialog = clipboardHistoryLoader.dialog as ClipboardHistoryDialog;
        if (dialog?.visible) {
            dialog.entries = [];
            dialog.text = "";
        }
    }

    function showClipboardHistory(): void {
        if (!root.currentSession || root.currentSession.privatePane) {
            root.clearClipboardHistory(true);
            return;
        }

        const dialog = clipboardHistoryLoader.load() as ClipboardHistoryDialog;
        dialog.targetSession = root.currentSession;
        dialog.entries = root.visibleClipboardHistoryEntries();
        dialog.open();
    }

    function matchesSubsequence(value: string, query: string): bool {
        let queryPosition = 0;
        const candidate = value.toLocaleLowerCase();
        const needle = query.toLocaleLowerCase();
        for (let index = 0; index < candidate.length && queryPosition < needle.length; ++index) {
            if (candidate[index] === needle[queryPosition])
                ++queryPosition;
        }
        return queryPosition === needle.length;
    }

    function pasteClipboardHistoryEntry(text: string): void {
        const dialog = clipboardHistoryLoader.dialog as ClipboardHistoryDialog;
        const targetSession = dialog.targetSession;
        dialog.close();

        if (targetSession !== root.currentSession || targetSession?.privatePane || targetSession?.readOnly) {
            root.showPassiveNotification(KI18n.i18nc("@info", "The target pane changed or cannot accept paste."));
            return;
        }

        root.terminal.requestPaste(text);
    }

    function selectAdvancedPasteHistoryEntry(text: string): void {
        const historyDialog = clipboardHistoryLoader.dialog as ClipboardHistoryDialog;
        const targetSession = historyDialog?.targetSession;
        const advancedDialog = advancedPasteLoader.dialog as AdvancedPasteDialog;
        historyDialog?.close();

        if (!advancedDialog || targetSession !== root.currentSession || targetSession?.privatePane
                || (advancedDialog.targetSession && advancedDialog.targetSession !== targetSession)) {
            root.showPassiveNotification(KI18n.i18nc("@info", "The pane changed or paste history is unavailable."));
            return;
        }
        advancedDialog.terminalView = root.terminal;
        advancedDialog.targetSession = targetSession;
        advancedDialog.pasteContent = text;
        advancedDialog.setClipboardSource(text);
        if (!advancedDialog.visible)
            advancedDialog.open();
    }

    function showNativeMarkdownPreview(source: string, isMarkdown: bool, wideMode: bool,
                                       viewTitle: string, sourceIsSafe: bool, inlineDocumentPath: string,
                                       inlineImageSession: TerminalSession): void {
        if (source.length === 0)
            return;
        const limit = sourceIsSafe ? 256 * 1024 : 128 * 1024;
        if (source.length > limit) {
            root.showPassiveNotification(KI18n.i18nc("@info", "The document is larger than the native preview limit."));
            return;
        }

        const dialog = markdownSelectionLoader.load() as MarkdownSelectionDialog;
        dialog.sourceText = source;
        dialog.sourceIsMarkdown = isMarkdown;
        dialog.wideMode = wideMode;
        dialog.sourceIsSafe = sourceIsSafe;
        dialog.previewTitle = viewTitle;
        dialog.inlineDocumentPath = inlineDocumentPath;
        dialog.inlineImageSession = inlineImageSession;
        dialog.desktopIntegration = root.desktopIntegration;
        dialog.open();
    }

    function rememberInlineDocument(origin: TerminalSession, fileName: string, sourcePath: string, text: string,
                                    mode: string, markdown: bool): void {
        if (!origin || origin.privatePane || text.length === 0 || text.length > 256 * 1024)
            return;
        root.lastInlineDocument = {
            origin,
            fileName: String(fileName || "Inline document").slice(0, 128),
            sourcePath: String(sourcePath || "").slice(0, 4096),
            text,
            mode,
            markdown
        };
    }

    function showLastInlineDocument(): void {
        if (!root.lastInlineDocument)
            return;
        const document = root.lastInlineDocument;
        if (!document.origin || document.origin.privatePane) {
            root.lastInlineDocument = null;
            return;
        }
        const title = KI18n.i18nc("@title:window", "Inline Document — %1", document.fileName);
        root.showNativeMarkdownPreview(document.text, document.markdown, document.mode === "wide", title, true,
                                       document.sourcePath, document.origin);
    }

    function updateTerminalDownloadProgress(origin: TerminalComponents.Session, transferId: int, fileName: string,
                                            receivedBytes: int, advertisedSize: int, active: bool): void {
        const index = terminalDownloads.findIndex(item => item.inProgress && item.origin === origin && item.transferId === transferId);
        const downloads = terminalDownloads.slice();
        if (!active) {
            if (index >= 0) {
                downloads.splice(index, 1);
                terminalDownloads = downloads;
                if (terminalDownloadsLoader.dialog)
                    terminalDownloadsLoader.dialog.downloads = downloads;
            }
            return;
        }
        if (index < 0 && downloads.filter(item => item.inProgress).length >= 8)
            return;

        const item = index >= 0 ? Object.assign({}, downloads[index]) : {
            id: ++terminalDownloadSerial, origin, transferId, fileName: String(fileName || "Unnamed file").slice(0, 128),
            byteCount: 0, sourceTitle: origin?.title || KI18n.i18nc("@info", "Terminal session"),
            contents: null, savedUrl: "", inProgress: true
        };
        item.receivedBytes = Math.max(0, receivedBytes);
        item.advertisedSize = Math.max(0, advertisedSize);
        if (index >= 0)
            downloads[index] = item;
        else
            downloads.push(item);
        terminalDownloads = downloads;
        if (terminalDownloadsLoader.dialog?.visible)
            terminalDownloadsLoader.dialog.downloads = downloads;
    }

    function cancelTerminalDownloadProgress(origin: TerminalComponents.Session): void {
        const downloads = terminalDownloads.filter(item => !(item.inProgress && item.origin === origin));
        if (downloads.length === terminalDownloads.length)
            return;
        terminalDownloads = downloads;
        if (terminalDownloadsLoader.dialog)
            terminalDownloadsLoader.dialog.downloads = downloads;
    }

    function queueTerminalDownload(origin: TerminalComponents.Session, transferId: int, fileName: string, contents: var, byteCount: int): void {
        const progressIndex = terminalDownloads.findIndex(item => item.inProgress && item.origin === origin && item.transferId === transferId);
        const pending = terminalDownloads.filter(item => !item.savedUrl && !item.inProgress);
        const queuedBytes = pending.reduce((total, item) => total + Number(item.byteCount), 0);
        if (!Number.isSafeInteger(byteCount) || byteCount < 0 || byteCount > 16 * 1024 * 1024
                || pending.length >= 8 || queuedBytes + byteCount > 32 * 1024 * 1024) {
            if (progressIndex >= 0) {
                const downloads = terminalDownloads.slice();
                downloads.splice(progressIndex, 1);
                terminalDownloads = downloads;
                if (terminalDownloadsLoader.dialog)
                    terminalDownloadsLoader.dialog.downloads = downloads;
            }
            root.showPassiveNotification(KI18n.i18nc("@info", "The terminal file queue is full; this transfer was discarded."));
            return;
        }

        const downloads = terminalDownloads.slice();
        const item = progressIndex >= 0 ? Object.assign({}, downloads[progressIndex]) : { id: ++terminalDownloadSerial };
        item.origin = origin;
        item.transferId = transferId;
        item.fileName = String(fileName || "Unnamed file").slice(0, 128);
        item.byteCount = byteCount;
        item.sourceTitle = origin?.title || KI18n.i18nc("@info", "Terminal session");
        item.contents = contents;
        item.savedUrl = "";
        item.inProgress = false;
        item.receivedBytes = byteCount;
        item.advertisedSize = 0;
        if (progressIndex >= 0)
            downloads[progressIndex] = item;
        else
            downloads.push(item);
        terminalDownloads = downloads;
        if (terminalDownloadsLoader.dialog?.visible)
            terminalDownloadsLoader.dialog.downloads = downloads;
        root.showPassiveNotification(KI18n.i18nc("@info", "Received %1 from a terminal. Open Terminal Downloads to save or remove it.", downloads[downloads.length - 1].fileName));
    }

    function removeTerminalDownload(index: int): void {
        if (index < 0 || index >= terminalDownloads.length)
            return;
        const downloads = terminalDownloads.slice();
        downloads.splice(index, 1);
        terminalDownloads = downloads;
        if (terminalDownloadsLoader.dialog)
            terminalDownloadsLoader.dialog.downloads = downloads;
    }

    function markTerminalDownloadSaved(id: int, savedUrl: string): void {
        const index = terminalDownloads.findIndex(item => item.id === id);
        if (index < 0 || !savedUrl)
            return;
        const downloads = terminalDownloads.slice();
        if (downloads[index].savedUrl)
            return;
        const oldestSavedIndex = downloads.findIndex(item => Boolean(item.savedUrl));
        if (oldestSavedIndex >= 0 && downloads.filter(item => Boolean(item.savedUrl)).length >= 24)
            downloads.splice(oldestSavedIndex, 1);
        const targetIndex = downloads.findIndex(item => item.id === id);
        if (targetIndex < 0)
            return;
        const item = Object.assign({}, downloads[targetIndex]);
        item.savedUrl = savedUrl;
        item.contents = null;
        downloads[targetIndex] = item;
        terminalDownloads = downloads;
        if (terminalDownloadsLoader.dialog)
            terminalDownloadsLoader.dialog.downloads = downloads;
    }

    function showTerminalDownloads(): void {
        const dialog = terminalDownloadsLoader.load() as TerminalDownloadsDialog;
        dialog.downloads = terminalDownloads;
        dialog.open();
    }

    function activateClipboardHistoryEntry(text: string): void {
        const dialog = clipboardHistoryLoader.dialog as ClipboardHistoryDialog;
        if (dialog?.selectForAdvancedPaste)
            root.selectAdvancedPasteHistoryEntry(text);
        else
            root.pasteClipboardHistoryEntry(text);
    }

    Connections {
        target: root.windowManager.clipboardHistoryStore

        function onEntriesChanged(): void {
            root.refreshClipboardHistoryDialog();
        }

        function onPersistentEnabledChanged(): void {
            root.refreshClipboardHistoryDialog();
        }
    }

    // Recency is deliberately per-window and transient. No command or query is recorded.
    property var recentPaletteActions: []

    function actionKeywords(action): string {
        if (action === closeOtherTabsAction) return KI18n.i18nc("@info:keywords", "close all other tabs except current preserve pinned");
        if (action === closeTabsAfterAction) return KI18n.i18nc("@info:keywords", "close tabs after current preserve pinned");
        if ([enterPaneModeAction, enterTabModeAction, exitKeyboardModeAction,
             paneModeFocusLeftAction, paneModeFocusRightAction, paneModeFocusUpAction, paneModeFocusDownAction,
             paneModeResizeLeftAction, paneModeResizeRightAction, paneModeResizeUpAction, paneModeResizeDownAction,
             paneModeSplitRightAction, paneModeSplitBelowAction, paneModeMaximizeAction, paneModeCloseAction,
             tabModePreviousAction, tabModeNextAction, tabModeMoveLeftAction, tabModeMoveRightAction,
             tabModeNewAction, tabModeCloseAction, tabModeRenameAction].includes(action))
            return KI18n.i18nc("@info:keywords", "keyboard mode modal leader layer shortcut navigation timeout Escape");
        if (action === focusModeAction) return KI18n.i18nc("@info:keywords", "focus zen hide chrome titlebar tabs distraction minimal view");
        if (action === alwaysOnTopAction) return KI18n.i18nc("@info:keywords", "always on top keep above floating overlay window stack");
        if (action === copyWithStylesAction) return KI18n.i18nc("@info:keywords", "copy rich text HTML style colors fonts selection clipboard");
        if (action === copyWithControlSequencesAction) return KI18n.i18nc("@info:keywords", "copy ANSI VT escape sequences colors formatting SGR terminal selection clipboard");
        if (action === renderSelectionNativelyAction) return KI18n.i18nc("@info:keywords", "render selection natively markdown preview formatted source read only headings tables lists");
        if (action === inlineDocumentAction) return KI18n.i18nc("@info:keywords", "view last inline document Markdown proportional text wide horizontal scrolling terminal file");
        if (action === terminalDownloadsAction) return KI18n.i18nc("@info:keywords", "terminal download receiving progress file transfer OSC 1337 save open locate review remove");
        if (action === quickSelectAction || action === quickSelectWordsAction) return KI18n.i18nc("@info:keywords", "quick select hint regex custom pattern word path file line URL address IP hash commit copy visible output");
        if (action === pasteHistoryAction) return KI18n.i18nc("@info:keywords", "paste history clipboard recent copy paste command local memory");
        if (action === pasteSlowAction) return KI18n.i18nc("@info:keywords", "paste slowly pace rate throttle 16 bytes delay clipboard input");
        if (action === advancedPasteAction) return KI18n.i18nc("@info:keywords", "advanced paste edit transform regex json pretty print tabs spaces base64 encode decode URL percent component clipboard representation image png replace");
        if (action === pasteEscapeSpecialAction) return KI18n.i18nc("@info:keywords", "paste escape shell spaces backslashes special characters quote command");
        if (action === pasteFileBase64Action) return KI18n.i18nc("@info:keywords", "paste file base64 encode clipboard local file contents");
        if (action === pasteFasterAction || action === pasteSlowerAction) return KI18n.i18nc("@info:keywords", "paste quick regular rate speed faster slower bytes delay");
        if (action === pasteSlowFasterAction || action === pasteSlowSlowerAction) return KI18n.i18nc("@info:keywords", "paste slowly pace rate speed faster slower bytes delay");
        if (action === cancelSlowPasteAction) return KI18n.i18nc("@info:keywords", "cancel stop interrupt slow paste clipboard transfer");
        if (action === commandTimelineAction) return KI18n.i18nc("@info:keywords", "command shell result exit runtime failure timeline OSC history");
        if (action === attentionHistoryAction) return KI18n.i18nc("@info:keywords", "attention alerts notifications bell activity silence output watch process exit history");
        if (action === saveOutputAction || action === saveSelectedOutputAction || action === saveRedactedOutputAction || action === printSelectionAction) return KI18n.i18nc("@info:keywords", "save export redact sensitive literal output selected text transcript JSONL timestamp");
        if (action === recordingsAction) return KI18n.i18nc("@info:keywords", "capture replay transcript playback log");
        if (action === paneMarksAction) return KI18n.i18nc("@info:keywords", "bookmark mark note checkpoint exit status success failure");
        if (action === outputWatchesAction) return KI18n.i18nc("@info:keywords", "rule automation watch match phrase notification");
        if (action === runMacrosAction) return KI18n.i18nc("@info:keywords", "macro runbook execute command sequence recovery delay retry checkpoint");
        if (action === draftAction) return KI18n.i18nc("@info:keywords", "snippet template parameter compose command macro runbook recovery automation");
        if (action === workflowTransferAction) return KI18n.i18nc("@info:keywords", "backup share export import commands hosts");
        if (action === remoteFilesAction) return KI18n.i18nc("@info:keywords", "remote file manager sftp download upload queue preview");
        if (action === localFilesAction) return KI18n.i18nc("@info:keywords", "file manager folder browse preview edit");
        if (action === remoteSystemAction) return KI18n.i18nc("@info:keywords", "remote server dashboard SSH CPU load memory disk processes monitoring");
        if (action === localSystemAction) return KI18n.i18nc("@info:keywords", "diagnostics resources memory disk process cpu");
        if (action === consoleToolsAction) return KI18n.i18nc("@info:keywords", "tmux serial picocom telnet multiplexer");
        if (action === managedTunnelAction) return KI18n.i18nc("@info:keywords", "SSH forward reverse socks tunnel port lifecycle");
        if (action === sessionShareAction) return KI18n.i18nc("@info:keywords","secure share collaboration invite session viewer SSH");
        if (action === projectToolsAction) return KI18n.i18nc("@info:keywords","git worktree IDE project tmux panes cloud AWS Azure Kubernetes extensions");
        if (action === teamTransferAction) return KI18n.i18nc("@info:keywords","encrypted sync team shared folder collaboration export import profile");
        if (action === credentialVaultAction) return KI18n.i18nc("@info:keywords", "credential vault password keychain secret private paste");
        if (action === sshAgentAction) return KI18n.i18nc("@info:keywords", "SSH key agent identity fingerprint password passphrase lock unlock lifetime");
        if (action === sshAction) return KI18n.i18nc("@info:keywords", "ssh sftp hosts server mosh tunnel proxy");
        if (action === quickTerminalAction) return KI18n.i18nc("@info:keywords", "summon dropdown quick terminal hotkey minimize quake");
        if (action === organizeTabsAction) return KI18n.i18nc("@info:keywords", "pin groups sort reopen closed tabs");
        if (action === workspacesAction) return KI18n.i18nc("@info:keywords", "layout session save restore workspace template");
        if (action === previousWorkspaceAction) return KI18n.i18nc("@info:keywords", "workspace switch previous running session group");
        if (action === paneHistoryAction) return KI18n.i18nc("@info:keywords", "search all terminal output history panes");
        if (action === groupInputAction) return KI18n.i18nc("@info:keywords", "broadcast multi paste selected terminals pause exclude emergency stop");
        if (action === privatePaneAction) return KI18n.i18nc("@info:keywords", "privacy sensitive exclude history automation");
        if (action === toggleBackgroundOpacityAction) return KI18n.i18nc("@info:keywords", "transparency opaque background opacity profile appearance toggle");
        if (action === toggleRetroEffectAction) return KI18n.i18nc("@info:keywords", "CRT scanlines shader display retro effect profile appearance toggle");
        if (action === gettingStartedAction) return KI18n.i18nc("@info:keywords", "welcome first run tutorial onboarding basics tabs panes keyboard shortcuts");
        if (action === workflowHelpAction) return KI18n.i18nc("@info:keywords", "guide documentation tutorial tips how to");
        return "";
    }

    function readCustomKeyboardModes(): var {
        try {
            const modes = JSON.parse(root.appSettings.customKeyboardModes || "[]");
            if (!Array.isArray(modes) || modes.length > 16)
                return [];
            return modes.filter(mode => mode && typeof mode.id === "string" && mode.id.length > 0
                && typeof mode.name === "string" && mode.name.length > 0 && typeof mode.entryShortcut === "string"
                && Number(mode.timeoutMs) >= 0 && Number.isFinite(Number(mode.timeoutMs)) && Array.isArray(mode.bindings)
                && mode.bindings.length > 0 && mode.bindings.length <= 32);
        } catch (error) {
            return [];
        }
    }

    function readProfileKeyboardMappings(): var {
        try {
            const mappings = JSON.parse(root.appSettings.profileKeyboardMappings || "[]");
            return Array.isArray(mappings) ? mappings.slice(0, 2048) : [];
        } catch (error) {
            return [];
        }
    }

    function updateCustomKeyboardModeRoutes(): void {
        const activeModeId = root.activeKeyboardMode.startsWith("custom:") ? root.activeKeyboardMode.slice(7) : "";
        const activePresetName = root.currentSession ? root.currentSession.currentPresetName : "";
        const modeResolutionOrder = activeModeId.length > 0 ? [activeModeId] : [];
        for (let index = root.keyboardModeStack.length - 1; index >= 0; --index) {
            const mode = String(root.keyboardModeStack[index]);
            if (mode.startsWith("custom:"))
                modeResolutionOrder.push(mode.slice(7));
        }
        root.windowManager.configureCustomKeyboardModeRoutes(root,
            root.customKeyboardModes,
            activeModeId,
            modeResolutionOrder,
            activePresetName,
            root.profileKeyboardMappings,
            root.terminalActionsEnabled);
    }

    function customKeyboardModeAppliesToCurrentProfile(mode): bool {
        const presetNames = Array.isArray(mode.presetNames) ? mode.presetNames : [];
        return presetNames.length === 0 || (root.currentSession && presetNames.includes(root.currentSession.currentPresetName));
    }

    function keyboardModeAction(actionId: string): var {
        const actions = {
            pane_focus_left: paneActions.focusLeft,
            pane_focus_right: paneActions.focusRight,
            pane_focus_up: paneActions.focusUp,
            pane_focus_down: paneActions.focusDown,
            pane_resize_left: paneActions.resizeLeft,
            pane_resize_right: paneActions.resizeRight,
            pane_resize_up: paneActions.resizeUp,
            pane_resize_down: paneActions.resizeDown,
            pane_split_right: paneActions.splitRight,
            pane_split_below: paneActions.splitBelow,
            pane_maximize: paneActions.maximize,
            pane_close: paneActions.close,
            pane_arrange_columns: paneActions.arrangeColumns,
            pane_arrange_rows: paneActions.arrangeRows,
            pane_arrange_grid: paneActions.arrangeGrid,
            pane_arrange_main_left: paneActions.arrangeMainLeft,
            pane_arrange_main_top: paneActions.arrangeMainTop,
            pane_layout_undo: paneActions.undoLayout,
            pane_layout_redo: paneActions.redoLayout,
            stack_panes: paneActions.stack,
            float_pane: paneActions.floatPane,
            toggle_floating_panes: paneActions.toggleFloatingPanes,
            pin_floating_pane: paneActions.pinFloatingPane,
            move_floating_pane_left: paneActions.moveFloatingLeft,
            move_floating_pane_right: paneActions.moveFloatingRight,
            move_floating_pane_up: paneActions.moveFloatingUp,
            move_floating_pane_down: paneActions.moveFloatingDown,
            resize_floating_pane_left: paneActions.resizeFloatingLeft,
            resize_floating_pane_right: paneActions.resizeFloatingRight,
            resize_floating_pane_up: paneActions.resizeFloatingUp,
            resize_floating_pane_down: paneActions.resizeFloatingDown,
            save_pane_layout_template: paneActions.saveLayoutTemplate,
            tab_previous: previousTabAction,
            tab_next: nextTabAction,
            tab_move_left: moveTabLeftAction,
            tab_move_right: moveTabRightAction,
            tab_new: newTabAction,
            tab_close: closeTabAction,
            tab_rename: renameTabAction
        };
        return actions[actionId] ?? null;
    }

    function enterCustomKeyboardMode(modeId: string, activationPolicy: string): void {
        const mode = root.customKeyboardModes.find(candidate => candidate.id === modeId);
        if (!mode || !root.terminalActionsEnabled || !root.customKeyboardModeAppliesToCurrentProfile(mode))
            return;
        const policy = activationPolicy === "stack" ? "stack" : "replace";
        if (policy === "stack" && root.activeKeyboardMode.length > 0)
            root.keyboardModeStack = root.keyboardModeStack.concat([root.activeKeyboardMode]).slice(-16);
        else if (policy !== "stack")
            root.keyboardModeStack = [];
        root.activeKeyboardMode = "custom:" + mode.id;
        if (Number(mode.timeoutMs) > 0) {
            keyboardModeTimer.interval = Number(mode.timeoutMs);
            keyboardModeTimer.restart();
        } else {
            keyboardModeTimer.stop();
        }
        root.focusTerminal();
    }

    function dispatchCustomKeyboardAction(actionId: string, payload: var): void {
        const mode = root.activeCustomKeyboardMode;
        if (!mode)
            return;
        const exitAfterAction = mode.exitAfterAction !== false;
        const actions = payload.actions && payload.actions.length > 0
            ? payload.actions : [{ actionId: actionId, text: payload.text, key: payload.key, modifiers: payload.modifiers }];
        for (const step of actions) {
            const stepId = String(step.actionId ?? "");
            if (stepId === "keyboard_mode_exit") {
                root.leaveKeyboardMode();
                return;
            }
            if (stepId === "terminal_ignore")
                continue;
            if (stepId === "terminal_send_text" || stepId === "terminal_send_key") {
                const session = root.currentSession;
                if (!session || session.readOnly || !session.active)
                    break;
                if (stepId === "terminal_send_text")
                    session.sendInput(String(step.text ?? ""));
                else {
                    const keys = step.keys && step.keys.length > 0
                        ? step.keys : [{ key: step.key, modifiers: step.modifiers }];
                    for (const key of keys)
                        root.terminal?.sendKey(Number(key.key), Number(key.modifiers), "");
                }
                continue;
            }
            const action = root.keyboardModeAction(stepId);
            if (!action || !action.enabled)
                break;
            action.trigger();
        }
        if (exitAfterAction)
            root.leaveKeyboardMode();
    }

    function dispatchProfileKeyboardMapping(payload: var): void {
        const session = root.currentSession;
        if (!session || session.readOnly || !session.active || session.currentPresetName !== String(payload.presetName ?? ""))
            return;
        for (const step of payload.actions ?? []) {
            const stepId = String(step.actionId ?? "");
            if (stepId === "terminal_ignore")
                continue;
            if (stepId === "terminal_send_text") {
                session.sendInput(String(step.text ?? ""));
                continue;
            }
            if (stepId === "terminal_send_key") {
                for (const key of step.keys ?? [])
                    root.terminal?.sendKey(Number(key.key), Number(key.modifiers), "");
                continue;
            }
            break;
        }
    }

    function activeCustomKeyboardModeSummary(): string {
        const mode = root.activeCustomKeyboardMode;
        if (!mode)
            return "";
        const bindings = mode.bindings.slice(0, 6).map(binding => {
            const actions = Array.isArray(binding.actions) && binding.actions.length > 0
                ? binding.actions : [{ actionId: binding.actionId, text: binding.text, forwardKey: binding.forwardKey }];
            const labels = actions.map(step => {
                if (step.actionId === "terminal_send_text")
                    return KI18n.i18nc("@info", "insert text");
                if (step.actionId === "terminal_send_key")
                    return KI18n.i18nc("@info", "send %1", step.forwardKey);
                if (step.actionId === "terminal_ignore")
                    return KI18n.i18nc("@info", "ignore key");
                if (step.actionId === "keyboard_mode_exit")
                    return KI18n.i18nc("@info", "exit mode");
                const action = root.keyboardModeAction(step.actionId);
                return action ? action.text : step.actionId;
            });
            const matchPrefix = binding.matchMode === "physical" ? KI18n.i18nc("@info", "physical ") : "";
            return matchPrefix + binding.shortcut + " " + labels.join(" → ");
        });
        if (mode.bindings.length > 6)
            bindings.push("…");
        const exitText = mode.exitAfterAction === false
            ? KI18n.i18nc("@info", "actions stay in mode") : KI18n.i18nc("@info", "actions exit mode");
        const unknownPolicy = String(mode.unknownKeyPolicy ?? "passthrough");
        const unknownText = unknownPolicy === "beep" ? KI18n.i18nc("@info", "unknown keys beep")
            : unknownPolicy === "ignore" ? KI18n.i18nc("@info", "unknown keys are ignored")
            : unknownPolicy === "end" ? KI18n.i18nc("@info", "unknown keys beep and exit")
            : unknownPolicy === "passthrough_and_end" ? KI18n.i18nc("@info", "unknown keys pass through and exit")
            : KI18n.i18nc("@info", "unknown keys pass through");
        const stackText = root.keyboardModeStack.length > 0
            ? KI18n.i18nc("@info", "stacked over %1 mode(s)", root.keyboardModeStack.length) : "";
        return bindings.join(" · ") + " · " + exitText + " · " + unknownText + (stackText.length > 0 ? " · " + stackText : "");
    }

    function actionUnavailableReason(action): string {
        if (action.enabled) return "";
        if (!root.currentSession) return KI18n.i18nc("@info:status", "Open a terminal pane first");
        if (action === exitKeyboardModeAction)
            return KI18n.i18nc("@info:status", "No shortcut mode is active");
        if (action === inlineDocumentAction && !root.lastInlineDocument)
            return KI18n.i18nc("@info:status", "No inline document has arrived in this window");
        if ([paneModeFocusLeftAction, paneModeFocusRightAction, paneModeFocusUpAction, paneModeFocusDownAction,
             paneModeResizeLeftAction, paneModeResizeRightAction, paneModeResizeUpAction, paneModeResizeDownAction,
             paneModeSplitRightAction, paneModeSplitBelowAction, paneModeMaximizeAction, paneModeCloseAction].includes(action)
            && root.activeKeyboardMode !== "pane")
            return KI18n.i18nc("@info:status", "Enter Pane Mode first");
        if ([tabModePreviousAction, tabModeNextAction, tabModeMoveLeftAction, tabModeMoveRightAction,
             tabModeNewAction, tabModeCloseAction, tabModeRenameAction].includes(action)
            && root.activeKeyboardMode !== "tab")
            return KI18n.i18nc("@info:status", "Enter Tab Mode first");
        if (action === pasteHistoryAction && root.currentSession.privatePane)
            return KI18n.i18nc("@info:status", "Paste history is cleared in a private pane");
        if (action === pasteFasterAction && root.currentSession.quickPasteChunkBytes >= 16384 && root.currentSession.quickPasteDelayMs <= 1)
            return KI18n.i18nc("@info:status", "Quick paste is already at its fastest rate");
        if (action === pasteSlowerAction && root.currentSession.quickPasteChunkBytes <= 64 && root.currentSession.quickPasteDelayMs >= 250)
            return KI18n.i18nc("@info:status", "Quick paste is already at its slowest rate");
        if (action === pasteSlowFasterAction && root.currentSession.slowPasteChunkBytes >= 256 && root.currentSession.slowPasteDelayMs <= 1)
            return KI18n.i18nc("@info:status", "Slow paste is already at its fastest rate");
        if (action === pasteSlowSlowerAction && root.currentSession.slowPasteChunkBytes <= 1 && root.currentSession.slowPasteDelayMs >= 1000)
            return KI18n.i18nc("@info:status", "Slow paste is already at its slowest rate");
        if (action === cancelSlowPasteAction && !root.slowPasteSession)
            return KI18n.i18nc("@info:status", "No slow paste is in progress");
        if ((action === pasteAction || action === pasteSlowAction || action === pasteSelectionAction) && root.currentSession.pasteInProgress)
            return KI18n.i18nc("@info:status", "A paste is already in progress");
        if (action === duplicateTabAction && root.currentSession.privatePane)
            return KI18n.i18nc("@info:status", "Cannot duplicate a private pane into a regular tab");
        if (action === paneActions.duplicate && root.currentSession.privatePane)
            return KI18n.i18nc("@info:status", "Cannot duplicate a private pane into a non-private pane");
        if ((action === outputWatchesAction || action === paneMarksAction || action === commandTimelineAction || action === saveRedactedOutputAction) && root.currentSession.privatePane)
            return KI18n.i18nc("@info:status", "Unavailable in a private pane");
        if ((action === copyAction || action === copyWithStylesAction || action === copyWithControlSequencesAction || action === renderSelectionNativelyAction || action === saveSelectedOutputAction || action === printSelectionAction) && !root.terminal?.hasSelection)
            return KI18n.i18nc("@info:status", "Select terminal text first");
        if ((action === pasteAction || action === pasteSelectionAction) && root.currentSession.readOnly)
            return KI18n.i18nc("@info:status", "Pane is read-only");
        if (action === toggleBackgroundOpacityAction && root.currentSession && !root.currentSession.backgroundTransparencySuppressed)
            return KI18n.i18nc("@info:status", "Background opacity is fully opaque; lower it in Appearance or the selected preset first");
        if ((action === pasteAction || action === pasteSelectionAction || action === activityOnceAction || action === silenceOnceAction) && !root.currentSession.active)
            return KI18n.i18nc("@info:status", "Requires a running process");
        if ((action === nextTabAction || action === previousTabAction || action === lastUsedTabAction || action === detachTabAction) && root.sessionModel.count < 2)
            return KI18n.i18nc("@info:status", "Requires more than one tab");
        if (action === closeOtherTabsAction && !root.hasOtherClosableTabs())
            return KI18n.i18nc("@info:status", "No other unpinned tabs to close");
        if (action === closeTabsAfterAction && !root.hasClosableTabsAfterCurrent())
            return KI18n.i18nc("@info:status", "No unpinned tabs after the current tab");
        if (action === paneActions.focusDivider && root.currentTab?.maximized)
            return KI18n.i18nc("@info:status", "Restore the split layout before focusing a divider");
        if (action === paneActions.undoLayout && !root.currentTab?.canUndoPaneLayout)
            return KI18n.i18nc("@info:status", "No reversible pane layout change to undo");
        if (action === paneActions.redoLayout && !root.currentTab?.canRedoPaneLayout)
            return KI18n.i18nc("@info:status", "No pane layout change to redo");
        if (action === paneActions.toggleFloatingPanes && (root.currentTab?.floatingPaneCount ?? 0) === 0)
            return KI18n.i18nc("@info:status", "No floating panes to show or hide");
        if (action === paneActions.pinFloatingPane && (!root.currentTab || !root.currentSession || !root.currentTab.isPaneFloating(root.currentSession)))
            return KI18n.i18nc("@info:status", "Focus a floating pane first");
        if ([paneActions.moveFloatingLeft, paneActions.moveFloatingRight, paneActions.moveFloatingUp, paneActions.moveFloatingDown,
             paneActions.resizeFloatingLeft, paneActions.resizeFloatingRight, paneActions.resizeFloatingUp, paneActions.resizeFloatingDown].includes(action)
            && (!root.currentTab || !root.currentSession || !root.currentTab.isPaneFloating(root.currentSession)))
            return KI18n.i18nc("@info:status", "Focus a floating pane first");
        if ([paneActions.maximize, paneActions.equalize, paneActions.stack, paneActions.floatPane, paneActions.arrangeColumns, paneActions.arrangeRows,
             paneActions.arrangeGrid, paneActions.arrangeMainLeft, paneActions.arrangeMainTop,
             paneActions.detach, paneActions.moveToTab,
             paneActions.next, paneActions.previous, paneActions.focusLeft, paneActions.focusRight,
             paneActions.focusUp, paneActions.focusDown, paneActions.focusDivider,
             paneActions.resizeLeft, paneActions.resizeRight,
             paneActions.resizeUp, paneActions.resizeDown].includes(action) && (root.currentTab?.paneCount ?? 0) < 2)
            return KI18n.i18nc("@info:status", "Requires more than one pane");
        if (action === findNextAction || action === findPreviousAction)
            return KI18n.i18nc("@info:status", "Enter a search in the Find bar first");
        return KI18n.i18nc("@info:status", "Unavailable in this context");
    }

    function rankPalette(entries: var, query: string): var {
        const needle = query.toLocaleLowerCase().trim();
        const words = needle.length ? needle.split(/\s+/) : [];
        const results = [];
        for (let index = 0; index < entries.length; ++index) {
            const entry = entries[index];
            const label = entry.label.toLocaleLowerCase();
            const terms = (entry.description + " " + entry.keywords).toLocaleLowerCase();
            const haystack = label + " " + terms;
            if (!words.every(word => haystack.includes(word))) continue;
            const recent = recentPaletteActions.indexOf(entry.action);
            const pin = root.appSettings.palettePins.indexOf(entry.pinId);
            let score = (entry.available ? 4 : 0) + (recent >= 0 ? 9 - recent : 0);
            if (pin >= 0) score += needle.length ? 3 : 100 + (32 - pin);
            if (needle.length) {
                if (label === needle || entry.shortcut.toLocaleLowerCase() === needle) score += 100;
                else if (label.startsWith(needle)) score += 50;
                else if (label.includes(needle)) score += 25;
                for (const word of words) {
                    if (label.split(/\s+/).some(part => part.startsWith(word))) score += 9;
                    else if (label.includes(word)) score += 4;
                }
            }
            results.push({entry: entry, score: score, index: index});
        }
        results.sort((a, b) => b.score - a.score || a.index - b.index);
        return results.map(result => result.entry);
    }

    function hasOtherClosableTabs(): bool {
        const current = root.sessionModel.currentIndex;
        for (let index = 0; index < root.sessionModel.count; ++index) {
            const tab = root.sessionModel.tabAt(index);
            if (index !== current && tab && !tab.pinned) return true;
        }
        return false;
    }

    function hasClosableTabsAfterCurrent(): bool {
        for (let index = root.sessionModel.currentIndex + 1; index < root.sessionModel.count; ++index) {
            const tab = root.sessionModel.tabAt(index);
            if (tab && !tab.pinned) return true;
        }
        return false;
    }

    function enterKeyboardMode(mode: string): void {
        if (!root.terminalActionsEnabled || (mode !== "pane" && mode !== "tab")) return;
        root.keyboardModeStack = [];
        root.activeKeyboardMode = mode;
        keyboardModeTimer.interval = root.appSettings.keyModeTimeoutMs;
        keyboardModeTimer.restart();
        root.focusTerminal();
    }

    function leaveKeyboardMode(): void {
        keyboardModeTimer.stop();
        if (root.keyboardModeStack.length > 0) {
            const previous = root.keyboardModeStack[root.keyboardModeStack.length - 1];
            root.keyboardModeStack = root.keyboardModeStack.slice(0, -1);
            root.activeKeyboardMode = previous;
            const previousMode = previous.startsWith("custom:")
                ? root.customKeyboardModes.find(mode => mode.id === previous.slice(7)) : null;
            keyboardModeTimer.interval = previousMode ? Number(previousMode.timeoutMs) : root.appSettings.keyModeTimeoutMs;
            if (keyboardModeTimer.interval > 0)
                keyboardModeTimer.restart();
            else
                keyboardModeTimer.stop();
        } else {
            root.activeKeyboardMode = "";
        }
    }

    function clearKeyboardModeStack(): void {
        keyboardModeTimer.stop();
        root.keyboardModeStack = [];
        root.activeKeyboardMode = "";
    }

    function rememberPaletteAction(action): void {
        recentPaletteActions = [action].concat(recentPaletteActions.filter(previous => !!previous && previous !== action)).slice(0, 8);
    }

    function showWorkflowHelp(): void {
        const docsBase = "https://github.com/snapetech-org/kwiNG/blob/main/docs/";
        const topics = [
            [quickTerminalAction, KI18n.i18nc("@info", "On KDE Plasma, F12 summons or hides the dedicated quick terminal while kwiNG is running and its shortcut can be changed in System Settings. Behavior settings choose its display and size and can hide it when focus leaves. To launch kwiNG when closed, or on another desktop, assign kwing --summon through the desktop's global shortcut settings. X11 supports top placement; Wayland placement and activation depend on the compositor."), "workspace-tools.md#tabs-and-quick-terminal"],
            [paneActions.focusDivider, KI18n.i18nc("@info", "Move keyboard focus from the active terminal to its nearest pane divider. Use the indicated arrow keys to resize the panes; hold Shift for larger steps."), "workspace-tools.md#keyboard-and-accessibility"],
            [paneActions.stack, KI18n.i18nc("@info", "Stack the existing panes behind a title strip. Their processes keep running; select a title or use pane navigation to expand another pane. Apply a tiled arrangement to return to the split layout."), "workspace-tools.md#workspace-layouts"],
            [paneActions.floatPane, KI18n.i18nc("@info", "Move the focused live pane into a movable, resizable overlay. Use its title bar to move it, its resize handle to size it, Pin to keep it visible when floating panes are hidden, or Tile Pane to return it."), "workspace-tools.md#workspace-layouts"],
            [paneActions.toggleFloatingPanes, KI18n.i18nc("@info", "Hide floating panes temporarily while their processes continue running. Pinned panes stay visible."), "workspace-tools.md#workspace-layouts"],
            [paneActions.pinFloatingPane, KI18n.i18nc("@info", "Keep the focused floating pane visible when floating panes are hidden."), "workspace-tools.md#workspace-layouts"],
            [paneActions.moveFloatingLeft, KI18n.i18nc("@info", "Move the focused floating pane left in small bounded steps. Assign the matching direction actions to keyboard shortcuts for keyboard movement."), "workspace-tools.md#workspace-layouts"],
            [paneActions.resizeFloatingRight, KI18n.i18nc("@info", "Expand the focused floating pane to the right in small bounded steps. Four direction actions support keyboard resizing."), "workspace-tools.md#workspace-layouts"],
            [paneActions.arrangeGrid, KI18n.i18nc("@info", "Rearrange the existing panes as columns, rows, a grid, or a main pane with supporting panes. Each running terminal keeps its process, history, profile and working directory."), "workspace-tools.md#workspace-layouts"],
            [paneActions.undoLayout, KI18n.i18nc("@info", "Undo or redo arrangements, equalization, divider resizing and same-tab pane moves while keeping the same running shells. Creating or closing a pane clears this bounded history."), "workspace-tools.md#workspace-layouts"],
            [paneActions.duplicate, KI18n.i18nc("@info", "Open a fresh pane with the current profile, working directory and container, then focus it. The running process and its environment are not cloned. Private panes cannot be duplicated into a regular pane."), "workspace-tools.md#workspace-layouts"],
            [duplicateTabAction, KI18n.i18nc("@info", "Open a fresh tab using the current launch preset, working-directory context and container. The running process and its modified environment are not cloned. Private panes cannot be duplicated into a regular tab."), "workspace-tools.md#tabs-and-quick-terminal"],
            [organizeTabsAction, KI18n.i18nc("@info", "Pin tabs to keep them at the start and protect from closure, give tabs group names, sort by group or title, and reopen recently closed local layouts as fresh shells."), "workspace-tools.md#tabs-and-quick-terminal"],
            [workspacesAction, KI18n.i18nc("@info", "Save one-window layouts or named sets of multiple windows. Review missing directories and profiles before opening fresh local shells. Customize pane plans or import and export portable single-window layouts."), "workspace-tools.md#workspace-layouts"],
            [draftAction, KI18n.i18nc("@info", "Review text before paste or copy. Use {{name}} for a quoted POSIX argument, :int for digits, :secret for a masked field and :raw for explicit raw syntax. For common errors, review a redacted non-private output preview and request an offline diagnostic draft. Use Edit macros to create command, delay, draft, note and clipboard steps. Run macros opens a local execution checkpoint; reviewed command steps run in new terminal tabs and stop at failures or manual review. Use explicit prerequisites to block dependent steps when a prerequisite is skipped. Author optional compensation commands; review and run rollback separately. Find named runbooks in the action palette. Recover uncertain steps only after inspecting their effects. The shell may echo pasted values or store them in history."), "workspace-tools.md#runbooks-and-shortcut-conflicts"],
            [commandTimelineAction, KI18n.i18nc("@info", "Use OSC 133 or OSC 633 shell marks from Bash, Zsh, Fish, PowerShell, Nushell or Elvish. Move between marked commands, search the timeline, and opt in separately to bounded shell-reported command text or output. Copy a command or insert it as an unsubmitted draft. Track duration and reported exit status, and arm one-shot failure or command-completion alerts. Shell marks are not verified process results."), "workspace-tools.md#output-local-files-and-portability"],
            [attentionHistoryAction, KI18n.i18nc("@info", "Review recent terminal bells, activity, silence, output watch matches, process exits, and shell command completion or failure. The per-window history stores event kind and time only, never terminal output, command text or notification bodies. Show an open pane or dismiss individual events."), "workspace-tools.md#attention-history"],
            [quickSelectAction, KI18n.i18nc("@info", "Find visible web addresses, paths, file-and-line locations, IPv4 addresses, hexadecimal IDs or configured regular-expression matches. Select up to 64 targets, choose line-break, space, comma or JSON joining, then copy or insert them in screen order through the normal paste policy. Open a URL explicitly, or review a local file and editor before jumping to its line. SSH and container paths are not opened as local files."), "workspace-tools.md#output-local-files-and-portability"],
            [quickSelectWordsAction, KI18n.i18nc("@info", "Choose visible words or configured regular-expression matches. Filter the list or use keyboard labels; select up to 64 targets for an ordered copy or guarded batch insert. A batch never sends Enter."), "workspace-tools.md#output-local-files-and-portability"],
            [copyWithStylesAction, KI18n.i18nc("@info", "Copy the current selection with its terminal colors and styles as rich HTML, while keeping the same plain-text clipboard value for applications that do not accept rich text."), "workspace-tools.md#output-local-files-and-portability"],
            [renderSelectionNativelyAction, KI18n.i18nc("@info", "Show selected Markdown in a read-only native preview without changing terminal output. Embedded images are omitted."), "workspace-tools.md#output-local-files-and-portability"],
            [inlineDocumentAction, KI18n.i18nc("@info", "Open the most recently received inline document in a read-only native view. Wide mode scrolls horizontally; the terminal copy stays selectable."), "workspace-tools.md#legacy-inline-graphics-in-native-terminal-panes"],
            [terminalDownloadsAction, KI18n.i18nc("@info", "Review bounded OSC 1337 transfers and live progress. Save a completed file to a location you select, then open it or locate it in the file manager."), "workspace-tools.md#terminal-file-downloads"],
            [copyWithControlSequencesAction, KI18n.i18nc("@info", "Copy generated VT control sequences with the selected text so another terminal can reproduce its cell styles. These are generated from the visible selection; they are not the original bytes sent by the program."), "workspace-tools.md#output-local-files-and-portability"],
            [pasteSlowAction, KI18n.i18nc("@info", "Review multiline clipboard text through the normal confirmation, then send the sanitized and bracketed paste at this session's slow-paste rate. The default is 16-byte chunks spaced 125 ms apart. A slow paste stays with its originating session and can be cancelled from Edit."), "workspace-tools.md#output-local-files-and-portability"],
            [advancedPasteAction, KI18n.i18nc("@info", "Choose plain text, HTML rendered as text, a file and link list, or a bounded clipboard image encoded as PNG Base64 when available. Edit the result before it enters the terminal, pretty-print valid JSON, convert tabs to a chosen number of spaces, apply bounded regex replacement, escape spaces and backslashes, or encode or decode UTF-8 Base64 or URL components. Multiline text still goes through the normal paste confirmation."), "workspace-tools.md#output-local-files-and-portability"],
            [pasteEscapeSpecialAction, KI18n.i18nc("@info", "Paste clipboard text after prefixing spaces and backslashes with a backslash. Multiline text still goes through the normal paste confirmation."), "workspace-tools.md#output-local-files-and-portability"],
            [pasteFileBase64Action, KI18n.i18nc("@info", "Read one local file from the clipboard and paste its Base64-encoded contents through the normal paste policy. Files larger than 16 MiB are refused."), "workspace-tools.md#output-local-files-and-portability"],
            [pasteFasterAction, KI18n.i18nc("@info", "Increase this session's regular paste rate. The default sends 1,024-byte chunks every 10 ms; paste rates can be adjusted in bounded steps."), "workspace-tools.md#output-local-files-and-portability"],
            [pasteSlowerAction, KI18n.i18nc("@info", "Decrease this session's regular paste rate. The default sends 1,024-byte chunks every 10 ms; paste rates can be adjusted in bounded steps."), "workspace-tools.md#output-local-files-and-portability"],
            [pasteSlowFasterAction, KI18n.i18nc("@info", "Increase this session's slow-paste rate. The default sends 16-byte chunks every 125 ms; paste rates can be adjusted in bounded steps."), "workspace-tools.md#output-local-files-and-portability"],
            [pasteSlowSlowerAction, KI18n.i18nc("@info", "Decrease this session's slow-paste rate. The default sends 16-byte chunks every 125 ms; paste rates can be adjusted in bounded steps."), "workspace-tools.md#output-local-files-and-portability"],
            [cancelSlowPasteAction, KI18n.i18nc("@info", "Stop the active paced clipboard transfer in any pane in this window. Bytes already sent remain in the terminal input stream."), "workspace-tools.md#output-local-files-and-portability"],
            [pasteHistoryAction, KI18n.i18nc("@info", "Opt in to a per-window in-memory history of text copied from or pasted into this terminal. It keeps at most 20 bounded entries, never watches unrelated clipboard changes, and clears when a private pane is entered."), "workspace-tools.md#output-local-files-and-portability"],
            [saveOutputAction, KI18n.i18nc("@info", "Save complete retained text or choose structured JSON Lines with an export-time timestamp and ordered text chunks. Select text and use Save Selected Text As to export only that reviewed selection. Times are export times, not historical command times. Use Print Selected Text for a native print review of the non-private selection."), "workspace-tools.md#output-local-files-and-portability"],
            [recordingsAction, KI18n.i18nc("@info", "Explicitly start recording incoming output only. Pause or stop at any time. Review styled graphical playback or accessible text in a standalone viewer with adjustable speed and no attached PTY. Separately start a timestamped log to preserve UTC receipt times and new incoming bytes for JSON Lines export. Select up to eight segments for bounded rotation and export the listed consecutive saved segments together. Output may contain secrets, so recordings stay local."), "workspace-tools.md#output-local-files-and-portability"],
            [paneMarksAction, KI18n.i18nc("@info", "Mark the selected text's starting row or the viewport's top row, name it and add a note. Positions can expire. A process-exit watch retains the pane on a matching result; it is not a per-command watch."), "workspace-tools.md#output-local-files-and-portability"],
            [outputWatchesAction, KI18n.i18nc("@info", "Watch literal or bounded regular-expression matches and terminal events. Regex watches can capture up to 64 sanitized matching lines per pane with review state and a jump back to local scrollback; capture may include commands or secrets and stays in memory. Save a named recipe or test a sample without arming it. Load and review a saved recipe, then arm once or repeat with a cooldown. Watches never execute commands; recipes never contain sampled output."), "workspace-tools.md#output-local-files-and-portability"],
            [sessionShareAction, KI18n.i18nc("@info","Share the current graphical viewport with up to eight separately invited peers. For remote guests, first establish an authenticated SSH forward. Retained history is opt-in. Independently grant draft suggestions, revoke guests or pause the stream; resume only after reviewing the viewport. No remote keyboard control."), "workspace-tools.md#secure-session-sharing"],
            [projectToolsAction, KI18n.i18nc("@info","Discover Git worktrees, project issues, tmux, Screen and Zellij sessions. In tmux Control Workspace, review the live layout and explicitly enable direct input for one pane; copy mode has separate controls. Choose the exact provider account, resource or container for cloud sessions and logs. Review signed sandboxed extensions and their one-time proposed actions. Native and web console availability depends on installed providers."), "workspace-tools.md#projects-consoles-extensions"],
            [teamTransferAction, KI18n.i18nc("@info","Review and encrypt presets, layouts, snippets and hosts for sharing. Synchronize eligible launch profiles continuously across devices through a folder or your HTTPS relay account; recover missing profiles and review conflicting edits. Remember credentials only through the native keychain. Local credentials, environment and profile deletion do not propagate."), "workspace-tools.md#continuous-encrypted-profile-synchronization"],
            [credentialVaultAction, KI18n.i18nc("@info", "Store a credential in the system keychain, or retrieve it for a reviewed private pane. No clipboard or plaintext fallback."), "workspace-tools.md#native-credentials-and-team-workflows"],
            [sshAgentAction, KI18n.i18nc("@info", "Inspect the existing SSH agent's public fingerprints, then explicitly add/remove a key or lock/unlock the shared agent in a private terminal. kwiNG does not store passphrases or key material."), "workspace-tools.md#native-credentials-and-team-workflows"],
            [managedTunnelAction, KI18n.i18nc("@info", "Manage a window-owned local, SOCKS or reverse SSH tunnel. Requires a trusted host and noninteractive authentication. Explicit start/stop, diagnostics and forwarding status; no shell command or persistent secret."), "workspace-tools.md#managed-tunnel-reconnection"],
            [sshAction, KI18n.i18nc("@info", "Choose a destination, terminal, SFTP, Mosh or local tunnel. The installed client owns authentication and verification. Discovered configuration aliases do not prove a server's identity."), "workspace-tools.md#connection-and-console-providers"],
            [consoleToolsAction, KI18n.i18nc("@info", "Discover tmux sessions or enter a name. Configure recognized serial devices on Linux, macOS or Windows with the installed client, or explicitly opt in to unencrypted Telnet. Install missing providers separately."), "workspace-tools.md#connection-and-console-providers"],
            [remoteFilesAction, KI18n.i18nc("@info", "Browse explicit SFTP hosts, preview and review UTF-8 text edits, and plan file or directory transfers. Pause or retry interrupted files with verified staging bytes. Unfinished transfers recover when you reconnect to the same endpoint; review them and explicitly start the queue. Final destinations are never silently overwritten."), "workspace-tools.md#integrated-remote-tools"],
            [localFilesAction, KI18n.i18nc("@info", "Browse the local machine, preview bounded UTF-8 files, copy paths, and open a new local shell in a folder. The inline editor checks whether the original changed before replacing it."), "workspace-tools.md#output-local-files-and-portability"],
            [remoteSystemAction, KI18n.i18nc("@info", "Request fixed read-only Linux memory, filesystem, load and uptime metrics via trusted noninteractive SSH. Optional remote-user process listing and 15-second refresh stop when closed."), "workspace-tools.md#integrated-remote-tools"],
            [localSystemAction, KI18n.i18nc("@info", "Read local memory, volume, load and process snapshots. Process details exclude command-line arguments and environments; these are not remote server metrics."), "workspace-tools.md#output-local-files-and-portability"],
            [workflowTransferAction, KI18n.i18nc("@info", "Export snippets, SSH bookmarks, serial profiles, watches or runbooks as local JSON. Review and select exact additions or replacements. Import does not run commands or arm rules."), "workspace-tools.md#portable-reviewed-workflows"],
            [paneHistoryAction, KI18n.i18nc("@info", "Search full retained history across every open window or one window. Use case, whole word, regex and a marked command range, then preview and open an exact numbered match. Recent mode samples a smaller snapshot. Private and alternate-screen panes are excluded."), "workspace-tools.md#search-and-pane-privacy"],
            [groupInputAction, KI18n.i18nc("@info", "Select eligible local idle shells for one-shot paste, reviewed command submission, or a separately confirmed live keyboard broadcast with pause, exclusions and emergency stop. Private, remote, read-only or busy panes are excluded."), "workspace-tools.md#search-and-pane-privacy"],
            [privatePaneAction, KI18n.i18nc("@info", "Private workspace panes are excluded from cross-pane tools, automated capture, saved layouts and crash checkpoints. The marker does not clear shell history, clipboard or already-saved recordings."), "workspace-tools.md#search-and-pane-privacy"],
            [toggleBackgroundOpacityAction, KI18n.i18nc("@info", "Temporarily make this pane opaque, then restore its launch preset or application opacity. This does not change saved settings."), "workspace-tools.md#output-local-files-and-portability"],
            [toggleRetroEffectAction, KI18n.i18nc("@info", "Temporarily toggle the built-in CRT scanline and soft-focus effect for this pane. A second toggle restores the preset choice; changing its preset also clears the temporary override. Custom Windows HLSL shaders are not supported."), "workspace-tools.md#output-local-files-and-portability"],
            [settingsAction, KI18n.i18nc("@info", "Use appearance, behavior, presets and keyboard settings to tailor the terminal. Search actual actions and configured shortcuts with Ctrl+Shift+P, and pin frequently used actions with Alt+P or the bookmark button. In Keyboard settings, inspect exact and prefix conflicts or likely terminal shortcuts before saving; external bindings may not be known."), "workspace-tools.md#keyboard-and-accessibility"]
        ];
        const helpDialog = workflowHelpDialog.load();
        helpDialog.topics = topics.map(item => ({
            title: item[0].text.replace(/&&/g, "\u0001").replace(/&/g, "").replace(/\u0001/g, "&"),
            details: item[1], action: item[0], keywords: root.actionKeywords(item[0]), available: item[0].enabled,
            reason: root.actionUnavailableReason(item[0]), documentationUrl: docsBase + item[2]
        }));
        helpDialog.open();
    }

    function dismissGettingStarted(): void {
        if (!root.appSettings.gettingStartedTourSeen) {
            root.appSettings.gettingStartedTourSeen = true;
            root.appSettings.save();
        }
    }

    function showGettingStarted(): void {
        (gettingStartedDialog.load()).open();
    }

    function showActionPicker(): void {
        const dialog = actionPickerLoader.load() as ActionPicker;
        const groups = [
            [KI18n.i18nc("@title:group", "Window and tabs"), [newWindowAction, quickTerminalAction, newTabAction, duplicateTabAction, closeTabAction,
                closeOtherTabsAction, closeTabsAfterAction,
                renameTabAction, organizeTabsAction, nextTabAction, previousTabAction, lastUsedTabAction, workspacesAction,
                previousWorkspaceAction, moveTabLeftAction, moveTabRightAction, detachTabAction,
                tabModePreviousAction, tabModeNextAction, tabModeMoveLeftAction, tabModeMoveRightAction,
                tabModeNewAction, tabModeCloseAction, tabModeRenameAction, searchTabsAction, searchPanesAction, fullscreenAction, alwaysOnTopAction,
                autoHideTabBarAction, focusModeAction]],
            [KI18n.i18nc("@title:group", "Panes"), [paneActions.splitRight, paneActions.splitBelow,
                paneActions.splitAutomatically, paneActions.duplicate, paneActions.close, paneActions.maximize, paneActions.equalize,
                paneActions.undoLayout, paneActions.redoLayout,
                paneActions.stack,
                paneActions.floatPane, paneActions.toggleFloatingPanes, paneActions.pinFloatingPane,
                paneActions.moveFloatingLeft, paneActions.moveFloatingRight, paneActions.moveFloatingUp, paneActions.moveFloatingDown,
                paneActions.resizeFloatingLeft, paneActions.resizeFloatingRight, paneActions.resizeFloatingUp, paneActions.resizeFloatingDown,
                paneActions.arrangeColumns, paneActions.arrangeRows, paneActions.arrangeGrid,
                paneActions.arrangeMainLeft, paneActions.arrangeMainTop,
                paneActions.detach, paneActions.moveToTab, paneActions.next, paneActions.previous,
                paneActions.focusLeft, paneActions.focusRight, paneActions.focusUp, paneActions.focusDown,
                paneActions.focusDivider, paneActions.resizeLeft, paneActions.resizeRight,
                paneActions.resizeUp, paneActions.resizeDown, paneModeFocusLeftAction, paneModeFocusRightAction,
                paneModeFocusUpAction, paneModeFocusDownAction, paneModeResizeLeftAction, paneModeResizeRightAction,
                paneModeResizeUpAction, paneModeResizeDownAction, paneModeSplitRightAction, paneModeSplitBelowAction,
                paneModeMaximizeAction, paneModeCloseAction]],
            [KI18n.i18nc("@title:group", "Keyboard Modes"), customKeyboardModeActions.actions.concat([enterPaneModeAction, enterTabModeAction, exitKeyboardModeAction])],
            [KI18n.i18nc("@title:group", "Terminal"), [copyAction, copyWithStylesAction, copyWithControlSequencesAction, renderSelectionNativelyAction, inlineDocumentAction, terminalDownloadsAction, pasteAction, pasteSlowAction, advancedPasteAction, pasteEscapeSpecialAction, pasteFileBase64Action,
                pasteFasterAction, pasteSlowerAction, pasteSlowFasterAction, pasteSlowSlowerAction, cancelSlowPasteAction, pasteSelectionAction, pasteHistoryAction,
                selectAllAction, selectionModeAction, readOnlyAction, findAction, findNextAction,
                findPreviousAction, zoomInAction, zoomOutAction, resetZoomAction, saveOutputAction, saveSelectedOutputAction, saveRedactedOutputAction, printSelectionAction,
                toggleBackgroundOpacityAction, toggleRetroEffectAction,
                clearHistoryAction, resetTerminalAction, previousPromptAction, nextPromptAction,
                copyCommandOutputAction, openDirectoryAction, openLinkChooserAction, quickSelectAction, quickSelectWordsAction, monitorActivityAction,
                monitorSilenceAction, sessionDetailsAction, draftAction, runMacrosAction, sshAction, sshAgentAction, credentialVaultAction, managedTunnelAction, paneHistoryAction, privatePaneAction, activityOnceAction, silenceOnceAction, groupInputAction, consoleToolsAction, recordingsAction, commandTimelineAction, attentionHistoryAction, paneMarksAction, localFilesAction, remoteFilesAction, outputWatchesAction, workflowTransferAction, teamTransferAction, projectToolsAction, sessionShareAction, localSystemAction, remoteSystemAction]],
            [KI18n.i18nc("@title:group", "Presets"), presetActions.actions],
            [KI18n.i18nc("@title:group", "Application"), [settingsAction, notificationsAction,
                gettingStartedAction, workflowHelpAction, aboutAction, reportBugAction, applicationQuitAction]]
        ];
        const entries = [];
        for (const group of groups) {
            for (const action of group[1]) {
                if (!action.visible)
                    continue;
                entries.push({
                    action: action,
                    pinId: action.paletteId ?? action.objectName ?? "",
                    label: action.text.replace(/&&/g, "\u0001").replace(/&/g, "").replace(/\u0001/g, "&"),
                    description: [group[0], action.shortcut ? String(action.shortcut) : "",
                        action.checkable && action.checked ? KI18n.i18nc("@info:status", "On") : "",
                        root.actionUnavailableReason(action),
                        recentPaletteActions.includes(action) ? KI18n.i18nc("@info:status", "Recent") : ""].filter(value => value).join(" · "),
                    shortcut: action.shortcut ? String(action.shortcut) : "",
                    keywords: root.actionKeywords(action),
                    available: action.enabled
                });
            }
        }
        // Named entries are reviewed recipes, never command dispatchers.
        if (runMacrosAction.enabled) {
            for (const recipe of root.sessionModel.macroRecipes()) {
                entries.push({
                    action: null, macroName: recipe.name, macroRevision: recipe.revision,
                    pinId: recipe.paletteId, label: recipe.name,
                    description: KI18n.i18nc("@info","Runbook · %1 steps · Review before running",recipe.steps.length),
                    shortcut: "", keywords: KI18n.i18nc("@info","macro runbook workflow recipe recovery"), available: true
                });
            }
        }
        dialog.entries = entries;
        dialog.open();
    }

    function showPanePicker(): void {
        const dialog = panePickerLoader.load() as PanePicker;
        dialog.entries = root.sessionModel.paneEntries();
        dialog.open();
    }

    function initialWindowSize(): size {
        terminalToolBar.contentItem.ensurePolished();
        const terminalSize = workspace.activePane.sizeForGrid(root.appSettings.windowColumns, root.appSettings.windowRows);
        return Qt.size(terminalSize.width + (root.tabsOnLeft && root.tabBarVisible ? sideTabRail.width : 0),
                       terminalSize.height + terminalToolBar.height);
    }

    function focusTerminal(): void {
        if (root.terminalActionsEnabled)
            workspace.focusCurrentPane();
    }

    function showPaneLayoutTemplates(targetTab = root.currentTab): void {
        const dialog = paneLayoutTemplatesLoader.load() as Controls.Dialog;
        dialog.targetTab = targetTab;
        dialog.open();
    }

    function applySavedPaneLayoutTemplate(entry): void {
        if (root.currentTab && root.currentTab.applyPaneLayoutTemplate(JSON.stringify(entry.layout)))
            root.focusTerminal();
    }

    function showFind(): void {
        if (workspace.activeContent) {
            workspace.activeContent.searchVisible = true;
            findBar.focusSearch();
        }
    }

    function hideFind(): void {
        if (workspace.activeContent)
            workspace.activeContent.searchVisible = false;

        findBar.cancelPendingSearch();
        if (terminal)
            terminal.clearSearch();
        focusTerminal();
    }

    function switchTab(offset: int): void {
        if (root.sessionModel.count > 0) {
            root.sessionModel.currentIndex = (root.sessionModel.currentIndex + offset + root.sessionModel.count) % root.sessionModel.count;
            root.focusTerminal();
        }
    }

    onClosing: event => {
        event.accepted = false;
        root.sessionModel.closeAll();
    }

    Connections {
        target: root.sessionModel

        function onRowsAboutToBeRemoved(parent: var, first: int, last: int): void {
            if (last - first + 1 === root.sessionModel.count) {
                // Hide before removing the terminal's content from the scene.
                root.hide();
            }
        }

        function onCurrentSessionChanged(): void {
            if (root.sessionModel.currentSession?.privatePane)
                root.clearClipboardHistory(true);
            const pasteDialog = pasteLoader.dialog as PasteDialog;
            if (pasteDialog?.visible && pasteDialog.targetSession !== root.sessionModel.currentSession) {
                pasteDialog.reject();
            }
            const advancedPasteDialog = advancedPasteLoader.dialog as AdvancedPasteDialog;
            if (advancedPasteDialog?.visible && advancedPasteDialog.targetSession !== root.sessionModel.currentSession) {
                advancedPasteDialog.reject();
            }
            const quickSelectDialog = quickSelectLoader.dialog as QuickSelectDialog;
            if (quickSelectDialog?.visible && quickSelectDialog.targetSession !== root.sessionModel.currentSession) {
                quickSelectDialog.reject();
            }
            const historyDialog = clipboardHistoryLoader.dialog as ClipboardHistoryDialog;
            if (historyDialog?.visible && historyDialog.targetSession !== root.sessionModel.currentSession) {
                historyDialog.reject();
            }
        }

        function onCloseConfirmationRequested(requestId: double, scope: int, title: string, confirmsMultipleTabs: bool): void {
            pasteLoader.reject();
            advancedPasteLoader.reject();
            renameLoader.reject();
            chooserLoader.reject();
            quickSelectLoader.reject();

            const closeDialog = closeLoader.load() as CloseDialog;
            closeDialog.requestId = requestId;
            closeDialog.scope = scope;
            closeDialog.sessionTitle = title;
            closeDialog.confirmsMultipleTabs = confirmsMultipleTabs;
            closeDialog.open();
        }

        function onCloseConfirmationCancelled(requestId: double): void {
            const closeDialog = closeLoader.dialog as CloseDialog;
            if (closeDialog?.requestId === requestId) {
                closeDialog.requestId = 0;
                closeDialog.close();
            }
        }
    }

    Connections {
        target: root.currentSession

        function onPrivatePaneChanged(): void {
            if (root.currentSession?.privatePane)
                root.clearClipboardHistory(true);
        }
    }

    Connections {
        target: root.slowPasteSession

        function onSlowPasteFinished(completed: bool): void {
            root.showPassiveNotification(completed
                ? KI18n.i18nc("@info", "Slow paste completed.")
                : KI18n.i18nc("@info", "Slow paste stopped."));
        }
    }

    Connections {
        target: root.terminal

        function onClipboardTextCopied(text: string): void {
            root.rememberClipboardHistory(text);
        }

        function onPasteAccepted(text: string): void {
            root.rememberClipboardHistory(text);
        }

    }

    Kirigami.Action {
        id: newWindowAction

        objectName: "newWindowAction"
        AC.ActionCollection.collection: "io.github.snapetech_org.kwing.tabs"
        AC.ActionCollection.action: "new_window"
        enabled: root.terminalActionsEnabled

        onTriggered: root.sessionModel.newWindow()
    }

    Kirigami.Action {
        id: newTabAction

        objectName: "newTabAction"
        AC.ActionCollection.collection: "io.github.snapetech_org.kwing.tabs"
        AC.ActionCollection.action: "new_tab"
        enabled: root.terminalActionsEnabled

        onTriggered: {
            root.sessionModel.newTab();
            root.focusTerminal();
        }
    }

    Kirigami.Action {
        id: duplicateTabAction

        objectName: "duplicateTabAction"
        AC.ActionCollection.collection: "io.github.snapetech_org.kwing.tabs"
        AC.ActionCollection.action: "duplicate_tab"
        enabled: root.terminalActionsEnabled && !!root.currentSession && !root.currentSession.privatePane

        onTriggered: {
            root.sessionModel.newTab();
            root.focusTerminal();
        }
    }

    Kirigami.Action {
        id: closeTabAction

        objectName: "closeTabAction"
        AC.ActionCollection.collection: "io.github.snapetech_org.kwing.tabs"
        AC.ActionCollection.action: "close_tab"
        enabled: root.terminalActionsEnabled && root.sessionModel.count > 0 && !root.sessionModel.currentTab?.pinned

        onTriggered: root.sessionModel.closeTab(root.sessionModel.currentIndex)
    }

    Kirigami.Action {
        id: closeOtherTabsAction
        objectName: "closeOtherTabsAction"
        AC.ActionCollection.collection: "io.github.snapetech_org.kwing.tabs"
        AC.ActionCollection.action: "close_other_tabs"
        enabled: root.terminalActionsEnabled && root.hasOtherClosableTabs()
        onTriggered: root.sessionModel.closeOtherTabs()
    }

    Kirigami.Action {
        id: closeTabsAfterAction
        objectName: "closeTabsAfterAction"
        AC.ActionCollection.collection: "io.github.snapetech_org.kwing.tabs"
        AC.ActionCollection.action: "close_tabs_after"
        enabled: root.terminalActionsEnabled && root.hasClosableTabsAfterCurrent()
        onTriggered: root.sessionModel.closeTabsAfter()
    }

    Kirigami.Action {
        id: enterPaneModeAction
        objectName: "enterPaneModeAction"
        AC.ActionCollection.collection: "io.github.snapetech_org.kwing.keyboard_modes"
        AC.ActionCollection.action: "enter_pane_mode"
        enabled: root.terminalActionsEnabled
        onTriggered: root.enterKeyboardMode("pane")
    }

    Kirigami.Action {
        id: enterTabModeAction
        objectName: "enterTabModeAction"
        AC.ActionCollection.collection: "io.github.snapetech_org.kwing.keyboard_modes"
        AC.ActionCollection.action: "enter_tab_mode"
        enabled: root.terminalActionsEnabled
        onTriggered: root.enterKeyboardMode("tab")
    }

    Kirigami.Action {
        id: exitKeyboardModeAction
        objectName: "exitKeyboardModeAction"
        AC.ActionCollection.collection: "io.github.snapetech_org.kwing.keyboard_modes"
        AC.ActionCollection.action: "exit_keyboard_mode"
        enabled: root.terminalActionsEnabled && root.activeKeyboardMode.length > 0
        onTriggered: root.leaveKeyboardMode()
    }

    Kirigami.Action {
        id: paneModeFocusLeftAction
        objectName: "paneModeFocusLeftAction"
        AC.ActionCollection.collection: "io.github.snapetech_org.kwing.keyboard_modes.panes"
        AC.ActionCollection.action: "pane_focus_left"
        enabled: root.terminalActionsEnabled && root.activeKeyboardMode === "pane" && paneActions.focusLeft.enabled
        onTriggered: { root.leaveKeyboardMode(); paneActions.focusLeft.trigger(); }
    }
    Kirigami.Action {
        id: paneModeFocusRightAction
        objectName: "paneModeFocusRightAction"
        AC.ActionCollection.collection: "io.github.snapetech_org.kwing.keyboard_modes.panes"
        AC.ActionCollection.action: "pane_focus_right"
        enabled: root.terminalActionsEnabled && root.activeKeyboardMode === "pane" && paneActions.focusRight.enabled
        onTriggered: { root.leaveKeyboardMode(); paneActions.focusRight.trigger(); }
    }
    Kirigami.Action {
        id: paneModeFocusUpAction
        objectName: "paneModeFocusUpAction"
        AC.ActionCollection.collection: "io.github.snapetech_org.kwing.keyboard_modes.panes"
        AC.ActionCollection.action: "pane_focus_up"
        enabled: root.terminalActionsEnabled && root.activeKeyboardMode === "pane" && paneActions.focusUp.enabled
        onTriggered: { root.leaveKeyboardMode(); paneActions.focusUp.trigger(); }
    }
    Kirigami.Action {
        id: paneModeFocusDownAction
        objectName: "paneModeFocusDownAction"
        AC.ActionCollection.collection: "io.github.snapetech_org.kwing.keyboard_modes.panes"
        AC.ActionCollection.action: "pane_focus_down"
        enabled: root.terminalActionsEnabled && root.activeKeyboardMode === "pane" && paneActions.focusDown.enabled
        onTriggered: { root.leaveKeyboardMode(); paneActions.focusDown.trigger(); }
    }
    Kirigami.Action {
        id: paneModeResizeLeftAction
        objectName: "paneModeResizeLeftAction"
        AC.ActionCollection.collection: "io.github.snapetech_org.kwing.keyboard_modes.panes"
        AC.ActionCollection.action: "pane_resize_left"
        enabled: root.terminalActionsEnabled && root.activeKeyboardMode === "pane" && paneActions.resizeLeft.enabled
        onTriggered: { root.leaveKeyboardMode(); paneActions.resizeLeft.trigger(); }
    }
    Kirigami.Action {
        id: paneModeResizeRightAction
        objectName: "paneModeResizeRightAction"
        AC.ActionCollection.collection: "io.github.snapetech_org.kwing.keyboard_modes.panes"
        AC.ActionCollection.action: "pane_resize_right"
        enabled: root.terminalActionsEnabled && root.activeKeyboardMode === "pane" && paneActions.resizeRight.enabled
        onTriggered: { root.leaveKeyboardMode(); paneActions.resizeRight.trigger(); }
    }
    Kirigami.Action {
        id: paneModeResizeUpAction
        objectName: "paneModeResizeUpAction"
        AC.ActionCollection.collection: "io.github.snapetech_org.kwing.keyboard_modes.panes"
        AC.ActionCollection.action: "pane_resize_up"
        enabled: root.terminalActionsEnabled && root.activeKeyboardMode === "pane" && paneActions.resizeUp.enabled
        onTriggered: { root.leaveKeyboardMode(); paneActions.resizeUp.trigger(); }
    }
    Kirigami.Action {
        id: paneModeResizeDownAction
        objectName: "paneModeResizeDownAction"
        AC.ActionCollection.collection: "io.github.snapetech_org.kwing.keyboard_modes.panes"
        AC.ActionCollection.action: "pane_resize_down"
        enabled: root.terminalActionsEnabled && root.activeKeyboardMode === "pane" && paneActions.resizeDown.enabled
        onTriggered: { root.leaveKeyboardMode(); paneActions.resizeDown.trigger(); }
    }
    Kirigami.Action {
        id: paneModeSplitRightAction
        objectName: "paneModeSplitRightAction"
        AC.ActionCollection.collection: "io.github.snapetech_org.kwing.keyboard_modes.panes"
        AC.ActionCollection.action: "pane_split_right"
        enabled: root.terminalActionsEnabled && root.activeKeyboardMode === "pane" && paneActions.splitRight.enabled
        onTriggered: { root.leaveKeyboardMode(); paneActions.splitRight.trigger(); }
    }
    Kirigami.Action {
        id: paneModeSplitBelowAction
        objectName: "paneModeSplitBelowAction"
        AC.ActionCollection.collection: "io.github.snapetech_org.kwing.keyboard_modes.panes"
        AC.ActionCollection.action: "pane_split_below"
        enabled: root.terminalActionsEnabled && root.activeKeyboardMode === "pane" && paneActions.splitBelow.enabled
        onTriggered: { root.leaveKeyboardMode(); paneActions.splitBelow.trigger(); }
    }
    Kirigami.Action {
        id: paneModeMaximizeAction
        objectName: "paneModeMaximizeAction"
        AC.ActionCollection.collection: "io.github.snapetech_org.kwing.keyboard_modes.panes"
        AC.ActionCollection.action: "pane_maximize"
        enabled: root.terminalActionsEnabled && root.activeKeyboardMode === "pane" && paneActions.maximize.enabled
        onTriggered: { root.leaveKeyboardMode(); paneActions.maximize.trigger(); }
    }
    Kirigami.Action {
        id: paneModeCloseAction
        objectName: "paneModeCloseAction"
        AC.ActionCollection.collection: "io.github.snapetech_org.kwing.keyboard_modes.panes"
        AC.ActionCollection.action: "pane_close"
        enabled: root.terminalActionsEnabled && root.activeKeyboardMode === "pane" && paneActions.close.enabled
        onTriggered: { root.leaveKeyboardMode(); paneActions.close.trigger(); }
    }

    Kirigami.Action {
        id: tabModePreviousAction
        objectName: "tabModePreviousAction"
        AC.ActionCollection.collection: "io.github.snapetech_org.kwing.keyboard_modes.tabs"
        AC.ActionCollection.action: "tab_previous"
        enabled: root.terminalActionsEnabled && root.activeKeyboardMode === "tab" && previousTabAction.enabled
        onTriggered: { root.leaveKeyboardMode(); previousTabAction.trigger(); }
    }
    Kirigami.Action {
        id: tabModeNextAction
        objectName: "tabModeNextAction"
        AC.ActionCollection.collection: "io.github.snapetech_org.kwing.keyboard_modes.tabs"
        AC.ActionCollection.action: "tab_next"
        enabled: root.terminalActionsEnabled && root.activeKeyboardMode === "tab" && nextTabAction.enabled
        onTriggered: { root.leaveKeyboardMode(); nextTabAction.trigger(); }
    }
    Kirigami.Action {
        id: tabModeMoveLeftAction
        objectName: "tabModeMoveLeftAction"
        AC.ActionCollection.collection: "io.github.snapetech_org.kwing.keyboard_modes.tabs"
        AC.ActionCollection.action: "tab_move_left"
        enabled: root.terminalActionsEnabled && root.activeKeyboardMode === "tab" && moveTabLeftAction.enabled
        onTriggered: { root.leaveKeyboardMode(); moveTabLeftAction.trigger(); }
    }
    Kirigami.Action {
        id: tabModeMoveRightAction
        objectName: "tabModeMoveRightAction"
        AC.ActionCollection.collection: "io.github.snapetech_org.kwing.keyboard_modes.tabs"
        AC.ActionCollection.action: "tab_move_right"
        enabled: root.terminalActionsEnabled && root.activeKeyboardMode === "tab" && moveTabRightAction.enabled
        onTriggered: { root.leaveKeyboardMode(); moveTabRightAction.trigger(); }
    }
    Kirigami.Action {
        id: tabModeNewAction
        objectName: "tabModeNewAction"
        AC.ActionCollection.collection: "io.github.snapetech_org.kwing.keyboard_modes.tabs"
        AC.ActionCollection.action: "tab_new"
        enabled: root.terminalActionsEnabled && root.activeKeyboardMode === "tab" && newTabAction.enabled
        onTriggered: { root.leaveKeyboardMode(); newTabAction.trigger(); }
    }
    Kirigami.Action {
        id: tabModeCloseAction
        objectName: "tabModeCloseAction"
        AC.ActionCollection.collection: "io.github.snapetech_org.kwing.keyboard_modes.tabs"
        AC.ActionCollection.action: "tab_close"
        enabled: root.terminalActionsEnabled && root.activeKeyboardMode === "tab" && closeTabAction.enabled
        onTriggered: { root.leaveKeyboardMode(); closeTabAction.trigger(); }
    }
    Kirigami.Action {
        id: tabModeRenameAction
        objectName: "tabModeRenameAction"
        AC.ActionCollection.collection: "io.github.snapetech_org.kwing.keyboard_modes.tabs"
        AC.ActionCollection.action: "tab_rename"
        enabled: root.terminalActionsEnabled && root.activeKeyboardMode === "tab" && renameTabAction.enabled
        onTriggered: { root.leaveKeyboardMode(); renameTabAction.trigger(); }
    }

    Kirigami.Action {
        id: quickTerminalAction
        objectName: "quickTerminalAction"
        text: root.quickTerminalWindow ? KI18n.i18nc("@action:inmenu", "Minimize Quick Terminal") : KI18n.i18nc("@action:inmenu", "Summon Quick Terminal")
        icon.name: "utilities-terminal"
        enabled: root.terminalActionsEnabled
        onTriggered: {
            if (root.quickTerminalWindow) root.windowManager.minimizeQuickTerminal();
            else root.windowManager.summonQuickTerminal();
        }
    }

    Kirigami.Action {
        id: organizeTabsAction
        objectName: "organizeTabsAction"
        text: KI18n.i18nc("@action:inmenu", "Organize Tabs…")
        icon.name: "view-list-details"
        enabled: root.terminalActionsEnabled
        onTriggered: {
            const organizer = tabOrganizer.load();
            organizer.targetTab = root.sessionModel.currentTab;
            organizer.open();
        }
    }

    DialogLoader {
        id: tabOrganizer
        source: Qt.resolvedUrl("TabOrganizer.qml")
        initialProperties: ({
            parent: Controls.Overlay.overlay,
            sessionModel: root.sessionModel,
        })
        returnFocusOnClose: true
    }

    PaneActions {
        id: paneActions

        sessionModel: root.sessionModel
        windowManager: root.windowManager
        currentPane: workspace.activePane
        enabled: root.terminalActionsEnabled

        onFocusRequested: root.focusTerminal()
        onFocusDividerRequested: workspace.focusDividerForCurrentPane()
        onSaveLayoutTemplateRequested: root.showPaneLayoutTemplates()
    }

    Kirigami.Action {
        id: renameTabAction

        objectName: "renameTabAction"
        AC.ActionCollection.collection: "io.github.snapetech_org.kwing.tabs"
        AC.ActionCollection.action: "rename_tab"
        enabled: root.terminalActionsEnabled && root.currentSession

        onTriggered: root.showRename(root.sessionModel.currentTab)
    }

    Kirigami.Action {
        id: nextTabAction

        objectName: "nextTabAction"
        AC.ActionCollection.collection: "io.github.snapetech_org.kwing.tabs"
        AC.ActionCollection.action: "next_tab"
        enabled: root.terminalActionsEnabled && root.sessionModel.count > 1

        onTriggered: root.switchTab(1)
    }

    Kirigami.Action {
        id: previousTabAction

        objectName: "previousTabAction"
        AC.ActionCollection.collection: "io.github.snapetech_org.kwing.tabs"
        AC.ActionCollection.action: "previous_tab"
        enabled: root.terminalActionsEnabled && root.sessionModel.count > 1

        onTriggered: root.switchTab(-1)
    }

    Kirigami.Action {
        id: lastUsedTabAction

        objectName: "lastUsedTabAction"
        AC.ActionCollection.collection: "io.github.snapetech_org.kwing.tabs"
        AC.ActionCollection.action: "last_used_tab"
        enabled: root.terminalActionsEnabled && root.sessionModel.count > 1

        onTriggered: {
            root.sessionModel.activateLastUsed();
            root.focusTerminal();
        }
    }

    Kirigami.Action {
        id: lastUsedTabReverseAction

        objectName: "lastUsedTabReverseAction"
        AC.ActionCollection.collection: "io.github.snapetech_org.kwing.tabs"
        AC.ActionCollection.action: "last_used_tab_reverse"
        enabled: root.terminalActionsEnabled && root.sessionModel.count > 1

        onTriggered: {
            root.sessionModel.activateLastUsed(true);
            root.focusTerminal();
        }
    }

    Kirigami.Action {
        id: moveTabLeftAction

        objectName: "moveTabLeftAction"
        AC.ActionCollection.collection: "io.github.snapetech_org.kwing.tabs"
        AC.ActionCollection.action: "move_tab_left"
        enabled: root.terminalActionsEnabled && root.sessionModel.currentIndex > 0

        onTriggered: root.sessionModel.moveTab(root.sessionModel.currentIndex, root.sessionModel.currentIndex - 1)
    }

    Kirigami.Action {
        id: moveTabRightAction

        objectName: "moveTabRightAction"
        AC.ActionCollection.collection: "io.github.snapetech_org.kwing.tabs"
        AC.ActionCollection.action: "move_tab_right"
        enabled: root.terminalActionsEnabled && root.sessionModel.currentIndex < root.sessionModel.count - 1

        onTriggered: root.sessionModel.moveTab(root.sessionModel.currentIndex, root.sessionModel.currentIndex + 1)
    }

    Kirigami.Action {
        id: detachTabAction

        objectName: "detachTabAction"
        AC.ActionCollection.collection: "io.github.snapetech_org.kwing.tabs"
        AC.ActionCollection.action: "detach_tab"
        enabled: root.terminalActionsEnabled && root.sessionModel.count > 1

        onTriggered: root.sessionModel.detachTab(root.sessionModel.currentIndex)
    }

    Kirigami.Action {
        id: searchTabsAction

        objectName: "searchTabsAction"
        AC.ActionCollection.collection: "io.github.snapetech_org.kwing.tabs"
        AC.ActionCollection.action: "search_tabs"
        enabled: root.terminalActionsEnabled

        onTriggered: root.showChooser(false)
    }

    Kirigami.Action {
        id: actionPickerAction
        objectName: "actionPickerAction"
        AC.ActionCollection.collection: "io.github.snapetech_org.kwing.tabs"
        AC.ActionCollection.action: "action_picker"
        enabled: root.terminalActionsEnabled
        onTriggered: root.showActionPicker()
    }

    Kirigami.Action {
        id: searchPanesAction
        objectName: "searchPanesAction"
        AC.ActionCollection.collection: "io.github.snapetech_org.kwing.tabs"
        AC.ActionCollection.action: "search_panes"
        enabled: root.terminalActionsEnabled
        onTriggered: root.showPanePicker()
    }

    Kirigami.Action {
        id: localSystemAction
        objectName: "localSystemAction"
        AC.ActionCollection.collection: "io.github.snapetech_org.kwing.terminal"
        AC.ActionCollection.action: "local_system"
        enabled: root.terminalActionsEnabled
        onTriggered: localSystemDialog.load().open()
    }

    DialogLoader {
        id: localSystemDialog
        source: Qt.resolvedUrl("LocalSystemDialog.qml")
        initialProperties: ({
            parent: Controls.Overlay.overlay,
            sessionModel: root.sessionModel,
        })
        returnFocusOnClose: true
    }

    Kirigami.Action {
        id: workflowTransferAction
        objectName: "workflowTransferAction"
        AC.ActionCollection.collection: "io.github.snapetech_org.kwing.terminal"
        AC.ActionCollection.action: "workflow_transfer"
        enabled: root.terminalActionsEnabled
        onTriggered: workflowTransferDialog.load().open()
    }

    DialogLoader {
        id: workflowTransferDialog
        source: Qt.resolvedUrl("WorkflowTransferDialog.qml")
        initialProperties: ({
            parent: Controls.Overlay.overlay,
            sessionModel: root.sessionModel,
        })
        returnFocusOnClose: true
    }

    Kirigami.Action {
        id: outputWatchesAction
        objectName: "outputWatchesAction"
        AC.ActionCollection.collection: "io.github.snapetech_org.kwing.terminal"
        AC.ActionCollection.action: "output_watches"
        enabled: root.terminalActionsEnabled && !!root.currentSession && !root.currentSession.privatePane
        onTriggered: outputWatchesDialog.load().open()
    }

    DialogLoader {
        id: outputWatchesDialog
        source: Qt.resolvedUrl("OutputWatchesDialog.qml")
        initialProperties: ({
            parent: Controls.Overlay.overlay,
            session: root.currentSession,
        })
        beforeOpen: function(loaded) {
            loaded.session = root.currentSession;
        }
        returnFocusOnClose: true
    }

    Kirigami.Action {
        id: localFilesAction
        objectName: "localFilesAction"
        AC.ActionCollection.collection: "io.github.snapetech_org.kwing.terminal"
        AC.ActionCollection.action: "local_files"
        enabled: root.terminalActionsEnabled
        onTriggered: localFilesDialog.load().open()
    }

    DialogLoader {
        id: localFilesDialog
        source: Qt.resolvedUrl("LocalFilesDialog.qml")
        initialProperties: ({
            parent: Controls.Overlay.overlay,
            sessionModel: root.sessionModel,
        })
        returnFocusOnClose: true
    }

    Kirigami.Action {
        id: paneMarksAction
        objectName: "paneMarksAction"
        AC.ActionCollection.collection: "io.github.snapetech_org.kwing.terminal"
        AC.ActionCollection.action: "pane_marks"
        enabled: root.terminalActionsEnabled && !!root.currentSession && !root.currentSession.privatePane
        onTriggered: marksDialog.load().open()
    }

    DialogLoader {
        id: marksDialog
        source: Qt.resolvedUrl("PaneMarksDialog.qml")
        initialProperties: ({
            parent: Controls.Overlay.overlay,
            session: root.currentSession,
        })
        beforeOpen: function(loaded) {
            loaded.session = root.currentSession;
        }
        returnFocusOnClose: true
    }

    Kirigami.Action {
        id: recordingsAction
        objectName: "recordingsAction"
        AC.ActionCollection.collection: "io.github.snapetech_org.kwing.terminal"
        AC.ActionCollection.action: "recordings"
        enabled: root.terminalActionsEnabled
        onTriggered: recordingDialog.load().open()
    }

    DialogLoader {
        id: recordingDialog
        source: Qt.resolvedUrl("RecordingDialog.qml")
        initialProperties: ({
            parent: Controls.Overlay.overlay,
            session: root.currentSession,
        })
        beforeOpen: function(loaded) {
            loaded.session = root.currentSession;
        }
        returnFocusOnClose: true
    }

    Kirigami.Action {
        id: groupInputAction
        objectName: "groupInputAction"
        AC.ActionCollection.collection: "io.github.snapetech_org.kwing.panes"
        AC.ActionCollection.action: "group_input"
        enabled: root.terminalActionsEnabled && !!root.currentSession
        onTriggered: groupInputDialog.load().open()
    }

    DialogLoader {
        id: groupInputDialog
        source: Qt.resolvedUrl("GroupInputDialog.qml")
        initialProperties: ({
            parent: Controls.Overlay.overlay,
            sessionModel: root.sessionModel,
        })
        returnFocusOnClose: true
    }

    Kirigami.Action {
        id: paneHistoryAction
        objectName: "paneHistoryAction"
        AC.ActionCollection.collection: "io.github.snapetech_org.kwing.terminal"
        AC.ActionCollection.action: "pane_history_search"
        enabled: root.terminalActionsEnabled
        onTriggered: {
            const historyDialog = paneHistoryDialog.load();
            historyDialog.initialQuery = "";
            historyDialog.open();
        }
    }

    Kirigami.Action {
        id: privatePaneAction
        objectName: "privatePaneAction"
        AC.ActionCollection.collection: "io.github.snapetech_org.kwing.terminal"
        AC.ActionCollection.action: "private_pane"
        enabled: root.terminalActionsEnabled && !!root.currentSession
        checkable: true
        checked: root.currentSession?.privatePane ?? false
        onTriggered: {
            root.currentSession.privatePane = !root.currentSession.privatePane;
            if (root.currentSession.privatePane) {
                root.clearClipboardHistory(true);
                root.showPassiveNotification(KI18n.i18nc("@info", "This pane is excluded from workspace output search, saved layouts and crash checkpoints."));
            }
        }
    }

    Kirigami.Action {
        id: activityOnceAction
        AC.ActionCollection.collection: "io.github.snapetech_org.kwing.terminal"
        AC.ActionCollection.action: "activity_once"
        enabled: root.terminalActionsEnabled && !!root.currentSession && root.currentSession.active && !root.currentSession.finished
        checkable: true
        checked: root.currentSession?.activityOnce ?? false
        onTriggered: root.currentSession.activityOnce = !root.currentSession.activityOnce
    }

    Kirigami.Action {
        id: silenceOnceAction
        AC.ActionCollection.collection: "io.github.snapetech_org.kwing.terminal"
        AC.ActionCollection.action: "silence_once"
        enabled: root.terminalActionsEnabled && !!root.currentSession && root.currentSession.active && !root.currentSession.finished
        checkable: true
        checked: root.currentSession?.silenceOnce ?? false
        onTriggered: root.currentSession.silenceOnce = !root.currentSession.silenceOnce
    }

    DialogLoader {
        id: paneHistoryDialog
        source: Qt.resolvedUrl("PaneHistorySearch.qml")
        initialProperties: ({
            parent: Controls.Overlay.overlay,
            sessionModel: root.sessionModel,
            windowManager: root.windowManager,
        })
        returnFocusOnClose: true
        Connections {
            target: paneHistoryDialog.item
            ignoreUnknownSignals: true

            function onPaneChosen(paneId, query, nativeMatch): void {
                if (nativeMatch) {
                    Qt.callLater(() => root.windowManager.focusHistorySession(paneId));
                    return;
                }
                if (root.sessionModel.activatePaneId(paneId)) {
                    Qt.callLater(() => {
                        if (workspace.activeContent && root.sessionModel.currentPaneId() === paneId) {
                            workspace.activeContent.searchText = query;
                            root.showFind();
                            root.search(true);
                        }
                    });
                }
            }
        }
    }

    Kirigami.Action {
        id: draftAction
        objectName: "draftAction"
        AC.ActionCollection.collection: "io.github.snapetech_org.kwing.terminal"
        AC.ActionCollection.action: "command_draft"
        enabled: root.terminalActionsEnabled && !!root.currentSession
        onTriggered: draftDialog.load().open()
    }

    Kirigami.Action {
        id: runMacrosAction
        objectName: "runMacrosAction"
        AC.ActionCollection.collection: "io.github.snapetech_org.kwing.terminal"
        AC.ActionCollection.action: "run_macros"
        enabled: root.terminalActionsEnabled && !!root.currentSession && !root.currentSession.privatePane && !root.currentSession.alternateScreen
        onTriggered: (draftDialog.load()).openExecution()
    }

    Kirigami.Action {
        id: workspacesAction
        objectName: "workspacesAction"
        AC.ActionCollection.collection: "io.github.snapetech_org.kwing.tabs"
        AC.ActionCollection.action: "workspaces"
        enabled: root.terminalActionsEnabled
        onTriggered: (workspacesDialog.load()).openWorkspace("")
    }

    Kirigami.Action {
        id: previousWorkspaceAction
        objectName: "previousWorkspaceAction"
        AC.ActionCollection.collection: "io.github.snapetech_org.kwing.tabs"
        AC.ActionCollection.action: "previous_workspace"
        enabled: root.terminalActionsEnabled
        onTriggered: root.windowManager.switchPreviousWorkspace()
    }

    DialogLoader {
        id: workspacesDialog
        source: Qt.resolvedUrl("WorkspacesDialog.qml")
        initialProperties: ({
            parent: Controls.Overlay.overlay,
            sessionModel: root.sessionModel,
            windowManager: root.windowManager,
        })
        returnFocusOnClose: true
    }

    Kirigami.Action {
        id: consoleToolsAction
        objectName: "consoleToolsAction"
        AC.ActionCollection.collection: "io.github.snapetech_org.kwing.tabs"
        AC.ActionCollection.action: "console_tools"
        enabled: root.terminalActionsEnabled
        onTriggered: consoleToolsDialog.load().open()
    }

    DialogLoader {
        id: consoleToolsDialog
        source: Qt.resolvedUrl("ConsoleTools.qml")
        initialProperties: ({
            parent: Controls.Overlay.overlay,
            sessionModel: root.sessionModel,
        })
        returnFocusOnClose: true
    }

    Kirigami.Action {
        id: commandTimelineAction
        objectName: "commandTimelineAction"
        text: KI18n.i18nc("@action:inmenu", "Command Timeline…")
        icon.name: "view-history"
        enabled: root.terminalActionsEnabled && !!root.currentSession && !root.currentSession.privatePane
        onTriggered: {
            const timelineDialog = commandTimelineDialog.load();
            timelineDialog.session = root.currentSession;
            timelineDialog.open();
        }
    }
    DialogLoader {
        id: commandTimelineDialog
        source: Qt.resolvedUrl("CommandTimelineDialog.qml")
        initialProperties: ({
            parent: Controls.Overlay.overlay,
            sessionModel: root.sessionModel,
        })
        returnFocusOnClose: true
    }

    Kirigami.Action {
        id: attentionHistoryAction
        objectName: "attentionHistoryAction"
        text: KI18n.i18nc("@action:inmenu", "Attention History…")
        icon.name: "notifications"
        enabled: !root.desktopIntegration.windowBlocked && !attentionHistoryDialog.showing && root.desktopIntegration.attentionHistory.length > 0
        onTriggered: attentionHistoryDialog.load().open()
    }
    DialogLoader {
        id: attentionHistoryDialog
        objectName: "attentionHistoryDialogLoader"
        source: Qt.resolvedUrl("AttentionHistoryDialog.qml")
        initialProperties: ({
            parent: Controls.Overlay.overlay,
            desktopIntegration: root.desktopIntegration,
        })
        returnFocusOnClose: true
    }

    Kirigami.Action {
        id: remoteSystemAction
        objectName: "remoteSystemAction"
        text: KI18n.i18nc("@action:inmenu", "Remote Linux System…")
        icon.name: "network-server"
        enabled: root.terminalActionsEnabled
        onTriggered: remoteSystemDialog.load().open()
    }
    DialogLoader {
        id: remoteSystemDialog
        source: Qt.resolvedUrl("RemoteSystemDialog.qml")
        initialProperties: ({
            parent: Controls.Overlay.overlay,
            sessionModel: root.sessionModel,
        })
        returnFocusOnClose: true
    }

    property RemoteFiles remoteBrowser: null
    Component { id: remoteBrowserComponent; RemoteFiles { objectName: "remoteFilesService" } }
    Kirigami.Action {
        id: remoteFilesAction
        objectName: "remoteFilesAction"
        icon.name: "folder-remote"
        text: root.remoteBrowser?.transferring ? KI18n.i18nc("@action:inmenu", "Remote Files (transferring)…")
            : KI18n.i18nc("@action:inmenu", "Remote Files (SFTP)…")
        enabled: root.terminalActionsEnabled
        onTriggered: {
            if (!root.remoteBrowser) root.remoteBrowser = remoteBrowserComponent.createObject(root) as RemoteFiles;
            if (root.remoteBrowser) remoteFilesDialog.load().open();
        }
    }
    DialogLoader {
        id: remoteFilesDialog
        source: Qt.resolvedUrl("RemoteFilesDialog.qml")
        initialProperties: ({
            parent: Controls.Overlay.overlay,
            browser: root.remoteBrowser,
            sessionModel: root.sessionModel,
        })
        beforeOpen: function(loaded) {
            loaded.browser = root.remoteBrowser;
            loaded.sessionModel = root.sessionModel;
        }
        returnFocusOnClose: true
    }

    Kirigami.Action {
        id: sshAgentAction
        objectName: "sshAgentAction"
        text: KI18n.i18nc("@action:inmenu", "SSH Key Agent…")
        icon.name: "dialog-password"
        enabled: root.terminalActionsEnabled
        onTriggered: sshAgentDialog.load().open()
    }
    DialogLoader {
        id: sshAgentDialog
        source: Qt.resolvedUrl("SshAgentDialog.qml")
        initialProperties: ({
            parent: Controls.Overlay.overlay,
            sessionModel: root.sessionModel,
        })
        returnFocusOnClose: true
    }

    Kirigami.Action {
        id: credentialVaultAction
        objectName: "credentialVaultAction"
        text: KI18n.i18nc("@action:inmenu", "Credential Vault…")
        icon.name: "password-show-off"
        enabled: root.terminalActionsEnabled
        onTriggered: credentialVaultDialog.load().open()
    }
    DialogLoader {
        id: credentialVaultDialog
        source: Qt.resolvedUrl("CredentialVaultDialog.qml")
        initialProperties: ({
            parent: Controls.Overlay.overlay,
            sessionModel: root.sessionModel,
        })
        returnFocusOnClose: true
    }

    Kirigami.Action {
        id: teamTransferAction
        objectName: "teamTransferAction"
        text: root.continuousProfileSync.active || root.accountProfileSync.active ? KI18n.i18nc("@action:inmenu", "Encrypted Team Workflows (sync active)…") : KI18n.i18nc("@action:inmenu", "Encrypted Team Workflows…")
        icon.name: "document-encrypt"
        enabled: root.terminalActionsEnabled
        onTriggered: teamTransferDialog.load().open()
    }
    required property ProfileSync continuousProfileSync
    required property AccountProfileSync accountProfileSync
    DialogLoader {
        id: teamTransferDialog
        source: Qt.resolvedUrl("TeamTransferDialog.qml")
        initialProperties: ({
            parent: Controls.Overlay.overlay,
            sessionModel: root.sessionModel,
            syncModel: root.windowManager.profileSyncModel(),
            profileSync: root.continuousProfileSync,
            accountSync: root.accountProfileSync,
        })
        beforeOpen: function(loaded) {
            loaded.sessionModel = root.sessionModel;
            loaded.syncModel = root.windowManager.profileSyncModel();
            loaded.profileSync = root.continuousProfileSync;
            loaded.accountSync = root.accountProfileSync;
        }
        returnFocusOnClose: true
    }
    Kirigami.Action {
        id: projectToolsAction
        objectName: "projectToolsAction"
        text: KI18n.i18nc("@action:inmenu", "Projects, Consoles & Extensions…")
        icon.name: "folder-development"
        enabled: root.terminalActionsEnabled
        onTriggered: projectToolsDialog.load().open()
    }
    DialogLoader {
        id: projectToolsDialog
        source: Qt.resolvedUrl("ProjectToolsDialog.qml")
        initialProperties: ({
            parent: Controls.Overlay.overlay,
            sessionModel: root.sessionModel,
        })
        returnFocusOnClose: true
    }
    property SessionShare sessionSharing: null
    Component { id: sessionSharingComponent; SessionShare { objectName: "sessionSharingService" } }
    Kirigami.Action {
        id: sessionShareAction
        objectName: "sessionShareAction"
        text: root.sessionSharing?.hosting || root.sessionSharing?.joining ? KI18n.i18nc("@action:inmenu", "Session Sharing (active)…") : KI18n.i18nc("@action:inmenu", "Secure Session Sharing…")
        icon.name: "network-workgroup"
        enabled: root.terminalActionsEnabled
        onTriggered: {
            if (!root.sessionSharing) root.sessionSharing = sessionSharingComponent.createObject(root) as SessionShare;
            if (root.sessionSharing) sessionShareDialog.load().open();
        }
    }
    DialogLoader {
        id: sessionShareDialog
        source: Qt.resolvedUrl("SessionShareDialog.qml")
        initialProperties: ({
            parent: Controls.Overlay.overlay,
            sessionModel: root.sessionModel,
            sharing: root.sessionSharing,
        })
        beforeOpen: function(loaded) {
            loaded.sessionModel = root.sessionModel;
            loaded.sharing = root.sessionSharing;
        }
        returnFocusOnClose: true
    }
    property ManagedTunnels managedTunnels: null
    Component { id: managedTunnelsComponent; ManagedTunnels { objectName: "managedTunnelService" } }
    Kirigami.Action {
        id: managedTunnelAction
        objectName: "managedTunnelAction"
        icon.name: "network-connect"
        text: (root.managedTunnels?.activeCount ?? 0) > 0 ? KI18n.i18nc("@action:inmenu", "Managed SSH Tunnels (%1 active)…", root.managedTunnels.activeCount)
            : KI18n.i18nc("@action:inmenu", "Managed SSH Tunnels…")
        enabled: root.terminalActionsEnabled
        onTriggered: {
            if (!root.managedTunnels) root.managedTunnels = managedTunnelsComponent.createObject(root) as ManagedTunnels;
            if (root.managedTunnels) managedTunnelDialog.load().open();
        }
    }
    DialogLoader {
        id: managedTunnelDialog
        source: Qt.resolvedUrl("ManagedTunnelDialog.qml")
        initialProperties: ({
            parent: Controls.Overlay.overlay,
            sessionModel: root.sessionModel,
            manager: root.managedTunnels,
        })
        beforeOpen: function(loaded) {
            loaded.sessionModel = root.sessionModel;
            loaded.manager = root.managedTunnels;
        }
        returnFocusOnClose: true
    }

    Kirigami.Action {
        id: sshAction
        objectName: "sshAction"
        AC.ActionCollection.collection: "io.github.snapetech_org.kwing.tabs"
        AC.ActionCollection.action: "ssh_connections"
        enabled: root.terminalActionsEnabled
        onTriggered: sshDialog.load().open()
    }

    DialogLoader {
        id: draftDialog
        source: Qt.resolvedUrl("CommandDraft.qml")
        initialProperties: ({
            parent: Controls.Overlay.overlay,
            sessionModel: root.sessionModel,
        })
        returnFocusOnClose: true
    }

    DialogLoader {
        id: sshDialog
        source: Qt.resolvedUrl("SshConnections.qml")
        initialProperties: ({
            parent: Controls.Overlay.overlay,
            sessionModel: root.sessionModel,
            terminalPresets: root.terminalPresets,
        })
        returnFocusOnClose: true
    }

    Kirigami.Action {
        id: sessionDetailsAction
        objectName: "sessionDetailsAction"
        AC.ActionCollection.collection: "io.github.snapetech_org.kwing.terminal"
        AC.ActionCollection.action: "session_details"
        enabled: root.terminalActionsEnabled && !!root.currentSession
        onTriggered: detailsDialog.load().open()
    }

    Kirigami.Action {
        id: copyAction

        objectName: "copyAction"
        AC.ActionCollection.collection: "io.github.snapetech_org.kwing.terminal"
        AC.ActionCollection.action: "copy"
        enabled: root.terminalActionsEnabled && root.terminal.hasSelection

        onTriggered: root.terminal.copy()
    }

    Kirigami.Action {
        id: copyWithStylesAction
        objectName: "copyWithStylesAction"
        AC.ActionCollection.collection: "io.github.snapetech_org.kwing.terminal"
        AC.ActionCollection.action: "copy_with_styles"
        enabled: root.terminalActionsEnabled && root.terminal.hasSelection
        onTriggered: {
            if (!root.terminal.copyWithStyles())
                root.showPassiveNotification(KI18n.i18nc("@info", "The selection could not be copied with styles."));
        }
    }

    Kirigami.Action {
        id: copyWithControlSequencesAction
        objectName: "copyWithControlSequencesAction"
        AC.ActionCollection.collection: "io.github.snapetech_org.kwing.terminal"
        AC.ActionCollection.action: "copy_with_control_sequences"
        enabled: root.terminalActionsEnabled && root.terminal.hasSelection
        onTriggered: {
            if (!root.terminal.copyWithControlSequences())
                root.showPassiveNotification(KI18n.i18nc("@info", "The selection could not be copied with control sequences."));
        }
    }

    Kirigami.Action {
        id: renderSelectionNativelyAction
        objectName: "renderSelectionNativelyAction"
        AC.ActionCollection.collection: "io.github.snapetech_org.kwing.terminal"
        AC.ActionCollection.action: "render_selection_natively"
        enabled: root.terminalActionsEnabled && root.terminal && root.terminal.hasSelection
        onTriggered: root.showNativeMarkdownPreview(root.terminal.selectedText, true, false, "", false, "", null)
    }

    Kirigami.Action {
        id: inlineDocumentAction
        objectName: "inlineDocumentAction"
        AC.ActionCollection.collection: "io.github.snapetech_org.kwing.terminal"
        AC.ActionCollection.action: "inline_document"
        text: KI18n.i18nc("@action", "View Last Inline Document")
        icon.name: "document-preview"
        enabled: root.terminalActionsEnabled && !!root.lastInlineDocument && !!root.lastInlineDocument.origin
            && !root.lastInlineDocument.origin.privatePane
        onTriggered: root.showLastInlineDocument()
    }

    Kirigami.Action {
        id: terminalDownloadsAction
        objectName: "terminalDownloadsAction"
        AC.ActionCollection.collection: "io.github.snapetech_org.kwing.terminal"
        AC.ActionCollection.action: "terminal_downloads"
        enabled: root.terminalActionsEnabled && root.terminalDownloads.length > 0
        onTriggered: root.showTerminalDownloads()
    }

    Kirigami.Action {
        id: pasteAction

        objectName: "pasteAction"
        AC.ActionCollection.collection: "io.github.snapetech_org.kwing.terminal"
        AC.ActionCollection.action: "paste"
        enabled: root.terminalActionsEnabled && root.currentSession && root.currentSession.active && !root.currentSession.readOnly && !root.currentSession.pasteInProgress

        onTriggered: root.terminal.paste()
    }

    Kirigami.Action {
        id: pasteSlowAction
        objectName: "pasteSlowAction"
        AC.ActionCollection.collection: "io.github.snapetech_org.kwing.terminal"
        AC.ActionCollection.action: "paste_slow"
        enabled: root.terminalActionsEnabled && root.currentSession && root.currentSession.active
            && !root.currentSession.readOnly && !root.currentSession.pasteInProgress
        onTriggered: {
            if (!root.terminal.pasteSlow())
                root.showPassiveNotification(KI18n.i18nc("@info", "The clipboard text could not start a slow paste."));
        }
    }

    Kirigami.Action {
        id: advancedPasteAction
        objectName: "advancedPasteAction"
        AC.ActionCollection.collection: "io.github.snapetech_org.kwing.terminal"
        AC.ActionCollection.action: "paste_advanced"
        enabled: root.terminalActionsEnabled && root.currentSession && root.currentSession.active
            && !root.currentSession.readOnly && !root.currentSession.pasteInProgress
        onTriggered: {
            const dialog = advancedPasteLoader.load() as AdvancedPasteDialog;
            dialog.terminalView = root.terminal;
            dialog.targetSession = root.currentSession;
            const representations = root.terminal.clipboardTextRepresentations();
            dialog.pasteContent = representations.length > 0 ? representations[0].text : "";
            dialog.open();
        }
    }

    Kirigami.Action {
        id: pasteEscapeSpecialAction
        objectName: "pasteEscapeSpecialAction"
        AC.ActionCollection.collection: "io.github.snapetech_org.kwing.terminal"
        AC.ActionCollection.action: "paste_escape_special"
        enabled: root.terminalActionsEnabled && root.currentSession && root.currentSession.active
            && !root.currentSession.readOnly && !root.currentSession.pasteInProgress
        onTriggered: {
            const result = root.terminal.transformPasteText(root.terminal.clipboardText(), "escape_special");
            if (result.ok)
                root.terminal.requestPaste(result.text);
            else
                root.showPassiveNotification(result.error);
        }
    }

    Kirigami.Action {
        id: pasteFileBase64Action
        objectName: "pasteFileBase64Action"
        AC.ActionCollection.collection: "io.github.snapetech_org.kwing.terminal"
        AC.ActionCollection.action: "paste_file_base64"
        enabled: root.terminalActionsEnabled && root.currentSession && root.currentSession.active
            && !root.currentSession.readOnly && !root.currentSession.pasteInProgress
        onTriggered: {
            if (!root.terminal.pasteFileBase64())
                root.showPassiveNotification(KI18n.i18nc("@info", "Place one local file up to 16 MiB on the clipboard to paste its Base64 contents."));
        }
    }

    Kirigami.Action {
        id: pasteFasterAction
        objectName: "pasteFasterAction"
        AC.ActionCollection.collection: "io.github.snapetech_org.kwing.terminal"
        AC.ActionCollection.action: "paste_faster"
        enabled: root.terminalActionsEnabled && root.currentSession
            && (root.currentSession.quickPasteChunkBytes < 16384 || root.currentSession.quickPasteDelayMs > 1)
        onTriggered: root.adjustPasteRate(false, 1)
    }

    Kirigami.Action {
        id: pasteSlowerAction
        objectName: "pasteSlowerAction"
        AC.ActionCollection.collection: "io.github.snapetech_org.kwing.terminal"
        AC.ActionCollection.action: "paste_slower"
        enabled: root.terminalActionsEnabled && root.currentSession
            && (root.currentSession.quickPasteChunkBytes > 64 || root.currentSession.quickPasteDelayMs < 250)
        onTriggered: root.adjustPasteRate(false, -1)
    }

    Kirigami.Action {
        id: pasteSlowFasterAction
        objectName: "pasteSlowFasterAction"
        AC.ActionCollection.collection: "io.github.snapetech_org.kwing.terminal"
        AC.ActionCollection.action: "paste_slow_faster"
        enabled: root.terminalActionsEnabled && root.currentSession
            && (root.currentSession.slowPasteChunkBytes < 256 || root.currentSession.slowPasteDelayMs > 1)
        onTriggered: root.adjustPasteRate(true, 1)
    }

    Kirigami.Action {
        id: pasteSlowSlowerAction
        objectName: "pasteSlowSlowerAction"
        AC.ActionCollection.collection: "io.github.snapetech_org.kwing.terminal"
        AC.ActionCollection.action: "paste_slow_slower"
        enabled: root.terminalActionsEnabled && root.currentSession
            && (root.currentSession.slowPasteChunkBytes > 1 || root.currentSession.slowPasteDelayMs < 1000)
        onTriggered: root.adjustPasteRate(true, -1)
    }

    Kirigami.Action {
        id: cancelSlowPasteAction
        objectName: "cancelSlowPasteAction"
        AC.ActionCollection.collection: "io.github.snapetech_org.kwing.terminal"
        AC.ActionCollection.action: "cancel_slow_paste"
        visible: !!root.slowPasteSession
        enabled: root.terminalActionsEnabled && visible
        onTriggered: root.slowPasteSession.cancelSlowPaste()
    }

    Kirigami.Action {
        id: sendInputReviewAction
        objectName: "sendInputReviewAction"
        enabled: root.terminalActionsEnabled && !!root.currentSession && !root.currentSession.readOnly
    }

    Controls.Dialog {
        id: windowsTerminalMenuInputReview
        objectName: "windowsTerminalMenuInputReview"
        parent: Controls.Overlay.overlay
        anchors.centerIn: parent
        modal: true
        width: Math.min(parent.width - Kirigami.Units.largeSpacing * 2, Kirigami.Units.gridUnit * 32)
        height: Math.min(parent.height - Kirigami.Units.largeSpacing * 2, Kirigami.Units.gridUnit * 24)
        title: KI18n.i18nc("@title:window", "Review Terminal Input")
        property string actionName: ""
        property string inputText: ""
        property string paneId: ""
        property string message: ""
        closePolicy: Controls.Popup.CloseOnEscape

        contentItem: ColumnLayout {
            Controls.Label {
                Layout.fillWidth: true
                text: KI18n.i18nc("@info", "Review the exact input before sending it to the current pane. kwiNG will not add Enter.")
                wrapMode: Text.WordWrap
            }
            Controls.Label {
                Layout.fillWidth: true
                text: windowsTerminalMenuInputReview.actionName
                textFormat: Text.PlainText
                font.bold: true
            }
            Controls.TextArea {
                Layout.fillWidth: true
                Layout.fillHeight: true
                text: JSON.stringify(windowsTerminalMenuInputReview.inputText)
                textFormat: TextEdit.PlainText
                readOnly: true
                selectByMouse: true
                wrapMode: TextEdit.WrapAnywhere
                Accessible.name: KI18n.i18nc("@label", "Escaped input to send")
            }
            Controls.Label {
                Layout.fillWidth: true
                visible: windowsTerminalMenuInputReview.message.length > 0
                text: windowsTerminalMenuInputReview.message
                color: Kirigami.Theme.negativeTextColor
                wrapMode: Text.WordWrap
            }
            RowLayout {
                Layout.alignment: Qt.AlignRight
                Controls.Button {
                    text: KI18n.i18nc("@action:button", "Cancel")
                    onClicked: windowsTerminalMenuInputReview.reject()
                }
                Controls.Button {
                    text: KI18n.i18nc("@action:button", "Send reviewed input")
                    enabled: windowsTerminalMenuInputReview.paneId.length > 0
                        && windowsTerminalMenuInputReview.paneId === root.sessionModel.currentPaneId()
                        && !!root.currentSession && !root.currentSession.readOnly
                    onClicked: {
                        if (root.sessionModel.sendReviewedInput(windowsTerminalMenuInputReview.paneId,
                                                               windowsTerminalMenuInputReview.inputText)) {
                            windowsTerminalMenuInputReview.accept();
                        } else {
                            windowsTerminalMenuInputReview.message = KI18n.i18nc("@info", "The current pane changed or can no longer accept input. Review the target and try again.");
                        }
                    }
                }
            }
        }
    }

    Kirigami.Action {
        id: pasteSelectionAction

        objectName: "pasteSelectionAction"
        AC.ActionCollection.collection: "io.github.snapetech_org.kwing.terminal"
        AC.ActionCollection.action: "paste_selection"
        enabled: root.terminalActionsEnabled && root.currentSession && root.currentSession.active && !root.currentSession.readOnly && !root.currentSession.pasteInProgress

        onTriggered: root.terminal.pasteSelection()
    }

    Kirigami.Action {
        id: pasteHistoryAction

        objectName: "pasteHistoryAction"
        AC.ActionCollection.collection: "io.github.snapetech_org.kwing.terminal"
        AC.ActionCollection.action: "paste_history"
        enabled: root.terminalActionsEnabled && !!root.currentSession && !root.currentSession.privatePane

        onTriggered: root.showClipboardHistory()
    }

    Kirigami.Action {
        id: selectAllAction

        objectName: "selectAllAction"
        AC.ActionCollection.collection: "io.github.snapetech_org.kwing.terminal"
        AC.ActionCollection.action: "select_all"
        enabled: root.terminalActionsEnabled

        onTriggered: root.terminal.selectAll()
    }

    Kirigami.Action {
        id: selectionModeAction

        objectName: "selectionModeAction"
        AC.ActionCollection.collection: "io.github.snapetech_org.kwing.terminal"
        AC.ActionCollection.action: "selection_mode"
        enabled: root.terminalActionsEnabled
        checkable: true
        checked: root.terminal && root.terminal.keyboardSelectionMode

        onTriggered: {
            root.terminal.toggleSelectionMode();
            root.focusTerminal();
        }
    }

    Kirigami.Action {
        id: saveOutputAction

        objectName: "saveOutputAction"
        AC.ActionCollection.collection: "io.github.snapetech_org.kwing.terminal"
        AC.ActionCollection.action: "save_output"
        enabled: root.terminalActionsEnabled && root.currentSession

        onTriggered: {
            const saveDialog = root.outputSaveDialog();
            if (!saveDialog) return;
            saveDialog.targetSession = root.currentSession;
            saveDialog.selectionRevision = "";
            saveDialog.open();
        }
    }

    Kirigami.Action {
        id: saveSelectedOutputAction
        objectName: "saveSelectedOutputAction"
        AC.ActionCollection.collection: "io.github.snapetech_org.kwing.terminal"
        AC.ActionCollection.action: "save_selected_output"
        enabled: root.terminalActionsEnabled && !!root.currentSession && !!root.terminal?.hasSelection
        onTriggered: {
            const revision = root.desktopIntegration.selectionExportRevision(root.currentSession);
            if (revision.length === 0) return;
            const saveDialog = root.outputSaveDialog();
            if (!saveDialog) return;
            saveDialog.targetSession = root.currentSession;
            saveDialog.selectionRevision = revision;
            saveDialog.open();
        }
    }

    Kirigami.Action {
        id: saveRedactedOutputAction
        objectName: "saveRedactedOutputAction"
        AC.ActionCollection.collection: "io.github.snapetech_org.kwing.terminal"
        AC.ActionCollection.action: "save_redacted_output"
        enabled: root.terminalActionsEnabled && !!root.currentSession && !root.currentSession.privatePane
        onTriggered: {
            let revision = "";
            let selectionNote = "";
            if (root.terminal?.hasSelection) {
                revision = root.desktopIntegration.selectionExportRevision(root.currentSession);
                if (revision.length === 0) {
                    selectionNote = KI18n.i18nc("@info", "The selection could not be reviewed. You can still preview retained history.");
                    root.desktopIntegration.clearError();
                }
            }
            const dialog = redactedOutputDialog.load();
            dialog.session = root.currentSession;
            dialog.selectionRevision = revision;
            dialog.open();
            dialog.message = selectionNote;
        }
    }

    DialogLoader {
        id: redactedOutputDialog
        objectName: "redactedOutputDialogLoader"
        source: Qt.resolvedUrl("RedactedOutputDialog.qml")
        initialProperties: ({
            parent: Controls.Overlay.overlay,
            desktopIntegration: root.desktopIntegration,
            session: root.currentSession,
        })
        returnFocusOnClose: true
    }

    Kirigami.Action {
        id: printSelectionAction
        objectName: "printSelectionAction"
        AC.ActionCollection.collection: "io.github.snapetech_org.kwing.terminal"
        AC.ActionCollection.action: "print_selection"
        enabled: root.terminalActionsEnabled && !!root.currentSession && !root.currentSession.privatePane && !!root.terminal?.hasSelection
        onTriggered: {
            const revision = root.desktopIntegration.selectionExportRevision(root.currentSession);
            if (revision.length > 0) root.desktopIntegration.printSelectedText(root.currentSession, revision);
            root.focusTerminal();
        }
    }

    Kirigami.Action {
        id: clearHistoryAction

        objectName: "clearHistoryAction"
        AC.ActionCollection.collection: "io.github.snapetech_org.kwing.terminal"
        AC.ActionCollection.action: "clear_history"
        enabled: root.terminalActionsEnabled && root.currentSession

        onTriggered: root.currentSession.clearScrollback()
    }

    Kirigami.Action {
        id: resetTerminalAction

        objectName: "resetTerminalAction"
        AC.ActionCollection.collection: "io.github.snapetech_org.kwing.terminal"
        AC.ActionCollection.action: "reset_terminal"
        enabled: root.terminalActionsEnabled && root.currentSession

        onTriggered: root.currentSession.resetTerminal()
    }

    Kirigami.Action {
        id: findAction

        objectName: "findAction"
        AC.ActionCollection.collection: "io.github.snapetech_org.kwing.terminal"
        AC.ActionCollection.action: "find"
        enabled: root.terminalActionsEnabled

        onTriggered: root.showFind()
    }

    Kirigami.Action {
        id: findNextAction

        objectName: "findNextAction"
        AC.ActionCollection.collection: "io.github.snapetech_org.kwing.terminal"
        AC.ActionCollection.action: "edit_find_next"
        enabled: root.terminalActionsEnabled && root.findVisible && findBar.text.length > 0

        onTriggered: root.search(true)
    }

    Kirigami.Action {
        id: findPreviousAction

        objectName: "findPreviousAction"
        AC.ActionCollection.collection: "io.github.snapetech_org.kwing.terminal"
        AC.ActionCollection.action: "edit_find_prev"
        enabled: root.terminalActionsEnabled && root.findVisible && findBar.text.length > 0

        onTriggered: root.search(false)
    }

    Kirigami.Action {
        id: scrollLineUpAction

        objectName: "scrollLineUpAction"
        AC.ActionCollection.collection: "io.github.snapetech_org.kwing.terminal"
        AC.ActionCollection.action: "scroll_line_up"
        enabled: root.historyScrollActionsEnabled

        onTriggered: root.terminal.scrollLines(-1)
    }

    Kirigami.Action {
        id: scrollLineDownAction

        objectName: "scrollLineDownAction"
        AC.ActionCollection.collection: "io.github.snapetech_org.kwing.terminal"
        AC.ActionCollection.action: "scroll_line_down"
        enabled: root.historyScrollActionsEnabled

        onTriggered: root.terminal.scrollLines(1)
    }

    Kirigami.Action {
        id: scrollPageUpAction

        objectName: "scrollPageUpAction"
        AC.ActionCollection.collection: "io.github.snapetech_org.kwing.terminal"
        AC.ActionCollection.action: "scroll_page_up"
        enabled: root.historyScrollActionsEnabled

        onTriggered: root.terminal.scrollPages(-1)
    }

    Kirigami.Action {
        id: scrollPageDownAction

        objectName: "scrollPageDownAction"
        AC.ActionCollection.collection: "io.github.snapetech_org.kwing.terminal"
        AC.ActionCollection.action: "scroll_page_down"
        enabled: root.historyScrollActionsEnabled

        onTriggered: root.terminal.scrollPages(1)
    }

    Kirigami.Action {
        id: previousPromptAction

        objectName: "previousPromptAction"
        AC.ActionCollection.collection: "io.github.snapetech_org.kwing.terminal"
        AC.ActionCollection.action: "previous_prompt"
        enabled: root.terminalActionsEnabled && root.currentSession

        onTriggered: root.currentSession.scrollPrompt(-1)
    }

    Kirigami.Action {
        id: nextPromptAction

        objectName: "nextPromptAction"
        AC.ActionCollection.collection: "io.github.snapetech_org.kwing.terminal"
        AC.ActionCollection.action: "next_prompt"
        enabled: root.terminalActionsEnabled && root.currentSession

        onTriggered: root.currentSession.scrollPrompt(1)
    }

    Kirigami.Action {
        id: copyCommandOutputAction

        objectName: "copyCommandOutputAction"
        AC.ActionCollection.collection: "io.github.snapetech_org.kwing.terminal"
        AC.ActionCollection.action: "copy_command_output"
        enabled: root.terminalActionsEnabled && root.currentSession

        onTriggered: {
            if (!root.terminal.copyCommandOutput())
                root.showPassiveNotification(KI18n.i18nc("@info", "No command output is marked by the shell in retained history."));
        }
    }

    Kirigami.Action {
        id: openDirectoryAction

        objectName: "openDirectoryAction"
        AC.ActionCollection.collection: "io.github.snapetech_org.kwing.terminal"
        AC.ActionCollection.action: "open_directory"
        enabled: root.terminalActionsEnabled && root.currentSession

        onTriggered: root.desktopIntegration.openCurrentDirectory(root.currentSession)
    }

    Kirigami.Action {
        id: openLinkChooserAction

        objectName: "openLinkChooserAction"
        AC.ActionCollection.collection: "io.github.snapetech_org.kwing.terminal"
        AC.ActionCollection.action: "open_link_chooser"
        enabled: root.terminalActionsEnabled

        onTriggered: root.showChooser(true)
    }

    Kirigami.Action {
        id: quickSelectAction

        objectName: "quickSelectAction"
        AC.ActionCollection.collection: "io.github.snapetech_org.kwing.terminal"
        AC.ActionCollection.action: "quick_select_text"
        enabled: root.terminalActionsEnabled

        onTriggered: root.showQuickSelect(false)
    }

    Kirigami.Action {
        id: quickSelectWordsAction

        objectName: "quickSelectWordsAction"
        AC.ActionCollection.collection: "io.github.snapetech_org.kwing.terminal"
        AC.ActionCollection.action: "quick_select_words"
        enabled: root.terminalActionsEnabled

        onTriggered: root.showQuickSelect(true)
    }

    Kirigami.Action {
        id: readOnlyAction

        objectName: "readOnlyAction"
        AC.ActionCollection.collection: "io.github.snapetech_org.kwing.terminal"
        AC.ActionCollection.action: "read_only"
        enabled: root.terminalActionsEnabled && root.currentSession
        checkable: true
        checked: root.currentSession ? root.currentSession.readOnly : false

        onTriggered: root.currentSession.readOnly = !root.currentSession.readOnly
    }

    Kirigami.Action {
        id: toggleBackgroundOpacityAction

        objectName: "toggleBackgroundOpacityAction"
        AC.ActionCollection.collection: "io.github.snapetech_org.kwing.terminal"
        AC.ActionCollection.action: "toggle_background_opacity"
        enabled: root.terminalActionsEnabled && root.currentSession
            && (root.currentSession.backgroundTransparencySuppressed || root.configuredBackgroundOpacity < 1)
        checkable: true
        checked: root.currentSession && !root.currentSession.backgroundTransparencySuppressed && root.configuredBackgroundOpacity < 1

        onTriggered: root.currentSession.toggleBackgroundTransparency()
    }

    Kirigami.Action {
        id: toggleRetroEffectAction

        objectName: "toggleRetroEffectAction"
        AC.ActionCollection.collection: "io.github.snapetech_org.kwing.terminal"
        AC.ActionCollection.action: "toggle_retro_effect"
        enabled: root.terminalActionsEnabled && root.currentSession
        checkable: true
        checked: root.currentSession && (root.currentSession.retroTerminalEffectOverride >= 0
            ? root.currentSession.retroTerminalEffectOverride === 1 : root.currentSession.presetRetroTerminalEffect === 1)

        onTriggered: root.currentSession.toggleRetroTerminalEffect()
    }

    Kirigami.Action {
        id: monitorActivityAction

        objectName: "monitorActivityAction"
        AC.ActionCollection.collection: "io.github.snapetech_org.kwing.terminal"
        AC.ActionCollection.action: "monitor_activity"
        enabled: root.terminalActionsEnabled && root.currentSession && root.currentSession.active
        checkable: true
        checked: root.currentSession ? root.currentSession.monitorActivity : false

        onTriggered: root.currentSession.monitorActivity = !root.currentSession.monitorActivity
    }

    Kirigami.Action {
        id: monitorSilenceAction

        objectName: "monitorSilenceAction"
        AC.ActionCollection.collection: "io.github.snapetech_org.kwing.terminal"
        AC.ActionCollection.action: "monitor_silence"
        enabled: root.terminalActionsEnabled && root.currentSession && root.currentSession.active
        checkable: true
        checked: root.currentSession ? root.currentSession.monitorSilence : false

        onTriggered: root.currentSession.monitorSilence = !root.currentSession.monitorSilence
    }

    Kirigami.Action {
        id: fullscreenAction

        objectName: "fullscreenAction"
        AC.ActionCollection.collection: "io.github.snapetech_org.kwing.tabs"
        AC.ActionCollection.action: "fullscreen"
        enabled: root.terminalActionsEnabled
        checkable: true
        checked: root.visibility === Window.FullScreen

        onTriggered: root.desktopIntegration.toggleFullScreen()
    }

    Kirigami.Action {
        id: focusModeAction

        objectName: "focusModeAction"
        AC.ActionCollection.collection: "io.github.snapetech_org.kwing.tabs"
        AC.ActionCollection.action: "focus_mode"
        enabled: root.terminalActionsEnabled
        checkable: true
        checked: root.focusMode

        onTriggered: {
            root.focusMode = checked;
            root.focusTerminal();
        }
    }

    Kirigami.Action {
        id: alwaysOnTopAction

        objectName: "alwaysOnTopAction"
        AC.ActionCollection.collection: "io.github.snapetech_org.kwing.window"
        AC.ActionCollection.action: "always_on_top"
        text: KI18n.i18nc("@action", "Always on Top")
        checkable: true
        checked: root.appSettings.alwaysOnTop

        onTriggered: {
            root.appSettings.alwaysOnTop = checked;
            root.appSettings.save();
        }
    }

    Kirigami.Action {
        id: zoomInAction

        objectName: "zoomInAction"
        AC.ActionCollection.collection: "io.github.snapetech_org.kwing.terminal"
        AC.ActionCollection.action: "view_zoom_in"
        enabled: root.terminalActionsEnabled

        onTriggered: root.terminal.zoomIn()
    }

    Kirigami.Action {
        id: zoomOutAction

        objectName: "zoomOutAction"
        AC.ActionCollection.collection: "io.github.snapetech_org.kwing.terminal"
        AC.ActionCollection.action: "view_zoom_out"
        enabled: root.terminalActionsEnabled

        onTriggered: root.terminal.zoomOut()
    }

    Kirigami.Action {
        id: resetZoomAction

        objectName: "resetZoomAction"
        AC.ActionCollection.collection: "io.github.snapetech_org.kwing.terminal"
        AC.ActionCollection.action: "reset_zoom"
        enabled: root.terminalActionsEnabled

        onTriggered: root.terminal.resetZoom()
    }

    Kirigami.Action {
        id: autoHideTabBarAction

        objectName: "autoHideTabBarAction"
        AC.ActionCollection.collection: "io.github.snapetech_org.kwing.tabs"
        AC.ActionCollection.action: "auto_hide_tab_bar"
        enabled: root.terminalActionsEnabled && !root.appSettings.isAutoHideTabBarImmutable
        checkable: true
        checked: root.appSettings.autoHideTabBar

        onTriggered: {
            root.appSettings.autoHideTabBar = checked;
            root.appSettings.save();
            root.focusTerminal();
        }
    }

    Kirigami.Action {
        id: settingsAction

        objectName: "settingsAction"
        AC.ActionCollection.collection: "org.kde.globalactions"
        AC.ActionCollection.action: AC.StandardActionData.Preferences
        enabled: root.terminalActionsEnabled

        onTriggered: settingsView.open()
    }

    Kirigami.Action {
        id: notificationsAction

        objectName: "notificationsAction"
        AC.ActionCollection.collection: "org.kde.globalactions"
        AC.ActionCollection.action: "options_configure_notifications"
        // Remove these suppressions when KNotifications adds qmltypes for this singleton.
        enabled: root.terminalActionsEnabled && KNotification.NotificationConfiguration.isAvailable // qmllint disable unresolved-type missing-property

        onTriggered: KNotification.NotificationConfiguration.show() // qmllint disable unresolved-type missing-property
    }

    Kirigami.Action {
        id: menuAction

        objectName: "menuAction"
        AC.ActionCollection.collection: "org.kde.globalactions"
        AC.ActionCollection.action: "menu"
        enabled: root.terminalActionsEnabled

        onTriggered: {
            if (root.useLocalMenuBar) {
                root.revealTraditionalMenu();
                const menuBar = traditionalMenuLoader.item as TraditionalMenuBar;
                menuBar?.fileMenu.open();
            } else {
                menuButton.openMenu();
            }
        }
    }

    Kirigami.Action {
        id: applicationQuitAction

        objectName: "quitAction"
        AC.ActionCollection.collection: "org.kde.globalactions"
        AC.ActionCollection.action: "quit"
        enabled: root.terminalActionsEnabled

        onTriggered: root.sessionModel.closeApplication()
    }

    Kirigami.Action {
        objectName: "findActionAction"
        AC.ActionCollection.collection: "org.kde.globalactions"
        AC.ActionCollection.action: "FindAction"
        enabled: root.terminalActionsEnabled
    }

    Kirigami.Action {
        objectName: "configureShortcutsAction"
        AC.ActionCollection.collection: "org.kde.globalactions"
        AC.ActionCollection.action: AC.StandardActionData.KeyBindings
        enabled: root.terminalActionsEnabled
    }

    Kirigami.Action {
        id: workflowHelpAction
        objectName: "workflowHelpAction"
        AC.ActionCollection.collection: "org.kde.globalactions"
        AC.ActionCollection.action: "workflow_help"
        enabled: !root.desktopIntegration.windowBlocked && !workflowHelpDialog.showing
        onTriggered: root.showWorkflowHelp()
    }

    Kirigami.Action {
        id: gettingStartedAction
        objectName: "gettingStartedAction"
        AC.ActionCollection.collection: "org.kde.globalactions"
        AC.ActionCollection.action: "getting_started"
        enabled: !root.desktopIntegration.windowBlocked && !gettingStartedDialog.showing
        onTriggered: root.showGettingStarted()
    }

    DialogLoader {
        id: gettingStartedDialog
        source: Qt.resolvedUrl("GettingStartedDialog.qml")
        initialProperties: ({ parent: Controls.Overlay.overlay })
        returnFocusOnClose: true

        Connections {
            target: gettingStartedDialog.item
            ignoreUnknownSignals: true

            function onClosed(): void {
                root.dismissGettingStarted();
            }

            function onOpenWorkspaceHelp(): void {
                Qt.callLater(root.showWorkflowHelp);
            }

            function onOpenDocumentation(url): void {
                Qt.openUrlExternally(url);
            }
        }
    }

    DialogLoader {
        id: workflowHelpDialog
        source: Qt.resolvedUrl("WorkflowHelpDialog.qml")
        initialProperties: ({
            parent: Controls.Overlay.overlay,
        })
        returnFocusOnClose: true
        Connections {
            target: workflowHelpDialog.item
            ignoreUnknownSignals: true

            function onOpenDocumentation(url): void {
                Qt.openUrlExternally(url);
            }

            function onOpenTool(action): void {
                Qt.callLater(() => {
                    if (action && action.enabled && root.terminalActionsEnabled)
                        action.trigger();
                });
            }
        }
    }

    Kirigami.Action {
        id: aboutAction

        objectName: "aboutAction"
        AC.ActionCollection.collection: "org.kde.globalactions"
        AC.ActionCollection.action: AC.StandardActionData.AboutApp
    }

    Kirigami.Action {
        id: reportBugAction

        objectName: "reportBugAction"
        text: KI18n.i18nc("@action:inmenu", "Report a kwiNG Issue…")
        icon.name: "tools-report-bug"
        onTriggered: Qt.openUrlExternally(KCoreAddons.AboutData.bugAddress)
    }

    Kirigami.Action {
        id: menuSeparator

        separator: true
    }

    function saveTerminalLayout(): void {
        if (!root.sessionModel.saveLayout())
            showLayoutError();
    }

    function showLayoutError(): void {
        layoutErrorLoader.load().open();
    }

    function restoreTerminalLayout(): void {
        (workspacesDialog.load()).openWorkspace("");
    }

    DialogLoader {
        id: layoutErrorLoader

        sourceComponent: Kirigami.PromptDialog {
            objectName: "layoutError"
            parent: Controls.Overlay.overlay
            title: KI18n.i18nc("@title:window", "Terminal Layout")
            subtitle: KI18n.i18nc("@info", "The terminal layout could not be saved or restored. Save a layout before trying to restore it.")
            standardButtons: Controls.Dialog.Ok
        }
    }

    function revealTraditionalMenu(): void {
        if (!menuBarRevealed) {
            menuReturnFocus = activeFocusItem;
            menuBarRevealed = true;
        }
    }

    function toggleTraditionalMenu(): void {
        if (!active || !useLocalMenuBar || !terminalActionsEnabled)
            return;

        if (menuBarRevealed)
            dismissTraditionalMenu();
        else
            revealTraditionalMenu();
    }

    function dismissTraditionalMenu(): void {
        const menuBar = traditionalMenuLoader.item as TraditionalMenuBar;
        const previousFocus = menuReturnFocus;
        if (!active || !activeFocusItem || menuBar?.activeFocus) {
            if (previousFocus && previousFocus.visible && previousFocus.enabled)
                previousFocus.forceActiveFocus();
            else
                focusTerminal();
        }
        menuBarRevealed = false;
        menuReturnFocus = null;
    }

    function dismissTraditionalMenuIfClosed(): void {
        const menuBar = traditionalMenuLoader.item as TraditionalMenuBar;
        if (menuBar && !menuBar.menus.some(menu => menu.visible))
            dismissTraditionalMenu();
    }

    function dismissTraditionalMenuIfFocusLeft(): void {
        const menuBar = traditionalMenuLoader.item as TraditionalMenuBar;
        if (menuBar && !menuBar.activeFocus)
            dismissTraditionalMenuIfClosed();
    }

    menuBar: Loader {
        id: traditionalMenuLoader
        active: root.useLocalMenuBar && root.menuBarRevealed
        visible: active
        sourceComponent: TraditionalMenuBar {}
        onLoaded: {
            const menuBar = item as TraditionalMenuBar;
            menuBar?.itemAt(0)?.forceActiveFocus(Qt.MenuBarFocusReason);
        }
    }

    // Both the application button and the Alt menu bar expose these same categories.
    component CommandMenu: Controls.Menu {
        modal: false
        onClosed: {
            if (root.menuBarRevealed)
                Qt.callLater(root.dismissTraditionalMenuIfClosed);
        }
    }

    component FileCommands: CommandMenu {
        title: KI18n.i18nc("@title:menu", "File")

        Controls.MenuItem { action: newTabAction }
        NewTabPresetMenu {}
        Controls.MenuItem { action: newWindowAction }
        Controls.MenuItem { action: quickTerminalAction }
        Controls.MenuSeparator {}
        Controls.MenuItem { action: workspacesAction }
        Controls.MenuItem { action: previousWorkspaceAction }
        Controls.MenuItem {
            text: KI18n.i18nc("@action:inmenu", "Save Terminal Layout")
            enabled: root.sessionModel.count > 0
            onTriggered: root.saveTerminalLayout()
        }
        Controls.MenuItem {
            text: KI18n.i18nc("@action:inmenu", "Restore Terminal Layout")
            onTriggered: root.restoreTerminalLayout()
        }
        Controls.MenuSeparator {}
        Controls.MenuItem { action: openDirectoryAction }
        Controls.MenuItem { action: localFilesAction }
        Controls.MenuItem { action: saveOutputAction }
        Controls.MenuItem { action: saveSelectedOutputAction }
        Controls.MenuItem { action: saveRedactedOutputAction }
        Controls.MenuItem { action: printSelectionAction }
        Controls.MenuSeparator {}
        Controls.MenuItem { action: closeTabAction }
    }

    component EditCommands: CommandMenu {
        title: KI18n.i18nc("@title:menu", "Edit")

        Controls.MenuItem { action: copyAction }
        Controls.MenuItem { action: copyWithStylesAction }
        Controls.MenuItem { action: copyWithControlSequencesAction }
        Controls.MenuItem { action: renderSelectionNativelyAction }
        Controls.MenuItem { action: inlineDocumentAction }
        Controls.MenuItem { action: terminalDownloadsAction }
        Controls.MenuItem { action: pasteAction }
        Controls.MenuItem { action: pasteSlowAction }
        Controls.MenuItem { action: advancedPasteAction }
        Controls.MenuItem { action: pasteEscapeSpecialAction }
        Controls.MenuItem { action: pasteFileBase64Action }
        Controls.MenuItem { action: pasteFasterAction }
        Controls.MenuItem { action: pasteSlowerAction }
        Controls.MenuItem { action: pasteSlowFasterAction }
        Controls.MenuItem { action: pasteSlowSlowerAction }
        Controls.MenuItem { action: cancelSlowPasteAction }
        Controls.MenuItem { action: pasteSelectionAction }
        Controls.MenuItem { action: pasteHistoryAction }
        Controls.MenuItem { action: draftAction }
        Controls.MenuItem { action: runMacrosAction }
        Controls.MenuSeparator {}
        Controls.MenuItem { action: selectAllAction }
        Controls.MenuItem { action: selectionModeAction }
        Controls.MenuItem { action: readOnlyAction }
        Controls.MenuSeparator {}
        Controls.MenuItem { action: findAction }
        Controls.MenuItem { action: findNextAction }
        Controls.MenuItem { action: findPreviousAction }
        Controls.MenuItem { action: paneHistoryAction }
    }

    component ViewCommands: CommandMenu {
        title: KI18n.i18nc("@title:menu", "View")

        Controls.MenuItem { action: zoomInAction }
        Controls.MenuItem { action: zoomOutAction }
        Controls.MenuItem { action: resetZoomAction }
        Controls.MenuItem { action: toggleBackgroundOpacityAction; Accessible.description: enabled ? "" : root.actionUnavailableReason(toggleBackgroundOpacityAction) }
        Controls.MenuItem { action: toggleRetroEffectAction }
        Controls.MenuSeparator {}
        Controls.MenuItem { action: fullscreenAction }
        Controls.MenuItem { action: alwaysOnTopAction }
        Controls.MenuItem { action: autoHideTabBarAction }
        Controls.MenuItem { action: focusModeAction }
        Controls.MenuSeparator {}
        Controls.MenuItem { action: sessionDetailsAction }
        Controls.MenuItem { action: localSystemAction }
    }

    component TabsCommands: CommandMenu {
        title: KI18n.i18nc("@title:menu", "Tabs")

        Controls.MenuItem { action: enterTabModeAction }
        Controls.MenuItem { action: duplicateTabAction; Accessible.description: enabled ? "" : root.actionUnavailableReason(duplicateTabAction) }
        Controls.MenuItem { action: closeOtherTabsAction; Accessible.description: enabled ? "" : root.actionUnavailableReason(closeOtherTabsAction) }
        Controls.MenuItem { action: closeTabsAfterAction; Accessible.description: enabled ? "" : root.actionUnavailableReason(closeTabsAfterAction) }
        Controls.MenuSeparator {}
        Controls.MenuItem { action: renameTabAction }
        Controls.MenuItem { action: organizeTabsAction }
        Controls.MenuItem { action: searchTabsAction }
        Controls.MenuSeparator {}
        Controls.MenuItem { action: nextTabAction }
        Controls.MenuItem { action: previousTabAction }
        Controls.MenuItem { action: lastUsedTabAction }
        Controls.MenuSeparator {}
        Controls.MenuItem { action: moveTabLeftAction }
        Controls.MenuItem { action: moveTabRightAction }
        Controls.MenuItem { action: detachTabAction }
    }

    component PanesCommands: CommandMenu {
        title: KI18n.i18nc("@title:menu", "Panes")

        Controls.MenuItem { action: enterPaneModeAction }
        Controls.MenuItem { action: paneActions.splitRight; Accessible.description: enabled ? "" : root.actionUnavailableReason(paneActions.splitRight) }
        Controls.MenuItem { action: paneActions.splitBelow; Accessible.description: enabled ? "" : root.actionUnavailableReason(paneActions.splitBelow) }
        Controls.MenuItem { action: paneActions.splitAutomatically; Accessible.description: enabled ? "" : root.actionUnavailableReason(paneActions.splitAutomatically) }
        Controls.MenuItem { action: paneActions.duplicate; Accessible.description: enabled ? "" : root.actionUnavailableReason(paneActions.duplicate) }
        Controls.MenuSeparator {}
        Controls.MenuItem { action: searchPanesAction; Accessible.description: enabled ? "" : root.actionUnavailableReason(searchPanesAction) }
        Controls.MenuItem { action: paneActions.maximize; Accessible.description: enabled ? "" : root.actionUnavailableReason(paneActions.maximize) }
        Controls.MenuItem { action: paneActions.equalize; Accessible.description: enabled ? "" : root.actionUnavailableReason(paneActions.equalize) }
        Controls.MenuItem { action: paneActions.undoLayout; Accessible.description: enabled ? "" : root.actionUnavailableReason(paneActions.undoLayout) }
        Controls.MenuItem { action: paneActions.redoLayout; Accessible.description: enabled ? "" : root.actionUnavailableReason(paneActions.redoLayout) }
        Controls.MenuItem { action: paneActions.stack; Accessible.description: enabled ? "" : root.actionUnavailableReason(paneActions.stack) }
        Controls.MenuItem { action: paneActions.floatPane; Accessible.description: enabled ? "" : root.actionUnavailableReason(paneActions.floatPane) }
        Controls.MenuItem { action: paneActions.toggleFloatingPanes; Accessible.description: enabled ? "" : root.actionUnavailableReason(paneActions.toggleFloatingPanes) }
        Controls.MenuItem { action: paneActions.pinFloatingPane; Accessible.description: enabled ? "" : root.actionUnavailableReason(paneActions.pinFloatingPane) }
        Controls.Menu {
            title: KI18n.i18nc("@title:menu", "Move Floating Pane")
            enabled: paneActions.moveFloatingLeft.enabled
            Controls.MenuItem { action: paneActions.moveFloatingLeft }
            Controls.MenuItem { action: paneActions.moveFloatingRight }
            Controls.MenuItem { action: paneActions.moveFloatingUp }
            Controls.MenuItem { action: paneActions.moveFloatingDown }
        }
        Controls.Menu {
            title: KI18n.i18nc("@title:menu", "Resize Floating Pane")
            enabled: paneActions.resizeFloatingLeft.enabled
            Controls.MenuItem { action: paneActions.resizeFloatingLeft }
            Controls.MenuItem { action: paneActions.resizeFloatingRight }
            Controls.MenuItem { action: paneActions.resizeFloatingUp }
            Controls.MenuItem { action: paneActions.resizeFloatingDown }
        }
        Controls.Menu {
            title: KI18n.i18nc("@title:menu", "Arrange Panes")
            enabled: root.currentTab && root.currentTab.paneCount > 1
            Controls.MenuItem { action: paneActions.arrangeColumns }
            Controls.MenuItem { action: paneActions.arrangeRows }
            Controls.MenuItem { action: paneActions.arrangeGrid }
            Controls.MenuItem { action: paneActions.arrangeMainLeft }
            Controls.MenuItem { action: paneActions.arrangeMainTop }
        }
        Controls.MenuItem { action: paneActions.saveLayoutTemplate }
        SavedPaneLayoutMenu {}
        Controls.MenuSeparator {}
        Controls.MenuItem { action: paneActions.resizeLeft; Accessible.description: enabled ? "" : root.actionUnavailableReason(paneActions.resizeLeft) }
        Controls.MenuItem { action: paneActions.resizeRight; Accessible.description: enabled ? "" : root.actionUnavailableReason(paneActions.resizeRight) }
        Controls.MenuItem { action: paneActions.resizeUp; Accessible.description: enabled ? "" : root.actionUnavailableReason(paneActions.resizeUp) }
        Controls.MenuItem { action: paneActions.resizeDown; Accessible.description: enabled ? "" : root.actionUnavailableReason(paneActions.resizeDown) }
        Controls.MenuItem { action: paneActions.focusDivider; Accessible.description: enabled ? "" : root.actionUnavailableReason(paneActions.focusDivider) }
        Controls.MenuSeparator {}
        Controls.MenuItem { action: groupInputAction; Accessible.description: enabled ? "" : root.actionUnavailableReason(groupInputAction) }
        Controls.MenuItem { action: privatePaneAction; Accessible.description: enabled ? "" : root.actionUnavailableReason(privatePaneAction) }
        Controls.MenuSeparator {}
        Controls.MenuItem { action: paneActions.moveToTab; Accessible.description: enabled ? "" : root.actionUnavailableReason(paneActions.moveToTab) }
        Controls.MenuItem { action: paneActions.detach; Accessible.description: enabled ? "" : root.actionUnavailableReason(paneActions.detach) }
        Controls.MenuItem { action: paneActions.close; Accessible.description: enabled ? "" : root.actionUnavailableReason(paneActions.close) }
    }

    component SavedPaneLayoutMenu: Controls.Menu {
        id: savedPaneLayoutMenu

        title: KI18n.i18nc("@title:menu", "Saved Pane Layouts")

        Instantiator {
            model: root.savedPaneLayoutTemplates

            delegate: Controls.MenuItem {
                required property int index
                required property var modelData

                objectName: "applyPaneLayoutTemplate_" + index
                text: modelData.name
                enabled: root.currentTab && root.currentTab.paneCount === modelData.layout.paneCount
                Accessible.description: enabled ? ""
                    : KI18n.i18nc("@info:accessibility", "This template requires %1 panes.", modelData.layout.paneCount)
                onTriggered: root.applySavedPaneLayoutTemplate(modelData)
            }

            onObjectAdded: (index, object) => savedPaneLayoutMenu.insertItem(index, object)
            onObjectRemoved: (index, object) => savedPaneLayoutMenu.removeItem(object)
        }

        Controls.MenuSeparator { visible: root.savedPaneLayoutTemplates.length > 0 }
        Controls.MenuItem {
            text: KI18n.i18nc("@action", "Manage Pane Layout Templates…")
            icon.name: "document-properties"
            onTriggered: root.showPaneLayoutTemplates()
        }
    }

    component OutputCommands: CommandMenu {
        title: KI18n.i18nc("@title:menu", "Output")

        Controls.MenuItem { action: recordingsAction }
        Controls.MenuItem { action: commandTimelineAction }
        Controls.MenuItem { action: attentionHistoryAction }
        Controls.MenuItem { action: paneMarksAction }
        Controls.MenuItem { action: outputWatchesAction }
        Controls.MenuSeparator {}
        Controls.MenuItem { action: previousPromptAction }
        Controls.MenuItem { action: nextPromptAction }
        Controls.MenuItem { action: copyCommandOutputAction }
        Controls.MenuItem { action: openLinkChooserAction }
        Controls.MenuItem { action: quickSelectAction }
        Controls.MenuItem { action: quickSelectWordsAction }
        Controls.MenuSeparator {}
        Controls.MenuItem { action: monitorActivityAction }
        Controls.MenuItem { action: monitorSilenceAction }
        Controls.MenuItem { action: activityOnceAction }
        Controls.MenuItem { action: silenceOnceAction }
        Controls.MenuSeparator {}
        Controls.MenuItem { action: clearHistoryAction }
        Controls.MenuItem { action: resetTerminalAction }
    }

    component ToolsCommands: CommandMenu {
        title: KI18n.i18nc("@title:menu", "Tools")

        Controls.MenuItem { action: sshAction }
        Controls.MenuItem { action: managedTunnelAction }
        Controls.MenuItem { action: remoteFilesAction }
        Controls.MenuItem { action: remoteSystemAction }
        Controls.MenuSeparator {}
        Controls.MenuItem { action: consoleToolsAction }
        Controls.MenuItem { action: projectToolsAction }
        Controls.MenuSeparator {}
        Controls.MenuItem { action: sessionShareAction }
        Controls.MenuItem { action: teamTransferAction }
        Controls.MenuItem { action: workflowTransferAction }
    }

    component SettingsCommands: CommandMenu {
        title: KI18n.i18nc("@title:menu", "Settings")

        Controls.MenuItem { action: settingsAction }
        Controls.MenuItem { action: notificationsAction }
        Controls.MenuSeparator {}
        Controls.MenuItem { action: sshAgentAction }
        Controls.MenuItem { action: credentialVaultAction }
    }

    component HelpCommands: CommandMenu {
        title: KI18n.i18nc("@title:menu", "Help")

        Controls.MenuItem { action: gettingStartedAction }
        Controls.MenuItem { action: workflowHelpAction }
        Controls.MenuItem { action: reportBugAction }
        Controls.MenuItem { action: aboutAction }
    }

    component TraditionalMenuBar: Controls.MenuBar {

        objectName: "traditionalMenuBar"
        readonly property alias fileMenu: traditionalFileMenu

        Keys.onEscapePressed: root.dismissTraditionalMenu()
        onActiveFocusChanged: {
            if (!activeFocus && root.menuBarRevealed)
                Qt.callLater(root.dismissTraditionalMenuIfFocusLeft);
        }

        FileCommands {
            id: traditionalFileMenu
            title: KI18n.i18nc("@title:menu", "&File")
            Controls.MenuItem { action: applicationQuitAction }
        }
        EditCommands {
            title: KI18n.i18nc("@title:menu", "&Edit")
        }
        ViewCommands {
            title: KI18n.i18nc("@title:menu", "&View")
        }
        TabsCommands {
            title: KI18n.i18nc("@title:menu", "&Tabs")
        }
        PanesCommands {
            title: KI18n.i18nc("@title:menu", "&Panes")
        }
        OutputCommands {
            title: KI18n.i18nc("@title:menu", "&Output")
        }
        ToolsCommands {
            title: KI18n.i18nc("@title:menu", "Too&ls")
        }
        SettingsCommands {
            title: KI18n.i18nc("@title:menu", "&Settings")
        }
        HelpCommands {
            title: KI18n.i18nc("@title:menu", "&Help")
            Controls.MenuSeparator {}
            Controls.MenuItem { action: actionPickerAction }
        }
    }

    Component {
        id: nativePresetFolderMenuComponent

        Platform.Menu {
            id: nativePresetFolderMenu

            required property var menuEntry
            property int rootMenuIndex: -1

            objectName: "newTabPresetFolder_" + menuEntry.path.replace(/\//g, "_")
            title: menuEntry.name
            icon.name: menuEntry.iconIsImage ? "" : menuEntry.icon
            icon.source: menuEntry.iconIsImage ? menuEntry.icon : ""

            Instantiator {
                model: nativePresetFolderMenu.menuEntry.entries.filter(item => item.kind === "preset")

                delegate: NativeMenuItem {
                    required property var modelData

                    readonly property int rootMenuIndex: nativePresetFolderMenu.menuEntry.entries
                        .findIndex(item => item.kind === "preset" && item.id === modelData.id)
                    readonly property var presetAction: presetActions.actions.find(item => item.paletteId === "preset:" + modelData.id)

                    action: presetAction
                    labelOverride: ""
                    hasIconOverride: !!modelData.icon
                    iconNameOverride: modelData.icon && !modelData.iconIsImage ? modelData.icon : ""
                    iconSourceOverride: modelData.icon && modelData.iconIsImage ? modelData.icon : ""
                }

                onObjectAdded: (index, object) => nativePresetFolderMenu.insertItem(object.rootMenuIndex, object)
                onObjectRemoved: (index, object) => nativePresetFolderMenu.removeItem(object)
            }

            Instantiator {
                model: nativePresetFolderMenu.menuEntry.entries.filter(item => item.kind === "action")

                delegate: NativeMenuItem {
                    required property var modelData
                    readonly property int rootMenuIndex: nativePresetFolderMenu.menuEntry.entries
                        .findIndex(item => item.kind === "action" && item.id === modelData.id)
                    objectName: "windowsTerminalAction_" + modelData.actionId
                    action: root.windowsTerminalMenuAction(modelData.appAction)
                    labelOverride: modelData.name
                    hasIconOverride: !!modelData.icon
                    iconNameOverride: modelData.icon && !modelData.iconIsImage ? modelData.icon : ""
                    iconSourceOverride: modelData.icon && modelData.iconIsImage ? modelData.icon : ""
                    onTriggered: {
                        if (modelData.appAction === "sendInputReviewAction")
                            root.reviewImportedMenuInput(modelData.name, modelData.inputText);
                    }
                }

                onObjectAdded: (index, object) => nativePresetFolderMenu.insertItem(object.rootMenuIndex, object)
                onObjectRemoved: (index, object) => nativePresetFolderMenu.removeItem(object)
            }

            Instantiator {
                model: nativePresetFolderMenu.menuEntry.entries.filter(item => item.kind === "separator")

                delegate: Platform.MenuSeparator {
                    required property var modelData

                    readonly property int rootMenuIndex: nativePresetFolderMenu.menuEntry.entries
                        .findIndex(item => item.kind === "separator" && item.id === modelData.id)

                    objectName: "newTabPresetSeparator_" + modelData.id
                }

                onObjectAdded: (index, object) => nativePresetFolderMenu.insertItem(object.rootMenuIndex, object)
                onObjectRemoved: (index, object) => nativePresetFolderMenu.removeItem(object)
            }

            Instantiator {
                model: nativePresetFolderMenu.menuEntry.entries.filter(item => item.kind === "folder")

                delegate: QtObject {
                    required property var modelData
                    property var createdMenu: null
                }

                onObjectAdded: (index, entry) => Qt.callLater(() => {
                    if (entry.createdMenu || !nativePresetFolderMenu.menuEntry.entries.some(item => item.kind === "folder" && item.path === entry.modelData.path))
                        return;
                    const menu = nativePresetFolderMenuComponent.createObject(nativePresetFolderMenu, {
                        menuEntry: entry.modelData,
                        rootMenuIndex: nativePresetFolderMenu.menuEntry.entries.findIndex(item => item.kind === "folder" && item.path === entry.modelData.path)
                    });
                    if (menu) {
                        entry.createdMenu = menu;
                        nativePresetFolderMenu.insertMenu(menu.rootMenuIndex, menu);
                    }
                })
                onObjectRemoved: (index, entry) => {
                    if (entry.createdMenu) {
                        nativePresetFolderMenu.removeMenu(entry.createdMenu);
                        entry.createdMenu.destroy();
                    }
                }
            }
        }
    }

    Loader {
        active: Kirigami.Settings.hasPlatformMenuBar && !root.focusMode

        sourceComponent: Platform.MenuBar {
            window: root

            Platform.Menu {
                title: KI18n.i18nc("@title:menu", "File")
                NativeMenuItem { action: newTabAction }
                Platform.Menu {
                    id: nativePresetsMenu

                    title: KI18n.i18nc("@title:menu", "New Tab with Preset")

                    Instantiator {
                        model: root.presetMenuRoots.filter(item => item.kind === "preset")

                        delegate: NativeMenuItem {
                            required property var modelData

                            readonly property int rootMenuIndex: root.presetMenuRoots.findIndex(item => item.kind === "preset" && item.id === modelData.id)
                            readonly property var presetAction: presetActions.actions.find(item => item.paletteId === "preset:" + modelData.id)

                            action: presetAction
                            hasIconOverride: !!modelData.icon
                            iconNameOverride: modelData.icon && !modelData.iconIsImage ? modelData.icon : ""
                            iconSourceOverride: modelData.icon && modelData.iconIsImage ? modelData.icon : ""
                        }

                        onObjectAdded: (index, object) => nativePresetsMenu.insertItem(object.rootMenuIndex, object)
                        onObjectRemoved: (index, object) => nativePresetsMenu.removeItem(object)
                    }

                    Instantiator {
                        model: root.presetMenuRoots.filter(item => item.kind === "action")

                        delegate: NativeMenuItem {
                            required property var modelData
                            readonly property int rootMenuIndex: root.presetMenuRoots.findIndex(item => item.kind === "action" && item.id === modelData.id)
                            objectName: "windowsTerminalAction_" + modelData.actionId
                            action: root.windowsTerminalMenuAction(modelData.appAction)
                            labelOverride: modelData.name
                            hasIconOverride: !!modelData.icon
                            iconNameOverride: modelData.icon && !modelData.iconIsImage ? modelData.icon : ""
                            iconSourceOverride: modelData.icon && modelData.iconIsImage ? modelData.icon : ""
                            onTriggered: {
                                if (modelData.appAction === "sendInputReviewAction")
                                    root.reviewImportedMenuInput(modelData.name, modelData.inputText);
                            }
                        }

                        onObjectAdded: (index, object) => nativePresetsMenu.insertItem(object.rootMenuIndex, object)
                        onObjectRemoved: (index, object) => nativePresetsMenu.removeItem(object)
                    }

                    Instantiator {
                        model: root.presetMenuRoots.filter(item => item.kind === "separator")

                        delegate: Platform.MenuSeparator {
                            required property var modelData

                            readonly property int rootMenuIndex: root.presetMenuRoots.findIndex(item => item.kind === "separator" && item.id === modelData.id)

                            objectName: "newTabPresetSeparator_" + modelData.id
                        }

                        onObjectAdded: (index, object) => nativePresetsMenu.insertItem(object.rootMenuIndex, object)
                        onObjectRemoved: (index, object) => nativePresetsMenu.removeItem(object)
                    }

                    Instantiator {
                        id: nativePresetFolderMenus

                        model: root.presetMenuRoots.filter(item => item.kind === "folder")

                        delegate: QtObject {
                            required property var modelData
                            property var createdMenu: null
                        }

                        onObjectAdded: (index, entry) => Qt.callLater(() => {
                            if (entry.createdMenu || !root.presetMenuRoots.some(item => item.kind === "folder" && item.path === entry.modelData.path))
                                return;
                            const menu = nativePresetFolderMenuComponent.createObject(nativePresetsMenu, {
                                menuEntry: entry.modelData,
                                rootMenuIndex: root.presetFolderIndex(root.presetMenuRoots, entry.modelData.path)
                            });
                            if (menu) {
                                entry.createdMenu = menu;
                                nativePresetsMenu.insertMenu(menu.rootMenuIndex, menu);
                            }
                        })
                        onObjectRemoved: (index, entry) => {
                            if (entry.createdMenu) {
                                nativePresetsMenu.removeMenu(entry.createdMenu);
                                entry.createdMenu.destroy();
                            }
                        }
                    }

                    Platform.MenuSeparator {}

                    Platform.MenuItem {
                        text: KI18n.i18nc("@action:inmenu", "Manage Presets…")
                        icon.name: "configure"
                        enabled: root.terminalActionsEnabled

                        onTriggered: settingsView.open("presets")
                    }
                }
                NativeMenuItem { action: newWindowAction }
                NativeMenuItem { action: quickTerminalAction }
                Platform.MenuSeparator {}
                NativeMenuItem { action: workspacesAction }
                NativeMenuItem { action: previousWorkspaceAction }
                Platform.MenuItem {
                    text: KI18n.i18nc("@action:inmenu", "Save Terminal Layout")
                    enabled: root.sessionModel.count > 0
                    onTriggered: root.saveTerminalLayout()
                }
                Platform.MenuItem {
                    text: KI18n.i18nc("@action:inmenu", "Restore Terminal Layout")
                    onTriggered: root.restoreTerminalLayout()
                }
                Platform.MenuSeparator {}
                NativeMenuItem { action: openDirectoryAction }
                NativeMenuItem { action: localFilesAction }
                NativeMenuItem { action: saveOutputAction }
                NativeMenuItem { action: saveSelectedOutputAction }
                NativeMenuItem { action: saveRedactedOutputAction }
                NativeMenuItem { action: printSelectionAction }
                Platform.MenuSeparator {}
                NativeMenuItem { action: closeTabAction }
                NativeMenuItem { action: applicationQuitAction; role: Platform.MenuItem.QuitRole }
            }

            NativeMenu {
                title: KI18n.i18nc("@title:menu", "Edit")
                actions: [copyAction, copyWithStylesAction, copyWithControlSequencesAction, renderSelectionNativelyAction, inlineDocumentAction, terminalDownloadsAction, pasteAction, pasteSlowAction,
                          advancedPasteAction, pasteEscapeSpecialAction, pasteFileBase64Action, pasteFasterAction, pasteSlowerAction,
                          pasteSlowFasterAction, pasteSlowSlowerAction, cancelSlowPasteAction, pasteSelectionAction, pasteHistoryAction, draftAction, runMacrosAction, menuSeparator,
                          selectAllAction, selectionModeAction, readOnlyAction, menuSeparator,
                          findAction, findNextAction, findPreviousAction, paneHistoryAction]
            }

            NativeMenu {
                title: KI18n.i18nc("@title:menu", "View")
                actions: [zoomInAction, zoomOutAction, resetZoomAction, toggleBackgroundOpacityAction, toggleRetroEffectAction, menuSeparator,
                          fullscreenAction, alwaysOnTopAction, autoHideTabBarAction, focusModeAction, menuSeparator,
                          sessionDetailsAction, localSystemAction]
            }

            NativeMenu {
                title: KI18n.i18nc("@title:menu", "Tabs")
                actions: [duplicateTabAction, closeOtherTabsAction, closeTabsAfterAction, menuSeparator, renameTabAction, organizeTabsAction, searchTabsAction, menuSeparator,
                          nextTabAction, previousTabAction, lastUsedTabAction, menuSeparator,
                          moveTabLeftAction, moveTabRightAction, detachTabAction]
            }

            NativeMenu {
                title: KI18n.i18nc("@title:menu", "Panes")
                actions: []

                NativeMenuItem { action: paneActions.splitRight; Accessible.description: enabled ? "" : root.actionUnavailableReason(paneActions.splitRight) }
                NativeMenuItem { action: paneActions.splitBelow; Accessible.description: enabled ? "" : root.actionUnavailableReason(paneActions.splitBelow) }
                NativeMenuItem { action: paneActions.splitAutomatically; Accessible.description: enabled ? "" : root.actionUnavailableReason(paneActions.splitAutomatically) }
                NativeMenuItem { action: paneActions.duplicate; Accessible.description: enabled ? "" : root.actionUnavailableReason(paneActions.duplicate) }
                Platform.MenuSeparator {}
                NativeMenuItem { action: searchPanesAction; Accessible.description: enabled ? "" : root.actionUnavailableReason(searchPanesAction) }
                NativeMenuItem { action: paneActions.maximize; Accessible.description: enabled ? "" : root.actionUnavailableReason(paneActions.maximize) }
                NativeMenuItem { action: paneActions.equalize; Accessible.description: enabled ? "" : root.actionUnavailableReason(paneActions.equalize) }
                NativeMenuItem { action: paneActions.undoLayout; Accessible.description: enabled ? "" : root.actionUnavailableReason(paneActions.undoLayout) }
                NativeMenuItem { action: paneActions.redoLayout; Accessible.description: enabled ? "" : root.actionUnavailableReason(paneActions.redoLayout) }
                NativeMenuItem { action: paneActions.stack; Accessible.description: enabled ? "" : root.actionUnavailableReason(paneActions.stack) }
                NativeMenuItem { action: paneActions.floatPane; Accessible.description: enabled ? "" : root.actionUnavailableReason(paneActions.floatPane) }
                NativeMenuItem { action: paneActions.toggleFloatingPanes; Accessible.description: enabled ? "" : root.actionUnavailableReason(paneActions.toggleFloatingPanes) }
                NativeMenuItem { action: paneActions.pinFloatingPane; Accessible.description: enabled ? "" : root.actionUnavailableReason(paneActions.pinFloatingPane) }
                NativeMenuItem { action: paneActions.moveFloatingLeft; Accessible.description: root.actionUnavailableReason(paneActions.moveFloatingLeft) }
                NativeMenuItem { action: paneActions.moveFloatingRight; Accessible.description: root.actionUnavailableReason(paneActions.moveFloatingRight) }
                NativeMenuItem { action: paneActions.moveFloatingUp; Accessible.description: root.actionUnavailableReason(paneActions.moveFloatingUp) }
                NativeMenuItem { action: paneActions.moveFloatingDown; Accessible.description: root.actionUnavailableReason(paneActions.moveFloatingDown) }
                NativeMenuItem { action: paneActions.resizeFloatingLeft; Accessible.description: root.actionUnavailableReason(paneActions.resizeFloatingLeft) }
                NativeMenuItem { action: paneActions.resizeFloatingRight; Accessible.description: root.actionUnavailableReason(paneActions.resizeFloatingRight) }
                NativeMenuItem { action: paneActions.resizeFloatingUp; Accessible.description: root.actionUnavailableReason(paneActions.resizeFloatingUp) }
                NativeMenuItem { action: paneActions.resizeFloatingDown; Accessible.description: root.actionUnavailableReason(paneActions.resizeFloatingDown) }
                NativeMenuItem { action: paneActions.arrangeColumns; Accessible.description: enabled ? "" : root.actionUnavailableReason(paneActions.arrangeColumns) }
                NativeMenuItem { action: paneActions.arrangeRows; Accessible.description: enabled ? "" : root.actionUnavailableReason(paneActions.arrangeRows) }
                NativeMenuItem { action: paneActions.arrangeGrid; Accessible.description: enabled ? "" : root.actionUnavailableReason(paneActions.arrangeGrid) }
                NativeMenuItem { action: paneActions.arrangeMainLeft; Accessible.description: enabled ? "" : root.actionUnavailableReason(paneActions.arrangeMainLeft) }
                NativeMenuItem { action: paneActions.arrangeMainTop; Accessible.description: enabled ? "" : root.actionUnavailableReason(paneActions.arrangeMainTop) }
                Platform.MenuSeparator {}
                NativeMenuItem { action: paneActions.resizeLeft; Accessible.description: enabled ? "" : root.actionUnavailableReason(paneActions.resizeLeft) }
                NativeMenuItem { action: paneActions.resizeRight; Accessible.description: enabled ? "" : root.actionUnavailableReason(paneActions.resizeRight) }
                NativeMenuItem { action: paneActions.resizeUp; Accessible.description: enabled ? "" : root.actionUnavailableReason(paneActions.resizeUp) }
                NativeMenuItem { action: paneActions.resizeDown; Accessible.description: enabled ? "" : root.actionUnavailableReason(paneActions.resizeDown) }
                NativeMenuItem { action: paneActions.focusDivider; Accessible.description: enabled ? "" : root.actionUnavailableReason(paneActions.focusDivider) }
                Platform.MenuSeparator {}
                NativeMenuItem { action: groupInputAction; Accessible.description: enabled ? "" : root.actionUnavailableReason(groupInputAction) }
                NativeMenuItem { action: privatePaneAction; Accessible.description: enabled ? "" : root.actionUnavailableReason(privatePaneAction) }
                Platform.MenuSeparator {}
                NativeMenuItem { action: paneActions.moveToTab; Accessible.description: enabled ? "" : root.actionUnavailableReason(paneActions.moveToTab) }
                NativeMenuItem { action: paneActions.detach; Accessible.description: enabled ? "" : root.actionUnavailableReason(paneActions.detach) }
                NativeMenuItem { action: paneActions.close; Accessible.description: enabled ? "" : root.actionUnavailableReason(paneActions.close) }
            }

            NativeMenu {
                title: KI18n.i18nc("@title:menu", "Output")
                actions: [recordingsAction, commandTimelineAction, attentionHistoryAction, paneMarksAction, outputWatchesAction, menuSeparator,
                          previousPromptAction, nextPromptAction, copyCommandOutputAction, openLinkChooserAction, quickSelectAction, quickSelectWordsAction, menuSeparator,
                          monitorActivityAction, monitorSilenceAction, activityOnceAction, silenceOnceAction, menuSeparator,
                          clearHistoryAction, resetTerminalAction]
            }

            NativeMenu {
                title: KI18n.i18nc("@title:menu", "Tools")
                actions: [sshAction, managedTunnelAction, remoteFilesAction, remoteSystemAction, menuSeparator,
                          consoleToolsAction, projectToolsAction, menuSeparator,
                          sessionShareAction, teamTransferAction, workflowTransferAction]
            }

            Platform.Menu {
                title: KI18n.i18nc("@title:menu", "Settings")
                NativeMenuItem { action: settingsAction; role: Platform.MenuItem.PreferencesRole }
                NativeMenuItem { action: notificationsAction }
                Platform.MenuSeparator {}
                NativeMenuItem { action: sshAgentAction }
                NativeMenuItem { action: credentialVaultAction }
            }

            Platform.Menu {
                title: KI18n.i18nc("@title:menu", "Help")
                NativeMenuItem { action: actionPickerAction }
                NativeMenuItem { action: gettingStartedAction }
                NativeMenuItem { action: workflowHelpAction }
                NativeMenuItem { action: reportBugAction }
                NativeMenuItem { action: aboutAction; role: Platform.MenuItem.AboutRole }
            }
        }
    }

    Connections {
        target: root.desktopIntegration

        function onWindowBlockedChanged(): void {
            root.focusTerminal();
        }
    }

    Instantiator {
        model: 9

        delegate: Kirigami.Action {
            required property int index

            AC.ActionCollection.collection: "io.github.snapetech_org.kwing.tabs"
            AC.ActionCollection.action: "tab_" + (index + 1)
            enabled: root.terminalActionsEnabled && root.sessionModel.count > 1 && index < root.sessionModel.count

            onTriggered: {
                root.sessionModel.currentIndex = index;
                root.focusTerminal();
            }
        }
    }

    Settings.ConfigurationView {
        id: settingsView

        objectName: "settingsView"
        window: root
        modules: [
            Settings.ConfigurationModule {
                moduleId: "appearance"
                text: KI18n.i18nc("@title", "Appearance")
                icon.name: "preferences-desktop-theme-global"
                page: () => Qt.createComponent("io.github.snapetech_org.kwing", "AppearanceSettings")
                initialProperties: () => ({
                    appSettings: root.appSettings,
                    terminalPalettes: root.terminalPalettes,
                    autoHideTabBarAction: autoHideTabBarAction,
                    desktopWallpaperAvailable: Qt.binding(() => !!wallpaperLoader.item?.available),
                    desktopWallpaperReady: Qt.binding(() => !!wallpaperLoader.item?.ready)
                })
            },

            Settings.ConfigurationModule {
                moduleId: "behavior"
                text: KI18n.i18nc("@title", "Behavior")
                icon.name: "preferences-system"
                page: () => Qt.createComponent("io.github.snapetech_org.kwing", "BehaviorSettings")
                initialProperties: () => ({ appSettings: root.appSettings, windowManager: root.windowManager })
            },

            Settings.ConfigurationModule {
                moduleId: "terminal"
                text: KI18n.i18nc("@title", "Terminal")
                icon.name: "utilities-terminal"
                page: () => Qt.createComponent("io.github.snapetech_org.kwing", "TerminalSettings")
                initialProperties: () => ({ appSettings: root.appSettings })
            },

            Settings.ConfigurationModule {
                moduleId: "automation"
                text: KI18n.i18nc("@title", "Automation")
                icon.name: "security-high"
                page: () => Qt.createComponent("io.github.snapetech_org.kwing", "AutomationSettings")
                initialProperties: () => ({ automationGrantStore: root.windowManager.automationGrantStore })
            },

            Settings.ConfigurationModule {
                moduleId: "presets"
                text: KI18n.i18nc("@title", "Presets")
                icon.name: "view-list-details"
                page: () => Qt.createComponent("io.github.snapetech_org.kwing", "PresetsSettings")
                initialProperties: () => ({ appSettings: root.appSettings, terminalPresets: root.terminalPresets, terminalPalettes: root.terminalPalettes, editor: root.windowManager.presetEditorFor(root.sessionModel), sessionModel: root.sessionModel })
            },

            Settings.ConfigurationModule {
                moduleId: "keyboard"
                text: KI18n.i18nc("@title", "Keyboard")
                icon.name: "input-keyboard"
                page: () => Qt.createComponent("io.github.snapetech_org.kwing", "KeyboardSettings")
                initialProperties: () => ({ windowManager: root.windowManager, appSettings: root.appSettings, terminalPresets: root.terminalPresets })
            }
        ]
    }

    PaneDrag {
        id: paneDrag

        windowManager: root.windowManager
        sessions: root.sessionModel
        enabled: root.visible && root.terminalActionsEnabled
    }

    pageStack.globalToolBar.style: Kirigami.ApplicationHeaderStyle.None
    pageStack.layers.Accessible.ignored: true

    pageStack.initialPage: Kirigami.Page {
        id: terminalPage

        padding: 0
        Accessible.ignored: true

        // Append tab drops not handled by a child drop area.
        background: DropArea {
            objectName: "terminalWindowDropArea"
            enabled: root.terminalActionsEnabled && root.windowManager !== null
            keys: ["application/x-kwi-terminal-tab"]

            onEntered: event => {
                event.accepted = root.windowManager !== null
                    && root.windowManager.acceptsDrag(event.getDataAsString("application/x-kwi-terminal-tab"))
                    && root.sessionModel.indexOfTab(root.windowManager.draggedTab) < 0;
            }

            onDropped: event => {
                event.accepted = false;

                if (root.windowManager !== null && root.windowManager.dropTab(event.getDataAsString("application/x-kwi-terminal-tab"), root.sessionModel, root.sessionModel.count))
                    event.accept(Qt.MoveAction);
            }
        }

        title: KI18n.i18nc("@title", "Terminal")

        Item {
            anchors.fill: parent

            Controls.ToolBar {
                id: terminalToolBar

                objectName: "terminalToolBar"
                // Keep the shared edge with the terminal on whole physical pixels.
                height: root.focusMode ? 0 : Math.floor(implicitHeight * tabFrame.dpr) / tabFrame.dpr
                clip: true
                anchors.left: parent.left
                anchors.right: parent.right
                y: root.appSettings.tabBarPosition === AppSettings.Bottom ? Math.round((parent.height - height) * tabFrame.dpr) / tabFrame.dpr : 0
                position: root.appSettings.tabBarPosition === AppSettings.Bottom ? Controls.ToolBar.Footer : Controls.ToolBar.Header
                leftPadding: Kirigami.Units.smallSpacing / 2
                rightPadding: Kirigami.Units.smallSpacing / 2
                topPadding: !root.tabsOnLeft && position === Controls.ToolBar.Footer ? sessionTabs.outerPadding : 0
                bottomPadding: !root.tabsOnLeft && position === Controls.ToolBar.Header ? sessionTabs.outerPadding : 0
                Kirigami.Theme.colorSet: position === Controls.ToolBar.Header ? Kirigami.Theme.Header : Kirigami.Theme.Window
                Kirigami.Theme.inherit: false

                background: Rectangle {
                    objectName: "terminalToolBarBackground"
                    color: root.appSettings.useAcrylicInTabRow
                        ? Qt.alpha(Kirigami.Theme.backgroundColor, 0.5)
                        : Kirigami.Theme.backgroundColor
                }

                Item {
                    id: tabFrame

                    objectName: "terminalTabFrame"
                    parent: terminalToolBar
                    anchors.left: parent.left
                    anchors.right: parent.right
                    y: terminalToolBar.position === Controls.ToolBar.Footer ? 0 : terminalToolBar.height - height
                    height: Math.max(1, Math.floor(dpr)) / dpr
                    Kirigami.Theme.colorSet: Kirigami.Theme.Window
                    Kirigami.Theme.inherit: false
                    z: 1

                    readonly property real dpr: typeof root.devicePixelRatio === "number" ? root.devicePixelRatio : Screen.devicePixelRatio
                    readonly property real tabOrigin: terminalToolBar.contentItem.x + toolbarTabSlot.x
                    readonly property real gapStart: root.tabsOnLeft || !root.tabBarVisible ? width : Math.max(0, Math.min(width, Math.round((tabOrigin + sessionTabs.selectedTabStart) * dpr) / dpr))
                    readonly property real gapEnd: Math.max(gapStart, Math.min(width, Math.round((tabOrigin + sessionTabs.selectedTabEnd) * dpr) / dpr))

                    Kirigami.Separator {
                        width: tabFrame.gapStart
                        height: tabFrame.height
                    }

                    Kirigami.Separator {
                        x: tabFrame.gapEnd
                        width: tabFrame.width - x
                        height: tabFrame.height
                    }
                }

                contentItem: RowLayout {
                    objectName: "terminalToolBarContents"
                    spacing: Kirigami.Units.smallSpacing / 2

                    Controls.ToolButton {
                        action: newTabAction
                        objectName: "newTabButton"

                        // Terminal Alt keys are reserved for explicitly configured shortcuts.
                        Kirigami.MnemonicData.enabled: false
                        display: Controls.AbstractButton.IconOnly
                        icon.width: Kirigami.Units.iconSizes.small
                        icon.height: Kirigami.Units.iconSizes.small
                        Controls.ToolTip.text: newTabAction.text + (newTabAction.shortcut ? " (" + newTabAction.shortcut + ")" : "")
                        Controls.ToolTip.visible: hovered || activeFocus
                        Controls.ToolTip.delay: Kirigami.Units.toolTipDelay
                    }

                    MenuButton {
                        id: presetMenuButton

                        objectName: "newTabPresetButton"
                        // Keep discovery reachable even before its first on-demand listing.
                        visible: true
                        enabled: root.terminalActionsEnabled
                        text: KI18n.i18nc("@action:button", "New Tab with Preset")
                        icon.name: "arrow-down"
                        Controls.ToolTip.text: text

                        menuComponent: NewTabPresetMenu {
                            modal: true
                            dim: false

                            objectName: "newTabPresetMenu"
                            y: root.appSettings.tabBarPosition === AppSettings.Bottom ? -height : presetMenuButton.height
                        }
                    }

                    Item {
                        id: toolbarTabSlot

                        Layout.fillWidth: true
                        Layout.fillHeight: true
                        implicitHeight: root.tabsOnLeft || !root.tabBarVisible ? 0 : sessionTabs.implicitHeight
                    }

                    MenuButton {
                        id: menuButton

                        objectName: "applicationMenuButton"
                        icon.name: "application-menu"
                        text: KI18n.i18nc("@action:button", "Application Menu")
                        Controls.ToolTip.text: !root.useLocalMenuBar && menuAction.shortcut ? text + " (" + menuAction.shortcut + ")" : text

                        menuComponent: Controls.Menu {
                            id: applicationMenu

                            objectName: "applicationMenu"
                            popupType: Controls.Popup.Window

                            // Qt positions popup windows within the display, but does not
                            // shrink them if their contents are taller than the work area.
                            height: Math.min(implicitHeight, Math.max(1,
                                Math.min(menuButton.Screen.height, menuButton.Screen.desktopAvailableHeight)
                                + Math.min(0, topInset) + Math.min(0, bottomInset)))

                            readonly property ListView menuItems: contentItem as ListView
                            property WheelHandler menuWheelHandler

                            onOpened: {
                                // The menu mixes item and separator heights. Keep its geometry
                                // stable as rows move in and out of the clipped viewport.
                                if (menuItems) {
                                    menuItems.cacheBuffer = Math.ceil(menuItems.contentHeight);
                                    if (!menuWheelHandler) {
                                        menuWheelHandler = menuWheelHandlerComponent.createObject(menuItems) as WheelHandler;
                                    }
                                }
                            }

                            Component {
                                id: menuWheelHandlerComponent

                                WheelHandler {
                                    parent: applicationMenu.menuItems
                                    target: null
                                    acceptedDevices: PointerDevice.Mouse | PointerDevice.TouchPad
                                    enabled: applicationMenu.menuItems.contentHeight > applicationMenu.menuItems.height

                                    // Apply input directly instead of letting Flickable turn it
                                    // into a velocity or continue a trackpad momentum phase.
                                    onWheel: event => {
                                        if (event.phase === Qt.ScrollMomentum)
                                            return;

                                        const view = applicationMenu.menuItems;
                                        const rowHeight = applicationMenu.itemAt(0)?.height || Kirigami.Units.gridUnit;
                                        const delta = event.pixelDelta.y || event.angleDelta.y / 120
                                            * Application.styleHints.wheelScrollLines * rowHeight;
                                        const end = view.originY + view.contentHeight - view.height;
                                        view.contentY = Math.max(view.originY, Math.min(end, view.contentY - delta));
                                    }
                                }
                            }

                            // A hovered row can be partially clipped while scrolling. Keep
                            // ListView from moving the viewport to reveal it on every hover.
                            Binding {
                                target: applicationMenu.menuItems
                                property: "highlightFollowsCurrentItem"
                                value: false
                                when: applicationMenu.menuItems !== null
                            }

                            // Let Menu handle arrow keys so it can distinguish keyboard
                            // selection from pointer hover and reveal the selected row.
                            Binding {
                                target: applicationMenu.menuItems
                                property: "keyNavigationEnabled"
                                value: false
                                when: applicationMenu.menuItems !== null
                            }

                            onCurrentIndexChanged: {
                                const item = itemAt(currentIndex) as Controls.MenuItem;
                                if (item && (item.focusReason === Qt.TabFocusReason
                                             || item.focusReason === Qt.BacktabFocusReason)) {
                                    menuItems?.positionViewAtIndex(currentIndex, ListView.Contain);
                                }
                            }

                            y: root.appSettings.tabBarPosition === AppSettings.Bottom ? -height : menuButton.height

                            // A modal popup window sends WindowBlocked to the terminal,
                            // disabling the very actions offered by this menu.
                            modal: false
                            dim: false

                            Controls.MenuItem { action: actionPickerAction }
                            Controls.MenuSeparator {}
                            FileCommands {}
                            EditCommands {}
                            ViewCommands {}
                            TabsCommands {}
                            PanesCommands {}
                            OutputCommands {}
                            ToolsCommands {}
                            SettingsCommands {}
                            HelpCommands {}
                            Controls.MenuSeparator {}
                            Controls.MenuItem { action: applicationQuitAction }
                        }
                    }
                }
            }

            // Use the same tab strip and actions in the toolbar and sidebar.
            TerminalTabs {
                id: sessionTabs

                parent: root.tabsOnLeft ? sideTabRail : toolbarTabSlot
                anchors.fill: parent
                anchors.margins: root.tabsOnLeft ? Kirigami.Units.smallSpacing : 0
                visible: root.tabBarVisible
                vertical: root.tabsOnLeft
                enabled: root.terminalActionsEnabled
                sessions: root.sessionModel
                dragController: root.windowManager
                position: root.appSettings.tabBarPosition === AppSettings.Bottom ? Controls.TabBar.Footer : Controls.TabBar.Header
                tabWidthMode: root.appSettings.tabWidthMode
                outerPadding: root.tabsOnLeft || root.visibility === Window.FullScreen ? 0 : tabFrame.height
                showStatusIcons: root.appSettings.showTabStatusIcons

                onNewTabRequested: newTabAction.trigger()
                onActivated: index => {
                    root.sessionModel.currentIndex = index;
                    root.focusTerminal();
                }

                onContextRequested: tab => {
                    const tabMenu = tabMenuLoader.load() as TabMenu;
                    tabMenu.targetTab = tab;
                    tabMenu.popup();
                }

                onRenameRequested: index => {
                    root.sessionModel.currentIndex = index;
                    root.showRename(root.sessionModel.currentTab);
                }
            }

            Item {
                id: sideTabRail

                visible: root.tabsOnLeft && root.tabBarVisible
                width: Kirigami.Units.gridUnit * 8
                anchors.left: parent.left
                anchors.top: terminalToolBar.bottom
                anchors.bottom: parent.bottom

                Rectangle {
                    anchors.fill: parent
                    color: Kirigami.Theme.backgroundColor
                }

                Kirigami.Separator {
                    anchors.right: parent.right
                    anchors.top: parent.top
                    anchors.bottom: parent.bottom
                }
            }

            ColumnLayout {
                id: terminalMessages

                height: root.focusMode ? 0 : Math.floor(implicitHeight * tabFrame.dpr) / tabFrame.dpr
                clip: true
                anchors.left: sideTabRail.visible ? sideTabRail.right : parent.left
                anchors.right: parent.right
                anchors.top: root.appSettings.tabBarPosition !== AppSettings.Bottom ? terminalToolBar.bottom : parent.top
                spacing: 0

                // Do not seize terminal focus or block actions on first launch.
                // The getting-started tour opens only by explicit user choice.
                Loader {
                    id: gettingStartedHintLoader
                    objectName: "gettingStartedHintLoader"

                    Layout.fillWidth: true
                    active: (root.gettingStartedHintEligible && !root.quickTerminalWindow
                        && !root.appSettings.gettingStartedTourSeen && !!root.currentSession
                        && !root.currentSession.alternateScreen) || item !== null

                    sourceComponent: Kirigami.InlineMessage {
                        objectName: "gettingStartedHint"
                        visible: root.gettingStartedHintEligible && !root.quickTerminalWindow
                            && !root.appSettings.gettingStartedTourSeen && !!root.currentSession
                            && !root.currentSession.alternateScreen
                        type: Kirigami.MessageType.Information
                        text: KI18n.i18nc("@info", "New to kwiNG? Discover tabs, panes, shortcuts and workspace tools.")
                        actions: [
                            Kirigami.Action {
                                text: KI18n.i18nc("@action", "Getting Started")
                                onTriggered: root.showGettingStarted()
                            },
                            Kirigami.Action {
                                text: KI18n.i18nc("@action", "Dismiss")
                                onTriggered: root.dismissGettingStarted()
                            }
                        ]
                    }
                }

                Kirigami.InlineMessage {
                    Layout.fillWidth: true
                    visible: root.currentSession?.recording ?? false
                    type: Kirigami.MessageType.Warning
                    text: root.currentSession?.recordingPaused
                        ? KI18n.i18nc("@info", "Recording paused")
                        : KI18n.i18nc("@info", "Recording incoming output")
                    actions: [
                        Kirigami.Action {
                            text: root.currentSession?.recordingPaused ? KI18n.i18nc("@action", "Resume") : KI18n.i18nc("@action", "Pause")
                            onTriggered: if (root.currentSession) root.currentSession.pauseRecording(!root.currentSession.recordingPaused)
                        },
                        Kirigami.Action {
                            text: KI18n.i18nc("@action", "Stop and Save")
                            onTriggered: if (root.currentSession) root.currentSession.stopRecording()
                        }
                    ]
                }

                Kirigami.InlineMessage {
                    Layout.fillWidth: true
                    visible: (root.sessionSharing?.hosting ?? false) || (root.sessionSharing?.joining ?? false)
                    type: Kirigami.MessageType.Warning
                    text: root.sessionSharing?.paused ? KI18n.i18nc("@info","Session sharing paused — no new screen or text is being sent") : root.sessionSharing?.hosting ? KI18n.i18nc("@info", "Session sharing active — terminal graphics and text may be visible to guests") : KI18n.i18nc("@info", "Connected to a shared terminal")
                    actions: [
                        Kirigami.Action { text: KI18n.i18nc("@action", "Review"); onTriggered: sessionShareDialog.load().open() },
                        Kirigami.Action { text: KI18n.i18nc("@action", "Stop"); onTriggered: root.sessionSharing?.stop() }
                    ]
                }

                Kirigami.InlineMessage {
                    Layout.fillWidth: true
                    visible: (root.currentSession?.reconnectStatus.length ?? 0) > 0
                    type: root.currentSession?.reconnectPending ? Kirigami.MessageType.Warning : Kirigami.MessageType.Information
                    text: root.currentSession?.reconnectStatus ?? ""
                    actions: [Kirigami.Action {
                        text: KI18n.i18nc("@action", "Disable reconnect")
                        onTriggered: root.currentSession?.cancelReconnect()
                    }]
                }

                TerminalSearchBar {
                    id: findBar

                    visible: root.findVisible
                    Layout.fillWidth: true
                    terminal: root.terminal
                    text: workspace.activeContent ? workspace.activeContent.searchText : ""
                    tabBarAtTop: root.appSettings.tabBarPosition !== AppSettings.Bottom

                    onQueryEdited: query => {
                        if (workspace.activeContent)
                            workspace.activeContent.searchText = query;
                    }
                    allowWorkspaceSearch: true
                    onWorkspaceSearchRequested: {
                        const historyDialog = paneHistoryDialog.load();
                        historyDialog.initialQuery = text;
                        historyDialog.open();
                    }
                    onCloseRequested: root.hideFind()
                }

                Kirigami.InlineMessage {
                    Layout.fillWidth: true
                    position: Kirigami.InlineMessage.Position.Header
                    visible: false
                    type: Kirigami.MessageType.Error
                    text: TextFormatting.plainTextToHtml(root.desktopIntegration.errorString)
                    Accessible.role: Accessible.StatusBar
                    Accessible.name: root.desktopIntegration.errorString
                    showCloseButton: true

                    onTextChanged: {
                        visible = text.length > 0;
                        if (visible && root.desktopIntegration.errorString.length > 0)
                            Accessible.announce(root.desktopIntegration.errorString, Accessible.Polite);
                    }
                    onVisibleChanged: {
                        if (!visible && text.length > 0) {
                            root.desktopIntegration.clearError();
                        }
                    }
                }

                Controls.Label {
                    objectName: "keyboardModeStatus"
                    Layout.fillWidth: true
                    visible: root.activeKeyboardMode.length > 0
                    padding: Kirigami.Units.smallSpacing
                    horizontalAlignment: Text.AlignHCenter
                    text: root.activeKeyboardMode === "pane"
                        ? KI18n.i18nc("@info", "Pane mode · H/J/K/L focus · Shift+H/J/K/L resize · R/D split · M maximize · X close · Esc exits · %1 ms timeout", root.appSettings.keyModeTimeoutMs)
                        : root.activeKeyboardMode === "tab"
                            ? KI18n.i18nc("@info", "Tab mode · [/] switch · Shift+[/] move · T new · C close · E rename · Esc exits · %1 ms timeout", root.appSettings.keyModeTimeoutMs)
                            : KI18n.i18nc("@info", "%1 mode · %2 · Esc exits · %3 ms timeout",
                                root.activeCustomKeyboardMode ? root.activeCustomKeyboardMode.name : KI18n.i18nc("@info", "Custom"),
                                root.activeCustomKeyboardModeSummary(),
                                root.activeCustomKeyboardMode ? root.activeCustomKeyboardMode.timeoutMs : root.appSettings.keyModeTimeoutMs)
                    Accessible.role: Accessible.StatusBar
                    Accessible.name: text
                    Accessible.description: KI18n.i18nc("@info:accessibility", "Unmapped keys continue to the terminal. Use Escape to leave this shortcut mode.")
                    background: Rectangle {
                        color: Kirigami.Theme.alternateBackgroundColor
                        border.color: Kirigami.Theme.separatorColor
                    }
                }
            }

            TerminalWorkspace {
                id: workspace

                focus: true
                anchors.left: terminalMessages.left
                anchors.right: parent.right
                anchors.top: terminalMessages.bottom
                anchors.bottom: root.appSettings.tabBarPosition === AppSettings.Bottom ? terminalToolBar.top : parent.bottom
                tab: root.currentTab
                windowManager: root.windowManager
                sessions: root.sessionModel
                desktopWallpaperSource: root.profileDesktopWallpaperSource
                profileBackgroundImageAcrossWindow: root.profileBackgroundImageAcrossWindowActive
                dropEnabled: root.terminalActionsEnabled

                onDragPaneRequested: (session, header, hotSpot) => paneDrag.start(session, header as PaneHeader, hotSpot)

                onClosePaneRequested: session => root.sessionModel.closePane(session)
                onPaneMenuRequested: position => (paneMenuLoader.load() as Controls.Menu).popup(workspace, position.x, position.y)
                onMultilinePasteRequested: (origin, text) => {
                    const pasteDialog = pasteLoader.load() as PasteDialog;
                    pasteDialog.targetSession = origin;
                    pasteDialog.pasteContent = text;
                    pasteDialog.slowPaste = false;
                    pasteDialog.open();
                }
                onTabsToSpacesPasteRequested: (origin, text, slowPaste) => {
                    const dialog = pasteTabsLoader.load() as PasteTabsDialog;
                    dialog.targetSession = origin;
                    dialog.pasteContent = text;
                    dialog.slowPaste = slowPaste;
                    dialog.open();
                }
                onTerminalFileTransferProgressReceived: (origin, transferId, fileName, receivedBytes, advertisedSize, active) => root.updateTerminalDownloadProgress(origin, transferId, fileName, receivedBytes, advertisedSize, active)
                onTerminalFileTransferReceived: (origin, transferId, fileName, contents, byteCount) => root.queueTerminalDownload(origin, transferId, fileName, contents, byteCount)
                onTerminalFileTransferProgressCancelled: origin => root.cancelTerminalDownloadProgress(origin)
                onTerminalInlineDocumentReceived: (origin, fileName, sourcePath, text, mode, markdown) => root.rememberInlineDocument(origin, fileName, sourcePath, text, mode, markdown)
                onSlowMultilinePasteRequested: (origin, text) => {
                    const pasteDialog = pasteLoader.load() as PasteDialog;
                    pasteDialog.targetSession = origin;
                    pasteDialog.pasteContent = text;
                    pasteDialog.slowPaste = true;
                    pasteDialog.open();
                }

                onContextMenuRequested: (view, position) => (terminalMenuLoader.load() as TerminalMenu).showFor(view, position)

                onLinkActivated: url => root.desktopIntegration.openUrl(url)
                onTerminalChanged: {
                    if (!root.findVisible)
                        root.focusTerminal();
                }

                PopupLoader {
                    id: paneMenuLoader

                    sourceComponent: Controls.Menu {
                        objectName: "paneMenu"
                        title: KI18n.i18nc("@title:menu", "Pane")
                        onClosed: root.focusTerminal()

                        Controls.MenuItem { action: paneActions.splitRight }
                        Controls.MenuItem { action: paneActions.splitBelow }
                        Controls.MenuItem { action: paneActions.splitAutomatically }
                        Controls.MenuItem { action: paneActions.duplicate; Accessible.description: root.actionUnavailableReason(paneActions.duplicate) }
                        Controls.MenuSeparator {}
                        Controls.MenuItem { action: paneActions.undoLayout; Accessible.description: root.actionUnavailableReason(paneActions.undoLayout) }
                        Controls.MenuItem { action: paneActions.redoLayout; Accessible.description: root.actionUnavailableReason(paneActions.redoLayout) }
                        Controls.MenuItem { action: paneActions.stack; Accessible.description: root.actionUnavailableReason(paneActions.stack) }
                        Controls.MenuItem { action: paneActions.floatPane; Accessible.description: root.actionUnavailableReason(paneActions.floatPane) }
                        Controls.MenuItem { action: paneActions.toggleFloatingPanes; Accessible.description: root.actionUnavailableReason(paneActions.toggleFloatingPanes) }
                        Controls.MenuItem { action: paneActions.pinFloatingPane; Accessible.description: root.actionUnavailableReason(paneActions.pinFloatingPane) }
                        Controls.Menu {
                            title: KI18n.i18nc("@title:menu", "Move Floating Pane")
                            enabled: paneActions.moveFloatingLeft.enabled
                            Controls.MenuItem { action: paneActions.moveFloatingLeft }
                            Controls.MenuItem { action: paneActions.moveFloatingRight }
                            Controls.MenuItem { action: paneActions.moveFloatingUp }
                            Controls.MenuItem { action: paneActions.moveFloatingDown }
                        }
                        Controls.Menu {
                            title: KI18n.i18nc("@title:menu", "Resize Floating Pane")
                            enabled: paneActions.resizeFloatingLeft.enabled
                            Controls.MenuItem { action: paneActions.resizeFloatingLeft }
                            Controls.MenuItem { action: paneActions.resizeFloatingRight }
                            Controls.MenuItem { action: paneActions.resizeFloatingUp }
                            Controls.MenuItem { action: paneActions.resizeFloatingDown }
                        }
                        Controls.MenuSeparator {}
                        Controls.Menu {
                            title: KI18n.i18nc("@title:menu", "Arrange Panes")
                            enabled: root.currentTab && root.currentTab.paneCount > 1
                            Controls.MenuItem { action: paneActions.arrangeColumns }
                            Controls.MenuItem { action: paneActions.arrangeRows }
                            Controls.MenuItem { action: paneActions.arrangeGrid }
                            Controls.MenuItem { action: paneActions.arrangeMainLeft }
                            Controls.MenuItem { action: paneActions.arrangeMainTop }
                        }
                        Controls.MenuItem { action: paneActions.saveLayoutTemplate }
                        SavedPaneLayoutMenu {}
                        Controls.MenuItem { action: paneActions.resizeLeft; Accessible.description: root.actionUnavailableReason(paneActions.resizeLeft) }
                        Controls.MenuItem { action: paneActions.resizeRight; Accessible.description: root.actionUnavailableReason(paneActions.resizeRight) }
                        Controls.MenuItem { action: paneActions.resizeUp; Accessible.description: root.actionUnavailableReason(paneActions.resizeUp) }
                        Controls.MenuItem { action: paneActions.resizeDown; Accessible.description: root.actionUnavailableReason(paneActions.resizeDown) }
                        Controls.MenuItem { action: paneActions.focusDivider; Accessible.description: root.actionUnavailableReason(paneActions.focusDivider) }
                        Controls.MenuSeparator {}
                        Controls.MenuItem { action: paneActions.moveToTab; Accessible.description: root.actionUnavailableReason(paneActions.moveToTab) }
                        Controls.MenuItem { action: paneActions.detach; Accessible.description: root.actionUnavailableReason(paneActions.detach) }
                    }
                }

                PopupLoader {
                    id: terminalMenuLoader
                    sourceComponent: TerminalMenu {}
                }

                component TerminalMenu: Controls.Menu {
                    id: terminalMenu

                    objectName: "terminalContextMenu"
                    title: KI18n.i18nc("@title:menu", "Terminal")
                    modal: true
                    dim: false
                    property url linkUrl

                    function showFor(view: TerminalComponents.TerminalView, position: point): void {
                        linkUrl = view.hoveredLink;
                        linkActions.refresh(linkUrl, root.desktopIntegration);
                        webShortcuts.refresh(view.selectedText);
                        popup(view, position.x, position.y);
                    }

                    WebShortcutModel {
                        id: webShortcuts

                        onConfigurationError: message => root.showPassiveNotification(TextFormatting.plainTextToHtml(message))
                    }

                    LinkActions {
                        id: linkActions
                    }

                    LinkMenuItems {
                        id: linkItems

                        menu: terminalMenu
                        model: linkActions.actions
                    }

                    Instantiator {
                        model: linkActions.applications.length > 0 ? 1 : 0

                        delegate: Controls.Menu {
                            id: openWithMenu

                            title: linkActions.menuTitle
                            icon.name: "system-run"

                            LinkMenuItems {
                                menu: openWithMenu
                                model: linkActions.applications
                            }

                            Controls.MenuSeparator {}

                            Controls.MenuItem {
                                action: Kirigami.Action { fromQAction: linkActions.chooserAction }
                            }
                        }

                        onObjectAdded: (index, object) => terminalMenu.insertMenu(linkItems.count, object)
                        onObjectRemoved: (index, object) => terminalMenu.removeMenu(object)
                    }

                    Controls.MenuItem {
                        text: KI18n.i18nc("@action", "Copy Link")
                        icon.name: "edit-copy"
                        visible: terminalMenu.linkUrl.toString().length > 0
                        enabled: visible

                        onTriggered: root.terminal.copyLink(terminalMenu.linkUrl)
                    }

                    Controls.MenuSeparator {
                        visible: terminalMenu.linkUrl.toString().length > 0
                    }

                    Controls.MenuItem {
                        action: copyAction
                    }

                    Controls.MenuItem {
                        action: copyWithStylesAction
                    }

                    Controls.MenuItem {
                        action: copyWithControlSequencesAction
                    }

                    Controls.MenuItem {
                        action: renderSelectionNativelyAction
                    }

                    Controls.MenuItem {
                        action: inlineDocumentAction
                    }

                    Controls.MenuItem {
                        action: copyCommandOutputAction
                    }

                    Controls.MenuItem {
                        action: pasteAction
                    }

                    Controls.MenuItem {
                        action: pasteSlowAction
                    }

                    Controls.MenuItem {
                        action: advancedPasteAction
                    }

                    Controls.MenuItem {
                        action: pasteEscapeSpecialAction
                    }

                    Controls.MenuItem {
                        action: pasteFileBase64Action
                    }

                    Controls.MenuItem {
                        action: pasteFasterAction
                    }

                    Controls.MenuItem {
                        action: pasteSlowerAction
                    }

                    Controls.MenuItem {
                        action: pasteSlowFasterAction
                    }

                    Controls.MenuItem {
                        action: pasteSlowSlowerAction
                    }

                    Controls.MenuItem {
                        action: cancelSlowPasteAction
                    }

                    Controls.MenuItem {
                        action: selectAllAction
                    }

                    Controls.MenuSeparator {}

                    Controls.MenuItem {
                        action: findAction
                    }

                    Instantiator {
                        model: webShortcuts.count > 0 ? 1 : 0

                        delegate: WebShortcutMenu {
                            providers: webShortcuts

                            onUrlRequested: url => root.desktopIntegration.openUrl(url)
                        }

                        onObjectAdded: (index, object) => terminalMenu.insertMenu(terminalMenu.count - 4, object)
                        onObjectRemoved: (index, object) => terminalMenu.removeMenu(object)
                    }

                    Controls.MenuSeparator {}

                    Controls.MenuItem {
                        action: openDirectoryAction
                    }

                    Controls.MenuSeparator {
                        visible: configureMenuItem.visible
                    }

                    Controls.MenuItem {
                        id: configureMenuItem

                        objectName: "contextConfigureAction"
                        action: settingsAction
                        visible: !root.tabBarVisible && !root.tabsOnLeft
                    }
                }
            }
        }
    }

    footer: TerminalKeyToolBar {
        id: terminalKeyToolBar
        anchors.left: parent.left
        anchors.right: parent.right
        y: -1
        visible: Kirigami.Settings.isMobile || Kirigami.Settings.tabletMode || root.appSettings.showKeyToolBar
        terminal: root.terminal
    }


    DialogLoader {
        id: closeLoader
        sourceComponent: CloseDialog {}
    }

    component CloseDialog: Kirigami.PromptDialog {
        id: closeDialog

        objectName: "closeConfirmation"

        property double requestId: 0
        property int scope: TabModel.Session
        property string sessionTitle
        property bool confirmsMultipleTabs: false
        property bool doNotAskAgain: false

        parent: Controls.Overlay.overlay
        preferredWidth: Kirigami.Units.gridUnit * 28
        maximumWidth: Math.min(preferredWidth, absoluteMaximumWidth)
        closePolicy: Controls.Popup.CloseOnEscape
        dialogType: Kirigami.PromptDialog.Warning
        title: scope === TabModel.Application ? KI18n.i18nc("@title:window", "Quit kwiNG?") : scope === TabModel.Window ? KI18n.i18nc("@title:window", "Close All Terminals?") : scope === TabModel.Tabs ? KI18n.i18nc("@title:window", "Close These Tabs?") : scope === TabModel.Tab ? KI18n.i18nc("@title:window", "Close Tab?") : KI18n.i18nc("@title:window", "Close Pane?")
        footer: PromptDialogFooter {
            id: closeDialogFooter

            actionRole: Controls.DialogButtonBox.DestructiveRole
            onRejected: closeDialog.reject()

            action: Kirigami.Action {
                text: closeDialog.scope === TabModel.Application ? KI18n.i18nc("@action:button", "Quit kwiNG") : closeDialog.scope === TabModel.Window ? KI18n.i18nc("@action:button", "Close All Terminals") : closeDialog.scope === TabModel.Tabs ? KI18n.i18nc("@action:button", "Close Tabs") : closeDialog.scope === TabModel.Tab ? KI18n.i18nc("@action:button", "Close Tab") : KI18n.i18nc("@action:button", "Close Pane")
                icon.name: "window-close"

                onTriggered: closeDialog.accept()
            }

            leadingComponent: Controls.CheckBox {
                objectName: "closeDoNotAskAgain"
                text: KI18n.i18nc("@option:check", "Do not ask again")
                enabled: closeDialog.confirmsMultipleTabs
                    ? !root.appSettings.isConfirmCloseAllTabsImmutable
                    : !root.appSettings.isConfirmCloseRunningImmutable
                checked: closeDialog.doNotAskAgain

                onToggled: closeDialog.doNotAskAgain = checked
            }
        }

        Controls.Label {
            id: closeMessage

            objectName: "closeConfirmationMessage"
            Layout.fillWidth: true
            text: closeDialog.scope === TabModel.Application ? KI18n.i18nc("@info", "Quitting will stop commands in all windows.") : closeDialog.scope === TabModel.Window ? KI18n.i18nc("@info", "Closing this window will close all its tabs and stop any running commands.") : closeDialog.scope === TabModel.Tabs ? KI18n.i18nc("@info", "Closing %1 will stop any running commands in those tabs.", closeTitleMetrics.elidedText) : closeDialog.scope === TabModel.Tab ? KI18n.i18nc("@info", "Closing “%1” will stop its running commands.", closeTitleMetrics.elidedText) : KI18n.i18nc("@info", "Closing “%1” will stop its running command.", closeTitleMetrics.elidedText)
            textFormat: Text.PlainText
            wrapMode: Text.Wrap

            TextMetrics {
                id: closeTitleMetrics

                font: closeMessage.font
                text: closeDialog.sessionTitle
                elide: Text.ElideMiddle
                elideWidth: closeMessage.width
            }
        }

        onAboutToShow: doNotAskAgain = false
        onOpened: closeDialogFooter.focusCancel()
        onClosed: root.focusTerminal()
        onAccepted: {
            const acceptedRequest = requestId;
            requestId = 0;
            root.sessionModel.confirmClose(acceptedRequest, doNotAskAgain);
        }

        onRejected: {
            const rejectedRequest = requestId;
            requestId = 0;

            if (rejectedRequest) {
                root.sessionModel.cancelClose(rejectedRequest);
            }
        }
    }

    DialogLoader {
        id: pasteLoader
        sourceComponent: PasteDialog {}
    }

    DialogLoader {
        id: pasteTabsLoader
        sourceComponent: PasteTabsDialog {}
    }

    DialogLoader {
        id: markdownSelectionLoader
        source: Qt.resolvedUrl("MarkdownSelectionDialog.qml")
    }

    Connections {
        target: root.lastInlineDocument ? root.lastInlineDocument.origin : null
        function onPrivatePaneChanged(): void {
            if (target && target.privatePane)
                root.lastInlineDocument = null;
        }
    }

    DialogLoader {
        id: terminalDownloadsLoader
        sourceComponent: TerminalDownloadsDialog {
            windowManager: root.windowManager
            desktopIntegration: root.desktopIntegration
            downloads: root.terminalDownloads
            onRemoveRequested: index => root.removeTerminalDownload(index)
            onSaveCompleted: (id, savedUrl) => root.markTerminalDownloadSaved(id, savedUrl)
        }
        returnFocusOnClose: true
    }

    DialogLoader {
        id: advancedPasteLoader
        sourceComponent: AdvancedPasteDialog {
            onPasteHistoryRequested: root.showClipboardHistoryForAdvancedPaste()
        }
    }

    DialogLoader {
        id: clipboardHistoryLoader
        sourceComponent: ClipboardHistoryDialog {}
    }

    component PasteDialog: Kirigami.PromptDialog {
        id: pasteDialog

        objectName: "pasteConfirmation"

        property string pasteContent
        property var targetSession: null
        property bool doNotAskAgain: false
        property bool slowPaste: false

        parent: Controls.Overlay.overlay
        preferredWidth: Kirigami.Units.gridUnit * 34
        contentBottomPadding: Kirigami.Units.smallSpacing
        closePolicy: Controls.Popup.CloseOnEscape
        dialogType: Kirigami.PromptDialog.Warning
        title: slowPaste
            ? KI18n.i18nc("@title:window", "Paste Multiple Lines Slowly?")
            : KI18n.i18nc("@title:window", "Paste Multiple Lines?")
        footer: PromptDialogFooter {
            id: pasteDialogFooter

            onRejected: pasteDialog.reject()

            action: Kirigami.Action {
                text: pasteDialog.slowPaste
                    ? KI18n.i18nc("@action:button", "Paste Slowly")
                    : KI18n.i18nc("@action:button", "Paste")
                icon.name: "edit-paste"

                onTriggered: pasteDialog.accept()
            }

            leadingComponent: Controls.CheckBox {
                objectName: "pasteDoNotAskAgain"
                text: KI18n.i18nc("@option:check", "Do not ask again")
                enabled: !root.appSettings.isConfirmMultilinePasteImmutable
                checked: pasteDialog.doNotAskAgain

                onToggled: pasteDialog.doNotAskAgain = checked
            }
        }

        ColumnLayout {
            Layout.fillWidth: true
            spacing: Kirigami.Units.largeSpacing

            Controls.Label {
                Layout.fillWidth: true
                text: KI18n.i18nc("@info", "Pasting this text may run commands.")
                wrapMode: Text.WordWrap
            }

            Controls.ScrollView {
                Layout.fillWidth: true
                Layout.preferredHeight: Math.min(Kirigami.Units.gridUnit * 12, root.height / 3)
                contentWidth: availableWidth
                Controls.ScrollBar.horizontal.policy: Controls.ScrollBar.AlwaysOff

                Controls.TextArea {
                    objectName: "pastePreview"
                    text: TextFormatting.escapeBidiControls(pasteDialog.pasteContent.slice(0, 2000))
                    textFormat: TextEdit.PlainText
                    readOnly: true
                    font.family: root.appSettings.fontFamily
                    wrapMode: TextEdit.Wrap
                    Accessible.name: KI18n.i18nc("@info:accessibility", "Paste preview")
                }
            }

            Controls.Label {
                Layout.fillWidth: true
                visible: pasteDialog.pasteContent.length > 2000
                text: KI18n.i18ncp("@info", "Showing the first character.", "Showing the first %1 characters.", 2000)
                wrapMode: Text.WordWrap
            }
        }

        onAboutToShow: doNotAskAgain = false
        onOpened: pasteDialogFooter.focusCancel()
        onClosed: root.focusTerminal()
        onAccepted: {
            if (targetSession && root.terminal && targetSession === root.terminal.session) {
                if (doNotAskAgain) {
                    root.appSettings.confirmMultilinePaste = false;
                    root.appSettings.save();
                }

                const accepted = slowPaste
                    ? targetSession.pasteApprovedTextSlow(pasteContent)
                    : targetSession.pasteApprovedText(pasteContent);
                if (accepted)
                    root.terminal.reportPasteAccepted(pasteContent, targetSession);
                else
                    root.showPassiveNotification(KI18n.i18nc("@info", "The target pane could not accept the paste."));
            }

            pasteContent = "";
            targetSession = null;
            slowPaste = false;
        }

        onRejected: {
            pasteContent = "";
            targetSession = null;
            slowPaste = false;
        }
    }

    component PasteTabsDialog: Kirigami.PromptDialog {
        id: pasteTabsDialog

        objectName: "pasteTabsConversionPrompt"

        property string pasteContent
        property var targetSession: null
        property bool slowPaste: false
        property bool doNotAskAgain: false

        parent: Controls.Overlay.overlay
        preferredWidth: Kirigami.Units.gridUnit * 34
        contentBottomPadding: Kirigami.Units.smallSpacing
        closePolicy: Controls.Popup.CloseOnEscape
        dialogType: Kirigami.PromptDialog.Information
        title: KI18n.i18nc("@title:window", "Convert Tabs to Spaces?")

        footer: Controls.ToolBar {
            position: Controls.ToolBar.Footer
            padding: Kirigami.Units.largeSpacing
            background: null

            contentItem: RowLayout {
                spacing: Kirigami.Units.largeSpacing

                Controls.CheckBox {
                    objectName: "pasteTabsDoNotAskAgain"
                    text: KI18n.i18nc("@option:check", "Do not ask again")
                    enabled: !root.appSettings.isPromptConvertTabsToSpacesImmutable
                    Accessible.description: root.appSettings.isPromptConvertTabsToSpacesImmutable
                        ? KI18n.i18nc("@info:accessibility", "This preference is controlled by system settings.") : ""
                    checked: pasteTabsDialog.doNotAskAgain
                    onToggled: pasteTabsDialog.doNotAskAgain = checked
                }

                Item { Layout.fillWidth: true }

                Controls.Button {
                    id: pasteTabsCancelButton
                    objectName: "pasteTabsCancelButton"
                    text: KI18n.i18nc("@action:button", "Cancel")
                    onClicked: pasteTabsDialog.reject()
                }

                Controls.Button {
                    objectName: "pasteTabsKeepButton"
                    text: KI18n.i18nc("@action:button", "Paste unchanged")
                    onClicked: pasteTabsDialog.finish(false)
                }

                Controls.Button {
                    objectName: "pasteTabsConvertButton"
                    text: KI18n.i18nc("@action:button", "Convert to spaces")
                    onClicked: pasteTabsDialog.finish(true)
                }
            }
        }

        function finish(convertTabs: bool): void {
            const session = targetSession;
            const terminalView = root.terminal;
            const useSlowPaste = slowPaste;
            if (session && terminalView && session === terminalView.session && !session.readOnly) {
                if (doNotAskAgain && !root.appSettings.isPromptConvertTabsToSpacesImmutable) {
                    root.appSettings.promptConvertTabsToSpaces = false;
                    root.appSettings.save();
                }

                let text = pasteContent;
                if (convertTabs) {
                    const transformed = terminalView.transformPasteText(text, "tabs_to_spaces", "4");
                    if (!transformed.ok) {
                        root.showPassiveNotification(transformed.error);
                        close();
                        return;
                    }
                    text = transformed.text;
                }

                close();
                pasteContent = "";
                targetSession = null;
                slowPaste = false;
                if (useSlowPaste)
                    terminalView.requestSlowPasteAfterTabConversionReview(text);
                else
                    terminalView.requestPasteAfterTabConversionReview(text);
                return;
            }

            close();
        }

        ColumnLayout {
            Layout.fillWidth: true
            spacing: Kirigami.Units.largeSpacing

            Controls.Label {
                Layout.fillWidth: true
                text: KI18n.i18nc("@info", "This text contains tab characters. Convert each tab to four spaces before pasting?")
                wrapMode: Text.WordWrap
            }

            Controls.ScrollView {
                Layout.fillWidth: true
                Layout.preferredHeight: Math.min(Kirigami.Units.gridUnit * 12, root.height / 3)
                contentWidth: availableWidth
                Controls.ScrollBar.horizontal.policy: Controls.ScrollBar.AlwaysOff

                Controls.TextArea {
                    objectName: "pasteTabsPreview"
                    text: TextFormatting.escapeBidiControls(pasteTabsDialog.pasteContent.slice(0, 2000))
                    textFormat: TextEdit.PlainText
                    readOnly: true
                    font.family: root.appSettings.fontFamily
                    wrapMode: TextEdit.Wrap
                    Accessible.name: KI18n.i18nc("@info:accessibility", "Paste with tabs preview")
                }
            }
        }

        onAboutToShow: doNotAskAgain = false
        onOpened: pasteTabsCancelButton.forceActiveFocus()
        onClosed: {
            pasteContent = "";
            targetSession = null;
            slowPaste = false;
            root.focusTerminal();
        }
    }

    component ClipboardHistoryDelegate: Controls.ItemDelegate {
        id: clipboardHistoryDelegate

        required property string modelData

        width: ListView.view.width
        highlighted: ListView.isCurrentItem
        Accessible.selected: highlighted
        Accessible.name: TextFormatting.escapeBidiControls(modelData)

        contentItem: Controls.Label {
            text: TextFormatting.escapeBidiControls(clipboardHistoryDelegate.modelData)
            textFormat: Text.PlainText
            wrapMode: Text.Wrap
            maximumLineCount: 4
            elide: Text.ElideRight
        }

        onClicked: root.activateClipboardHistoryEntry(modelData)
    }

    component ClipboardHistoryDialog: KirigamiDialogs.SearchDialog {
        id: clipboardHistoryDialog

        objectName: "clipboardHistoryDialog"
        property var entries: []
        property var targetSession: null
        property bool selectForAdvancedPaste: false

        parent: Controls.Overlay.overlay
        height: Math.min(Kirigami.Units.gridUnit * 20, parent.height - topMargin - bottomMargin)
        model: {
            const query = text.toLocaleLowerCase();
            if (query.length === 0)
                return entries;
            return entries.filter(entry => root.matchesSubsequence(entry, query));
        }
        searchFieldPlaceholderText: KI18n.i18nc("@info:placeholder", "Search copied and pasted text…")
        emptyText: root.clipboardHistoryEnabled || root.windowManager.clipboardHistoryStore.persistentEnabled
            ? KI18n.i18nc("@info", "No matching history. Copy or paste text in a non-private pane to add it.")
            : KI18n.i18nc("@info", "History is off. Enable remembering here or save history to disk to collect copies and pastes.")

        delegate: ClipboardHistoryDelegate {}

        footer: RowLayout {
            ColumnLayout {
                Controls.CheckBox {
                    objectName: "rememberClipboardHistoryCheckBox"
                    text: KI18n.i18nc("@option:check", "Remember in this window")
                    checked: root.clipboardHistoryEnabled
                    onToggled: root.clipboardHistoryEnabled = checked
                }

                Controls.CheckBox {
                    objectName: "persistentClipboardHistoryCheckBox"
                    text: KI18n.i18nc("@option:check", "Save copy/paste history to disk")
                    checked: root.windowManager.clipboardHistoryStore.persistentEnabled
                    onToggled: root.windowManager.clipboardHistoryStore.persistentEnabled = checked
                }
            }

            Item { Layout.fillWidth: true }

            Controls.Button {
                objectName: "clearClipboardHistoryButton"
                text: KI18n.i18nc("@action:button", "Clear History")
                icon.name: "edit-clear-history"
                enabled: clipboardHistoryDialog.entries.length > 0
                onClicked: root.clearAllClipboardHistory()
            }
        }

        onAccepted: {
            if (currentItem)
                root.activateClipboardHistoryEntry((currentItem as ClipboardHistoryDelegate).modelData);
        }

        onClosed: {
            entries = [];
            targetSession = null;
            selectForAdvancedPaste = false;
            text = "";
            root.focusTerminal();
        }
    }

    PopupLoader {
        id: tabMenuLoader
        sourceComponent: TabMenu {}
    }

    component TabMenu: Controls.Menu {
        id: tabMenu

        objectName: "tabContextMenu"
        title: KI18n.i18nc("@title:menu", "Tab")
        property TerminalTab targetTab: null

        function targetIndex(): int {
            return root.sessionModel.indexOfTab(targetTab);
        }

        onAboutToShow: {
            const index = targetIndex();
            contextMoveLeft.enabled = index > 0;
            contextMoveRight.enabled = index >= 0 && index < root.sessionModel.count - 1;
        }

        Controls.MenuItem {
            objectName: "tabContextRename"
            text: renameTabAction.text
            icon.name: renameTabAction.icon.name
            enabled: tabMenu.targetTab !== null

            onTriggered: root.showRename(tabMenu.targetTab)
        }

        Controls.MenuItem {
            text: tabMenu.targetTab?.pinned ? KI18n.i18nc("@action:inmenu", "Unpin Tab") : KI18n.i18nc("@action:inmenu", "Pin Tab")
            icon.name: "pin"
            enabled: tabMenu.targetTab !== null
            onTriggered: root.sessionModel.setTabPinned(tabMenu.targetTab, !tabMenu.targetTab.pinned)
        }
        Controls.MenuItem {
            text: organizeTabsAction.text
            icon.name: organizeTabsAction.icon.name
            onTriggered: {
                const organizer = tabOrganizer.load();
                organizer.targetTab = tabMenu.targetTab;
                organizer.open();
            }
        }

        Controls.MenuItem {
            id: contextMoveLeft

            objectName: "tabContextMoveLeft"
            text: moveTabLeftAction.text
            icon.name: moveTabLeftAction.icon.name
            Accessible.description: enabled ? "" : tabMenu.targetIndex() < 0
                ? KI18n.i18nc("@info:accessibility", "Select a tab before moving it.")
                : KI18n.i18nc("@info:accessibility", "This tab is already first.")

            onTriggered: root.sessionModel.moveTab(tabMenu.targetIndex(), tabMenu.targetIndex() - 1)
        }

        Controls.MenuItem {
            id: contextMoveRight

            objectName: "tabContextMoveRight"
            text: moveTabRightAction.text
            icon.name: moveTabRightAction.icon.name
            Accessible.description: enabled ? "" : tabMenu.targetIndex() < 0
                ? KI18n.i18nc("@info:accessibility", "Select a tab before moving it.")
                : KI18n.i18nc("@info:accessibility", "This tab is already last.")

            onTriggered: root.sessionModel.moveTab(tabMenu.targetIndex(), tabMenu.targetIndex() + 1)
        }

        Controls.MenuItem {
            objectName: "tabContextDetach"
            text: detachTabAction.text
            icon.name: detachTabAction.icon.name
            enabled: tabMenu.targetTab !== null && root.sessionModel.count > 1
            Accessible.description: enabled ? "" : tabMenu.targetTab === null
                ? KI18n.i18nc("@info:accessibility", "Select a tab before detaching it.")
                : KI18n.i18nc("@info:accessibility", "Open another tab before detaching this tab.")

            onTriggered: root.sessionModel.detachTab(tabMenu.targetIndex())
        }

        Controls.MenuSeparator {}

        Controls.MenuItem {
            objectName: "tabContextClose"
            text: closeTabAction.text
            icon.name: closeTabAction.icon.name
            enabled: tabMenu.targetTab !== null && !tabMenu.targetTab.pinned
            Accessible.description: enabled ? "" : tabMenu.targetTab?.pinned
                ? KI18n.i18nc("@info:accessibility", "Unpin this tab before closing it.")
                : KI18n.i18nc("@info:accessibility", "Select a tab before closing it.")

            onTriggered: root.sessionModel.closeTab(tabMenu.targetIndex())
        }
    }

    DialogLoader {
        id: renameLoader
        sourceComponent: RenameDialog {}
    }

    DialogLoader {
        id: paneLayoutTemplatesLoader
        source: Qt.resolvedUrl("PaneLayoutTemplatesDialog.qml")
        initialProperties: ({ appSettings: root.appSettings })
        returnFocusOnClose: true
    }

    component RenameDialog: Kirigami.PromptDialog {
        id: renameDialog

        objectName: "renameDialog"

        property TerminalTab targetTab: null

        parent: Controls.Overlay.overlay
        preferredWidth: Kirigami.Units.gridUnit * 26
        closePolicy: Controls.Popup.CloseOnEscape
        title: KI18n.i18nc("@title:window", "Rename Tab")
        footer: PromptDialogFooter {
            onRejected: renameDialog.reject()

            action: Kirigami.Action {
                text: KI18n.i18nc("@action:button", "Rename")
                icon.name: "edit-rename"

                onTriggered: renameDialog.accept()
            }
        }

        ColumnLayout {
            Layout.fillWidth: true

            Controls.TextField {
                id: renameField

                objectName: "renameField"
                Layout.fillWidth: true
                maximumLength: 128
                placeholderText: KI18n.i18nc("@info:placeholder", "Automatic title")
                Accessible.name: KI18n.i18nc("@label:textbox", "Tab title")

                onAccepted: renameDialog.accept()
            }

            Controls.Label {
                Layout.fillWidth: true
                text: KI18n.i18nc("@info", "Leave empty to use the automatic title.")
                wrapMode: Text.WordWrap
            }
        }

        onAboutToShow: renameField.text = targetTab ? targetTab.customTitle : ""
        onOpened: {
            renameField.forceActiveFocus();
            renameField.selectAll();
        }

        onAccepted: {
            if (root.sessionModel.indexOfTab(targetTab) >= 0)
                targetTab.customTitle = renameField.text;
        }

        onClosed: {
            targetTab = null;
            root.focusTerminal();
        }
    }

    component ChooserDelegate: Controls.ItemDelegate {
        id: chooserDelegate

        required property bool choosingLinks
        required property int index
        required property var modelData

        width: ListView.view.width
        text: modelData.label
        Accessible.description: chooserDelegate.choosingLinks ? (modelData.url?.toString() ?? "") : ""
        highlighted: ListView.isCurrentItem
        Accessible.selected: highlighted

        contentItem: KirigamiDelegates.TitleSubtitle {
            title: chooserDelegate.text
            subtitle: chooserDelegate.choosingLinks ? (chooserDelegate.modelData.url?.toString() ?? "") : ""
            selected: chooserDelegate.highlighted || chooserDelegate.down
            font: chooserDelegate.font
            textFormat: Text.PlainText
        }

        onClicked: root.chooseEntry(modelData)
    }

    component QuickSelectDelegate: Controls.ItemDelegate {
        id: quickSelectDelegate

        required property var modelData
        required property var ownerDialog

        width: ListView.view.width
        highlighted: ListView.isCurrentItem
        Accessible.selected: highlighted
        Accessible.description: quickSelectDelegate.modelData.kind === "custom"
            ? KI18n.i18nc("@info:accessibility", "Custom Quick Select pattern %1", quickSelectDelegate.modelData.patternIndex)
            : quickSelectDelegate.modelData.kind

        contentItem: RowLayout {
            spacing: Kirigami.Units.smallSpacing

            Controls.Label {
                text: quickSelectDelegate.modelData.hint
                font.bold: true
                horizontalAlignment: Text.AlignHCenter
                verticalAlignment: Text.AlignVCenter
                Layout.preferredWidth: Kirigami.Units.gridUnit * 2
                Layout.preferredHeight: Kirigami.Units.gridUnit * 1.5
                leftPadding: Kirigami.Units.smallSpacing
                rightPadding: Kirigami.Units.smallSpacing
                background: Rectangle {
                    radius: Kirigami.Units.smallSpacing
                    color: quickSelectDelegate.highlighted ? Kirigami.Theme.highlightColor : Kirigami.Theme.alternateBackgroundColor
                }
                color: quickSelectDelegate.highlighted ? Kirigami.Theme.highlightedTextColor : Kirigami.Theme.textColor
            }

            KirigamiDelegates.TitleSubtitle {
                title: quickSelectDelegate.modelData.text
                subtitle: quickSelectDelegate.modelData.kind === "path-line" ? KI18n.i18nc("@info", "File and line")
                    : quickSelectDelegate.modelData.kind === "custom" ? KI18n.i18nc("@info", "Custom pattern %1", quickSelectDelegate.modelData.patternIndex)
                    : quickSelectDelegate.modelData.kind === "ip" ? KI18n.i18nc("@info", "IP address")
                    : quickSelectDelegate.modelData.kind === "hash" ? KI18n.i18nc("@info", "Commit or hexadecimal ID")
                    : quickSelectDelegate.modelData.kind === "url" ? KI18n.i18nc("@info", "Web address")
                    : quickSelectDelegate.modelData.kind === "word" ? KI18n.i18nc("@info", "Word")
                    : KI18n.i18nc("@info", "Path")
                selected: quickSelectDelegate.highlighted || quickSelectDelegate.down
                font: quickSelectDelegate.font
                textFormat: Text.PlainText
                Layout.fillWidth: true
            }

            Controls.CheckBox {
                objectName: "quickSelectTargetCheck_" + quickSelectDelegate.modelData.hint
                checked: quickSelectDelegate.ownerDialog.isSelected(quickSelectDelegate.modelData)
                enabled: quickSelectDelegate.ownerDialog.targetSession === root.currentSession
                Accessible.name: KI18n.i18nc("@action:button", "Select target %1", quickSelectDelegate.modelData.text)

                onClicked: quickSelectDelegate.ownerDialog.toggleSelection(quickSelectDelegate.modelData)
            }
        }

        onClicked: root.chooseQuickSelectHint(modelData)
    }

    // Build the picker from the same actions as the menus. Never dispatch a command string.
    DialogLoader {
        id: actionPickerLoader
        sourceComponent: ActionPicker {}
    }

    component ActionPicker: KirigamiDialogs.SearchDialog {
        id: picker
        objectName: "actionPicker"
        property var entries: []
        property var pendingAction: null
        property var pendingMacro: null
        readonly property bool macroContext: !!root.currentSession && !root.currentSession.privatePane && !root.currentSession.alternateScreen
        parent: Controls.Overlay.overlay
        height: Math.min(Kirigami.Units.gridUnit * 24, parent.height - topMargin - bottomMargin)
        searchFieldPlaceholderText: KI18n.i18nc("@info:placeholder", "Find an action or shortcut… (Alt+P: pin)")
        emptyText: KI18n.i18nc("@info", "No matching actions.")
        model: root.rankPalette(entries.filter(entry => !entry.macroName || picker.macroContext), text)

        function togglePin(pinId: string): void {
            if (!entries.some(entry => entry.pinId === pinId && pinId.length > 0)) return;
            const pinned = root.appSettings.palettePins.includes(pinId);
            if (!root.appSettings.setPalettePinned(pinId, !pinned))
                root.showPassiveNotification(KI18n.i18nc("@info", "Could not update pinned actions. You can pin up to 32; unpin an action or clear the list in Behavior settings."));
        }

        Shortcut {
            sequence: "Alt+P"
            enabled: picker.visible && !!picker.currentItem?.modelData?.pinId
            onActivated: picker.togglePin(picker.currentItem.modelData.pinId)
        }

        function choose(entry): void {
            if (entry.available) {
                if (entry.macroName) {
                    if (!macroContext) return;
                    pendingMacro = {name:entry.macroName, revision:entry.macroRevision, pane:root.sessionModel.currentPaneId()};
                } else pendingAction = entry.action;
                close();
            }
        }

        delegate: RowLayout {
            id: actionResult
            required property var modelData
            readonly property bool pinned: root.appSettings.palettePins.includes(modelData.pinId)
            width: ListView.view.width
            spacing: Kirigami.Units.smallSpacing
            Controls.ItemDelegate {
                id: actionButton
                Layout.fillWidth: true
                text: actionResult.modelData.label
                enabled: actionResult.modelData.available
                highlighted: actionResult.ListView.isCurrentItem
                Accessible.selected: highlighted
                Accessible.description: actionResult.modelData.description
                contentItem: KirigamiDelegates.TitleSubtitle {
                    title: actionButton.text
                    subtitle: actionResult.modelData.description + (actionResult.pinned ? " · " + KI18n.i18nc("@info:status", "Pinned") : "")
                    selected: actionButton.highlighted || actionButton.down
                    textFormat: Text.PlainText
                }
                onClicked: picker.choose(actionResult.modelData)
            }
            Controls.ToolButton {
                objectName: "palettePin_" + actionResult.modelData.pinId
                visible: actionResult.modelData.pinId.length > 0
                icon.name: actionResult.pinned ? "bookmark-remove" : "bookmark-new"
                text: actionResult.pinned ? KI18n.i18nc("@action:button", "Unpin action") : KI18n.i18nc("@action:button", "Pin action")
                display: Controls.AbstractButton.IconOnly
                Accessible.name: text + ": " + actionResult.modelData.label
                Controls.ToolTip.visible: hovered || activeFocus
                Controls.ToolTip.text: text + " (Alt+P)"
                onClicked: picker.togglePin(actionResult.modelData.pinId)
            }
        }

        onAccepted: if (currentItem) choose(currentItem.modelData)
        onClosed: {
            const action = pendingAction;
            const macro = pendingMacro;
            pendingAction = null; pendingMacro = null;
            entries = [];
            root.focusTerminal();
            // Recheck the actual action after the modal shortcut guard is released.
            Qt.callLater(() => {
                if (macro && root.terminalActionsEnabled && runMacrosAction.enabled && root.sessionModel.currentPaneId() === macro.pane) {
                    const current = root.sessionModel.macroRecipes().find(row => row.name === macro.name && row.revision === macro.revision);
                    if (!current) {
                        root.showPassiveNotification(KI18n.i18nc("@info","Runbook changed; reopen the action palette to review it."));
                        return;
                    }
                    if (!(draftDialog.load()).openNamedExecution(macro.name,macro.revision))
                        root.showPassiveNotification(KI18n.i18nc("@info","Close the current runbook checkpoint before opening a different named recipe."));
                } else if (action && action.enabled && root.terminalActionsEnabled) {
                    root.rememberPaletteAction(action);
                    action.trigger();
                }
            });
        }
    }

    DialogLoader {
        id: panePickerLoader
        sourceComponent: PanePicker {}
    }

    component PanePicker: KirigamiDialogs.SearchDialog {
        id: picker
        objectName: "panePicker"
        property var entries: []
        parent: Controls.Overlay.overlay
        height: Math.min(Kirigami.Units.gridUnit * 22, parent.height - topMargin - bottomMargin)
        searchFieldPlaceholderText: KI18n.i18nc("@info:placeholder", "Find a pane by title, host or directory…")
        emptyText: KI18n.i18nc("@info", "No matching panes.")
        model: entries.filter(entry => text.toLocaleLowerCase().trim().split(/\s+/).every(word =>
            (entry.label + " " + entry.context).toLocaleLowerCase().includes(word)))

        function choose(entry): void {
            close();
            root.sessionModel.activatePaneId(entry.id);
        }

        delegate: Controls.ItemDelegate {
            id: paneResult
            required property var modelData
            width: ListView.view.width
            text: modelData.label
            Accessible.description: modelData.context
            highlighted: ListView.isCurrentItem
            Accessible.selected: highlighted
            contentItem: KirigamiDelegates.TitleSubtitle {
                title: paneResult.text
                subtitle: paneResult.modelData.context
                selected: paneResult.highlighted || paneResult.down
                textFormat: Text.PlainText
            }
            onClicked: picker.choose(modelData)
        }
        onAccepted: if (currentItem) choose(currentItem.modelData)
        onClosed: {
            entries = [];
            root.focusTerminal();
        }
    }

    DialogLoader {
        id: detailsDialog
        sourceComponent: Controls.Dialog {
            objectName: "sessionDetails"
            parent: Controls.Overlay.overlay
            anchors.centerIn: parent
            modal: true
            title: KI18n.i18nc("@title:window", "Session Details")
            standardButtons: Controls.Dialog.Close
            width: Math.min(parent.width - Kirigami.Units.largeSpacing * 2, Kirigami.Units.gridUnit * 32)
            height: Math.min(parent.height - Kirigami.Units.largeSpacing * 2, Kirigami.Units.gridUnit * 22)
            onOpened: root.currentSession?.refreshProcessInfo()
            onClosed: root.focusTerminal()
            Controls.ScrollView {
                anchors.fill: parent
                Controls.TextArea {
                    readOnly: true
                    selectByMouse: true
                    wrapMode: TextEdit.Wrap
                    textFormat: TextEdit.PlainText
                    Accessible.name: KI18n.i18nc("@info:accessibility", "Session details")
                    text: {
                        const session = root.currentSession;
                        if (!session)
                            return KI18n.i18nc("@info", "Session closed.");
                        const details = [
                            KI18n.i18nc("@info", "Title: %1", session.title),
                            KI18n.i18nc("@info", "Preset: %1", session.currentPresetName),
                            KI18n.i18nc("@info", "Local account: %1", session.localUserName + "@" + session.localHostName),
                            KI18n.i18nc("@info", "SSH process: %1", session.hasSshInfo ? session.sshUserName + "@" + session.sshHostName + ":" + session.sshPort : KI18n.i18nc("@info", "Not detected")),
                            KI18n.i18nc("@info", "Reported directory: %1", session.workingDirectory),
                            KI18n.i18nc("@info", "Program: %1", session.launchedProgramName),
                            KI18n.i18nc("@info", "Foreground process: %1", session.foregroundCommandName),
                            KI18n.i18nc("@info", "Local process ID: %1", session.processId),
                            KI18n.i18nc("@info", "Grid: %1 × %2", session.gridSize.width, session.gridSize.height),
                            KI18n.i18nc("@info", "Scrollback limit: %1 lines", session.scrollbackLines),
                            KI18n.i18nc("@info", "Input: %1", session.readOnly ? KI18n.i18nc("@info", "Read-only") : KI18n.i18nc("@info", "Enabled")),
                            KI18n.i18nc("@info", "SSH metadata describes the local client process, not verified remote identity.")
                        ];
                        const variables = session.userVariables;
                        const variableNames = Object.keys(variables).sort();
                        details.push(KI18n.i18nc("@info", "Session user variables: %1", variableNames.length));
                        for (const name of variableNames)
                            details.push(KI18n.i18nc("@info", "%1 = %2", name, variables[name]));
                        return details.join("\n");
                    }
                }
            }
        }
    }

    DialogLoader {
        id: chooserLoader
        sourceComponent: ChooserDialog {}
    }

    DialogLoader {
        id: quickSelectLoader
        sourceComponent: QuickSelectDialog {}
    }

    DialogLoader {
        id: quickSelectFileLoader
        sourceComponent: QuickSelectFileDialog {}
    }

    component QuickSelectFileDialog: Kirigami.PromptDialog {
        id: quickSelectFileDialog

        objectName: "quickSelectFileReview"
        property var targetSession: null
        property var entry: null
        property var review: ({})
        property alias editorPicker: quickSelectEditorPicker

        parent: Controls.Overlay.overlay
        preferredWidth: Kirigami.Units.gridUnit * 32
        closePolicy: Controls.Popup.CloseOnEscape
        title: KI18n.i18nc("@title:window", "Open Local File in Editor")
        footer: PromptDialogFooter {
            onRejected: quickSelectFileDialog.reject()

            action: Kirigami.Action {
                text: KI18n.i18nc("@action:button", "Open in Editor")
                icon.name: "document-open"
                enabled: quickSelectFileDialog.targetSession === root.currentSession && quickSelectFileDialog.editorPicker.currentIndex >= 0

                onTriggered: root.openQuickSelectFileReview(quickSelectFileDialog)
            }
        }

        ColumnLayout {
            Layout.fillWidth: true
            spacing: Kirigami.Units.largeSpacing

            Controls.Label {
                Layout.fillWidth: true
                text: KI18n.i18nc("@info", "Review the local destination before opening this terminal reference.")
                wrapMode: Text.WordWrap
            }

            Controls.Label {
                Layout.fillWidth: true
                text: KI18n.i18nc("@label", "Resolved file: %1", quickSelectFileDialog.review.path ?? "")
                textFormat: Text.PlainText
                wrapMode: Text.WrapAnywhere
                Accessible.name: text
            }

            Controls.Label {
                Layout.fillWidth: true
                visible: (quickSelectFileDialog.review.line ?? 0) > 0
                text: (quickSelectFileDialog.review.column ?? 0) > 0
                    ? KI18n.i18nc("@label", "Line %1, column %2", quickSelectFileDialog.review.line, quickSelectFileDialog.review.column)
                    : KI18n.i18nc("@label", "Line %1", quickSelectFileDialog.review.line)
            }

            Controls.ComboBox {
                id: quickSelectEditorPicker

                objectName: "quickSelectFileEditor"
                Layout.fillWidth: true
                model: quickSelectFileDialog.review.editors ?? []
                textRole: "label"
                valueRole: "id"
                Accessible.name: KI18n.i18nc("@label", "Editor")
            }
        }

        onClosed: {
            targetSession = null;
            entry = null;
            review = ({});
            root.focusTerminal();
        }
    }

    component QuickSelectDialog: KirigamiDialogs.SearchDialog {
        id: quickSelectDialog

        objectName: "quickSelectDialog"
        property var entries: []
        property var selectedEntries: []
        property var targetSession: null
        property string selectedJoiner: "newline"

        function targetKey(entry): string {
            return [entry.startRow, entry.startColumn, entry.endRow, entry.endColumn, entry.text].join(":");
        }

        function isSelected(entry): bool {
            const key = targetKey(entry);
            return selectedEntries.some(selected => targetKey(selected) === key);
        }

        function toggleSelection(entry): void {
            const key = targetKey(entry);
            if (isSelected(entry)) {
                selectedEntries = selectedEntries.filter(selected => targetKey(selected) !== key);
                return;
            }
            if (selectedEntries.length >= 64) {
                root.showPassiveNotification(KI18n.i18nc("@info", "Quick Select can batch up to 64 targets."));
                return;
            }
            selectedEntries = [...selectedEntries, entry];
        }

        function selectedText(): string {
            const values = [...selectedEntries]
                .sort((left, right) => left.startRow - right.startRow || left.startColumn - right.startColumn)
                .map(entry => entry.text);
            if (selectedJoiner === "json")
                return JSON.stringify(values);
            const separator = selectedJoiner === "space" ? " " : selectedJoiner === "comma" ? ", " : "\n";
            return values.join(separator);
        }

        parent: Controls.Overlay.overlay
        height: Math.min(Kirigami.Units.gridUnit * 20, parent.height - topMargin - bottomMargin)
        model: {
            const query = text.toLocaleLowerCase();
            if (query.length === 0) return entries;
            const hintMatches = entries.filter(entry => entry.hint.toLocaleLowerCase().startsWith(query));
            return hintMatches.length > 0 ? hintMatches : entries.filter(entry => entry.text.toLocaleLowerCase().includes(query));
        }
        searchFieldPlaceholderText: KI18n.i18nc("@info:placeholder", "Type a hint or filter visible text…")
        emptyText: entries.length === 0 ? KI18n.i18nc("@info", "No quick-select targets are visible.") : KI18n.i18nc("@info", "No matching targets.")

        delegate: QuickSelectDelegate {
            ownerDialog: quickSelectDialog
        }

        footer: Controls.DialogButtonBox {
            Controls.ComboBox {
                objectName: "quickSelectBatchJoiner"
                Controls.DialogButtonBox.buttonRole: Controls.DialogButtonBox.ActionRole
                visible: quickSelectDialog.selectedEntries.length > 1
                model: [
                    { label: KI18n.i18nc("@item:inlistbox", "Line breaks"), value: "newline" },
                    { label: KI18n.i18nc("@item:inlistbox", "Spaces"), value: "space" },
                    { label: KI18n.i18nc("@item:inlistbox", "Comma + space"), value: "comma" },
                    { label: KI18n.i18nc("@item:inlistbox", "JSON list"), value: "json" },
                ]
                textRole: "label"
                valueRole: "value"
                currentIndex: model.findIndex(option => option.value === quickSelectDialog.selectedJoiner)
                Accessible.name: KI18n.i18nc("@label", "Join selected targets with")

                onActivated: quickSelectDialog.selectedJoiner = currentValue
            }

            MenuButton {
                objectName: "quickSelectBatchMenuButton"
                Controls.DialogButtonBox.buttonRole: Controls.DialogButtonBox.ActionRole
                visible: quickSelectDialog.selectedEntries.length > 0
                enabled: visible && quickSelectDialog.targetSession === root.currentSession
                text: KI18n.i18nc("@action:button", "Selected (%1)", quickSelectDialog.selectedEntries.length)
                icon.name: "edit-select-all"
                Accessible.name: KI18n.i18nc("@action:button", "Actions for %1 selected targets", quickSelectDialog.selectedEntries.length)

                menu: Controls.Menu {
                    Controls.MenuItem {
                        objectName: "copyQuickSelectTargetsButton"
                        text: KI18n.i18nc("@action:menu", "Copy Selected")
                        icon.name: "edit-copy"
                        onTriggered: root.copyQuickSelectBatch(quickSelectDialog)
                    }

                    Controls.MenuItem {
                        objectName: "insertQuickSelectTargetsButton"
                        text: KI18n.i18nc("@action:menu", "Insert Selected")
                        icon.name: "go-next"
                        enabled: !quickSelectDialog.targetSession?.readOnly
                        Accessible.description: KI18n.i18nc("@info:accessibility", "Targets are joined in terminal order and use the normal paste policy.")
                        onTriggered: root.insertQuickSelectBatch(quickSelectDialog)
                    }
                }
            }

            Controls.Button {
                objectName: "openQuickSelectLinkButton"
                Controls.DialogButtonBox.buttonRole: Controls.DialogButtonBox.ActionRole
                visible: quickSelectDialog.currentItem !== null && (quickSelectDialog.currentItem as QuickSelectDelegate).modelData.kind === "url"
                enabled: visible && quickSelectDialog.targetSession === root.currentSession
                text: KI18n.i18nc("@action:button", "Open Link")
                icon.name: "internet-services"

                onClicked: root.openQuickSelectHint((quickSelectDialog.currentItem as QuickSelectDelegate).modelData)
            }

            Controls.Button {
                objectName: "openQuickSelectFileButton"
                Controls.DialogButtonBox.buttonRole: Controls.DialogButtonBox.ActionRole
                visible: quickSelectDialog.currentItem !== null && ["path", "path-line"].includes((quickSelectDialog.currentItem as QuickSelectDelegate).modelData.kind)
                enabled: visible && quickSelectDialog.targetSession === root.currentSession
                text: KI18n.i18nc("@action:button", "Open in Editor…")
                icon.name: "document-open"

                onClicked: root.reviewQuickSelectFile((quickSelectDialog.currentItem as QuickSelectDelegate).modelData)
            }

            Controls.Button {
                objectName: "insertQuickSelectTargetButton"
                Controls.DialogButtonBox.buttonRole: Controls.DialogButtonBox.ActionRole
                enabled: quickSelectDialog.currentItem !== null && quickSelectDialog.targetSession === root.currentSession && !quickSelectDialog.targetSession?.readOnly
                text: KI18n.i18nc("@action:button", "Insert into Terminal")
                icon.name: "go-next"

                onClicked: root.insertQuickSelectHint((quickSelectDialog.currentItem as QuickSelectDelegate).modelData)
            }
        }

        onAccepted: {
            if (currentItem)
                root.chooseQuickSelectHint((currentItem as QuickSelectDelegate).modelData);
        }

        onClosed: {
            entries = [];
            selectedEntries = [];
            selectedJoiner = "newline";
            targetSession = null;
            text = "";
            root.focusTerminal();
        }
    }

    component ChooserDialog: KirigamiDialogs.SearchDialog {
        id: chooserDialog

        objectName: "chooserDialog"

        property bool choosingLinks: false
        property var entries: []

        parent: Controls.Overlay.overlay
        height: Math.min(Kirigami.Units.gridUnit * 20, parent.height - topMargin - bottomMargin)
        model: entries.filter(entry => (entry.label + (choosingLinks ? " " + entry.url : "")).toLocaleLowerCase().includes(text.toLocaleLowerCase()))
        searchFieldPlaceholderText: choosingLinks ? KI18n.i18nc("@info:placeholder", "Filter links…") : KI18n.i18nc("@info:placeholder", "Filter tabs…")
        emptyText: choosingLinks ? (entries.length === 0 ? KI18n.i18nc("@info", "No links in the visible terminal output.") : KI18n.i18nc("@info", "No matching links.")) : KI18n.i18nc("@info", "No matching tabs.")

        footer: Controls.DialogButtonBox {
            visible: chooserDialog.choosingLinks

            Controls.Button {
                objectName: "copyLinkButton"
                Controls.DialogButtonBox.buttonRole: Controls.DialogButtonBox.ActionRole
                enabled: chooserDialog.currentItem !== null
                text: KI18n.i18nc("@action:button", "Copy Link")
                icon.name: "edit-copy"

                onClicked: {
                    root.terminal.copyLink((chooserDialog.currentItem as ChooserDelegate).modelData.url);
                    chooserDialog.close();
                }
            }
        }

        delegate: ChooserDelegate {
            choosingLinks: chooserDialog.choosingLinks
        }

        onAccepted: {
            if (currentItem)
                (currentItem as ChooserDelegate).clicked();
        }

        onClosed: root.focusTerminal()
    }

    property Dialogs.FileDialog saveDialog: null
    function outputSaveDialog(): Dialogs.FileDialog {
        if (!saveDialog) saveDialog = saveDialogComponent.createObject(root) as Dialogs.FileDialog;
        return saveDialog;
    }
    Component {
      id: saveDialogComponent
      Dialogs.FileDialog {
        id: outputDialog

        objectName: "saveOutputDialog"

        property var targetSession: null
        property string selectionRevision: ""

        title: selectionRevision.length > 0 ? KI18n.i18nc("@title:window", "Save Selected Terminal Text")
            : KI18n.i18nc("@title:window", "Save Terminal Output")
        fileMode: Dialogs.FileDialog.SaveFile
        defaultSuffix: selectedNameFilter.index === 1 ? "jsonl" : "txt"
        nameFilters: [KI18n.i18nc("@item:inlistbox", "Plain text (*.txt)"),
            KI18n.i18nc("@item:inlistbox", "Structured text, export timestamp (*.jsonl)"), KI18n.i18nc("@item:inlistbox", "All files (*)")]

        onAccepted: {
            root.desktopIntegration.exportOutput(selectedFile, targetSession, selectedNameFilter.index === 1, selectionRevision);
            targetSession = null;
            selectionRevision = "";
            root.focusTerminal();
        }

        onRejected: {
            targetSession = null;
            selectionRevision = "";
            root.focusTerminal();
        }
    }
    }
}
