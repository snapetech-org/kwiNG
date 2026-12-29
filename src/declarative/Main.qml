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

Kirigami.AbstractApplicationWindow {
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

    background: Loader {
        id: wallpaperLoader

        active: root.appSettings.useDesktopWallpaper || !!settingsView.configViewItem
        visible: root.appSettings.useDesktopWallpaper
        sourceComponent: WallpaperBackground {
            blur: root.appSettings.backgroundBlur && root.appSettings.backgroundOpacity < 1
            fallbackColor: root.terminal?.backgroundColor ?? Kirigami.Theme.backgroundColor
        }
    }

    // Kwi provides its own configurable Quit action.
    quitAction.enabled: false

    title: root.currentTab && root.currentSession ? (root.appSettings.windowTitleFromApplication ? root.currentSession.applicationTitle : root.currentTab.title) : ""

    required property WindowManager windowManager
    readonly property bool findVisible: workspace.activeContent && workspace.activeContent.searchVisible
    readonly property TerminalComponents.TerminalView terminal: workspace.terminal

    // Qt 6.11 Action shortcuts in unopened MenuItems can trigger through modal dialogs.
    // Remove when Qt blocks these shortcuts while a modal dialog is open.
    property bool quickTerminalWindow: false
    property bool focusMode: false
    property bool gettingStartedHintEligible: false
    readonly property bool terminalActionsEnabled: root.terminal !== null && !root.desktopIntegration.windowBlocked && !reviewLoader.showing && !closeLoader.showing && !pasteLoader.showing && !clipboardHistoryLoader.showing && !renameLoader.showing && !tabColorLoader.item?.visible && !chooserLoader.showing && !quickSelectLoader.showing && !quickSelectFileLoader.showing && !actionPickerLoader.showing && !panePickerLoader.showing && !detailsDialog.showing && !draftDialog.showing && !sshDialog.showing && !workspacesDialog.showing && !paneHistoryDialog.showing && !groupInputDialog.showing && !redactedOutputDialog.showing && !consoleToolsDialog.showing && !recordingDialog.showing && !marksDialog.showing && !localFilesDialog.showing && !outputWatchesDialog.showing && !workflowTransferDialog.showing && !localSystemDialog.showing && !workflowHelpDialog.showing && !gettingStartedDialog.showing && !tabOrganizer.showing && !managedTunnelDialog.showing && !remoteFilesDialog.showing && !commandTimelineDialog.showing && !attentionHistoryDialog.showing && !remoteSystemDialog.showing && !sshAgentDialog.showing && !credentialVaultDialog.showing && !teamTransferDialog.showing && !projectToolsDialog.showing && !sessionShareDialog.showing && !root.saveDialog?.visible && !layoutErrorLoader.showing && !settingsView.configViewItem
    readonly property bool historyScrollActionsEnabled: root.terminalActionsEnabled && root.currentSession && root.terminal.activeFocus && !root.currentSession.alternateScreen && !root.terminal.keyboardSelectionMode
    readonly property bool tabBarVisible: !root.focusMode && (!root.appSettings.autoHideTabBar || root.sessionModel.count > 1)
    readonly property bool tabsOnLeft: root.appSettings.tabBarPosition === AppSettings.Left
    readonly property bool useLocalMenuBar: root.appSettings.showMenuBar && !Kirigami.Settings.hasPlatformMenuBar && !root.focusMode
    property bool menuBarRevealed: false
    property Item menuReturnFocus: null

    Component.onCompleted: {
        root.focusMode = root.appSettings.startInFocusMode;
        Qt.callLater(root.focusTerminal);
    }

    onTerminalChanged: Qt.callLater(root.focusTerminal)

    onActiveChanged: {
        if (!active && menuBarRevealed)
            dismissTraditionalMenu();
    }
    onUseLocalMenuBarChanged: {
        if (!useLocalMenuBar && menuBarRevealed)
            dismissTraditionalMenu();
    }
    Connections {
        target: root.desktopIntegration

        function onContextHelpRequested(): void { root.showWorkflowHelp(); }

        function onBareAltReleased(): void {
            // Finish delivering Alt to the current focus item before moving focus.
            Qt.callLater(root.toggleTraditionalMenu);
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
    readonly property real configuredBackgroundOpacity: !currentSession ? 1
        : currentSession.presetBackgroundOpacity >= 0 ? currentSession.presetBackgroundOpacity
        : currentSession.settings.backgroundOpacity
    readonly property var paneActions: paneActionsLoader.item

    Instantiator {
        id: presetActions

        readonly property list<Kirigami.Action> actions: Array.from({length: count}, (_, index) => objectAt(index))

        model: root.terminalPresets.entries

        delegate: Kirigami.Action {
            required property var modelData

            objectName: "launchPreset_" + modelData.name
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

    component PopupLoader: Loader {
        active: false

        property var initialProperties: ({})
        property var beforeOpen: null
        property Item invoker: null
        property TerminalSession sourceSession: null

        function load(): var {
            if (!(item as T.Popup)?.visible) {
                invoker = root.activeFocusItem;
                sourceSession = root.currentSession;
            }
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

        function restoreInvoker(): void {
            const previous = invoker;
            invoker = null;
            if (sourceSession === root.currentSession && previous?.visible && previous.enabled
                    && previous.Window.window === root && (root.terminalActionsEnabled || loader === workflowHelpDialog))
                previous.forceActiveFocus(Qt.PopupFocusReason);
            else
                root.focusTerminal();
        }

        function reject(): void {
            if (showing)
                dialog.reject();
        }

        Connections {
            target: loader.returnFocusOnClose ? loader.item : null
            ignoreUnknownSignals: true

            function onClosed(): void {
                loader.restoreInvoker();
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

    component NewTabPresetMenu: Controls.Menu {
        id: presetMenu

        onAboutToShow: root.sessionModel.refreshContainers()

        title: KI18n.i18nc("@title:menu", "New Tab with Preset")

        Instantiator {
            model: presetActions.actions

            delegate: Controls.MenuItem {
                required property Kirigami.Action modelData

                objectName: modelData.objectName
                action: modelData
            }

            onObjectAdded: (index, object) => presetMenu.insertItem(index, object)
            onObjectRemoved: (index, object) => presetMenu.removeItem(object)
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
            onObjectAdded: (index, menu) => presetMenu.insertMenu(presetActions.actions.length, menu)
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

            onTriggered: root.openSettings("presets")
        }
    }

    function search(forward: bool): void {
        const bar = findBarLoader.item as TerminalSearchBar;
        if (bar)
            bar.search(forward);
    }

    function showRename(tab: TerminalTab): void {
        if (!tab || root.sessionModel.indexOfTab(tab) < 0) return;
        const dialog = renameLoader.load() as RenameDialog;
        dialog.targetTab = tab;
        dialog.open();
    }

    function organizeTabs(tab: TerminalTab, mode: string): void {
        if (tab && root.sessionModel.indexOfTab(tab) < 0) return;
        const organizer = tabOrganizer.load();
        organizer.targetTab = tab;
        organizer.mode = mode;
        organizer.open();
    }

    function showChooser(links: bool): void {
        const chooserDialog = chooserLoader.load() as ChooserDialog;
        chooserDialog.choosingLinks = links;
        chooserDialog.entries = links ? terminal.links() : root.sessionModel.entries();
        chooserDialog.open();
    }

    function chooseEntry(entry): void {
        const chooserDialog = chooserLoader.dialog as ChooserDialog;
        const choosingLinks = chooserDialog.choosingLinks;
        const target = choosingLinks ? entry.url : entry.tab;
        chooserDialog.close();

        if (choosingLinks) {
            root.desktopIntegration.openUrl(target);
        } else if (target) {
            const index = root.sessionModel.indexOfTab(target);
            if (index >= 0) root.sessionModel.currentIndex = index;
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
        if (!clipboardHistoryEnabled || root.currentSession?.privatePane || text.length === 0 || text.length > 32768)
            return;

        const entries = root.clipboardHistory.filter(entry => entry !== text);
        entries.unshift(text);
        while (entries.length > 20)
            entries.pop();
        root.clipboardHistory = entries;
    }

    function clearClipboardHistory(stopRemembering: bool): void {
        root.clipboardHistory = [];
        if (stopRemembering)
            root.clipboardHistoryEnabled = false;
        const dialog = clipboardHistoryLoader.dialog as ClipboardHistoryDialog;
        if (dialog?.visible)
            dialog.reject();
    }

    function showClipboardHistory(): void {
        if (!root.currentSession || root.currentSession.privatePane) {
            root.clearClipboardHistory(true);
            return;
        }

        const dialog = clipboardHistoryLoader.load() as ClipboardHistoryDialog;
        dialog.targetSession = root.currentSession;
        dialog.entries = root.clipboardHistory.slice();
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

    // Recency is deliberately per-window and transient. No command or query is recorded.
    property var recentPaletteActions: []

    function actionKeywords(action): string {
        if (action === focusModeAction) return KI18n.i18nc("@info:keywords", "focus zen hide chrome titlebar tabs distraction minimal view");
        if (action === quickSelectAction || action === quickSelectWordsAction) return KI18n.i18nc("@info:keywords", "quick select hint regex custom pattern word path file line URL address IP hash commit copy visible output");
        if (action === pasteHistoryAction) return KI18n.i18nc("@info:keywords", "paste history clipboard recent copy paste command local memory");
        if (action === defaultFontSizeAction || action === saveFontSizeAction || action === resetZoomAction)
            return KI18n.i18nc("@info:keywords", "appearance terminal text font size points zoom default new windows tabs panes");
        if (action === settingsAction) return KI18n.i18nc("@info:keywords", "preferences appearance behavior default window size rows columns grid font");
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
        if (action === tabOptionsAction) return KI18n.i18nc("@info:keywords", "tab context menu pin rename automatic title colour icon group duplicate layout move window close other tabs");
        if (action === tabBarOptionsAction) return KI18n.i18nc("@info:keywords", "tab bar position top bottom left new preset recently closed");
        if (action === organizeTabsAction) return KI18n.i18nc("@info:keywords", "pin groups sort reopen closed tabs panes splits");
        if (action === workspacesAction) return KI18n.i18nc("@info:keywords", "layout session save restore workspace template");
        if (action === previousWorkspaceAction) return KI18n.i18nc("@info:keywords", "workspace switch previous running session group");
        if (action === paneHistoryAction) return KI18n.i18nc("@info:keywords", "search all terminal output history panes");
        if (action === groupInputAction) return KI18n.i18nc("@info:keywords", "broadcast multi paste selected terminals");
        if (action === privatePaneAction) return KI18n.i18nc("@info:keywords", "privacy sensitive exclude history automation");
        if (action === toggleBackgroundOpacityAction) return KI18n.i18nc("@info:keywords", "transparency opaque background opacity profile appearance toggle");
        if (action === gettingStartedAction) return KI18n.i18nc("@info:keywords", "welcome first run tutorial onboarding basics tabs panes keyboard shortcuts");
        if (action === workflowHelpAction) return KI18n.i18nc("@info:keywords", "guide documentation tutorial tips how to");
        return "";
    }

    function actionUnavailableReason(action): string {
        if (!action) return "";
        if (action.enabled) return "";
        if (!root.currentSession || !root.currentTab) return KI18n.i18nc("@info:status", "Open a terminal pane first");
        if (action === pasteHistoryAction && root.currentSession.privatePane)
            return KI18n.i18nc("@info:status", "Paste history is cleared in a private pane");
        if (action === duplicateTabAction && root.currentSession.privatePane)
            return KI18n.i18nc("@info:status", "Cannot duplicate a private pane into a regular tab");
        if (action === paneActions?.duplicate && root.currentSession.privatePane)
            return KI18n.i18nc("@info:status", "Cannot duplicate a private pane into a non-private pane");
        if (action === saveFontSizeAction && root.appSettings.fontSizeLocked)
            return KI18n.i18nc("@info", "The default font size is locked by configuration.");
        if (action === saveFontSizeAction && !root.appSettings.followsSystemFontSize && root.terminal?.effectiveFontPointSize === root.appSettings.fontPointSize)
            return KI18n.i18nc("@info", "This size is already the default.");
        if ((action === closeTabAction || (action === paneActions?.close && root.currentTab.paneCount === 1)) && root.currentTab.pinned)
            return KI18n.i18nc("@info", "Unpin this tab before closing it.");
        if (action === moveTabLeftAction || action === moveTabRightAction)
            return KI18n.i18nc("@info", "Tabs can only move within their pinned or unpinned group.");
        if (action === runMacrosAction && (root.currentSession.privatePane || root.currentSession.alternateScreen))
            return KI18n.i18nc("@info", "Run macros in a non-private pane outside a full-screen program.");
        if (action === focusTabBarAction && !root.tabBarVisible)
            return KI18n.i18nc("@info", "Show the tab bar or open another tab first.");
        const tabActionMatch = /^switchToTab([1-9])Action$/.exec(action.objectName);
        if (tabActionMatch && Number(tabActionMatch[1]) > root.sessionModel.count)
            return KI18n.i18nc("@info:status", "Open tab %1 first", tabActionMatch[1]);
        if ((action === outputWatchesAction || action === paneMarksAction || action === commandTimelineAction || action === saveRedactedOutputAction) && root.currentSession.privatePane)
            return KI18n.i18nc("@info:status", "Unavailable in a private pane");
        if ((action === copyAction || action === saveSelectedOutputAction || action === printSelectionAction) && !root.terminal?.hasSelection)
            return KI18n.i18nc("@info:status", "Select terminal text first");
        if ((action === pasteAction || action === pasteSelectionAction) && root.currentSession.readOnly)
            return KI18n.i18nc("@info:status", "Pane is read-only");
        if (action === toggleBackgroundOpacityAction && root.currentSession && !root.currentSession.backgroundTransparencySuppressed)
            return KI18n.i18nc("@info:status", "Background opacity is fully opaque; lower it in Appearance or the selected preset first");
        if ((action === pasteAction || action === pasteSelectionAction || action === activityOnceAction || action === silenceOnceAction) && !root.currentSession.active)
            return KI18n.i18nc("@info:status", "Requires a running process");
        if ((action === nextTabAction || action === previousTabAction || action === lastUsedTabAction || action === lastUsedTabReverseAction || action === detachTabAction) && root.sessionModel.count < 2)
            return KI18n.i18nc("@info:status", "Requires more than one tab");
        if ([scrollLineUpAction, scrollLineDownAction, scrollPageUpAction, scrollPageDownAction].includes(action)) {
            if (root.currentSession.alternateScreen)
                return KI18n.i18nc("@info:status", "Unavailable while a full-screen terminal program is active");
            if (root.terminal?.keyboardSelectionMode)
                return KI18n.i18nc("@info:status", "Exit keyboard selection mode first");
            if (!root.terminal?.activeFocus)
                return KI18n.i18nc("@info:status", "Focus the terminal first");
        }
        if (action === paneActions?.focusDivider && root.currentTab?.maximized)
            return KI18n.i18nc("@info:status", "Restore the split layout before focusing a divider");
        if ([paneActions?.maximize, paneActions?.equalize, paneActions?.detach, paneActions?.moveToTab,
             paneActions?.next, paneActions?.previous, paneActions?.focusLeft, paneActions?.focusRight,
             paneActions?.focusUp, paneActions?.focusDown, paneActions?.focusDivider,
             paneActions?.resizeLeft, paneActions?.resizeRight,
             paneActions?.resizeUp, paneActions?.resizeDown].includes(action) && (root.currentTab?.paneCount ?? 0) < 2)
            return KI18n.i18nc("@info:status", "Requires more than one pane");
        if (action === findNextAction || action === findPreviousAction)
            return KI18n.i18nc("@info:status", "Focus the Find bar and enter a search first");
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
                if (label === needle || entry.shortcuts?.some(key => key.toLocaleLowerCase() === needle)) score += 100;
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

    function rememberPaletteAction(action): void {
        recentPaletteActions = [action].concat(recentPaletteActions.filter(previous => !!previous && previous !== action)).slice(0, 8);
    }

    readonly property var helpContext: {
        if (panePickerLoader.showing && (panePickerLoader.item as PanePicker)?.bellsOnly) return focusToolbarAction;
        if (findBarLoader.item?.activeFocus && root.terminalActionsEnabled) return selectionModeAction;
        if (localSystemDialog.showing) return localSystemAction;
        if (workflowTransferDialog.showing) return workflowTransferAction;
        if (outputWatchesDialog.showing) return outputWatchesAction;
        if (localFilesDialog.showing) return localFilesAction;
        if (marksDialog.showing) return paneMarksAction;
        if (recordingDialog.showing) return recordingsAction;
        if (groupInputDialog.showing) return groupInputAction;
        if (paneHistoryDialog.showing) return paneHistoryAction;
        if (workspacesDialog.showing) return workspacesAction;
        if (consoleToolsDialog.showing) return consoleToolsAction;
        if (commandTimelineDialog.showing) return commandTimelineAction;
        if (remoteSystemDialog.showing) return remoteSystemAction;
        if (remoteFilesDialog.showing) return remoteFilesAction;
        if (sshAgentDialog.showing) return sshAgentAction;
        if (credentialVaultDialog.showing) return credentialVaultAction;
        if (teamTransferDialog.showing) return teamTransferAction;
        if (projectToolsDialog.showing) return projectToolsAction;
        if (sessionShareDialog.showing) return sessionShareAction;
        if (managedTunnelDialog.showing) return managedTunnelAction;
        if (draftDialog.showing) return draftAction;
        if (sshDialog.showing) return sshAction;
        if (tabOrganizer.showing) return organizeTabsAction;
        if (settingsView.configViewItem) return settingsAction;
        return null;
    }

    // A local drag has its own Escape shortcut until it ends.
    Binding {
        target: root.terminal
        property: "escapeShortcutEnabled"
        when: !!root.terminal && sessionTabs.localDragActive
        value: true
    }

    Binding {
        target: root.desktopIntegration
        property: "contextHelpEnabled"
        value: !!root.helpContext && !workflowHelpDialog.showing
    }

    // Keep optional tool components lazily loaded. The dialog item exists
    // only while its own loader has an active instance.
    function helpTopicFor(tool: var): string {
        return tool?.helpTopic ?? "";
    }

    function showWorkflowHelp(): void {
        if (workflowHelpDialog.showing) return;
        const docsBase = root.windowManager.guideBase();
        const topics = [
            [selectionModeAction, KI18n.i18nc("@info", "In keyboard selection mode use the arrows to select, Enter to copy or Escape to cancel. The shell does not receive these keys."), "workspace-tools.md#keyboard-and-accessibility"],
            [focusTabBarAction, KI18n.i18nc("@info", "Use Focus Tab Bar and the arrow keys to choose a tab. Shift+F10 opens its options. Escape returns to the terminal. Focus Toolbar reaches preset, alert and menu controls. Press F1 inside a workspace tool for its help."), "workspace-tools.md#tabs-and-quick-terminal"],
            [quickTerminalAction, KI18n.i18nc("@info", "On KDE Plasma, F12 summons or hides the dedicated quick terminal while kwiNG is running and its shortcut can be changed in System Settings. Behavior settings choose its display and size and can hide it when focus leaves. To launch kwiNG when closed, or on another desktop, assign kwing --summon through the desktop's global shortcut settings. X11 supports top placement; Wayland placement and activation depend on the compositor."), "workspace-tools.md#tabs-and-quick-terminal"],
            [paneActions?.focusDivider, KI18n.i18nc("@info", "Move keyboard focus from the active terminal to its nearest pane divider. Use the indicated arrow keys to resize the panes; hold Shift for larger steps."), "workspace-tools.md#keyboard-and-accessibility"],
            [paneActions?.duplicate, KI18n.i18nc("@info", "Open a fresh pane with the current profile, working directory and container, then focus it. The running process and its environment are not cloned. Private panes cannot be duplicated into a regular pane."), "workspace-tools.md#workspace-layouts"],
            [duplicateTabAction, KI18n.i18nc("@info", "Open a fresh tab using the current launch preset, working-directory context and container. The running process and its modified environment are not cloned. Private panes cannot be duplicated into a regular tab."), "workspace-tools.md#tabs-and-quick-terminal"],
            [tabOptionsAction, KI18n.i18nc("@info", "Open the active tab’s menu even when the tab bar is hidden. Search Tabs and Organize Tabs also offer options for each result."), "workspace-tools.md#tabs-and-quick-terminal"],
            [tabBarOptionsAction, KI18n.i18nc("@info", "Choose a tab bar position, create a tab or review recently closed layouts, even when the bar is full."), "workspace-tools.md#tabs-and-quick-terminal"],
            [renameTabAction, KI18n.i18nc("@info", "Right-click a tab or double-click its label to rename it. Choose Use Automatic Title to follow the current pane’s title. Right-click empty tab bar space for new tabs and recently closed layouts."), "workspace-tools.md#tabs-and-quick-terminal"],
            [organizeTabsAction, KI18n.i18nc("@info", "Pin tabs to keep them at the start and protect from closure, give tabs group names, sort by group or title, and reopen recently closed local layouts as fresh shells."), "workspace-tools.md#tabs-and-quick-terminal"],
            [workspacesAction, KI18n.i18nc("@info", "Save one-window layouts or named sets of multiple windows. Review missing directories and profiles before opening fresh local shells. Customize pane plans or import and export portable single-window layouts."), "workspace-tools.md#workspace-layouts"],
            [draftAction, KI18n.i18nc("@info", "Review text before paste or copy. Use {{name}} for a quoted POSIX argument, :int for digits, :secret for a masked field and :raw for explicit raw syntax. For common errors, review a redacted non-private output preview and request an offline diagnostic draft. Use Edit macros to create command, delay, draft, note and clipboard steps. Run macros opens a local execution checkpoint; reviewed command steps run in new terminal tabs and stop at failures or manual review. Use explicit prerequisites to block dependent steps when a prerequisite is skipped. Author optional compensation commands; review and run rollback separately. Find named runbooks in the action palette. Recover uncertain steps only after inspecting their effects. The shell may echo pasted values or store them in history."), "workspace-tools.md#runbooks-and-shortcut-conflicts"],
            [commandTimelineAction, KI18n.i18nc("@info", "Use OSC 133 or OSC 633 shell marks from Bash, Zsh, Fish, PowerShell, Nushell or Elvish. Move between marked commands, search the timeline, and opt in separately to bounded shell-reported command text or output. Copy a command or insert it as an unsubmitted draft. Track duration and reported exit status, and arm one-shot failure or command-completion alerts. Shell marks are not verified process results."), "workspace-tools.md#output-local-files-and-portability"],
            [attentionHistoryAction, KI18n.i18nc("@info", "Review recent terminal bells, activity, silence, output watch matches, process exits, and shell command completion or failure. The per-window history stores event kind and time only, never terminal output, command text or notification bodies. Show an open pane or dismiss individual events."), "workspace-tools.md#attention-history"],
            [quickSelectAction, KI18n.i18nc("@info", "Find visible web addresses, paths, file-and-line locations, IPv4 addresses, hexadecimal IDs or configured regular-expression matches. Select up to 64 targets, choose line-break, space, comma or JSON joining, then copy or insert them in screen order through the normal paste policy. Open a URL explicitly, or review a local file and editor before jumping to its line. SSH and container paths are not opened as local files."), "workspace-tools.md#output-local-files-and-portability"],
            [quickSelectWordsAction, KI18n.i18nc("@info", "Choose visible words or configured regular-expression matches. Filter the list or use keyboard labels; select up to 64 targets for an ordered copy or guarded batch insert. A batch never sends Enter."), "workspace-tools.md#output-local-files-and-portability"],
            [pasteHistoryAction, KI18n.i18nc("@info", "Opt in to a per-window in-memory history of text copied from or pasted into this terminal. It keeps at most 20 bounded entries, never watches unrelated clipboard changes, and clears when a private pane is entered."), "workspace-tools.md#output-local-files-and-portability"],
            [saveOutputAction, KI18n.i18nc("@info", "Save complete retained text or choose structured JSON Lines with an export-time timestamp and ordered text chunks. Select text and use Save Selected Text As to export only that reviewed selection. Times are export times, not historical command times. Use Print Selected Text for a native print review of the non-private selection."), "workspace-tools.md#output-local-files-and-portability"],
            [recordingsAction, KI18n.i18nc("@info", "Explicitly start recording incoming output only. Pause or stop at any time. Review styled graphical playback or accessible text in a standalone viewer with adjustable speed and no attached PTY. Separately start a timestamped log to preserve UTC receipt times and new incoming bytes for JSON Lines export. Select up to eight segments for bounded rotation and export the listed consecutive saved segments together. Output may contain secrets, so recordings stay local."), "workspace-tools.md#output-local-files-and-portability"],
            [paneMarksAction, KI18n.i18nc("@info", "Mark the selected text's starting row or the viewport's top row, name it and add a note. Positions can expire. A process-exit watch retains the pane on a matching result; it is not a per-command watch."), "workspace-tools.md#output-local-files-and-portability"],
            [outputWatchesAction, KI18n.i18nc("@info", "Watch up to four literal case-sensitive phrases in new stream bytes with any, all or ordered matching. Save a named recipe or test a sample without arming it. Load and review a saved recipe, then arm once or repeat with a cooldown. Watches never execute commands; recipes never contain sampled output."), "workspace-tools.md#output-local-files-and-portability"],
            [sessionShareAction, KI18n.i18nc("@info","Share the current graphical viewport with up to eight separately invited peers. For remote guests, first establish an authenticated SSH forward. Retained history is opt-in. Independently grant draft suggestions, revoke guests or pause the stream; resume only after reviewing the viewport. No remote keyboard control."), "workspace-tools.md#secure-session-sharing"],
            [projectToolsAction, KI18n.i18nc("@info","Discover Git worktrees, project issues, tmux, Screen and Zellij sessions. In tmux Control Workspace, review the live layout and explicitly enable direct input for one pane; copy mode has separate controls. Choose the exact provider account, resource or container for cloud sessions and logs. Review signed sandboxed extensions and their one-time proposed actions. Native and web console availability depends on installed providers."), "workspace-tools.md#projects-consoles-and-extensions"],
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
            [groupInputAction, KI18n.i18nc("@info", "Select recipients explicitly and paste one line to recognized idle local shells. No Enter and no live keyboard broadcast. Private, remote or busy panes are excluded."), "workspace-tools.md#search-and-pane-privacy"],
            [privatePaneAction, KI18n.i18nc("@info", "Private panes are excluded from cross-pane tools, automated capture, saved layouts and crash checkpoints. Enabling privacy also clears marks, output rules, the command timeline and captured output, stops recording and sharing, and leaves shell history, clipboard and saved recordings intact."), "workspace-tools.md#search-and-pane-privacy"],
            [toggleBackgroundOpacityAction, KI18n.i18nc("@info", "Temporarily make this pane opaque, then restore its launch preset or application opacity. This does not change saved settings."), "workspace-tools.md#output-local-files-and-portability"],
            [defaultFontSizeAction, KI18n.i18nc("@info", "Choose the default font size for windows, tabs and panes in Appearance. Keep the system font family or choose your own. Use System Size follows desktop size changes again."), "workspace-tools.md#font-and-window-size"],
            [saveFontSizeAction, KI18n.i18nc("@info", "Save the active pane’s displayed size as the default. Zoom is temporary until you save it. Reset Zoom returns a pane to the saved size."), "workspace-tools.md#font-and-window-size"],
            [settingsAction, KI18n.i18nc("@info", "Use appearance, behavior, presets and keyboard settings to tailor the terminal. Search actions and configured shortcuts with Ctrl+Shift+P or Find an Action, and pin frequently used actions with Alt+P or the bookmark button. In Keyboard settings, inspect exact and prefix conflicts or likely terminal shortcuts before saving; external bindings may not be known."), "workspace-tools.md#keyboard-and-accessibility"]
        ];
        const helpDialog = workflowHelpDialog.load();
        helpDialog.guideBase = docsBase;
        helpDialog.initialTopic = root.helpContext === projectToolsAction ? helpTopicFor(projectToolsDialog.item)
            : root.helpContext === remoteFilesAction ? helpTopicFor(remoteFilesDialog.item)
            : root.helpContext === focusToolbarAction ? "bells"
            : root.helpContext === credentialVaultAction ? "vault-paste"
            : root.helpContext === selectionModeAction ? "review"
            : root.helpContext?.objectName ?? "";
        helpDialog.referenceOnly = !!root.helpContext;
        helpDialog.topics = topics.map(item => ({
            id: item[0].objectName,
            label: item[0] === privatePaneAction ? KI18n.i18nc("@action", "Review Privacy…")
                : item[0] === quickTerminalAction || item[0] === selectionModeAction || item[0] === focusTabBarAction || item[0] === paneActions?.focusDivider ? item[0].text : "",
            title: item[0].text.replace(/&&/g, "\u0001").replace(/&/g, "").replace(/\u0001/g, "&"),
            details: item[1], action: item[0], keywords: root.actionKeywords(item[0]), available: item[0].enabled,
            reason: root.actionUnavailableReason(item[0]), documentationUrl: docsBase + item[2]
        })).concat(helpDialog.guides);
        helpDialog.open();
    }

    function dismissGettingStarted(): void {
        if (!root.appSettings.gettingStartedTourSeen) {
            root.appSettings.gettingStartedTourSeen = true;
            root.appSettings.saveChanges();
        }
    }

    function showGettingStarted(): void {
        const tour = gettingStartedDialog.load();
        tour.guideBase = root.windowManager.guideBase();
        tour.bindings = {
            newTab: String(newTabAction.shortcut || ""), tabs: String(searchTabsAction.shortcut || ""),
            splitRight: String(paneActions?.splitRight.shortcut || ""), splitBelow: String(paneActions?.splitBelow.shortcut || ""),
            palette: String(actionPickerAction.shortcut || "")
        };
        tour.open();
    }

    function showActionPicker(): void {
        const dialog = actionPickerLoader.load() as ActionPicker;
        const bindings = root.windowManager.appliedShortcutNames();
        const groups = [
            [KI18n.i18nc("@title:group", "Window and tabs"), [newWindowAction, quickTerminalAction, newTabAction, duplicateTabAction, closeTabAction, focusTabBarAction, focusToolbarAction,
                renameTabAction, tabOptionsAction, tabBarOptionsAction, organizeTabsAction, nextTabAction, previousTabAction, lastUsedTabAction, lastUsedTabReverseAction, workspacesAction, previousWorkspaceAction, moveTabLeftAction,
                moveTabRightAction, detachTabAction, searchTabsAction, searchPanesAction, fullscreenAction,
                autoHideTabBarAction, focusModeAction].concat(numberedTabActions.actions)],
            [KI18n.i18nc("@title:group", "Panes"), [paneActions?.splitRight, paneActions?.splitBelow,
                paneActions?.splitAutomatically, paneActions?.duplicate, paneActions?.close, paneActions?.maximize, paneActions?.equalize,
                paneActions?.detach, paneActions?.moveToTab, paneActions?.next, paneActions?.previous,
                paneActions?.focusLeft, paneActions?.focusRight, paneActions?.focusUp, paneActions?.focusDown,
                paneActions?.focusDivider, paneActions?.resizeLeft, paneActions?.resizeRight,
                paneActions?.resizeUp, paneActions?.resizeDown]],
            [KI18n.i18nc("@title:group", "Terminal"), [copyAction, pasteAction, pasteSelectionAction, pasteHistoryAction,
                selectAllAction, selectionModeAction, readOnlyAction, findAction, findNextAction,
                findPreviousAction, scrollLineUpAction, scrollLineDownAction, scrollPageUpAction, scrollPageDownAction,
                zoomInAction, zoomOutAction, resetZoomAction, defaultFontSizeAction, saveFontSizeAction,
                saveOutputAction, saveSelectedOutputAction, saveRedactedOutputAction, printSelectionAction, toggleBackgroundOpacityAction,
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
                const bindingId = action.AC.ActionCollection.collection + "/" + action.AC.ActionCollection.action;
                const shortcuts = Array.from(bindings[bindingId] ?? []);
                if (action.shortcut && !shortcuts.includes(String(action.shortcut))) shortcuts.unshift(String(action.shortcut));
                entries.push({
                    action: action,
                    pinId: action.paletteId ?? action.objectName ?? "",
                    label: action.text.replace(/&&/g, "\u0001").replace(/&/g, "").replace(/\u0001/g, "&"),
                    description: [group[0], shortcuts.join(" / "),
                        action.checkable && action.checked ? KI18n.i18nc("@info:status", "On") : "",
                        root.actionUnavailableReason(action),
                        recentPaletteActions.includes(action) ? KI18n.i18nc("@info:status", "Recent") : ""].filter(value => value).join(" · "),
                    shortcuts: shortcuts,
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
                    shortcuts: [], keywords: KI18n.i18nc("@info","macro runbook workflow recipe recovery"), available: true
                });
            }
        }
        // Settings matches open a specific control without changing its value.
        function addSetting(page, control, label, keywords) {
            entries.push({
                action: settingsAction, page: page, control: control, pinId: "",
                label: label, description: KI18n.i18nc("@info", "Settings · %1", pageTitles[page]),
                keywords: keywords, shortcuts: [], available: settingsAction.enabled
            });
        }
        const pageTitles = {
            appearance: KI18n.i18nc("@title", "Appearance"),
            behavior: KI18n.i18nc("@title", "Behavior"),
            terminal: KI18n.i18nc("@title", "Terminal")
        };
        addSetting("appearance", "fontSizeSetting", KI18n.i18nc("@action", "Default font size"), KI18n.i18nc("@info:keywords", "point size new tabs windows zoom text"));
        addSetting("appearance", "systemFontSetting", KI18n.i18nc("@action", "Use system font"), KI18n.i18nc("@info:keywords", "monospace family typeface"));
        addSetting("appearance", "fontFamilySetting", KI18n.i18nc("@action", "Font family"), KI18n.i18nc("@info:keywords", "custom typeface monospace"));
        addSetting("appearance", "boldTextStyleSetting", KI18n.i18nc("@action", "Bold text style"), KI18n.i18nc("@info:keywords", "bright colors"));
        addSetting("appearance", "windowColorSchemeSelector", KI18n.i18nc("@action", "Window color scheme"), KI18n.i18nc("@info:keywords", "application theme light dark"));
        addSetting("appearance", "colorSchemeSelector", KI18n.i18nc("@action", "Terminal color scheme"), KI18n.i18nc("@info:keywords", "palette theme colors dark light"));
        addSetting("appearance", "backgroundOpacitySetting", KI18n.i18nc("@action", "Background opacity"), KI18n.i18nc("@info:keywords", "transparency transparent"));
        addSetting("appearance", "backgroundBlurSetting", KI18n.i18nc("@action", "Background blur"), KI18n.i18nc("@info:keywords", "translucent"));
        addSetting("appearance", "desktopWallpaperSetting", KI18n.i18nc("@action", "Desktop wallpaper"), KI18n.i18nc("@info:keywords", "background picture"));
        addSetting("appearance", "paddingSetting", KI18n.i18nc("@action", "Terminal padding"), KI18n.i18nc("@info:keywords", "spacing margin"));
        addSetting("appearance", "showScrollBarSetting", KI18n.i18nc("@action", "Show scroll bar"), KI18n.i18nc("@info:keywords", "scrollbar"));
        addSetting("appearance", "autoHideScrollBarSetting", KI18n.i18nc("@action", "Auto-hide scroll bar"), KI18n.i18nc("@info:keywords", "scrollbar"));
        addSetting("appearance", "tabBarPositionSetting", KI18n.i18nc("@action", "Tab bar position"), KI18n.i18nc("@info:keywords", "vertical horizontal top bottom left sidebar"));
        addSetting("appearance", "tabRailWidthSetting", KI18n.i18nc("@action", "Tab sidebar width"), KI18n.i18nc("@info:keywords", "resize left tabs rail"));
        addSetting("appearance", "autoHideTabBarSetting", KI18n.i18nc("@action", "Hide tab bar for a single tab"), KI18n.i18nc("@info:keywords", "auto hide"));
        addSetting("appearance", "showTabStatusIconsSetting", KI18n.i18nc("@action", "Tab status icons"), KI18n.i18nc("@info:keywords", "program icon"));
        addSetting("appearance", "showPaneHeadersSetting", KI18n.i18nc("@action", "Show pane headers"), KI18n.i18nc("@info:keywords", "splits title"));
        addSetting("appearance", "showKeyToolBarSetting", KI18n.i18nc("@action", "Show key toolbar"), KI18n.i18nc("@info:keywords", "touch keyboard"));
        addSetting("behavior", "openNewInstancesInTabsSetting", KI18n.i18nc("@action", "Open new instances in tabs"), KI18n.i18nc("@info:keywords", "windows launch"));
        addSetting("behavior", "useCustomWindowSizeSetting", KI18n.i18nc("@action", "Default window size"), KI18n.i18nc("@info:keywords", "new windows grid width height rows columns"));
        addSetting("behavior", "terminalShortcutModeSetting", KI18n.i18nc("@action", "Terminal shortcut mode"), KI18n.i18nc("@info:keywords", "keyboard input pass through ctrl alt prefer application"));
        addSetting("behavior", "confirmCloseRunningSetting", KI18n.i18nc("@action", "Confirm closing running commands"), KI18n.i18nc("@info:keywords", "quit process warning pinned tabs"));
        addSetting("behavior", "confirmMultilinePasteSetting", KI18n.i18nc("@action", "Multiline paste warning"), KI18n.i18nc("@info:keywords", "confirm paste multiple lines clipboard"));
        addSetting("behavior", "copyOnSelectSetting", KI18n.i18nc("@action", "Copy on selection"), KI18n.i18nc("@info:keywords", "clipboard select"));
        addSetting("behavior", "requireCtrlForLinksSetting", KI18n.i18nc("@action", "Require Ctrl to open links"), KI18n.i18nc("@info:keywords", "click URLs"));
        addSetting("behavior", "visualBellSetting", KI18n.i18nc("@action", "Visual bell"), KI18n.i18nc("@info:keywords", "alerts flash notifications"));
        addSetting("terminal", "titleFormatField", KI18n.i18nc("@action", "Tab title format"), KI18n.i18nc("@info:keywords", "local name directory"));
        addSetting("terminal", "remoteTitleFormatField", KI18n.i18nc("@action", "Remote tab title format"), KI18n.i18nc("@info:keywords", "ssh host name"));
        addSetting("terminal", "screenTitleModeSetting", KI18n.i18nc("@action", "Screen title mode"), KI18n.i18nc("@info:keywords", "window name shell"));
        addSetting("terminal", "windowTitleFromApplication", KI18n.i18nc("@action", "Application window title"), KI18n.i18nc("@info:keywords", "command shell"));
        addSetting("terminal", "scrollbackMode", KI18n.i18nc("@action", "Scrollback history"), KI18n.i18nc("@info:keywords", "buffer lines unlimited limit"));
        addSetting("terminal", "silenceInterval", KI18n.i18nc("@action", "Silence interval"), KI18n.i18nc("@info:keywords", "seconds monitor inactivity"));
        addSetting("terminal", "cursorStyleSetting", KI18n.i18nc("@action", "Cursor style"), KI18n.i18nc("@info:keywords", "shape block underline bar"));
        addSetting("terminal", "cursorBlinkingSetting", KI18n.i18nc("@action", "Cursor blinking"), KI18n.i18nc("@info:keywords", "blink caret flashing"));
        dialog.entries = entries;
        dialog.open();
    }

    function showPanePicker(bellsOnly: bool): void {
        const dialog = panePickerLoader.load() as PanePicker;
        dialog.bellsOnly = bellsOnly;
        dialog.open();
    }

    function initialWindowSize(): size {
        if (!workspace.activePane)
            return Qt.size(root.width, root.height);
        terminalToolBar.contentItem.ensurePolished();
        terminalMessages.ensurePolished();
        const terminalSize = workspace.activePane.sizeForGrid(root.appSettings.windowColumns, root.appSettings.windowRows);
        return Qt.size(terminalSize.width + (root.tabsOnLeft && root.tabBarVisible ? sideTabRail.width : 0),
                       terminalSize.height + terminalToolBar.height + terminalMessages.height
                           + (terminalKeyToolBarLoader.active ? terminalKeyToolBarLoader.implicitHeight : 0));
    }

    function focusTerminal(): void {
        if (root.terminalActionsEnabled)
            workspace.focusCurrentPane();
    }

    function showFind(): void {
        if (workspace.activeContent) {
            findBarLoader.active = true;
            const bar = findBarLoader.item as TerminalSearchBar;
            if (!bar)
                return;
            workspace.activeContent.searchVisible = true;
            bar.focusSearch();
        }
    }

    function hideFind(): void {
        if (workspace.activeContent)
            workspace.activeContent.searchVisible = false;

        const bar = findBarLoader.item as TerminalSearchBar;
        if (bar)
            bar.cancelPendingSearch();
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

    Connections {
        target: root.appSettings
        function onSaveFailedChanged(): void {
            if (root.appSettings.saveFailed && !settingsView.configViewItem)
                root.showPassiveNotification(KI18n.i18nc("@info", "Could not save preferences. Open Settings to retry."));
        }
    }

    property var loadedPresetEditor: null
    readonly property bool hasDirtyPreset: loadedPresetEditor?.dirty ?? false
    Binding {
        target: root.sessionModel
        property: "unsavedWork"
        value: (draftDialog.showing && !!draftDialog.item?.dirty)
            || (localFilesDialog.showing && !!localFilesDialog.item?.dirty)
            || !!remoteFilesDialog.item?.dirty || root.hasDirtyPreset
    }

    onClosing: event => {
        event.accepted = false;
        root.sessionModel.closeAll();
    }

    Connections {
        target: root.sessionModel

        function onUnsavedCloseBlocked(): void {
            if (draftDialog.showing && draftDialog.item.dirty)
                draftDialog.item.reviewClose();
            else if (localFilesDialog.showing && localFilesDialog.item.dirty)
                localFilesDialog.item.reviewClose();
            else if (remoteFilesDialog.item?.dirty)
                remoteFilesDialog.item.reviewClose();
            else if (root.hasDirtyPreset) {
                root.openSettings("presets");
                root.showPassiveNotification(KI18n.i18nc("@info", "Save or reset the edited preset before closing."));
            }
        }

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
            const quickSelectDialog = quickSelectLoader.dialog as QuickSelectDialog;
            if (quickSelectDialog?.visible && quickSelectDialog.targetSession !== root.sessionModel.currentSession) {
                quickSelectDialog.reject();
            }
            const historyDialog = clipboardHistoryLoader.dialog as ClipboardHistoryDialog;
            if (historyDialog?.visible && historyDialog.targetSession !== root.sessionModel.currentSession) {
                historyDialog.reject();
            }
        }

        function onCloseConfirmationRequested(requestId: double, scope: int, title: string): void {
            pasteLoader.reject();
            renameLoader.reject();
            chooserLoader.reject();
            quickSelectLoader.reject();

            const closeDialog = closeLoader.load() as CloseDialog;
            closeDialog.requestId = requestId;
            closeDialog.scope = scope;
            closeDialog.sessionTitle = title;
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
        onTriggered: root.organizeTabs(root.sessionModel.currentTab, "all")
    }

    DialogLoader {
        id: tabOrganizer
        source: Qt.resolvedUrl("TabOrganizer.qml")
        initialProperties: ({
            parent: Controls.Overlay.overlay,
            sessionModel: root.sessionModel,
        })
    }

    Connections {
        target: tabOrganizer.item
        ignoreUnknownSignals: true
        function onOptionsRequested(tab: TerminalTab, anchor: Item): void {
            tabMenuLoader.fromDialog(tab, anchor, tabOrganizer.dialog);
        }
        function onClosed(): void { tabMenuLoader.afterDialog(tabOrganizer); }
    }

    Loader {
        id: paneActionsLoader

        objectName: "paneActionsLoader"
        active: false
        sourceComponent: Component {
            PaneActions {
                sessionModel: root.sessionModel
                windowManager: root.windowManager
                currentPane: workspace.activePane
                enabled: root.terminalActionsEnabled

                onFocusRequested: root.focusTerminal()
                onFocusDividerRequested: workspace.focusDividerForCurrentPane()
            }
        }
    }

    Connections {
        target: root.windowManager

        function onActionDefinitionsReady(): void {
            paneActionsLoader.active = true;
        }
    }

    Kirigami.Action {
        id: tabOptionsAction
        objectName: "tabOptionsAction"
        AC.ActionCollection.collection: "io.github.snapetech_org.kwing.tabs"
        AC.ActionCollection.action: "tab_options"
        enabled: root.terminalActionsEnabled && !!root.currentTab
        onTriggered: tabMenuLoader.showFor(root.currentTab, root.tabBarVisible ? sessionTabs.selectedButton : menuButton)
    }

    Kirigami.Action {
        id: tabBarOptionsAction
        objectName: "tabBarOptionsAction"
        AC.ActionCollection.collection: "io.github.snapetech_org.kwing.tabs"
        AC.ActionCollection.action: "tab_bar_options"
        enabled: root.terminalActionsEnabled
        onTriggered: (stripMenuLoader.load() as Controls.Menu).popup(menuButton, 0, menuButton.height)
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
        enabled: root.terminalActionsEnabled && root.sessionModel.currentIndex > (root.currentTab?.pinned ? 0 : root.sessionModel.pinnedCount)

        onTriggered: root.sessionModel.moveTab(root.sessionModel.currentIndex, root.sessionModel.currentIndex - 1)
    }

    Kirigami.Action {
        id: moveTabRightAction

        objectName: "moveTabRightAction"
        AC.ActionCollection.collection: "io.github.snapetech_org.kwing.tabs"
        AC.ActionCollection.action: "move_tab_right"
        enabled: root.terminalActionsEnabled && !!root.currentTab
                 && root.sessionModel.currentIndex + 1 < (root.currentTab.pinned ? root.sessionModel.pinnedCount : root.sessionModel.count)

        onTriggered: root.sessionModel.moveTab(root.sessionModel.currentIndex, root.sessionModel.currentIndex + 1)
    }

    Binding {
        target: moveTabLeftAction
        property: "text"
        when: root.tabsOnLeft || sessionTabs.reversed
        value: root.tabsOnLeft ? KI18n.i18nc("@action", "Move Tab Up") : KI18n.i18nc("@action", "Move Tab Right")
    }
    Binding {
        target: moveTabRightAction
        property: "text"
        when: root.tabsOnLeft || sessionTabs.reversed
        value: root.tabsOnLeft ? KI18n.i18nc("@action", "Move Tab Down") : KI18n.i18nc("@action", "Move Tab Left")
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
        id: focusTabBarAction
        objectName: "focusTabBarAction"
        AC.ActionCollection.collection: "io.github.snapetech_org.kwing.tabs"
        AC.ActionCollection.action: "focus_tabs"
        enabled: root.terminalActionsEnabled && root.tabBarVisible
        onTriggered: sessionTabs.focusCurrentTab()
    }

    Kirigami.Action {
        id: focusToolbarAction
        objectName: "focusToolbarAction"
        AC.ActionCollection.collection: "io.github.snapetech_org.kwing.tabs"
        AC.ActionCollection.action: "focus_toolbar"
        enabled: root.terminalActionsEnabled && terminalToolBar.visible
        onTriggered: presetMenuButton.forceActiveFocus(Qt.ShortcutFocusReason)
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
        onTriggered: root.showPanePicker(false)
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
            checked = Qt.binding(() => root.currentSession?.privatePane ?? false);
            root.reviewPane("privacy");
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
        id: pasteAction

        objectName: "pasteAction"
        AC.ActionCollection.collection: "io.github.snapetech_org.kwing.terminal"
        AC.ActionCollection.action: "paste"
        enabled: root.terminalActionsEnabled && root.currentSession && root.currentSession.active && !root.currentSession.readOnly

        onTriggered: root.terminal.paste()
    }

    Kirigami.Action {
        id: pasteSelectionAction

        objectName: "pasteSelectionAction"
        AC.ActionCollection.collection: "io.github.snapetech_org.kwing.terminal"
        AC.ActionCollection.action: "paste_selection"
        enabled: root.terminalActionsEnabled && root.currentSession && root.currentSession.active && !root.currentSession.readOnly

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

        onTriggered: root.reviewPane("clear")
    }

    Kirigami.Action {
        id: resetTerminalAction

        objectName: "resetTerminalAction"
        AC.ActionCollection.collection: "io.github.snapetech_org.kwing.terminal"
        AC.ActionCollection.action: "reset_terminal"
        enabled: root.terminalActionsEnabled && root.currentSession

        onTriggered: root.reviewPane("reset")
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
        enabled: root.terminalActionsEnabled && root.findVisible && findBarLoader.item?.activeFocus && (findBarLoader.item?.text.length ?? 0) > 0

        onTriggered: root.search(true)
    }

    Kirigami.Action {
        id: findPreviousAction

        objectName: "findPreviousAction"
        AC.ActionCollection.collection: "io.github.snapetech_org.kwing.terminal"
        AC.ActionCollection.action: "edit_find_prev"
        enabled: root.terminalActionsEnabled && root.findVisible && findBarLoader.item?.activeFocus && (findBarLoader.item?.text.length ?? 0) > 0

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
        id: defaultFontSizeAction
        objectName: "defaultFontSizeAction"
        AC.ActionCollection.collection: "io.github.snapetech_org.kwing.terminal"
        AC.ActionCollection.action: "default_font_size"
        enabled: root.terminalActionsEnabled
        onTriggered: {
            root.settingsTarget = "fontSizeSetting";
            root.openSettings("appearance");
        }
    }

    Kirigami.Action {
        id: saveFontSizeAction
        objectName: "saveFontSizeAction"
        AC.ActionCollection.collection: "io.github.snapetech_org.kwing.terminal"
        AC.ActionCollection.action: "save_font_size"
        enabled: root.terminalActionsEnabled && !root.appSettings.fontSizeLocked
            && (root.appSettings.followsSystemFontSize || root.terminal.effectiveFontPointSize !== root.appSettings.fontPointSize)

        onTriggered: {
            const points = root.terminal.effectiveFontPointSize;
            if (root.appSettings.saveFontSize(points)) {
                root.showPassiveNotification(KI18n.i18nc("@info", "Default font size saved: %1 pt", points.toLocaleString(Qt.locale(), 'f', 1)));
            } else {
                root.showPassiveNotification(KI18n.i18nc("@info", "Could not save the default font size. Check your configuration file permissions."));
            }
            root.focusTerminal();
        }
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
            root.appSettings.saveChanges();
            root.focusTerminal();
        }
    }

    Kirigami.Action {
        id: settingsAction

        objectName: "settingsAction"
        AC.ActionCollection.collection: "org.kde.globalactions"
        AC.ActionCollection.action: AC.StandardActionData.Preferences
        enabled: root.terminalActionsEnabled

        onTriggered: root.openSettings("")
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

            function onAccepted(): void {
                root.dismissGettingStarted();
            }

            function onRejected(): void {
                root.dismissGettingStarted();
            }

            function onOpenWorkspaceHelp(): void {
                Qt.callLater(root.showWorkflowHelp);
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

            function onOpenTool(action): void {
                const source = workflowHelpDialog.sourceSession;
                Qt.callLater(() => {
                    if (source && action?.enabled && root.terminalActionsEnabled && source === root.currentSession)
                        action.trigger();
                    else if (source && source === root.currentSession && action && root.terminalActionsEnabled)
                        root.showPassiveNotification(root.actionUnavailableReason(action));
                    else
                        root.showPassiveNotification(KI18n.i18nc("@info", "This tool or its target changed. Reopen Help and choose again."));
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
        Controls.MenuItem { action: pasteAction }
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
        Controls.MenuItem { action: defaultFontSizeAction }
        Controls.MenuItem { action: saveFontSizeAction }
        Controls.MenuSeparator {}
        Controls.MenuItem { action: fullscreenAction }
        Controls.MenuItem { action: autoHideTabBarAction }
        Controls.MenuItem { action: focusModeAction }
        Controls.MenuSeparator {}
        Controls.MenuItem { action: sessionDetailsAction }
        Controls.MenuItem { action: localSystemAction }
    }

    component TabsCommands: CommandMenu {
        title: KI18n.i18nc("@title:menu", "Tabs")

        Controls.MenuItem { action: duplicateTabAction; Accessible.description: enabled ? "" : root.actionUnavailableReason(duplicateTabAction) }
        Controls.MenuSeparator {}
        Controls.MenuItem { action: renameTabAction }
        Controls.MenuItem { action: tabOptionsAction }
        Controls.MenuItem { action: tabBarOptionsAction }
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

        Controls.MenuItem { action: paneActions?.splitRight; Accessible.description: enabled ? "" : root.actionUnavailableReason(paneActions?.splitRight) }
        Controls.MenuItem { action: paneActions?.splitBelow; Accessible.description: enabled ? "" : root.actionUnavailableReason(paneActions?.splitBelow) }
        Controls.MenuItem { action: paneActions?.splitAutomatically; Accessible.description: enabled ? "" : root.actionUnavailableReason(paneActions?.splitAutomatically) }
        Controls.MenuItem { action: paneActions?.duplicate; Accessible.description: enabled ? "" : root.actionUnavailableReason(paneActions?.duplicate) }
        Controls.MenuSeparator {}
        Controls.MenuItem { action: searchPanesAction; Accessible.description: enabled ? "" : root.actionUnavailableReason(searchPanesAction) }
        Controls.MenuItem { action: paneActions?.maximize; Accessible.description: enabled ? "" : root.actionUnavailableReason(paneActions?.maximize) }
        Controls.MenuItem { action: paneActions?.equalize; Accessible.description: enabled ? "" : root.actionUnavailableReason(paneActions?.equalize) }
        Controls.MenuSeparator {}
        Controls.MenuItem { action: paneActions?.resizeLeft; Accessible.description: enabled ? "" : root.actionUnavailableReason(paneActions?.resizeLeft) }
        Controls.MenuItem { action: paneActions?.resizeRight; Accessible.description: enabled ? "" : root.actionUnavailableReason(paneActions?.resizeRight) }
        Controls.MenuItem { action: paneActions?.resizeUp; Accessible.description: enabled ? "" : root.actionUnavailableReason(paneActions?.resizeUp) }
        Controls.MenuItem { action: paneActions?.resizeDown; Accessible.description: enabled ? "" : root.actionUnavailableReason(paneActions?.resizeDown) }
        Controls.MenuItem { action: paneActions?.focusDivider; Accessible.description: enabled ? "" : root.actionUnavailableReason(paneActions?.focusDivider) }
        Controls.MenuSeparator {}
        Controls.MenuItem { action: groupInputAction; Accessible.description: enabled ? "" : root.actionUnavailableReason(groupInputAction) }
        Controls.MenuItem { action: privatePaneAction; Accessible.description: enabled ? "" : root.actionUnavailableReason(privatePaneAction) }
        Controls.MenuSeparator {}
        Controls.MenuItem { action: paneActions?.moveToTab; Accessible.description: enabled ? "" : root.actionUnavailableReason(paneActions?.moveToTab) }
        Controls.MenuItem { action: paneActions?.detach; Accessible.description: enabled ? "" : root.actionUnavailableReason(paneActions?.detach) }
        Controls.MenuItem { action: paneActions?.close; Accessible.description: enabled ? "" : root.actionUnavailableReason(paneActions?.close) }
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

        Controls.MenuItem { action: focusTabBarAction }
        Controls.MenuItem { action: focusToolbarAction }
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
                        model: presetActions.actions

                        delegate: NativeMenuItem {
                            required property Kirigami.Action modelData

                            action: modelData
                        }

                        onObjectAdded: (index, object) => nativePresetsMenu.insertItem(index, object)
                        onObjectRemoved: (index, object) => nativePresetsMenu.removeItem(object)
                    }

                    Platform.MenuSeparator {}

                    Platform.MenuItem {
                        text: KI18n.i18nc("@action:inmenu", "Manage Presets…")
                        icon.name: "configure"
                        enabled: root.terminalActionsEnabled

                        onTriggered: root.openSettings("presets")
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
                actions: [copyAction, pasteAction, pasteSelectionAction, pasteHistoryAction, draftAction, runMacrosAction, menuSeparator,
                          selectAllAction, selectionModeAction, readOnlyAction, menuSeparator,
                          findAction, findNextAction, findPreviousAction, paneHistoryAction]
            }

            NativeMenu {
                title: KI18n.i18nc("@title:menu", "View")
                actions: [zoomInAction, zoomOutAction, resetZoomAction, toggleBackgroundOpacityAction, defaultFontSizeAction, saveFontSizeAction, menuSeparator,
                          fullscreenAction, autoHideTabBarAction, focusModeAction, menuSeparator,
                          sessionDetailsAction, localSystemAction]
            }

            NativeMenu {
                title: KI18n.i18nc("@title:menu", "Tabs")
                actions: [duplicateTabAction, renameTabAction, tabOptionsAction, tabBarOptionsAction, organizeTabsAction, searchTabsAction, menuSeparator,
                          nextTabAction, previousTabAction, lastUsedTabAction, menuSeparator,
                          moveTabLeftAction, moveTabRightAction, detachTabAction]
            }

            NativeMenu {
                title: KI18n.i18nc("@title:menu", "Panes")
                actions: []

                NativeMenuItem { action: paneActions?.splitRight; Accessible.description: enabled ? "" : root.actionUnavailableReason(paneActions?.splitRight) }
                NativeMenuItem { action: paneActions?.splitBelow; Accessible.description: enabled ? "" : root.actionUnavailableReason(paneActions?.splitBelow) }
                NativeMenuItem { action: paneActions?.splitAutomatically; Accessible.description: enabled ? "" : root.actionUnavailableReason(paneActions?.splitAutomatically) }
                NativeMenuItem { action: paneActions?.duplicate; Accessible.description: enabled ? "" : root.actionUnavailableReason(paneActions?.duplicate) }
                Platform.MenuSeparator {}
                NativeMenuItem { action: searchPanesAction; Accessible.description: enabled ? "" : root.actionUnavailableReason(searchPanesAction) }
                NativeMenuItem { action: paneActions?.maximize; Accessible.description: enabled ? "" : root.actionUnavailableReason(paneActions?.maximize) }
                NativeMenuItem { action: paneActions?.equalize; Accessible.description: enabled ? "" : root.actionUnavailableReason(paneActions?.equalize) }
                Platform.MenuSeparator {}
                NativeMenuItem { action: paneActions?.resizeLeft; Accessible.description: enabled ? "" : root.actionUnavailableReason(paneActions?.resizeLeft) }
                NativeMenuItem { action: paneActions?.resizeRight; Accessible.description: enabled ? "" : root.actionUnavailableReason(paneActions?.resizeRight) }
                NativeMenuItem { action: paneActions?.resizeUp; Accessible.description: enabled ? "" : root.actionUnavailableReason(paneActions?.resizeUp) }
                NativeMenuItem { action: paneActions?.resizeDown; Accessible.description: enabled ? "" : root.actionUnavailableReason(paneActions?.resizeDown) }
                NativeMenuItem { action: paneActions?.focusDivider; Accessible.description: enabled ? "" : root.actionUnavailableReason(paneActions?.focusDivider) }
                Platform.MenuSeparator {}
                NativeMenuItem { action: groupInputAction; Accessible.description: enabled ? "" : root.actionUnavailableReason(groupInputAction) }
                NativeMenuItem { action: privatePaneAction; Accessible.description: enabled ? "" : root.actionUnavailableReason(privatePaneAction) }
                Platform.MenuSeparator {}
                NativeMenuItem { action: paneActions?.moveToTab; Accessible.description: enabled ? "" : root.actionUnavailableReason(paneActions?.moveToTab) }
                NativeMenuItem { action: paneActions?.detach; Accessible.description: enabled ? "" : root.actionUnavailableReason(paneActions?.detach) }
                NativeMenuItem { action: paneActions?.close; Accessible.description: enabled ? "" : root.actionUnavailableReason(paneActions?.close) }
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
                NativeMenuItem { action: focusTabBarAction }
                NativeMenuItem { action: focusToolbarAction }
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
        id: numberedTabActions
        model: 9
        readonly property list<Kirigami.Action> actions: Array.from({length: count}, (_, index) => objectAt(index))

        delegate: Kirigami.Action {
            required property int index

            objectName: "switchToTab" + (index + 1) + "Action"
            AC.ActionCollection.collection: "io.github.snapetech_org.kwing.tabs"
            AC.ActionCollection.action: "tab_" + (index + 1)
            enabled: root.terminalActionsEnabled && index < root.sessionModel.count

            onTriggered: {
                root.sessionModel.currentIndex = index;
                root.focusTerminal();
            }
        }
    }

    property Item settingsInvoker: null
    property TerminalSession settingsSource: null
    property string settingsTarget: ""
    property string settingsPage: ""
    function openSettings(page: string): void {
        settingsPage = page;
        settingsInvoker = root.activeFocusItem;
        settingsSource = root.currentSession;
        settingsView.openWindow(page);
    }

    Settings.ConfigurationView {
        id: settingsView

        function openWindow(defaultModule: string): void {
            if (configViewItem) {
                if (typeof configViewItem.requestActivate === "function")
                    Qt.callLater(configViewItem.requestActivate);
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
                options.width = root.width;
                options.height = root.height;
            } else {
                options.width = Kirigami.Units.gridUnit * 50;
                options.height = Kirigami.Units.gridUnit * 30;
                options.minimumWidth = Kirigami.Units.gridUnit * 50;
                options.minimumHeight = Kirigami.Units.gridUnit * 30;
            }

            const settingsWindow = component.createObject(root, options);
            if (!settingsWindow)
                return;

            configViewItem = settingsWindow;
            settingsWindow.closing.connect(event => {
                if (!event.accepted || configViewItem !== settingsWindow)
                    return;
                settingsWindow.destroy();
                configViewItem = null;
            });
        }

        onConfigViewItemChanged: if (!configViewItem) {
            root.settingsTarget = "";
            if (!root.settingsInvoker) return;
            const previous = root.settingsInvoker;
            root.settingsInvoker = null;
            Qt.callLater(() => {
                if (!root.terminalActionsEnabled) return;
                if (previous?.visible && previous.enabled && previous.Window.window === root && root.settingsSource === root.currentSession)
                    previous.forceActiveFocus(Qt.PopupFocusReason);
                else root.focusTerminal();
            });
        }

        objectName: "settingsView"
        // ConfigurationView's open() requires Kirigami.ApplicationWindow.pageStack.
        // This window uses AbstractApplicationWindow, so its desktop settings dialog is created directly.
        modules: [
            Settings.ConfigurationModule {
                moduleId: "appearance"
                text: KI18n.i18nc("@title", "Appearance")
                icon.name: "preferences-desktop-theme-global"
                page: () => Qt.createComponent("io.github.snapetech_org.kwing", "AppearanceSettings")
                initialProperties: () => ({
                    appSettings: root.appSettings,
                    focusSetting: root.settingsPage === "appearance" ? root.settingsTarget : "",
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
                initialProperties: () => ({
                    appSettings: root.appSettings,
                    windowManager: root.windowManager,
                    focusSetting: root.settingsPage === "behavior" ? root.settingsTarget : "",
                    currentGrid: Qt.binding(() => root.currentSession?.gridSize ?? Qt.size(0, 0))
                })
            },

            Settings.ConfigurationModule {
                moduleId: "terminal"
                text: KI18n.i18nc("@title", "Terminal")
                icon.name: "utilities-terminal"
                page: () => Qt.createComponent("io.github.snapetech_org.kwing", "TerminalSettings")
                initialProperties: () => ({ appSettings: root.appSettings, focusSetting: root.settingsPage === "terminal" ? root.settingsTarget : "" })
            },

            Settings.ConfigurationModule {
                moduleId: "presets"
                text: KI18n.i18nc("@title", "Presets")
                icon.name: "view-list-details"
                page: () => Qt.createComponent("io.github.snapetech_org.kwing", "PresetsSettings")
                initialProperties: () => {
                    root.loadedPresetEditor = root.windowManager.presetEditorFor(root.sessionModel);
                    return { appSettings: root.appSettings, terminalPresets: root.terminalPresets,
                        terminalPalettes: root.terminalPalettes, editor: root.loadedPresetEditor };
                }
            },

            Settings.ConfigurationModule {
                moduleId: "keyboard"
                text: KI18n.i18nc("@title", "Keyboard")
                icon.name: "input-keyboard"
                page: () => Qt.createComponent("io.github.snapetech_org.kwing", "KeyboardSettings")
                initialProperties: () => ({ windowManager: root.windowManager })
            }
        ]
    }

    PaneDrag {
        id: paneDrag

        windowManager: root.windowManager
        sessions: root.sessionModel
        enabled: root.visible && root.terminalActionsEnabled
    }

    // This window has one permanent terminal page, so it does not need Kirigami's PageRow navigation stack.
    Kirigami.Page {
        id: terminalPage

        anchors.fill: parent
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
                Keys.onEscapePressed: root.focusTerminal()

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
                    color: Kirigami.Theme.backgroundColor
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
                        TapHandler {
                            enabled: !root.tabBarVisible || root.tabsOnLeft
                            acceptedButtons: Qt.RightButton
                            onTapped: (stripMenuLoader.load() as Controls.Menu).popup()
                        }
                    }

                    // Keep the total outside the scrolling tab strip. Count each
                    // tab once, even when several of its panes have rung.
                    Controls.ToolButton {
                        id: pendingBells
                        objectName: "pendingBellsButton"
                        property int ringingTabCount: root.windowManager.pendingBellTabs(root.sessionModel)
                        Connections {
                            target: root.windowManager
                            function onPanePickerChanged(): void {
                                pendingBells.ringingTabCount = root.windowManager.pendingBellTabs(root.sessionModel);
                            }
                        }
                        visible: ringingTabCount > 0
                        enabled: root.terminalActionsEnabled
                        Kirigami.MnemonicData.enabled: false
                        implicitWidth: Math.max(implicitBackgroundWidth + leftInset + rightInset, implicitContentWidth + leftPadding + rightPadding)
                        Accessible.name: KI18n.i18ncp("@action:button", "Show pending bells in %1 tab", "Show pending bells in %1 tabs", ringingTabCount)
                        contentItem: RowLayout {
                            spacing: Kirigami.Units.smallSpacing
                            BellIndicator { pending: pendingBells.ringingTabCount > 0 }
                            Controls.Label {
                                text: String(pendingBells.ringingTabCount)
                                font: pendingBells.font
                            }
                        }
                        Controls.ToolTip.text: Accessible.name
                        Controls.ToolTip.visible: hovered || activeFocus
                        Controls.ToolTip.delay: Kirigami.Units.toolTipDelay
                        onClicked: root.showPanePicker(true)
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
                            popupType: Controls.Popup.Item

                            // Keep the menu viewport within the visible display height as
                            // the action list grows.
                            height: Math.min(implicitHeight, Math.max(1,
                                Math.min(menuButton.Screen.height, menuButton.Screen.desktopAvailableHeight)
                                + Math.min(0, topInset) + Math.min(0, bottomInset)))

                            readonly property ListView menuItems: contentItem as ListView
                            property WheelHandler menuWheelHandler

                            onOpened: {
                                // The menu mixes item and separator heights. Keep its geometry
                                // stable as rows move in and out of the clipped viewport.
                                if (menuItems) {
                                    menuItems.Accessible.role = Accessible.PopupMenu;
                                    menuItems.Accessible.name = KI18n.i18nc("@title:accessibility", "Application Menu");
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
                renameShortcut: String(renameTabAction.shortcut || "")
                onTerminalFocusRequested: root.focusTerminal()

                parent: root.tabsOnLeft ? sideTabRail : toolbarTabSlot
                anchors.fill: parent
                anchors.margins: root.tabsOnLeft ? Kirigami.Units.smallSpacing : 0
                visible: root.tabBarVisible
                vertical: root.tabsOnLeft
                enabled: root.terminalActionsEnabled
                sessions: root.sessionModel
                dragController: root.windowManager
                position: root.appSettings.tabBarPosition === AppSettings.Bottom ? Controls.TabBar.Footer : Controls.TabBar.Header
                outerPadding: root.tabsOnLeft || root.visibility === Window.FullScreen ? 0 : tabFrame.height
                showStatusIcons: root.appSettings.showTabStatusIcons

                onNewTabRequested: newTabAction.trigger()
                onActivated: index => {
                    root.sessionModel.currentIndex = index;
                    root.focusTerminal();
                }

                onContextRequested: (tab, anchor) => tabMenuLoader.showFor(tab, anchor)
                onStripContextRequested: (stripMenuLoader.load() as Controls.Menu).popup()
                onRenameRequested: tab => root.showRename(tab)
            }

            Item {
                id: sideTabRail

                visible: root.tabsOnLeft && root.tabBarVisible
                objectName: "sideTabRail"
                readonly property int unit: Kirigami.Units.gridUnit
                property int preview: -1
                width: Math.min(Math.max(unit * 5, Math.floor(root.width * 0.45)), unit * (preview > 0 ? preview : root.appSettings.tabRailWidth))
                function resizeTo(units: int): void {
                    if (root.appSettings.isTabRailWidthImmutable) return;
                    root.appSettings.tabRailWidth = Math.max(5, Math.min(24, units));
                    root.appSettings.saveChanges();
                }
                anchors.left: parent.left
                anchors.top: terminalToolBar.bottom
                anchors.bottom: parent.bottom

                Rectangle {
                    anchors.fill: parent
                    color: Kirigami.Theme.backgroundColor
                }

                MouseArea {
                    id: railHandle
                    objectName: "tabRailResize"
                    anchors.right: parent.right
                    anchors.top: parent.top
                    anchors.bottom: parent.bottom
                    width: Math.max(6, Kirigami.Units.smallSpacing)
                    z: 5
                    enabled: !root.appSettings.isTabRailWidthImmutable && root.terminalActionsEnabled
                    activeFocusOnTab: true
                    hoverEnabled: true
                    cursorShape: Qt.SplitHCursor
                    Accessible.role: Accessible.Grip
                    Accessible.name: KI18n.i18nc("@info:accessibility", "Tab sidebar width")
                    Accessible.description: KI18n.i18nc("@info", "Drag or use Left and Right to resize. Double-click or press Home to reset.")
                    Controls.ToolTip.text: Accessible.description
                    Controls.ToolTip.visible: containsMouse && !pressed
                    Controls.ToolTip.delay: Kirigami.Units.toolTipDelay
                    Keys.onLeftPressed: sideTabRail.resizeTo(root.appSettings.tabRailWidth - 1)
                    Keys.onRightPressed: sideTabRail.resizeTo(root.appSettings.tabRailWidth + 1)
                    Keys.onPressed: event => {
                        if (event.key === Qt.Key_Home) { sideTabRail.resizeTo(8); event.accepted = true; }
                    }
                    Keys.onEscapePressed: root.focusTerminal()
                    onDoubleClicked: sideTabRail.resizeTo(8)
                    onPositionChanged: mouse => {
                        if (!pressed) return;
                        const units = Math.round(mapToItem(sideTabRail, mouse.x, mouse.y).x / sideTabRail.unit);
                        sideTabRail.preview = Math.max(5, Math.min(24, Math.floor(root.width * 0.45 / sideTabRail.unit), units));
                    }
                    onReleased: {
                        if (sideTabRail.preview > 0) sideTabRail.resizeTo(sideTabRail.preview);
                        sideTabRail.preview = -1;
                    }
                    onCanceled: sideTabRail.preview = -1
                    Rectangle {
                        anchors.right: parent.right
                        height: parent.height
                        width: railHandle.containsMouse || railHandle.activeFocus || railHandle.pressed ? 3 : 1
                        color: width === 3 ? Kirigami.Theme.highlightColor : Kirigami.Theme.disabledTextColor
                    }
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

                Loader {
                    id: findBarLoader

                    objectName: "terminalSearchBarLoader"
                    active: false
                    asynchronous: false
                    Layout.fillWidth: true
                    sourceComponent: Component {
                        TerminalSearchBar {
                            objectName: "terminalSearchBar"

                            visible: root.findVisible
                            width: parent.width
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
                    }
                }

                Loader {
                    id: desktopErrorMessageLoader
                    objectName: "desktopErrorMessageLoader"

                    Layout.fillWidth: true
                    active: root.desktopIntegration.errorString.length > 0
                    sourceComponent: Component {
                        Kirigami.InlineMessage {
                            objectName: "desktopErrorMessage"
                            position: Kirigami.InlineMessage.Position.Header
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
                dropEnabled: root.terminalActionsEnabled

                onDragPaneRequested: (session, header, hotSpot) => paneDrag.start(session, header as PaneHeader, hotSpot)

                onClosePaneRequested: session => root.sessionModel.closePane(session)
                onPaneMenuRequested: position => (paneMenuLoader.load() as Controls.Menu).popup(workspace, position.x, position.y)
                onMultilinePasteRequested: (origin, text) => {
                    const pasteDialog = pasteLoader.load() as PasteDialog;
                    if (pasteDialog.visible || origin !== root.currentSession) return;
                    pasteDialog.targetSession = origin;
                    pasteDialog.pasteContent = text;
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

                        Controls.MenuItem { action: paneActions?.splitRight }
                        Controls.MenuItem { action: paneActions?.splitBelow }
                        Controls.MenuItem { action: paneActions?.splitAutomatically }
                        Controls.MenuItem { action: paneActions?.duplicate; Accessible.description: root.actionUnavailableReason(paneActions?.duplicate) }
                        Controls.MenuSeparator {}
                        Controls.MenuItem { action: paneActions?.resizeLeft; Accessible.description: root.actionUnavailableReason(paneActions?.resizeLeft) }
                        Controls.MenuItem { action: paneActions?.resizeRight; Accessible.description: root.actionUnavailableReason(paneActions?.resizeRight) }
                        Controls.MenuItem { action: paneActions?.resizeUp; Accessible.description: root.actionUnavailableReason(paneActions?.resizeUp) }
                        Controls.MenuItem { action: paneActions?.resizeDown; Accessible.description: root.actionUnavailableReason(paneActions?.resizeDown) }
                        Controls.MenuItem { action: paneActions?.focusDivider; Accessible.description: root.actionUnavailableReason(paneActions?.focusDivider) }
                        Controls.MenuSeparator {}
                        Controls.MenuItem { action: paneActions?.moveToTab; Accessible.description: root.actionUnavailableReason(paneActions?.moveToTab) }
                        Controls.MenuItem { action: paneActions?.detach; Accessible.description: root.actionUnavailableReason(paneActions?.detach) }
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
                        action: copyCommandOutputAction
                    }

                    Controls.MenuItem {
                        action: pasteAction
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

                        onObjectAdded: (index, object) => terminalMenu.insertMenu(terminalMenu.count - 7, object)
                        onObjectRemoved: (index, object) => terminalMenu.removeMenu(object)
                    }

                    Controls.MenuSeparator {}

                    Controls.MenuItem {
                        action: openDirectoryAction
                    }

                    Controls.MenuItem {
                        action: tabOptionsAction
                        visible: !root.tabBarVisible
                        enabled: visible && action.enabled
                        height: visible ? implicitHeight : 0
                    }

                    Controls.MenuItem {
                        action: tabBarOptionsAction
                        visible: !root.tabBarVisible
                        enabled: visible && action.enabled
                        height: visible ? implicitHeight : 0
                    }

                    Controls.MenuSeparator {}

                    Controls.Menu {
                        title: KI18n.i18nc("@title:menu", "Font Size")
                        Controls.MenuItem { action: zoomInAction }
                        Controls.MenuItem { action: zoomOutAction }
                        Controls.MenuItem { action: resetZoomAction }
                        Controls.MenuSeparator {}
                        Controls.MenuItem { action: defaultFontSizeAction }
                        Controls.MenuItem { action: saveFontSizeAction }
                    }

                    Controls.MenuItem {
                        objectName: "contextConfigureAction"
                        action: settingsAction
                    }
                }
            }
        }
    }

    footer: Loader {
        id: terminalKeyToolBarLoader
        objectName: "terminalKeyToolBarLoader"
        anchors.left: parent.left
        anchors.right: parent.right
        active: Kirigami.Settings.isMobile || Kirigami.Settings.tabletMode || root.appSettings.showKeyToolBar
        sourceComponent: TerminalKeyToolBar {
            objectName: "terminalKeyToolBar"
            y: -1
            terminal: root.terminal
        }
    }


    function reviewPane(operation: string): void {
        if (!root.terminalActionsEnabled || !root.currentSession) return;
        const dialog = reviewLoader.load();
        dialog.operation = operation;
        dialog.wasPrivate = root.currentSession.privatePane;
        dialog.targetName = TextFormatting.escapeBidiControls(root.currentSession.title)
            || KI18n.i18nc("@info", "Tab %1", root.sessionModel.currentIndex + 1);
        dialog.open();
    }

    DialogLoader {
        id: reviewLoader
        returnFocusOnClose: true
        sourceComponent: Controls.Dialog {
            id: review
            objectName: "paneChangeReview"
            property string operation
            property string targetName
            property bool wasPrivate
            readonly property bool valid: !!reviewLoader.sourceSession && reviewLoader.sourceSession === root.currentSession
                && root.currentSession.privatePane === wasPrivate
            readonly property string change: operation === "clear" ? KI18n.i18nc("@action", "Clear Scrollback")
                : operation === "reset" ? KI18n.i18nc("@action", "Reset Terminal")
                : wasPrivate ? KI18n.i18nc("@action", "Turn Off Privacy") : KI18n.i18nc("@action", "Make Pane Private")
            parent: Controls.Overlay.overlay
            modal: true
            anchors.centerIn: parent
            width: Math.min(parent.width - Kirigami.Units.gridUnit, Kirigami.Units.gridUnit * 28)
            title: change
            closePolicy: Controls.Popup.CloseOnEscape
            onOpened: cancelChange.forceActiveFocus(Qt.PopupFocusReason)
            onClosed: targetName = ""
            contentItem: Controls.Label {
                wrapMode: Text.Wrap
                textFormat: Text.PlainText
                text: !review.valid ? KI18n.i18nc("@info", "The active pane changed. Cancel and review the new target.")
                    : KI18n.i18nc("@info", "Pane %1", review.targetName) + "\n\n" +
                    (review.operation === "reset" ? KI18n.i18nc("@info", "Reset the terminal state and discard screen contents and scrollback. This cannot be undone.")
                    : review.operation === "clear" ? KI18n.i18nc("@info", "Discard this pane’s scrollback permanently. Save any output you need first.")
                    : review.wasPrivate ? KI18n.i18nc("@info", "Workspace searches, capture and layout saves can include this pane again. Previously discarded data cannot be recovered.")
                    : KI18n.i18nc("@info", "This clears marks, output rules, the command timeline and captured output, stops recording and tracking, cancels reconnection and revokes sharing. Save anything you need first. Shell history and saved files remain."))
                onTextChanged: if (review.opened) Accessible.announce(this.text, Accessible.Assertive)
            }
            footer: Controls.DialogButtonBox {
                Controls.Button {
                    id: cancelChange
                    text: KI18n.i18nc("@action", "Cancel")
                    Controls.DialogButtonBox.buttonRole: Controls.DialogButtonBox.RejectRole
                }
                Controls.Button {
                    objectName: "confirmPaneChange"
                    enabled: review.valid
                    text: review.change
                    Controls.DialogButtonBox.buttonRole: Controls.DialogButtonBox.ActionRole
                    onClicked: {
                        if (!review.valid) return;
                        const session = reviewLoader.sourceSession;
                        if (review.operation === "clear") session.clearScrollback();
                        else if (review.operation === "reset") session.resetTerminal();
                        else session.privatePane = !review.wasPrivate;
                        review.accept();
                    }
                }
            }
        }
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
        property bool doNotAskAgain: false

        parent: Controls.Overlay.overlay
        preferredWidth: Kirigami.Units.gridUnit * 28
        maximumWidth: Math.min(preferredWidth, absoluteMaximumWidth)
        closePolicy: Controls.Popup.CloseOnEscape
        dialogType: Kirigami.PromptDialog.Warning
        title: scope === TabModel.Tabs ? KI18n.i18nc("@title:window", "Close Multiple Tabs?") : scope === TabModel.Application ? KI18n.i18nc("@title:window", "Quit kwiNG?") : scope === TabModel.Window ? KI18n.i18nc("@title:window", "Close All Terminals?") : scope === TabModel.Tab ? KI18n.i18nc("@title:window", "Close Tab?") : KI18n.i18nc("@title:window", "Close Pane?")
        footer: PromptDialogFooter {
            id: closeDialogFooter

            actionRole: Controls.DialogButtonBox.DestructiveRole
            onRejected: closeDialog.reject()

            action: Kirigami.Action {
                text: closeDialog.scope === TabModel.Tabs ? KI18n.i18nc("@action:button", "Close Tabs") : closeDialog.scope === TabModel.Application ? KI18n.i18nc("@action:button", "Quit kwiNG") : closeDialog.scope === TabModel.Window ? KI18n.i18nc("@action:button", "Close All Terminals") : closeDialog.scope === TabModel.Tab ? KI18n.i18nc("@action:button", "Close Tab") : KI18n.i18nc("@action:button", "Close Pane")
                icon.name: "window-close"

                onTriggered: closeDialog.accept()
            }

            leadingComponent: Controls.CheckBox {
                visible: closeDialog.scope !== TabModel.Tabs
                objectName: "closeDoNotAskAgain"
                text: KI18n.i18nc("@option:check", "Do not ask again")
                enabled: !root.appSettings.isConfirmCloseRunningImmutable
                checked: closeDialog.doNotAskAgain

                onToggled: closeDialog.doNotAskAgain = checked
            }
        }

        Controls.Label {
            id: closeMessage

            objectName: "closeConfirmationMessage"
            Layout.fillWidth: true
            text: closeDialog.scope === TabModel.Tabs ? closeDialog.sessionTitle : closeDialog.scope === TabModel.Application ? KI18n.i18nc("@info", "Quitting closes every window, including pinned tabs, and stops running commands.") : closeDialog.scope === TabModel.Window ? KI18n.i18ncp("@info", "Closing this window closes %1 tab and stops its commands.", "Closing this window closes %1 tabs and stops their commands.", root.sessionModel.count) + (root.sessionModel.pinnedCount ? " " + KI18n.i18ncp("@info", "This includes %1 pinned tab.", "This includes %1 pinned tabs.", root.sessionModel.pinnedCount) : "") : closeDialog.scope === TabModel.Tab ? KI18n.i18nc("@info", "Closing “%1” will stop its running commands.", closeTitleMetrics.elidedText) : KI18n.i18nc("@info", "Closing “%1” will stop its running command.", closeTitleMetrics.elidedText)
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
        id: clipboardHistoryLoader
        sourceComponent: ClipboardHistoryDialog {}
    }

    component PasteDialog: Kirigami.PromptDialog {
        id: pasteDialog

        objectName: "pasteConfirmation"

        property string pasteContent
        property int page: 0
        property bool stripEnding: false
        readonly property string approved: stripEnding ? pasteContent.replace(/[\r\n]+$/, "") : pasteContent
        readonly property int pageSize: 8192
        readonly property int pages: Math.max(1, Math.ceil(approved.length / pageSize))
        readonly property int lineCount: approved.length ? (approved.match(/\r\n|[\n\r]/g) ?? []).length + (/([\r\n])$/.test(approved) ? 0 : 1) : 0

        function boundary(index: int): int {
            const pos = index * pageSize;
            const code = approved.charCodeAt(pos);
            return (code >= 0xdc00 && code <= 0xdfff) || (code === 10 && approved.charCodeAt(pos - 1) === 13) ? pos - 1 : pos;
        }
        onPagesChanged: page = Math.min(page, pages - 1)
        property var targetSession: null
        property bool doNotAskAgain: false

        parent: Controls.Overlay.overlay
        preferredWidth: Kirigami.Units.gridUnit * 34
        contentBottomPadding: Kirigami.Units.smallSpacing
        closePolicy: Controls.Popup.CloseOnEscape
        dialogType: Kirigami.PromptDialog.Warning
        title: KI18n.i18nc("@title:window", "Paste Multiple Lines?")
        footer: PromptDialogFooter {
            id: pasteDialogFooter

            onRejected: pasteDialog.reject()

            action: Kirigami.Action {
                text: KI18n.i18nc("@action:button", "Paste")
                icon.name: "edit-paste"

                enabled: pasteDialog.approved.length > 0 && !!pasteDialog.targetSession && !pasteDialog.targetSession.readOnly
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
                textFormat: Text.PlainText
                text: KI18n.i18nc("@info", "Pasting into “%1” may run commands.", TextFormatting.escapeBidiControls(pasteDialog.targetSession?.title ?? ""))
                    + " " + KI18n.i18ncp("@info", "%1 line.", "%1 lines.", pasteDialog.lineCount)
                maximumLineCount: 3
                elide: Text.ElideMiddle
                wrapMode: Text.WordWrap
            }

            Controls.ScrollView {
                Layout.fillWidth: true
                Layout.preferredHeight: Math.min(Kirigami.Units.gridUnit * 12, root.height / 3)
                contentWidth: availableWidth
                Controls.ScrollBar.horizontal.policy: Controls.ScrollBar.AlwaysOff

                WorkspaceTextArea {
                    objectName: "pastePreview"
                    text: TextFormatting.escapeBidiControls(pasteDialog.approved.slice(pasteDialog.boundary(pasteDialog.page), pasteDialog.boundary(pasteDialog.page + 1)))
                    onTextChanged: cursorPosition = 0
                    textFormat: TextEdit.PlainText
                    readOnly: true
                    font.family: root.appSettings.fontFamily
                    wrapMode: TextEdit.Wrap
                    Accessible.name: KI18n.i18nc("@info:accessibility", "Paste preview")
                }
            }

            RowLayout {
                visible: pasteDialog.pages > 1
                Controls.Button {
                    text: KI18n.i18nc("@action:button", "Previous")
                    enabled: pasteDialog.page > 0
                    onClicked: --pasteDialog.page
                }
                Controls.Label { text: KI18n.i18nc("@info", "Page %1 of %2", pasteDialog.page + 1, pasteDialog.pages) }
                Controls.Button {
                    text: KI18n.i18nc("@action:button", "Next")
                    enabled: pasteDialog.page + 1 < pasteDialog.pages
                    onClicked: ++pasteDialog.page
                }
                Controls.Button {
                    text: KI18n.i18nc("@action:button", "Last")
                    enabled: pasteDialog.page + 1 < pasteDialog.pages
                    onClicked: pasteDialog.page = pasteDialog.pages - 1
                }
            }
            RowLayout {
                Controls.CheckBox {
                    visible: /[\r\n]$/.test(pasteDialog.pasteContent)
                    text: KI18n.i18nc("@option:check", "Remove trailing newlines")
                    checked: pasteDialog.stripEnding
                    onToggled: pasteDialog.stripEnding = checked
                }
                Controls.Button {
                    text: KI18n.i18nc("@action:button", "Edit in Draft…")
                    enabled: pasteDialog.approved.length > 0 && root.sessionModel.validDraft(pasteDialog.approved)
                    onClicked: {
                        if (pasteDialog.targetSession !== root.currentSession) return;
                        const text = pasteDialog.approved;
                        pasteDialog.reject();
                        draftDialog.load().editText(text);
                    }
                }
            }
        }

        onAboutToShow: {
            page = 0;
            stripEnding = false;
            doNotAskAgain = false;
        }
        onOpened: pasteDialogFooter.focusCancel()
        onClosed: root.focusTerminal()
        onAccepted: {
            if (targetSession && root.terminal && targetSession === root.terminal.session) {
                if (!approved.length || !targetSession.pasteApprovedText(approved)) {
                    root.showPassiveNotification(KI18n.i18nc("@info", "Paste failed. Check that the terminal is connected and writable."));
                } else {
                    root.terminal.reportPasteAccepted(approved, targetSession);
                    if (doNotAskAgain && !root.appSettings.isConfirmMultilinePasteImmutable) {
                        root.appSettings.confirmMultilinePaste = false;
                        if (!root.appSettings.saveChanges()) root.appSettings.confirmMultilinePaste = true;
                    }
                }
            }

            pasteContent = "";
            targetSession = null;
        }

        onRejected: {
            pasteContent = "";
            targetSession = null;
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

        onClicked: root.pasteClipboardHistoryEntry(modelData)
    }

    component ClipboardHistoryDialog: KirigamiDialogs.SearchDialog {
        id: clipboardHistoryDialog

        objectName: "clipboardHistoryDialog"
        property var entries: []
        property var targetSession: null

        parent: Controls.Overlay.overlay
        height: Math.min(Kirigami.Units.gridUnit * 20, parent.height - topMargin - bottomMargin)
        model: {
            const query = text.toLocaleLowerCase();
            if (query.length === 0)
                return entries;
            return entries.filter(entry => root.matchesSubsequence(entry, query));
        }
        searchFieldPlaceholderText: KI18n.i18nc("@info:placeholder", "Search copied and pasted text…")
        emptyText: root.clipboardHistoryEnabled
            ? KI18n.i18nc("@info", "No matching history. Copy or paste text in a non-private pane to add it.")
            : KI18n.i18nc("@info", "History is off. Enable remembering to collect new copies and pastes.")

        delegate: ClipboardHistoryDelegate {}

        footer: RowLayout {
            Controls.CheckBox {
                objectName: "rememberClipboardHistoryCheckBox"
                text: KI18n.i18nc("@option:check", "Remember in this window")
                checked: root.clipboardHistoryEnabled
                onToggled: root.clipboardHistoryEnabled = checked
            }

            Item { Layout.fillWidth: true }

            Controls.Button {
                objectName: "clearClipboardHistoryButton"
                text: KI18n.i18nc("@action:button", "Clear History")
                icon.name: "edit-clear-history"
                enabled: clipboardHistoryDialog.entries.length > 0
                onClicked: {
                    root.clipboardHistory = [];
                    clipboardHistoryDialog.entries = [];
                    clipboardHistoryDialog.text = "";
                }
            }
        }

        onAccepted: {
            if (currentItem)
                root.pasteClipboardHistoryEntry((currentItem as ClipboardHistoryDelegate).modelData);
        }

        onClosed: {
            entries = [];
            targetSession = null;
            text = "";
            root.focusTerminal();
        }
    }

    PopupLoader {
        id: stripMenuLoader
        sourceComponent: TabPopupMenu {
            objectName: "tabStripContextMenu"
            title: KI18n.i18nc("@title:menu", "Tab Bar")
            Controls.MenuItem { action: newTabAction }
            NewTabPresetMenu {}
            Controls.MenuItem {
                text: KI18n.i18nc("@action:inmenu", "Recently Closed Tabs and Panes…")
                icon.name: "edit-undo"
                enabled: root.sessionModel.closedTabs.length > 0
                onTriggered: root.organizeTabs(null, "recent")
            }
            Controls.MenuSeparator {}
            Controls.MenuItem { action: searchTabsAction }
            Controls.MenuItem { action: organizeTabsAction }
            Controls.Menu {
                id: positionMenu
                title: KI18n.i18nc("@title:menu", "Tab Bar Position")
                enabled: !root.appSettings.isTabBarPositionImmutable
                Instantiator {
                    model: [KI18n.i18nc("@item:inlistbox tab bar position", "Top"),
                            KI18n.i18nc("@item:inlistbox tab bar position", "Bottom"),
                            KI18n.i18nc("@item:inlistbox tab bar position", "Left")]
                    delegate: Controls.MenuItem {
                        required property int index
                        required property string modelData
                        text: modelData
                        checkable: true
                        checked: root.appSettings.tabBarPosition === index
                        onTriggered: {
                            root.appSettings.tabBarPosition = index;
                            root.appSettings.saveChanges();
                        }
                    }
                    onObjectAdded: (index, item) => positionMenu.addItem(item)
                    onObjectRemoved: (index, item) => positionMenu.removeItem(item)
                }
            }
            Controls.MenuItem { action: autoHideTabBarAction }
        }
    }

    Loader {
        id: tabColorLoader
        active: false
        sourceComponent: Dialogs.ColorDialog {
            property TerminalTab targetTab: null
            title: KI18n.i18nc("@title:window", "Choose Tab Colour")
            onAccepted: {
                if (targetTab && root.sessionModel.indexOfTab(targetTab) >= 0)
                    targetTab.tabColor = selectedColor.toString();
                targetTab = null;
                root.focusTerminal();
            }
            onRejected: {
                targetTab = null;
                root.focusTerminal();
            }
        }
        function choose(tab: TerminalTab): void {
            active = true;
            item.targetTab = tab;
            item.selectedColor = tab.tabColor || root.Kirigami.Theme.highlightColor;
            item.open();
        }
    }

    PopupLoader {
        id: tabMenuLoader
        property TerminalTab pendingTab: null
        property var pendingPoint: null

        function showFor(tab: TerminalTab, anchor: Item): void {
            const location = anchor ? anchor.mapToItem(root.contentItem, 0, anchor.height) : null;
            popupAt(tab, location);
        }
        function popupAt(tab: TerminalTab, location: var): void {
            if (!tab || root.sessionModel.indexOfTab(tab) < 0) return;
            const options = load() as TabContextMenu;
            options.targetTab = tab;
            if (location)
                options.popup(root.contentItem, location.x, location.y);
            else
                options.popup();
        }
        // A picker can destroy its delegates while closing. Keep the stable
        // tab identity and the window coordinates, never the delegate index.
        function fromDialog(tab: TerminalTab, anchor: Item, dialog: T.Dialog): void {
            pendingTab = tab;
            pendingPoint = anchor ? anchor.mapToItem(root.contentItem, 0, anchor.height) : null;
            dialog.close();
        }
        function afterDialog(loader: DialogLoader): void {
            const tab = pendingTab;
            const location = pendingPoint;
            pendingTab = null;
            pendingPoint = null;
            loader.restoreInvoker();
            if (tab) popupAt(tab, location);
        }
        sourceComponent: TabContextMenu {
            sessions: root.sessionModel
            windows: root.windowManager
            desktop: root.desktopIntegration
            vertical: root.tabsOnLeft
            reversed: sessionTabs.reversed
            onRenameRequested: tab => root.showRename(tab)
            onColorRequested: tab => tabColorLoader.choose(tab)
            onOrganizeRequested: (tab, editGroup) => root.organizeTabs(tab, editGroup ? "group" : "all")
            onRecentRequested: root.organizeTabs(null, "recent")
            onFocusRequested: root.focusTerminal()
            onFailed: reason => root.showPassiveNotification(reason)
        }
    }

    DialogLoader {
        id: renameLoader
        sourceComponent: RenameDialog {}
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

            Controls.Label {
                Layout.fillWidth: true
                textFormat: Text.PlainText
                text: KI18n.i18nc("@info", "Tab — %1", renameDialog.targetTab?.title ?? "")
                elide: Text.ElideMiddle
                font.bold: true
            }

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
                textFormat: Text.PlainText
                text: KI18n.i18nc("@info", "Leave empty to follow the current pane’s title (%1).", renameDialog.targetTab?.currentSession?.title ?? "")
                maximumLineCount: 3
                elide: Text.ElideRight
                wrapMode: Text.WordWrap
            }
        }

        Connections {
            target: renameDialog.visible ? root.sessionModel : null
            function onCountChanged(): void {
                if (root.sessionModel.indexOfTab(renameDialog.targetTab) < 0) renameDialog.reject();
            }
        }

        onAboutToShow: renameField.text = targetTab ? targetTab.customTitle : ""
        onOpened: {
            renameField.forceActiveFocus();
            renameField.selectAll();
        }

        onAccepted: {
            if (targetTab && root.sessionModel.indexOfTab(targetTab) >= 0)
                targetTab.customTitle = renameField.text;
        }

        onClosed: {
            targetTab = null;
            renameLoader.restoreInvoker();
        }
    }

    component ChooserDelegate: Controls.ItemDelegate {
        id: chooserDelegate

        required property bool choosingLinks
        required property int index
        required property var modelData

        width: ListView.view.width
        text: modelData.label
        Accessible.description: chooserDelegate.choosingLinks ? (modelData.url?.toString() ?? "") : bell.description
        highlighted: ListView.isCurrentItem
        Accessible.selected: highlighted

        contentItem: RowLayout {
            spacing: Kirigami.Units.smallSpacing
            BellIndicator {
                id: bell
                objectName: "searchTabBell"
                pending: !chooserDelegate.choosingLinks && (chooserDelegate.modelData.tab?.bellPending ?? false)
                selected: chooserDelegate.highlighted || chooserDelegate.down
            }
            KirigamiDelegates.TitleSubtitle {
                Layout.fillWidth: true
                title: chooserDelegate.text
                subtitle: chooserDelegate.choosingLinks ? (chooserDelegate.modelData.url?.toString() ?? "") : ""
                selected: chooserDelegate.highlighted || chooserDelegate.down
                font: chooserDelegate.font
                textFormat: Text.PlainText
            }
            TabOptionsButton {
                row: chooserDelegate
                tab: chooserDelegate.choosingLinks ? null : (chooserDelegate.modelData.tab ?? null)
                onRequested: (target, anchor) => tabMenuLoader.fromDialog(target, anchor, chooserLoader.dialog)
            }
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
        property var pendingSetting: null
        readonly property bool macroContext: !!root.currentSession && !root.currentSession.privatePane && !root.currentSession.alternateScreen
        parent: Controls.Overlay.overlay
        height: Math.min(Kirigami.Units.gridUnit * 24, parent.height - topMargin - bottomMargin)
        searchFieldPlaceholderText: KI18n.i18nc("@info:placeholder", "Find an action, setting or shortcut… (Alt+P: pin)")
        emptyText: KI18n.i18nc("@info", "No matching actions.")
        model: root.rankPalette(entries.filter(entry => (!entry.macroName || picker.macroContext)
            && (!entry.control || picker.text.trim().length > 0)), text)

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
                } else {
                    pendingAction = entry.action;
                    pendingSetting = entry.control ? entry : null;
                }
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
            const setting = pendingSetting;
            pendingSetting = null;
            pendingAction = null; pendingMacro = null;
            entries = [];
            const source = actionPickerLoader.sourceSession;
            actionPickerLoader.restoreInvoker();
            // Recheck the actual action after the modal shortcut guard is released.
            Qt.callLater(() => {
                if (!macro && !action) return;
                if (!source || root.currentSession !== source || !root.terminalActionsEnabled || (macro
                    ? !runMacrosAction.enabled || root.sessionModel.currentPaneId() !== macro.pane : !action.enabled)) {
                    const blocker = source && source === root.currentSession && root.terminalActionsEnabled
                        ? root.actionUnavailableReason(macro ? runMacrosAction : action) : "";
                    root.showPassiveNotification(blocker || KI18n.i18nc("@info", "The action or pane changed. Open Find an Action and choose again."));
                    return;
                }
                if (macro && root.terminalActionsEnabled && runMacrosAction.enabled && root.sessionModel.currentPaneId() === macro.pane) {
                    const current = root.sessionModel.macroRecipes().find(row => row.name === macro.name && row.revision === macro.revision);
                    if (!current) {
                        root.showPassiveNotification(KI18n.i18nc("@info","Runbook changed; reopen the action palette to review it."));
                        return;
                    }
                    if (!(draftDialog.load()).openNamedExecution(macro.name,macro.revision))
                        root.showPassiveNotification(KI18n.i18nc("@info","Close the current runbook checkpoint before opening a different named recipe."));
                } else if (action && action.enabled && root.terminalActionsEnabled) {
                    if (setting) {
                        root.settingsTarget = setting.control;
                        root.openSettings(setting.page);
                        return;
                    }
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
        property bool bellsOnly: false
        property var entries: []
        parent: Controls.Overlay.overlay
        height: Math.min(Kirigami.Units.gridUnit * (bellsOnly ? 34 : 22), parent.height - topMargin - bottomMargin)
        searchFieldPlaceholderText: bellsOnly ? KI18n.i18nc("@info:placeholder", "Filter terminals with pending bells…")
                                             : KI18n.i18nc("@info:placeholder", "Find a pane across windows by title, host or directory…")
        emptyText: bellsOnly ? KI18n.i18nc("@info", "No matching terminals with pending bells.") : KI18n.i18nc("@info", "No matching panes.")
        onAboutToShow: entries = root.windowManager.panePickerEntries(root.sessionModel)
        Connections {
            target: root.windowManager
            enabled: picker.visible
            function onPanePickerChanged(): void {
                picker.entries = root.windowManager.panePickerEntries(root.sessionModel);
            }
        }
        model: entries.filter(entry => (!bellsOnly || entry.session?.bellPending) && text.toLocaleLowerCase().trim().split(/\s+/).every(word =>
            (entry.label + " " + entry.context).toLocaleLowerCase().includes(word)))

        function choose(entry): void {
            const paneId = entry.id;
            close();
            if (!root.windowManager.focusPickedPane(root.sessionModel, paneId))
                root.showPassiveNotification(KI18n.i18nc("@info", "That pane is no longer available."));
        }

        delegate: Controls.ItemDelegate {
            id: paneResult
            required property var modelData
            width: ListView.view.width
            text: modelData.label
            Accessible.description: [bell.description, modelData.context].filter(text => text.length > 0).join("\n")
            highlighted: ListView.isCurrentItem
            Accessible.selected: highlighted
            contentItem: RowLayout {
                spacing: Kirigami.Units.smallSpacing
                BellIndicator {
                    id: bell
                    objectName: "searchPaneBell"
                    pending: paneResult.modelData.session?.bellPending ?? false
                    selected: paneResult.highlighted || paneResult.down
                }
                KirigamiDelegates.TitleSubtitle {
                    Layout.fillWidth: true
                    title: paneResult.text
                    subtitle: paneResult.modelData.context
                    selected: paneResult.highlighted || paneResult.down
                    textFormat: Text.PlainText
                }
            }
            onClicked: picker.choose(modelData)
        }
        onAccepted: if (currentItem) choose(currentItem.modelData)
        onClosed: {
            entries = [];
            panePickerLoader.restoreInvoker();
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
            onClosed: detailsDialog.restoreInvoker()
            contentItem: Controls.ScrollView {
                implicitHeight: Kirigami.Units.gridUnit * 18
                WorkspaceTextArea {
                    readOnly: true
                    selectByMouse: true
                    wrapMode: TextEdit.Wrap
                    textFormat: TextEdit.PlainText
                    Accessible.name: KI18n.i18nc("@info:accessibility", "Session details")
                    text: {
                        const session = root.currentSession;
                        if (!session)
                            return KI18n.i18nc("@info", "Session closed.");
                        return [
                            KI18n.i18nc("@info", "Title: %1", session.title),
                            KI18n.i18nc("@info", "Preset: %1", session.currentPresetName),
                            KI18n.i18nc("@info", "Local account: %1", session.localUserName + "@" + session.localHostName),
                            KI18n.i18nc("@info", "SSH process: %1", session.hasSshInfo ? session.sshUserName + "@" + session.sshHostName + ":" + session.sshPort : KI18n.i18nc("@info", "Not detected")),
                            KI18n.i18nc("@info", "Reported directory: %1", session.workingDirectory),
                            KI18n.i18nc("@info", "Program: %1", session.launchedProgramName),
                            KI18n.i18nc("@info", "Foreground process: %1", session.foregroundCommandName),
                            KI18n.i18nc("@info", "Local process ID: %1", session.processId),
                            KI18n.i18nc("@info", "Grid: %1 × %2", session.gridSize.width, session.gridSize.height),
                            KI18n.i18nc("@info", "Font: %1, %2 pt (default %3 pt)", root.appSettings.fontFamily,
                                (root.terminal?.effectiveFontPointSize ?? root.appSettings.fontPointSize).toLocaleString(Qt.locale(), 'f', 1),
                                root.appSettings.fontPointSize.toLocaleString(Qt.locale(), 'f', 1)),
                            KI18n.i18nc("@info", "Scrollback limit: %1 lines", session.scrollbackLines),
                            KI18n.i18nc("@info", "Input: %1", session.readOnly ? KI18n.i18nc("@info", "Read-only") : KI18n.i18nc("@info", "Enabled")),
                            KI18n.i18nc("@info", "SSH metadata describes the local client process, not verified remote identity.")
                        ].join("\n");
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

        onClosed: {
            entries = [];
            tabMenuLoader.afterDialog(chooserLoader);
        }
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
