// SPDX-FileCopyrightText: 2026 Eike Hein <hein@kde.org>
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL

pragma ComponentBehavior: Bound

import QtQuick
import QtQml.Models
import QtQuick.Window
import QtQuick.Controls as Controls
import QtQuick.Templates as T
import QtQuick.Layouts
import Qt.labs.platform as Platform
import org.kde.ki18n
import org.kde.coreaddons as KCoreAddons
import org.kde.notification as KNotification
import org.kde.kirigami as Kirigami
import org.kde.kirigami.dialogs as KirigamiDialogs
import org.kde.kirigami.actioncollection as AC
import org.kde.kirigami.delegates as KirigamiDelegates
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
    property string pendingRecovery: ""
    property int quickSelectMatcherRequestSequence: 0
    property var pendingQuickSelectMatcherRequest: null
    readonly property bool terminalActionsEnabled: root.terminal !== null && !root.desktopIntegration.windowBlocked && !elevationDialog.visible && !reviewLoader.showing && !closeLoader.showing && !pasteLoader.showing && !clipboardHistoryLoader.showing && !renameLoader.showing && !tabColorLoader.item?.visible && !chooserLoader.showing && !quickSelectLoader.showing && !quickSelectFileLoader.showing && !quickSelectActionLoader.showing && !quickSelectMultiActionLoader.showing && !quickSelectBufferSaveLoader.showing && !quickSelectBufferLoader.showing && !actionPickerLoader.showing && !panePickerLoader.showing && !detailsDialog.showing && !draftDialog.showing && !sshDialog.showing && !workspacesDialog.showing && !workgroupsDialog.showing && !workgroupReviewPromptLoader.showing && !workgroupClippingsLoader.showing && !paneHistoryDialog.showing && !groupInputDialog.showing && !redactedOutputDialog.showing && !consoleToolsDialog.showing && !recordingDialog.showing && !marksDialog.showing && !localFilesDialog.showing && !outputWatchesDialog.showing && !workflowTransferDialog.showing && !localSystemDialog.showing && !workflowHelpDialog.showing && !gettingStartedDialog.showing && !tabOrganizer.showing && !managedTunnelDialog.showing && !remoteFilesDialog.showing && !commandTimelineDialog.showing && !attentionHistoryDialog.showing && !remoteSystemDialog.showing && !sshAgentDialog.showing && !credentialVaultDialog.showing && !outputWatchAlertDialog.showing && !teamTransferDialog.showing && !projectToolsDialog.showing && !sessionShareDialog.showing && !root.saveDialog?.visible && !layoutErrorLoader.showing && !settingsView.configViewItem
    readonly property bool historyScrollActionsEnabled: root.terminalActionsEnabled && root.currentSession && root.terminal.activeFocus && !root.currentSession.alternateScreen && !root.terminal.keyboardSelectionMode
    readonly property bool tabBarVisible: !root.focusMode && (!root.appSettings.autoHideTabBar || root.sessionModel.count > 1)
    readonly property bool tabsOnLeft: root.appSettings.tabBarPosition === AppSettings.Left
    readonly property string inputBroadcastRecipientSummary: {
        const ids = root.sessionModel.inputBroadcastRecipientIds;
        return root.sessionModel.inputRecipients().filter(record => ids.includes(record.id))
            .map(record => TextFormatting.escapeBidiControls(record.label) + " — "
                + TextFormatting.escapeBidiControls(record.remote ? record.broadcastContext : record.context)
                + " [" + record.id.slice(0, 8) + "]"
                + (record.id === root.sessionModel.currentPaneId() ? KI18n.i18nc("@info", " (source)") : ""))
            .join(", ");
    }
    readonly property bool useLocalMenuBar: root.appSettings.showMenuBar && !Kirigami.Settings.hasPlatformMenuBar && !root.focusMode
    readonly property var quickSelectJoinerOptions: [
        { label: KI18n.i18nc("@item:inlistbox", "Line breaks"), value: "newline" },
        { label: KI18n.i18nc("@item:inlistbox", "Spaces"), value: "space" },
        { label: KI18n.i18nc("@item:inlistbox", "Comma + space"), value: "comma" },
        { label: KI18n.i18nc("@item:inlistbox", "No separator"), value: "empty" },
        { label: KI18n.i18nc("@item:inlistbox", "JSON list"), value: "json" },
        { label: KI18n.i18nc("@item:inlistbox", "Automatic by target type"), value: "auto" },
        { label: KI18n.i18nc("@item:inlistbox", "Use one target…"), value: "index" },
    ]
    readonly property var quickSelectKindOptions: [
        { label: KI18n.i18nc("@item:inlistbox", "All target types"), value: "all" },
        { label: KI18n.i18nc("@item:inlistbox", "URLs and hyperlinks"), value: "url" },
        { label: KI18n.i18nc("@item:inlistbox", "Paths"), value: "path" },
        { label: KI18n.i18nc("@item:inlistbox", "File and line"), value: "path-line" },
        { label: KI18n.i18nc("@item:inlistbox", "IP addresses"), value: "ip" },
        { label: KI18n.i18nc("@item:inlistbox", "Numbers"), value: "number" },
        { label: KI18n.i18nc("@item:inlistbox", "Hashes"), value: "hash" },
        { label: KI18n.i18nc("@item:inlistbox", "Words"), value: "word" },
        { label: KI18n.i18nc("@item:inlistbox", "Custom patterns"), value: "custom" },
    ]
    readonly property var quickSelectTrailingSpaceOptions: [
        { label: KI18n.i18nc("@item:inlistbox", "Automatic for multiple targets"), value: "auto" },
        { label: KI18n.i18nc("@item:inlistbox", "Always add a trailing space"), value: "always" },
        { label: KI18n.i18nc("@item:inlistbox", "Never add a trailing space"), value: "never" },
    ]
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

        function onQuickSelectMatcherFinished(requestId, hints, error): void {
            const pending = root.pendingQuickSelectMatcherRequest;
            if (!pending || pending.id !== requestId) return;
            root.pendingQuickSelectMatcherRequest = null;
            if (pending.session !== root.currentSession || pending.session.privatePane || pending.session.privilegeBoundary) return;
            if (error.length > 0) {
                root.showPassiveNotification(KI18n.i18nc("@info", "Custom Quick Select matcher: %1", error));
            }
            const scriptHints = hints.map(match => Object.assign({}, match, { matcherCommand: pending.command }));
            root.presentQuickSelectHints(pending.includeWords, pending.nativeHints.concat(scriptHints));
        }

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
    readonly property var windowActions: windowActionsLoader.item?.items
    readonly property var presetActions: ({actions: presetActionsLoader.item?.actions ?? []})

    function loadPresetActions(): void
    {
        presetActionsLoader.active = true;
    }

    Loader {
        id: presetActionsLoader
        objectName: "presetActionsLoader"
        active: false

        sourceComponent: Item {
            visible: false
            width: 0
            height: 0

            readonly property list<Kirigami.Action> actions: Array.from({length: presetActions.count}, (_, index) => presetActions.objectAt(index))

            Instantiator {
                id: presetActions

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

        onAboutToShow: {
            root.loadPresetActions();
            root.sessionModel.refreshContainers();
        }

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
        const bar = findBarLoader.item;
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

    function presentQuickSelectHints(includeWords: bool, matches: var): void {
        if (matches.length === 0) {
            root.showPassiveNotification(KI18n.i18nc("@info", "No quick-select targets are visible."));
            return;
        }

        matches.sort((left, right) => left.startRow - right.startRow || left.startColumn - right.startColumn);

        const alphabet = root.appSettings.quickSelectAlphabet;
        const entries = matches.map((match, index) => {
            const hint = root.quickSelectHintWithOffset(index, matches.length, alphabet, root.appSettings.quickSelectHintOffset);
            return Object.assign({}, match, { hint: hint });
        });

        const dialog = quickSelectLoader.load() as QuickSelectDialog;
        dialog.targetSession = root.currentSession;
        dialog.selectedEntries = [];
        dialog.selectedJoiner = "newline";
        dialog.selectedTrailingSpace = "auto";
        dialog.selectedIndex = 1;
        dialog.selectedKind = "all";
        dialog.entries = entries;
        dialog.open();
    }

    function showQuickSelect(includeWords: bool): void {
        const nativeHints = root.terminal.quickSelectHints(includeWords, root.appSettings.quickSelectPatterns);
        const command = root.appSettings.quickSelectMatcher;
        if (command.length === 0) {
            root.presentQuickSelectHints(includeWords, nativeHints);
            return;
        }
        const error = root.appSettings.quickSelectMatcherError(command);
        if (error.length > 0) {
            root.showPassiveNotification(KI18n.i18nc("@info", "Custom Quick Select matcher: %1", error));
            root.presentQuickSelectHints(includeWords, nativeHints);
            return;
        }

        const requestId = ++root.quickSelectMatcherRequestSequence;
        root.pendingQuickSelectMatcherRequest = {
            id: requestId,
            session: root.currentSession,
            includeWords: includeWords,
            nativeHints: nativeHints,
            command: command,
        };
        root.desktopIntegration.startQuickSelectMatcher(root.terminal, root.currentSession, command, requestId);
    }

    function quickSelectHintsMatch(left, right): bool {
        return left && right && left.kind === right.kind && left.text === right.text
            && left.startColumn === right.startColumn && left.startRow === right.startRow
            && left.endColumn === right.endColumn && left.endRow === right.endRow
            && (left.kind !== "custom" || ((left.matcherScript ?? false) === (right.matcherScript ?? false)
                && left.patternIndex === right.patternIndex
                && JSON.stringify(left.captures ?? {}) === JSON.stringify(right.captures ?? {})
                && JSON.stringify(left.metadata ?? {}) === JSON.stringify(right.metadata ?? {})))
            && (left.kind !== "url" || (left.url?.toString() ?? "") === (right.url?.toString() ?? ""));
    }

    function quickSelectCurrentEntry(entry): var {
        if (!root.terminal || !entry) return null;
        if (entry.matcherScript) {
            if (entry.matcherCommand !== root.appSettings.quickSelectMatcher) return null;
            return root.terminal.selectTextHint(entry) ? entry : null;
        }
        const current = root.terminal.quickSelectHints(true, root.appSettings.quickSelectPatterns)
            .find(match => root.quickSelectHintsMatch(match, entry));
        return current && root.terminal.selectTextHint(current) ? current : null;
    }

    function quickSelectEntryIsCurrent(entry): bool {
        return root.quickSelectCurrentEntry(entry) !== null;
    }

    function quickSelectKindMatches(entry: var, kind: string): bool {
        return kind === "all" || entry.kind === kind;
    }

    function quickSelectBatchText(entries: var, joiner: string, selectedIndex: int): string {
        const ordered = [...entries].sort((left, right) => left.startRow - right.startRow || left.startColumn - right.startColumn);
        const values = ordered.map(entry => entry.text);
        if (joiner === "index") return values[selectedIndex - 1] ?? "";
        if (joiner === "json") return JSON.stringify(values);
        if (joiner === "empty") return values.join("");
        if (joiner === "space") return values.join(" ");
        if (joiner === "comma") return values.join(", ");
        if (joiner === "auto") {
            const wordLikeKinds = ["word", "url", "ip", "number", "hash"];
            const useSpaces = ordered.length > 0 && ordered.every(entry => wordLikeKinds.includes(entry.kind));
            return values.join(useSpaces ? " " : "\n");
        }
        return values.join("\n");
    }

    function quickSelectBatchOutputText(entries: var, joiner: string, selectedIndex: int, trailingSpace: string): string {
        const text = root.quickSelectBatchText(entries, joiner, selectedIndex);
        if (text.length === 0) return text;
        if (trailingSpace === "always" || (trailingSpace === "auto" && entries.length > 1)) return text + " ";
        return text;
    }

    function quickSelectBatchActionEntry(entries: var, joiner: string, selectedIndex: int, trailingSpace: string): var {
        if (!entries || entries.length === 0 || entries.length > 64) return null;
        const ordered = [...entries].sort((left, right) => left.startRow - right.startRow || left.startColumn - right.startColumn);
        const captures = {};
        const firstCaptures = ordered[0].captures ?? {};
        for (const name of Object.keys(firstCaptures)) {
            if (!ordered.every(entry => Object.prototype.hasOwnProperty.call(entry.captures ?? {}, name))) continue;
            const captureEntries = ordered.map(entry => ({
                text: entry.captures[name],
                kind: entry.kind,
                startRow: entry.startRow,
                startColumn: entry.startColumn
            }));
            captures[name] = root.quickSelectBatchOutputText(captureEntries, joiner, selectedIndex, trailingSpace);
        }
        const text = root.quickSelectBatchOutputText(ordered, joiner, selectedIndex, trailingSpace);
        if (text.length === 0) return null;
        return {
            text: text,
            captures: captures,
            count: ordered.length
        };
    }

    function quickSelectCurrentBatch(entries, joiner: string, selectedIndex: int, trailingSpace: string, expectedEntry): var {
        if (!entries || entries.length === 0 || entries.length > 64 || !expectedEntry) return null;
        const currentEntries = [];
        for (const entry of entries) {
            const current = root.quickSelectCurrentEntry(entry);
            if (!current) return null;
            currentEntries.push(current);
        }
        const current = root.quickSelectBatchActionEntry(currentEntries, joiner, selectedIndex, trailingSpace);
        if (!current || current.text !== expectedEntry.text
            || (expectedEntry.count !== undefined && current.count !== expectedEntry.count)
            || JSON.stringify(current.captures) !== JSON.stringify(expectedEntry.captures ?? {})) return null;
        return { entries: currentEntries, entry: current };
    }

    function quickSelectActionDefinitionSignature(actions: var): string {
        return JSON.stringify(actions.map(action => [action.name, action.kind, action.configuration]));
    }

    function quickSelectHint(index: int, count: int, alphabet: string): string {
        return root.quickSelectHintWithOffset(index, count, alphabet, 0);
    }

    function quickSelectHintWithOffset(index: int, count: int, alphabet: string, offset: int): string {
        if (index < 0 || index >= count || alphabet.length < 2) return "";
        const base = alphabet.length;
        const firstIndex = Math.max(0, offset);
        let width = 1;
        let capacity = base;
        while (capacity < firstIndex + count) {
            capacity *= base;
            width++;
        }
        const characters = new Array(width);
        let remainder = index + firstIndex;
        for (let position = width - 1; position >= 0; position--) {
            characters[position] = alphabet[remainder % base];
            remainder = Math.floor(remainder / base);
        }
        return characters.join("");
    }

    function quickSelectUppercaseTargetIndex(entries: var, typed: string): int {
        if (typed.length === 0 || typed !== typed.toUpperCase()) return -1;
        if (entries.some(entry => entry.hint === typed)) return -1;

        const matches = entries
            .map((entry, index) => ({ entry, index }))
            .filter(item => item.entry.hint !== item.entry.hint.toUpperCase() && item.entry.hint.toUpperCase() === typed);
        return matches.length === 1 ? matches[0].index : -1;
    }

    function chooseQuickSelectHint(entry, pasteAfterCopy = false): void {
        const dialog = quickSelectLoader.dialog as QuickSelectDialog;
        const targetSession = dialog.targetSession;
        dialog.close();

        if (targetSession !== root.currentSession || !root.quickSelectEntryIsCurrent(entry)) {
            root.showPassiveNotification(KI18n.i18nc("@info", "Terminal output changed. Open Quick Select again."));
            return;
        }

        root.terminal.copy();
        if (pasteAfterCopy) {
            if (targetSession.readOnly) {
                root.showPassiveNotification(KI18n.i18nc("@info", "Selected text copied. The terminal is read-only, so it was not inserted."));
                return;
            }
            root.terminal.requestPaste(entry.text);
            return;
        }
        root.showPassiveNotification(KI18n.i18nc("@info", "Selected text copied to the clipboard."));
    }

    function copyQuickSelectPrimarySelection(entry): void {
        const dialog = quickSelectLoader.dialog as QuickSelectDialog;
        const targetSession = dialog.targetSession;
        dialog.close();

        if (targetSession !== root.currentSession || !root.quickSelectEntryIsCurrent(entry)) {
            root.showPassiveNotification(KI18n.i18nc("@info", "Terminal output changed. Open Quick Select again."));
            return;
        }
        if (!root.terminal.copyTextToPrimarySelection(entry.text)) {
            root.showPassiveNotification(KI18n.i18nc("@info", "Primary selection is unavailable on this desktop or the target exceeds the 1 MiB copy limit."));
            return;
        }
        root.showPassiveNotification(KI18n.i18nc("@info", "Selected text copied to the primary selection."));
    }

    function insertQuickSelectHint(entry): void {
        const dialog = quickSelectLoader.dialog as QuickSelectDialog;
        const targetSession = dialog.targetSession;
        dialog.close();

        if (targetSession !== root.currentSession || !root.quickSelectEntryIsCurrent(entry)) {
            root.showPassiveNotification(KI18n.i18nc("@info", "Terminal output changed. Open Quick Select again."));
            return;
        }

        root.terminal.requestPaste(entry.text);
    }

    function openQuickSelectHint(entry): void {
        const dialog = quickSelectLoader.dialog as QuickSelectDialog;
        const targetSession = dialog.targetSession;
        dialog.close();

        const currentEntry = root.quickSelectCurrentEntry(entry);
        if (targetSession !== root.currentSession || !currentEntry || currentEntry.kind !== "url" || !currentEntry.url) {
            root.showPassiveNotification(KI18n.i18nc("@info", "Terminal output changed. Open Quick Select again."));
            return;
        }

        root.desktopIntegration.openUrl(currentEntry.url);
    }

    function reviewQuickSelectFile(entry): void {
        const quickSelectDialog = quickSelectLoader.dialog as QuickSelectDialog;
        const targetSession = quickSelectDialog.targetSession;
        const currentEntry = root.quickSelectCurrentEntry(entry);
        if (targetSession !== root.currentSession || !currentEntry) {
            quickSelectDialog.close();
            root.showPassiveNotification(KI18n.i18nc("@info", "Terminal output changed. Open Quick Select again."));
            return;
        }

        const review = root.desktopIntegration.reviewQuickSelectFile(targetSession, currentEntry.text);
        if (!review.valid) {
            root.showPassiveNotification(review.error);
            return;
        }

        quickSelectDialog.close();
        const dialog = quickSelectFileLoader.load() as QuickSelectFileDialog;
        dialog.targetSession = targetSession;
        dialog.entry = currentEntry;
        dialog.review = review;
        dialog.open();
    }

    function openQuickSelectFileReview(dialog): void {
        const targetSession = dialog.targetSession;
        const entry = dialog.entry;
        const currentEntry = root.quickSelectCurrentEntry(entry);
        if (targetSession !== root.currentSession || !currentEntry) {
            dialog.close();
            root.showPassiveNotification(KI18n.i18nc("@info", "Terminal output changed. Open Quick Select again."));
            return;
        }

        if (root.desktopIntegration.openQuickSelectFile(targetSession, currentEntry.text, dialog.review.path, dialog.editorPicker.currentValue))
            dialog.accept();
    }

    function reviewQuickSelectAction(entry, actionIndex: int): void {
        const quickSelectDialog = quickSelectLoader.dialog as QuickSelectDialog;
        const targetSession = quickSelectDialog.targetSession;
        const currentEntry = root.quickSelectCurrentEntry(entry);
        if (targetSession !== root.currentSession || !currentEntry) {
            quickSelectDialog.close();
            root.showPassiveNotification(KI18n.i18nc("@info", "Terminal output changed. Open Quick Select again."));
            return;
        }

        const actions = root.appSettings.parseQuickSelectActions(root.appSettings.quickSelectActions);
        if (actionIndex < 0 || actionIndex >= actions.length) {
            const error = root.appSettings.quickSelectActionsError(root.appSettings.quickSelectActions);
            root.showPassiveNotification(error.length > 0 ? error : KI18n.i18nc("@info", "The Quick Select action changed. Choose it again."));
            return;
        }
        const action = actions[actionIndex];
        if (action.kind === "buffer" && (targetSession.privatePane || targetSession.privilegeBoundary)) {
            root.showPassiveNotification(KI18n.i18nc("@info", "Named Quick Select buffers are unavailable in private or privileged panes."));
            return;
        }
        if (action.kind === "handler" && (targetSession.privatePane || targetSession.privilegeBoundary)) {
            root.showPassiveNotification(KI18n.i18nc("@info", "Custom Quick Select handlers are unavailable in private or privileged panes."));
            return;
        }
        const targetUrl = action.kind === "url" ? root.desktopIntegration.quickSelectUrlFromTemplate(action.urlTemplate, currentEntry.text, currentEntry.captures ?? {}) : null;
        const targetCommand = action.kind === "command"
            ? root.desktopIntegration.quickSelectCommandFromTemplate(action.program, action.arguments, currentEntry.text, currentEntry.captures ?? {})
            : action.kind === "handler" ? { program: action.program, arguments: action.arguments,
                                              payload: root.desktopIntegration.quickSelectHandlerPayloadPreview([currentEntry]) } : null;
        if ((action.kind === "url" && (!targetUrl || targetUrl.toString().length === 0))
            || (["command", "handler"].includes(action.kind) && (!targetCommand || !targetCommand.program))
            || (action.kind === "handler" && !targetCommand.payload)
            || (action.kind === "buffer" && !action.bufferName)) {
            const error = root.appSettings.quickSelectActionsError(root.appSettings.quickSelectActions);
            root.showPassiveNotification(error.length > 0 ? error : KI18n.i18nc("@info", "The selected target cannot be used by this action."));
            return;
        }

        quickSelectDialog.close();
        const dialog = quickSelectActionLoader.load() as QuickSelectActionDialog;
        dialog.targetSession = targetSession;
        dialog.entry = currentEntry;
        dialog.actionName = action.name;
        dialog.actionKind = action.kind;
        dialog.actionConfiguration = action.configuration;
        dialog.targetUrl = targetUrl;
        dialog.program = targetCommand?.program ?? "";
        dialog.commandArguments = targetCommand?.arguments ?? [];
        dialog.handlerPayload = action.kind === "handler" ? targetCommand.payload : "";
        dialog.bufferName = action.bufferName ?? "";
        dialog.open();
    }

    function resolveQuickSelectAction(entry, action, matches): var {
        const targetUrl = action.kind === "url"
            ? root.desktopIntegration.quickSelectUrlFromTemplate(action.urlTemplate, entry.text, entry.captures ?? {}) : null;
        const targetCommand = action.kind === "command"
            ? root.desktopIntegration.quickSelectCommandFromTemplate(action.program, action.arguments, entry.text, entry.captures ?? {}) : null;
        const handlerEntries = matches && matches.length > 0 ? matches : [entry];
        const targetHandler = action.kind === "handler"
            ? { program: action.program, arguments: action.arguments,
                payload: root.desktopIntegration.quickSelectHandlerPayloadPreview(handlerEntries) } : null;
        if ((action.kind === "url" && (!targetUrl || targetUrl.toString().length === 0))
            || (action.kind === "command" && (!targetCommand || !targetCommand.program || targetCommand.arguments.length === 0))
            || (action.kind === "handler" && (!targetHandler || !targetHandler.program || !targetHandler.payload)))
            return null;
        return {
            name: action.name,
            kind: action.kind,
            configuration: action.configuration,
            url: targetUrl?.toString() ?? "",
            program: targetCommand?.program ?? targetHandler?.program ?? "",
            arguments: targetCommand?.arguments ?? targetHandler?.arguments ?? [],
            handlerPayload: targetHandler?.payload ?? "",
            bufferName: action.bufferName ?? ""
        };
    }

    function quickSelectActionSummary(action): string {
        if (action.kind === "url")
            return KI18n.i18nc("@label", "Open URL: %1", TextFormatting.escapeBidiControls(action.url));
        if (action.kind === "command")
            return KI18n.i18nc("@label", "Run without a shell: %1", TextFormatting.escapeBidiControls(JSON.stringify([action.program].concat(action.arguments))));
        if (action.kind === "handler")
            return KI18n.i18nc("@label", "Send reviewed target JSON to: %1", TextFormatting.escapeBidiControls(JSON.stringify([action.program].concat(action.arguments))));
        if (action.kind === "primary")
            return KI18n.i18nc("@label", "Copy to primary selection");
        if (action.kind === "clipboard")
            return KI18n.i18nc("@label", "Copy to system clipboard");
        const overwrite = root.desktopIntegration.quickSelectBuffer(action.bufferName).length > 0;
        return overwrite
            ? KI18n.i18nc("@label", "Replace named buffer %1", action.bufferName)
            : KI18n.i18nc("@label", "Save to named buffer %1", action.bufferName);
    }

    function reviewQuickSelectActions(entry): void {
        const quickSelectDialog = quickSelectLoader.dialog as QuickSelectDialog;
        const targetSession = quickSelectDialog.targetSession;
        const currentEntry = root.quickSelectCurrentEntry(entry);
        if (targetSession !== root.currentSession || !currentEntry) {
            quickSelectDialog.close();
            root.showPassiveNotification(KI18n.i18nc("@info", "Terminal output changed. Open Quick Select again."));
            return;
        }

        const actions = root.appSettings.parseQuickSelectActions(root.appSettings.quickSelectActions);
        const parseError = root.appSettings.quickSelectActionsError(root.appSettings.quickSelectActions);
        if (parseError.length > 0) {
            root.showPassiveNotification(parseError);
            return;
        }
        if (actions.length < 2) return;
        const resolvedActions = actions.map(action => root.resolveQuickSelectAction(currentEntry, action, [currentEntry]));
        if (resolvedActions.some(action => action === null)) {
            const error = root.appSettings.quickSelectActionsError(root.appSettings.quickSelectActions);
            root.showPassiveNotification(error.length > 0 ? error : KI18n.i18nc("@info", "At least one configured action cannot use this target."));
            return;
        }

        quickSelectDialog.close();
        const dialog = quickSelectMultiActionLoader.load() as QuickSelectMultiActionDialog;
        dialog.targetSession = targetSession;
        dialog.entry = currentEntry;
        dialog.actionEntries = resolvedActions;
        dialog.actionDefinitionSignature = root.quickSelectActionDefinitionSignature(actions);
        dialog.batchEntries = [];
        dialog.selectedActionNames = [];
        dialog.open();
    }

    function reviewQuickSelectBatchActions(quickSelectDialog): void {
        const targetSession = quickSelectDialog.targetSession;
        const selectedEntries = [...quickSelectDialog.selectedEntries]
            .sort((left, right) => left.startRow - right.startRow || left.startColumn - right.startColumn);
        const expectedEntry = root.quickSelectBatchActionEntry(selectedEntries, quickSelectDialog.selectedJoiner,
                                                               quickSelectDialog.selectedIndex, quickSelectDialog.selectedTrailingSpace);
        const currentBatch = targetSession === root.currentSession
            ? root.quickSelectCurrentBatch(selectedEntries, quickSelectDialog.selectedJoiner, quickSelectDialog.selectedIndex,
                                           quickSelectDialog.selectedTrailingSpace, expectedEntry) : null;
        if (!currentBatch) {
            quickSelectDialog.close();
            root.showPassiveNotification(KI18n.i18nc("@info", "Terminal output or selected targets changed. Open Quick Select again."));
            return;
        }

        const actions = root.appSettings.parseQuickSelectActions(root.appSettings.quickSelectActions);
        const parseError = root.appSettings.quickSelectActionsError(root.appSettings.quickSelectActions);
        if (parseError.length > 0) {
            root.showPassiveNotification(parseError);
            return;
        }
        const entry = currentBatch.entry;
        const resolvedActions = actions.map(action => root.resolveQuickSelectAction(entry, action, currentBatch.entries)).filter(action => action !== null);
        if (resolvedActions.length === 0) {
            root.showPassiveNotification(KI18n.i18nc("@info", "No configured action can use this selected target batch."));
            return;
        }

        quickSelectDialog.close();
        const dialog = quickSelectMultiActionLoader.load() as QuickSelectMultiActionDialog;
        dialog.targetSession = targetSession;
        dialog.entry = entry;
        dialog.actionEntries = resolvedActions;
        dialog.actionDefinitionSignature = root.quickSelectActionDefinitionSignature(actions);
        dialog.batchEntries = currentBatch.entries;
        dialog.batchJoiner = quickSelectDialog.selectedJoiner;
        dialog.batchSelectedIndex = quickSelectDialog.selectedIndex;
        dialog.batchTrailingSpace = quickSelectDialog.selectedTrailingSpace;
        dialog.selectedActionNames = [];
        dialog.open();
    }

    function runQuickSelectActions(dialog): void {
        const targetSession = dialog.targetSession;
        let entry = null;
        if (targetSession === root.currentSession && dialog.batchEntries.length > 0) {
            const currentBatch = root.quickSelectCurrentBatch(dialog.batchEntries, dialog.batchJoiner, dialog.batchSelectedIndex,
                                                              dialog.batchTrailingSpace, dialog.entry);
            if (currentBatch) {
                dialog.batchEntries = currentBatch.entries;
                entry = currentBatch.entry;
            }
        } else if (targetSession === root.currentSession) {
            entry = root.quickSelectCurrentEntry(dialog.entry);
        }
        if (!entry) {
            dialog.reject();
            root.showPassiveNotification(KI18n.i18nc("@info", "Terminal output or selected targets changed. Review the Quick Select actions again."));
            return;
        }
        dialog.entry = entry;

        const selected = dialog.actionEntries.filter(action => dialog.selectedActionNames.includes(action.name));
        const configuredActions = root.appSettings.parseQuickSelectActions(root.appSettings.quickSelectActions);
        const actionSetIsCurrent = dialog.actionDefinitionSignature.length > 0
            ? dialog.actionDefinitionSignature === root.quickSelectActionDefinitionSignature(configuredActions)
            : configuredActions.length === dialog.actionEntries.length
                && configuredActions.every((action, index) => action.name === dialog.actionEntries[index].name
                    && action.kind === dialog.actionEntries[index].kind
                    && action.configuration === dialog.actionEntries[index].configuration);
        if (selected.length === 0 || !actionSetIsCurrent) {
            dialog.reject();
            root.showPassiveNotification(KI18n.i18nc("@info", "The configured Quick Select actions changed. Review them again."));
            return;
        }

        const currentActions = selected.map(reviewed => {
            const configured = configuredActions.find(action => action.name === reviewed.name && action.kind === reviewed.kind
                && action.configuration === reviewed.configuration);
            return configured ? root.resolveQuickSelectAction(entry, configured, dialog.batchEntries.length > 0 ? dialog.batchEntries : [entry]) : null;
        });
        const stillCurrent = currentActions.every((action, index) => action !== null
            && action.url === selected[index].url && action.program === selected[index].program
            && JSON.stringify(action.arguments) === JSON.stringify(selected[index].arguments)
            && action.handlerPayload === selected[index].handlerPayload
            && action.bufferName === selected[index].bufferName);
        if (!stillCurrent || (selected.some(action => ["buffer", "handler"].includes(action.kind))
            && (targetSession.privatePane || targetSession.privilegeBoundary))) {
            dialog.reject();
            root.showPassiveNotification(KI18n.i18nc("@info", "The target context or a configured action changed. Review the Quick Select actions again."));
            return;
        }

        let completed = 0;
        for (const action of selected) {
            let succeeded = true;
            if (action.kind === "url") {
                const targetUrl = root.desktopIntegration.quickSelectUrlFromTemplate(action.configuration, entry.text, entry.captures ?? {});
                root.desktopIntegration.openUrl(targetUrl);
            } else if (action.kind === "command") {
                succeeded = root.desktopIntegration.runQuickSelectCommand(action.program, action.arguments);
            } else if (action.kind === "handler") {
                const matches = dialog.batchEntries.length > 0 ? dialog.batchEntries : [entry];
                succeeded = root.desktopIntegration.runQuickSelectHandler(action.program, action.arguments, matches);
            } else if (action.kind === "primary") {
                succeeded = root.terminal.copyTextToPrimarySelection(entry.text);
            } else if (action.kind === "clipboard") {
                succeeded = root.terminal.copyText(entry.text);
            } else if (action.kind === "buffer") {
                succeeded = root.desktopIntegration.storeQuickSelectBuffer(action.bufferName, entry.text);
            }
            if (!succeeded) {
                dialog.reject();
                root.showPassiveNotification(completed === 0
                    ? KI18n.i18nc("@info", "The selected Quick Select action could not be completed.")
                    : KI18n.i18nc("@info", "An action failed after %1 earlier action(s) completed; those effects remain.", completed));
                return;
            }
            ++completed;
        }

        dialog.accept();
        root.showPassiveNotification(selected.some(action => action.kind === "handler")
            ? KI18n.i18nc("@info", "Started %1 reviewed Quick Select action(s).", completed)
            : KI18n.i18nc("@info", "Completed %1 reviewed Quick Select action(s).", completed));
    }

    function clearQuickSelectBuffersForPrivacy(): void {
        root.desktopIntegration.clearQuickSelectBuffers();
        const bufferDialog = quickSelectBufferLoader.dialog as QuickSelectBufferDialog;
        if (bufferDialog?.visible)
            bufferDialog.reject();
        const actionDialog = quickSelectActionLoader.dialog as QuickSelectActionDialog;
        if (actionDialog?.visible && ["buffer", "handler"].includes(actionDialog.actionKind))
            actionDialog.reject();
        const multiActionDialog = quickSelectMultiActionLoader.dialog as QuickSelectMultiActionDialog;
        if (multiActionDialog?.visible && multiActionDialog.actionEntries.some(action => ["buffer", "handler"].includes(action.kind)))
            multiActionDialog.reject();
        const saveDialog = quickSelectBufferSaveLoader.dialog as QuickSelectBufferSaveDialog;
        if (saveDialog?.visible)
            saveDialog.reject();
    }

    function openQuickSelectAction(dialog): void {
        const targetSession = dialog.targetSession;
        const entry = targetSession === root.currentSession ? root.quickSelectCurrentEntry(dialog.entry) : null;
        if (!entry) {
            dialog.close();
            root.showPassiveNotification(KI18n.i18nc("@info", "Terminal output changed. Review the Quick Select action again."));
            return;
        }
        if (dialog.actionKind === "buffer" && (targetSession.privatePane || targetSession.privilegeBoundary)) {
            dialog.reject();
            root.showPassiveNotification(KI18n.i18nc("@info", "Named Quick Select buffers are unavailable in private or privileged panes."));
            return;
        }
        if (dialog.actionKind === "handler" && (targetSession.privatePane || targetSession.privilegeBoundary)) {
            dialog.reject();
            root.showPassiveNotification(KI18n.i18nc("@info", "Custom Quick Select handlers are unavailable in private or privileged panes."));
            return;
        }

        const actions = root.appSettings.parseQuickSelectActions(root.appSettings.quickSelectActions);
        const configuredAction = actions.find(action => action.name === dialog.actionName && action.kind === dialog.actionKind
            && action.configuration === dialog.actionConfiguration);
        const actionIsCurrent = configuredAction !== undefined;
        const targetUrl = actionIsCurrent && dialog.actionKind === "url"
            ? root.desktopIntegration.quickSelectUrlFromTemplate(dialog.actionConfiguration, entry.text, entry.captures ?? {}) : null;
        const targetCommand = actionIsCurrent && dialog.actionKind === "command"
            ? root.desktopIntegration.quickSelectCommandFromTemplate(configuredAction.program, configuredAction.arguments, entry.text, entry.captures ?? {}) : null;
        const targetHandler = actionIsCurrent && dialog.actionKind === "handler"
            ? { program: configuredAction.program, arguments: configuredAction.arguments,
                payload: root.desktopIntegration.quickSelectHandlerPayloadPreview([entry]) } : null;
        const targetBufferName = actionIsCurrent && dialog.actionKind === "buffer" ? configuredAction.bufferName : "";
        const urlIsCurrent = dialog.actionKind === "url" && targetUrl && targetUrl.toString() === dialog.targetUrl?.toString();
        const commandIsCurrent = dialog.actionKind === "command" && targetCommand && targetCommand.program === dialog.program
            && JSON.stringify(targetCommand.arguments) === JSON.stringify(dialog.commandArguments);
        const handlerIsCurrent = dialog.actionKind === "handler" && targetHandler && targetHandler.program === dialog.program
            && JSON.stringify(targetHandler.arguments) === JSON.stringify(dialog.commandArguments)
            && targetHandler.payload === dialog.handlerPayload;
        const primarySelectionIsCurrent = dialog.actionKind === "primary" && dialog.actionConfiguration === "clipboard:primary";
        const clipboardIsCurrent = dialog.actionKind === "clipboard" && dialog.actionConfiguration === "clipboard:standard";
        const bufferIsCurrent = dialog.actionKind === "buffer" && targetBufferName.length > 0 && targetBufferName === dialog.bufferName;
        if (!urlIsCurrent && !commandIsCurrent && !handlerIsCurrent && !primarySelectionIsCurrent && !clipboardIsCurrent && !bufferIsCurrent) {
            dialog.close();
            root.showPassiveNotification(KI18n.i18nc("@info", "The Quick Select action changed. Review it again before running it."));
            return;
        }

        if (dialog.actionKind === "primary") {
            if (!root.terminal.copyTextToPrimarySelection(entry.text)) {
                root.showPassiveNotification(KI18n.i18nc("@info", "Primary selection is unavailable on this desktop or the target exceeds 1 MiB."));
                return;
            }
            dialog.accept();
            root.showPassiveNotification(KI18n.i18nc("@info", "Selected text copied to the primary selection."));
            return;
        }
        if (dialog.actionKind === "clipboard") {
            if (!root.terminal.copyText(entry.text)) {
                root.showPassiveNotification(KI18n.i18nc("@info", "The selected target is empty or exceeds the 1 MiB copy limit."));
                return;
            }
            dialog.accept();
            root.showPassiveNotification(KI18n.i18nc("@info", "Selected text copied to the clipboard."));
            return;
        }
        if (dialog.actionKind === "buffer") {
            if (!root.desktopIntegration.storeQuickSelectBuffer(targetBufferName, entry.text)) {
                root.showPassiveNotification(KI18n.i18nc("@info", "The named buffer is full or the selected target is too large."));
                return;
            }
            dialog.accept();
            root.showPassiveNotification(KI18n.i18nc("@info", "Selected text saved to buffer %1.", targetBufferName));
            return;
        }
        if (dialog.actionKind === "command") {
            if (!root.desktopIntegration.runQuickSelectCommand(targetCommand.program, targetCommand.arguments)) {
                root.showPassiveNotification(KI18n.i18nc("@info", "The reviewed command could not be started."));
                return;
            }
            dialog.accept();
        } else if (dialog.actionKind === "handler") {
            if (!root.desktopIntegration.runQuickSelectHandler(targetHandler.program, targetHandler.arguments, [entry])) {
                root.showPassiveNotification(KI18n.i18nc("@info", "The reviewed Quick Select handler could not be started with this target."));
                return;
            }
            dialog.accept();
        } else {
            dialog.close();
            root.desktopIntegration.openUrl(targetUrl);
        }
    }

    function copyQuickSelectBatch(dialog): void {
        const targetSession = dialog.targetSession;
        const selected = dialog.selectedEntries;
        const expected = root.quickSelectBatchActionEntry(selected, dialog.selectedJoiner, dialog.selectedIndex, dialog.selectedTrailingSpace);
        const current = targetSession === root.currentSession
            ? root.quickSelectCurrentBatch(selected, dialog.selectedJoiner, dialog.selectedIndex, dialog.selectedTrailingSpace, expected) : null;
        if (!current) {
            root.showPassiveNotification(KI18n.i18nc("@info", "Terminal output changed. Select the targets again."));
            return;
        }

        if (!root.terminal.copyText(current.entry.text)) {
            root.showPassiveNotification(KI18n.i18nc("@info", "The selected targets are empty or exceed the 1 MiB copy limit."));
            return;
        }

        dialog.close();
        root.showPassiveNotification(KI18n.i18nc("@info", "Selected targets copied to the clipboard."));
    }

    function copyQuickSelectBatchToPrimary(dialog): void {
        const targetSession = dialog.targetSession;
        const selected = dialog.selectedEntries;
        const expected = root.quickSelectBatchActionEntry(selected, dialog.selectedJoiner, dialog.selectedIndex, dialog.selectedTrailingSpace);
        const current = targetSession === root.currentSession
            ? root.quickSelectCurrentBatch(selected, dialog.selectedJoiner, dialog.selectedIndex, dialog.selectedTrailingSpace, expected) : null;
        if (!current) {
            root.showPassiveNotification(KI18n.i18nc("@info", "Terminal output changed. Select the targets again."));
            return;
        }
        if (!root.terminal.copyTextToPrimarySelection(current.entry.text)) {
            root.showPassiveNotification(KI18n.i18nc("@info", "Primary selection is unavailable on this desktop or the selection exceeds 1 MiB."));
            return;
        }
        dialog.close();
        root.showPassiveNotification(KI18n.i18nc("@info", "Selected targets copied to the primary selection."));
    }

    function insertQuickSelectBatch(dialog): void {
        const targetSession = dialog.targetSession;
        const selected = dialog.selectedEntries;
        const expected = root.quickSelectBatchActionEntry(selected, dialog.selectedJoiner, dialog.selectedIndex, dialog.selectedTrailingSpace);
        const current = targetSession === root.currentSession && !targetSession?.readOnly
            ? root.quickSelectCurrentBatch(selected, dialog.selectedJoiner, dialog.selectedIndex, dialog.selectedTrailingSpace, expected) : null;
        if (!current) {
            root.showPassiveNotification(KI18n.i18nc("@info", "Terminal output changed or input is disabled. Select the targets again."));
            return;
        }

        const text = current.entry.text;
        if (text.length > 256 * 1024) {
            root.showPassiveNotification(KI18n.i18nc("@info", "The selected targets exceed the 256 KiB insert limit."));
            return;
        }
        root.terminal.requestPaste(text);
        dialog.close();
    }

    function reviewQuickSelectBatchBuffer(dialog): void {
        const targetSession = dialog.targetSession;
        const selected = dialog.selectedEntries;
        const expected = root.quickSelectBatchActionEntry(selected, dialog.selectedJoiner, dialog.selectedIndex, dialog.selectedTrailingSpace);
        const current = targetSession === root.currentSession && !targetSession?.privatePane && !targetSession?.privilegeBoundary
            ? root.quickSelectCurrentBatch(selected, dialog.selectedJoiner, dialog.selectedIndex, dialog.selectedTrailingSpace, expected) : null;
        if (!current) {
            root.showPassiveNotification(KI18n.i18nc("@info", "Terminal output changed or named buffers are unavailable in this pane."));
            return;
        }
        const text = current.entry.text;
        if (text.length === 0 || text.length > 32768) {
            root.showPassiveNotification(KI18n.i18nc("@info", "The joined targets are empty or exceed the 32,768-character named-buffer limit."));
            return;
        }

        dialog.close();
        const saveDialog = quickSelectBufferSaveLoader.load() as QuickSelectBufferSaveDialog;
        saveDialog.targetSession = targetSession;
        saveDialog.selectedEntries = current.entries;
        saveDialog.reviewedText = text;
        saveDialog.reviewedContext = targetSession.contextRevision;
        saveDialog.selectedJoiner = dialog.selectedJoiner;
        saveDialog.selectedIndex = dialog.selectedIndex;
        saveDialog.selectedTrailingSpace = dialog.selectedTrailingSpace;
        saveDialog.bufferName = "";
        saveDialog.open();
    }

    function saveQuickSelectBatchBuffer(dialog): void {
        const targetSession = dialog.targetSession;
        const selected = dialog.selectedEntries;
        const expected = { text: dialog.reviewedText, captures: root.quickSelectBatchActionEntry(selected, dialog.selectedJoiner,
                                                                                                 dialog.selectedIndex, dialog.selectedTrailingSpace)?.captures ?? {} };
        const current = targetSession === root.currentSession
            ? root.quickSelectCurrentBatch(selected, dialog.selectedJoiner, dialog.selectedIndex, dialog.selectedTrailingSpace, expected) : null;
        if (!targetSession || targetSession !== root.currentSession || targetSession.contextRevision !== dialog.reviewedContext
            || targetSession.privatePane || targetSession.privilegeBoundary || !current) {
            dialog.reject();
            root.showPassiveNotification(KI18n.i18nc("@info", "The target context changed. Review the selected targets again."));
            return;
        }
        const bufferName = dialog.bufferName;
        if (!root.desktopIntegration.storeQuickSelectBuffer(bufferName, current.entry.text)) {
            root.showPassiveNotification(KI18n.i18nc("@info", "The buffer name is invalid, the joined text is too large, or the named-buffer capacity is full."));
            return;
        }

        dialog.accept();
        root.showPassiveNotification(KI18n.i18nc("@info", "Selected targets saved to buffer %1.", bufferName));
    }

    property bool clipboardHistoryEnabled: false

    function rememberClipboardHistory(text: string): void {
        if (!clipboardHistoryEnabled || !root.currentSession || root.currentSession.privilegeBoundary || root.currentSession.privatePane || text.length === 0 || text.length > 32768)
            return;

        root.appSettings.rememberClipboardHistory(text);
    }

    function clearClipboardHistory(stopRemembering: bool): void {
        root.appSettings.clearClipboardHistory();
        if (stopRemembering)
            root.clipboardHistoryEnabled = false;
        const dialog = clipboardHistoryLoader.dialog as ClipboardHistoryDialog;
        if (dialog?.visible)
            dialog.reject();
    }

    function showClipboardHistory(): void {
        if (root.currentSession?.privilegeBoundary)
            return;
        if (!root.currentSession || root.currentSession.privatePane) {
            root.clearClipboardHistory(true);
            return;
        }

        const dialog = clipboardHistoryLoader.load() as ClipboardHistoryDialog;
        dialog.targetSession = root.currentSession;
        dialog.reviewedContext = root.currentSession.contextRevision;
        dialog.entries = root.appSettings.clipboardHistory.slice();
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

        if (!targetSession || targetSession !== root.currentSession || targetSession.contextRevision !== dialog.reviewedContext || targetSession.privilegeBoundary || targetSession.privatePane || targetSession?.readOnly) {
            root.showPassiveNotification(KI18n.i18nc("@info", "The target pane changed or cannot accept paste."));
            return;
        }

        root.terminal.requestPaste(text);
    }

    function showQuickSelectBuffers(quickSelectDialog): void {
        const targetSession = quickSelectDialog.targetSession;
        const names = root.desktopIntegration.quickSelectBufferNames;
        if (targetSession !== root.currentSession || targetSession?.privatePane || targetSession?.privilegeBoundary
            || targetSession?.readOnly || names.length === 0) {
            root.showPassiveNotification(KI18n.i18nc("@info", "No named Quick Select buffers can be pasted into this pane."));
            return;
        }

        const dialog = quickSelectBufferLoader.load() as QuickSelectBufferDialog;
        dialog.targetSession = targetSession;
        dialog.reviewedContext = targetSession.contextRevision;
        dialog.entries = names.map(name => ({ name: name }));
        quickSelectDialog.close();
        dialog.open();
    }

    function pasteQuickSelectBuffer(dialog, name: string): void {
        const targetSession = dialog.targetSession;
        const text = root.desktopIntegration.quickSelectBuffer(name);
        if (!targetSession || targetSession !== root.currentSession || targetSession.contextRevision !== dialog.reviewedContext
            || targetSession.privilegeBoundary || targetSession.privatePane || targetSession.readOnly || !targetSession.active || text.length === 0) {
            dialog.reject();
            root.showPassiveNotification(KI18n.i18nc("@info", "The named buffer or terminal context changed. Review the paste again."));
            return;
        }

        dialog.close();
        root.terminal.requestPaste(text);
    }

    // Recency is deliberately per-window and transient. No command or query is recorded.
    property var recentPaletteActions: []

    function actionKeywords(action): string {
        if (action === root.windowActions?.focusModeAction) return KI18n.i18nc("@info:keywords", "focus zen hide chrome titlebar tabs distraction minimal view");
        if (action === root.windowActions?.quickSelectAction || action === root.windowActions?.quickSelectWordsAction) return KI18n.i18nc("@info:keywords", "quick select hint regex custom pattern word path file line URL address IP hash commit copy visible output");
        if (action === root.windowActions?.pasteHistoryAction) return KI18n.i18nc("@info:keywords", "paste history clipboard recent copy paste command local memory disk persistent erase private");
        if (action === root.windowActions?.defaultFontSizeAction || action === root.windowActions?.saveFontSizeAction || action === root.windowActions?.resetZoomAction)
            return KI18n.i18nc("@info:keywords", "appearance terminal text font size points zoom default new windows tabs panes");
        if (action === root.windowActions?.settingsAction) return KI18n.i18nc("@info:keywords", "preferences appearance behavior default window size rows columns grid font");
        if (action === root.windowActions?.elevatedTabAction || action === root.windowActions?.elevatedSplitAction || action === root.windowActions?.protectedEditAction)
            return KI18n.i18nc("@info:keywords", "sudo run0 doas sudoedit root administrator local run as another user")
        if (action === root.windowActions?.commandTimelineAction) return KI18n.i18nc("@info:keywords", "command shell result exit runtime failure timeline OSC history");
        if (action === root.windowActions?.attentionHistoryAction) return KI18n.i18nc("@info:keywords", "attention alerts notifications bell activity silence output watch process exit history");
        if (action === root.windowActions?.saveOutputAction || action === root.windowActions?.saveSelectedOutputAction || action === root.windowActions?.saveRedactedOutputAction || action === root.windowActions?.printSelectionAction) return KI18n.i18nc("@info:keywords", "save export redact sensitive literal output selected text transcript JSONL timestamp");
        if (action === root.windowActions?.recordingsAction) return KI18n.i18nc("@info:keywords", "capture replay transcript playback log");
        if (action === root.windowActions?.paneMarksAction) return KI18n.i18nc("@info:keywords", "bookmark mark note checkpoint exit status success failure");
        if (action === root.windowActions?.outputWatchesAction) return KI18n.i18nc("@info:keywords", "rule automation watch match phrase regex title tab status variable trigger order");
        if (action === root.windowActions?.runMacrosAction) return KI18n.i18nc("@info:keywords", "macro runbook execute command sequence recovery delay retry checkpoint");
        if (action === root.windowActions?.draftAction) return KI18n.i18nc("@info:keywords", "snippet template parameter compose command macro runbook recovery automation");
        if (action === root.windowActions?.workflowTransferAction) return KI18n.i18nc("@info:keywords", "backup share export import commands hosts");
        if (action === root.windowActions?.remoteFilesAction) return KI18n.i18nc("@info:keywords", "remote file manager sftp download upload queue preview");
        if (action === root.windowActions?.localFilesAction) return KI18n.i18nc("@info:keywords", "file manager folder browse preview edit");
        if (action === root.windowActions?.remoteSystemAction) return KI18n.i18nc("@info:keywords", "remote server dashboard SSH CPU load memory disk processes monitoring");
        if (action === root.windowActions?.localSystemAction) return KI18n.i18nc("@info:keywords", "diagnostics resources memory disk process cpu");
        if (action === root.windowActions?.consoleToolsAction) return KI18n.i18nc("@info:keywords", "tmux serial picocom telnet multiplexer");
        if (action === root.windowActions?.managedTunnelAction) return KI18n.i18nc("@info:keywords", "SSH forward reverse socks tunnel port lifecycle");
        if (action === root.windowActions?.sessionShareAction) return KI18n.i18nc("@info:keywords","secure share collaboration invite session viewer SSH");
        if (action === root.windowActions?.projectToolsAction) return KI18n.i18nc("@info:keywords","git worktree IDE project tmux panes cloud AWS Azure Kubernetes extensions");
        if (action === root.windowActions?.teamTransferAction) return KI18n.i18nc("@info:keywords","encrypted sync team shared folder collaboration export import profile");
        if (action === root.windowActions?.credentialVaultAction) return KI18n.i18nc("@info:keywords", "credential vault password keychain secret private paste");
        if (action === root.windowActions?.sshAgentAction) return KI18n.i18nc("@info:keywords", "SSH key agent identity fingerprint password passphrase lock unlock lifetime");
        if (action === root.windowActions?.sshAction) return KI18n.i18nc("@info:keywords", "ssh sftp hosts server mosh tunnel proxy");
        if (action === root.windowActions?.quickTerminalAction) return KI18n.i18nc("@info:keywords", "summon dropdown quick terminal hotkey minimize quake");
        if (action === root.windowActions?.tabOptionsAction) return KI18n.i18nc("@info:keywords", "tab context menu pin rename automatic title colour icon group duplicate layout move window close other tabs");
        if (action === root.windowActions?.tabBarOptionsAction) return KI18n.i18nc("@info:keywords", "tab bar position top bottom left new preset recently closed");
        if (action === root.windowActions?.organizeTabsAction) return KI18n.i18nc("@info:keywords", "pin groups sort reopen closed tabs panes splits");
        if (action === root.windowActions?.workspacesAction) return KI18n.i18nc("@info:keywords", "layout session save restore workspace template");
        if (action === root.windowActions?.previousWorkspaceAction) return KI18n.i18nc("@info:keywords", "workspace switch previous running session group");
        if (action === root.windowActions?.paneHistoryAction) return KI18n.i18nc("@info:keywords", "search all terminal output history panes");
        if (action === root.windowActions?.groupInputAction) return KI18n.i18nc("@info:keywords", "broadcast multi paste synchronized keystrokes pause resume stop selected panes");
        if (action === root.windowActions?.stopInputBroadcastAction) return KI18n.i18nc("@info:keywords", "emergency stop cancel broadcast synchronized keyboard input panes");
        if (action === root.windowActions?.privatePaneAction) return KI18n.i18nc("@info:keywords", "privacy sensitive exclude history automation");
        if (action === root.windowActions?.toggleBackgroundOpacityAction) return KI18n.i18nc("@info:keywords", "transparency opaque background opacity profile appearance toggle");
        if (action === root.windowActions?.gettingStartedAction) return KI18n.i18nc("@info:keywords", "welcome first run tutorial onboarding basics tabs panes keyboard shortcuts");
        if (action === root.windowActions?.workflowHelpAction) return KI18n.i18nc("@info:keywords", "guide documentation tutorial tips how to");
        return "";
    }

    function actionUnavailableReason(action): string {
        if (!action) return "";
        if (action.enabled) return "";
        if (!root.currentSession || !root.currentTab) return KI18n.i18nc("@info:status", "Open a terminal pane first");
        if (action === root.windowActions?.pasteHistoryAction && root.currentSession.privatePane)
            return KI18n.i18nc("@info:status", "Paste history is cleared in a private pane");
        if (action === root.windowActions?.duplicateTabAction && root.currentSession.privatePane)
            return KI18n.i18nc("@info:status", "Cannot duplicate a private pane into a regular tab");
        if (action === paneActions?.duplicate && root.currentSession.privatePane)
            return KI18n.i18nc("@info:status", "Cannot duplicate a private pane into a non-private pane");
        if (action === root.windowActions?.saveFontSizeAction && root.appSettings.fontSizeLocked)
            return KI18n.i18nc("@info", "The default font size is locked by configuration.");
        if (action === root.windowActions?.saveFontSizeAction && !root.appSettings.followsSystemFontSize && root.terminal?.effectiveFontPointSize === root.appSettings.fontPointSize)
            return KI18n.i18nc("@info", "This size is already the default.");
        if ((action === root.windowActions?.closeTabAction || (action === paneActions?.close && root.currentTab.paneCount === 1)) && root.currentTab.pinned)
            return KI18n.i18nc("@info", "Unpin this tab before closing it.");
        if (action === root.windowActions?.moveTabLeftAction || action === root.windowActions?.moveTabRightAction)
            return KI18n.i18nc("@info", "Tabs can only move within their pinned or unpinned group.");
        if (action === root.windowActions?.runMacrosAction && (root.currentSession.privatePane || root.currentSession.alternateScreen))
            return KI18n.i18nc("@info", "Run macros in a non-private pane outside a full-screen program.");
        if (action === root.windowActions?.focusTabBarAction && !root.tabBarVisible)
            return KI18n.i18nc("@info", "Show the tab bar or open another tab first.");
        const tabActionMatch = /^switchToTab([1-9])Action$/.exec(action.objectName);
        if (tabActionMatch && Number(tabActionMatch[1]) > root.sessionModel.count)
            return KI18n.i18nc("@info:status", "Open tab %1 first", tabActionMatch[1]);
        if ((action === root.windowActions?.outputWatchesAction || action === root.windowActions?.paneMarksAction || action === root.windowActions?.commandTimelineAction || action === root.windowActions?.saveRedactedOutputAction) && root.currentSession.privatePane)
            return KI18n.i18nc("@info:status", "Unavailable in a private pane");
        if ((action === root.windowActions?.copyAction || action === root.windowActions?.saveSelectedOutputAction || action === root.windowActions?.printSelectionAction) && !root.terminal?.hasSelection)
            return KI18n.i18nc("@info:status", "Select terminal text first");
        if (action === root.windowActions?.inputBufferAction && root.currentSession.readOnly)
            return KI18n.i18nc("@info:status", "Pane is read-only");
        if (action === root.windowActions?.inputBufferAction && root.currentSession.privatePane)
            return KI18n.i18nc("@info:status", "Input buffering is unavailable in a private pane");
        if ((action === root.windowActions?.pasteAction || action === root.windowActions?.pasteSelectionAction) && root.currentSession.readOnly)
            return KI18n.i18nc("@info:status", "Pane is read-only");
        if (action === root.windowActions?.toggleBackgroundOpacityAction && root.currentSession && !root.currentSession.backgroundTransparencySuppressed)
            return KI18n.i18nc("@info:status", "Background opacity is fully opaque; lower it in Appearance or the selected preset first");
        if ((action === root.windowActions?.pasteAction || action === root.windowActions?.pasteSelectionAction || action === root.windowActions?.activityOnceAction || action === root.windowActions?.silenceOnceAction) && !root.currentSession.active)
            return KI18n.i18nc("@info:status", "Requires a running process");
        if ((action === root.windowActions?.nextTabAction || action === root.windowActions?.previousTabAction || action === root.windowActions?.lastUsedTabAction || action === root.windowActions?.lastUsedTabReverseAction || action === root.windowActions?.detachTabAction) && root.sessionModel.count < 2)
            return KI18n.i18nc("@info:status", "Requires more than one tab");
        if ([root.windowActions?.scrollLineUpAction, root.windowActions?.scrollLineDownAction, root.windowActions?.scrollPageUpAction, root.windowActions?.scrollPageDownAction].includes(action)) {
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
        if (action === root.windowActions?.findNextAction || action === root.windowActions?.findPreviousAction)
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
        if (panePickerLoader.showing && (panePickerLoader.item as PanePicker)?.bellsOnly) return root.windowActions?.focusToolbarAction;
        if (findBarLoader.item?.activeFocus && root.terminalActionsEnabled) return root.windowActions?.selectionModeAction;
        if (localSystemDialog.showing) return root.windowActions?.localSystemAction;
        if (workflowTransferDialog.showing) return root.windowActions?.workflowTransferAction;
        if (outputWatchesDialog.showing) return root.windowActions?.outputWatchesAction;
        if (localFilesDialog.showing) return root.windowActions?.localFilesAction;
        if (marksDialog.showing) return root.windowActions?.paneMarksAction;
        if (recordingDialog.showing) return root.windowActions?.recordingsAction;
        if (groupInputDialog.showing) return root.windowActions?.groupInputAction;
        if (paneHistoryDialog.showing) return root.windowActions?.paneHistoryAction;
        if (workspacesDialog.showing) return root.windowActions?.workspacesAction;
        if (consoleToolsDialog.showing) return root.windowActions?.consoleToolsAction;
        if (commandTimelineDialog.showing) return root.windowActions?.commandTimelineAction;
        if (remoteSystemDialog.showing) return root.windowActions?.remoteSystemAction;
        if (remoteFilesDialog.showing) return root.windowActions?.remoteFilesAction;
        if (sshAgentDialog.showing) return root.windowActions?.sshAgentAction;
        if (credentialVaultDialog.showing) return root.windowActions?.credentialVaultAction;
        if (teamTransferDialog.showing) return root.windowActions?.teamTransferAction;
        if (projectToolsDialog.showing) return root.windowActions?.projectToolsAction;
        if (sessionShareDialog.showing) return root.windowActions?.sessionShareAction;
        if (managedTunnelDialog.showing) return root.windowActions?.managedTunnelAction;
        if (draftDialog.showing) return root.windowActions?.draftAction;
        if (sshDialog.showing) return root.windowActions?.sshAction;
        if (tabOrganizer.showing) return root.windowActions?.organizeTabsAction;
        if (settingsView.configViewItem) return root.windowActions?.settingsAction;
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
            [root.windowActions?.selectionModeAction, KI18n.i18nc("@info", "In keyboard selection mode use the arrows to select, Enter to copy or Escape to cancel. The shell does not receive these keys."), "workspace-tools.md#keyboard-and-accessibility"],
            [root.windowActions?.focusTabBarAction, KI18n.i18nc("@info", "Use Focus Tab Bar and the arrow keys to choose a tab. Shift+F10 opens its options. Escape returns to the terminal. Focus Toolbar reaches preset, alert and menu controls. Press F1 inside a workspace tool for its help."), "workspace-tools.md#tabs-and-quick-terminal"],
            [root.windowActions?.quickTerminalAction, KI18n.i18nc("@info", "On KDE Plasma, F12 summons or hides the dedicated quick terminal while kwiNG is running and its shortcut can be changed in System Settings. Behavior settings choose its display and size and can hide it when focus leaves. To launch kwiNG when closed, or on another desktop, assign kwing --summon through the desktop's global shortcut settings. X11 supports top placement; Wayland placement and activation depend on the compositor."), "workspace-tools.md#tabs-and-quick-terminal"],
            [paneActions?.focusDivider, KI18n.i18nc("@info", "Move keyboard focus from the active terminal to its nearest pane divider. Use the indicated arrow keys to resize the panes; hold Shift for larger steps."), "workspace-tools.md#keyboard-and-accessibility"],
            [paneActions?.duplicate, KI18n.i18nc("@info", "Open a fresh pane with the current profile, working directory and container, then focus it. The running process and its environment are not cloned. Private panes cannot be duplicated into a regular pane."), "workspace-tools.md#workspace-layouts"],
            [root.windowActions?.duplicateTabAction, KI18n.i18nc("@info", "Open a fresh tab using the current launch preset, working-directory context and container. The running process and its modified environment are not cloned. Private panes cannot be duplicated into a regular tab."), "workspace-tools.md#tabs-and-quick-terminal"],
            [root.windowActions?.tabOptionsAction, KI18n.i18nc("@info", "Open the active tab’s menu even when the tab bar is hidden. Search Tabs and Organize Tabs also offer options for each result."), "workspace-tools.md#tabs-and-quick-terminal"],
            [root.windowActions?.tabBarOptionsAction, KI18n.i18nc("@info", "Choose a tab bar position, create a tab or review recently closed layouts, even when the bar is full."), "workspace-tools.md#tabs-and-quick-terminal"],
            [root.windowActions?.renameTabAction, KI18n.i18nc("@info", "Right-click a tab or double-click its label to rename it. Choose Use Automatic Title to follow the current pane’s title. Right-click empty tab bar space for new tabs and recently closed layouts."), "workspace-tools.md#tabs-and-quick-terminal"],
            [root.windowActions?.organizeTabsAction, KI18n.i18nc("@info", "Pin tabs to keep them at the start and protect from closure, collapse groups, or select several tabs to move, group, pin or close. Recently closed local layouts reopen as fresh shells."), "workspace-tools.md#tabs-and-quick-terminal"],
            [root.windowActions?.workspacesAction, KI18n.i18nc("@info", "Save one-window layouts or named sets of multiple windows. Review missing directories and profiles before opening fresh local shells. Customize pane plans or import and export portable single-window layouts."), "workspace-tools.md#workspace-layouts"],
            [root.windowActions?.draftAction, KI18n.i18nc("@info", "Review text before paste or copy. Use {{name}} for a quoted POSIX argument, :int for digits, :secret for a masked field and :raw for explicit raw syntax. For common errors, review a redacted non-private output preview and request an offline diagnostic draft. Use Edit macros to create command, delay, draft, note and clipboard steps. Run macros opens a local execution checkpoint; reviewed command steps run in new terminal tabs and stop at failures or manual review. Use explicit prerequisites to block dependent steps when a prerequisite is skipped. Author optional compensation commands; review and run rollback separately. Find named runbooks in the action palette. Recover uncertain steps only after inspecting their effects. The shell may echo pasted values or store them in history."), "workspace-tools.md#runbooks-and-shortcut-conflicts"],
            [root.windowActions?.commandTimelineAction, KI18n.i18nc("@info", "Use OSC 133 or OSC 633 shell marks from Bash, Zsh, Fish, PowerShell, Nushell, Elvish, tcsh or Xonsh. Move between marked commands, select the latest marked command output, search the timeline, and opt in separately to bounded shell-reported command text or output. Optionally keep up to 200 captured commands with local directories from OSC 7 or Windows Terminal/ConEmu OSC 9;9 reports, remote OSC 7/9;9 or Report Directory URLs when a host is available, and active or regex-reported nested SSH user/host context in the local settings file across restarts. Scope saved commands by local directory, remote directory or SSH identity; remote URLs are inert context. Copy a command or insert it as an unsubmitted draft; preview or copy captured output as text. Track duration and reported exit status, and arm one-shot failure or command-completion alerts. Shell marks are not verified process results."), "workspace-tools.md#output-local-files-and-portability"],
            [root.windowActions?.attentionHistoryAction, KI18n.i18nc("@info", "Review recent terminal bells, activity, silence, output watch matches, process exits, and shell command completion or failure. The per-window history stores event kind and time only, never terminal output, command text or notification bodies. Show an open pane or dismiss individual events."), "workspace-tools.md#attention-history"],
            [root.windowActions?.quickSelectAction, KI18n.i18nc("@info", "Find visible web addresses and terminal hyperlinks, paths, file-and-line locations, IPv4 addresses, standalone numbers, hexadecimal IDs or configured regular-expression matches. A named target capture group selects only that part of a custom match. Filter candidates by target type or text. Select up to 64 targets, join them with line breaks, spaces, comma-space, no separator, JSON or an automatic separator based on target type, or choose one target by its 1-based screen-order position. Choose whether the result gets a trailing space. Copy or insert through the normal paste policy. A full uppercase hint copies and inserts its target through that policy. Open a URL explicitly, or review a local file and editor before jumping to its line. SSH and container paths are not opened as local files."), "workspace-tools.md#output-local-files-and-portability"],
            [root.windowActions?.quickSelectWordsAction, KI18n.i18nc("@info", "Choose visible words or configured regular-expression matches. Filter the list or use keyboard labels; select up to 64 targets for an ordered copy or guarded batch insert, or use one screen-order index from that selection. Hint labels use the configurable alphabet from Appearance settings. Typing a full uppercase hint copies and inserts its exact target through the normal paste policy; partial filters never insert. A batch never sends Enter."), "workspace-tools.md#output-local-files-and-portability"],
            [root.windowActions?.pasteHistoryAction, KI18n.i18nc("@info", "Opt in to remembering explicit copies and accepted pastes from this window. Keep up to 20 bounded entries in memory or optionally on this device across restarts. Persistence is disabled by default and turning it off erases the saved list; private panes clear history."), "workspace-tools.md#output-local-files-and-portability"],
            [root.windowActions?.saveOutputAction, KI18n.i18nc("@info", "Save complete retained text or choose structured JSON Lines with an export-time timestamp and ordered text chunks. Select text and use Save Selected Text As to export only that reviewed selection. Times are export times, not historical command times. Use Print Selected Text for a native print review of the non-private selection."), "workspace-tools.md#output-local-files-and-portability"],
            [root.windowActions?.recordingsAction, KI18n.i18nc("@info", "Explicitly start recording incoming output only. Pause or stop at any time. Review styled graphical playback or accessible text in a standalone viewer with adjustable speed and no attached PTY. Separately start a timestamped log to preserve UTC receipt times and new incoming bytes for JSON Lines export. Select up to eight segments for bounded rotation and export the listed consecutive saved segments together. Output may contain secrets, so recordings stay local."), "workspace-tools.md#output-local-files-and-portability"],
            [root.windowActions?.paneMarksAction, KI18n.i18nc("@info", "Mark the selected text's starting row or the viewport's top row, name it and add a note. Positions can expire. A process-exit watch retains the pane on a matching result; it is not a per-command watch."), "workspace-tools.md#output-local-files-and-portability"],
            [root.windowActions?.outputWatchesAction, KI18n.i18nc("@info", "Watch bounded output matches and session events, including shell commands, OSC and DCS/APC/PM/SOS strings, directory changes, foreground jobs, idle, bells, notifications and progress. Long-running command watches can filter by command name; command-finished/failed events can filter success, failure, unknown status or an exact exit code. Rules can post notifications or user-authored in-window alerts, request native window attention without activating the window, buffer typed input per pane and send the exact bytes when buffering stops, ring the bell, set title/status/tab color, add marks or variables, highlight or restyle matched text, create hyperlinks, annotate output, open the credential vault for a private reviewed paste, capture output, or prepare text for explicit review before insertion without Enter; start one local session coprocess that can return bytes through normal pane input safeguards, with silent mode diverting incoming output from the visible terminal; set program marks, command failure/completion alerts, activity/silence monitors, read-only input, idle-sleep inhibition while a foreground job is busy, or whether text watches inspect alternate-screen apps. Event watches remain active when alternate-screen text watches are off. Set Profile Setting uses a searchable, category-labeled picker for program marks, command alerts, activity/silence monitoring, read-only input, desktop idle inhibition during foreground jobs, alternate-screen text-watch inspection, metadata-only command-timeline tracking, separate command-text/output capture, and terminal checkbox overrides for scrollbar visibility/auto-hide, visual bell, cursor blink, bold font and bright bold colors, Sixel rightward scrolling, multiline-paste confirmation, copy-on-select, link-click modifiers, alternate-mouse-scroll, application-title, mouse-reporting and separate mouse-wheel, click/drag and alternate-screen-only permissions, application-controlled bracketed-paste framing for approved clipboard pastes, plus terminal clipboard-write permissions. Alternate scroll follows the application mode by default; turning off application title changes suppresses subsequent terminal title messages while manual kwiNG titles remain separate. Mouse reporting follows app-requested modes unless disabled per pane. Separate settings control wheel and click/drag delivery, and an optional alternate-screen restriction suppresses mouse reports outside full-screen apps. Turning alternate mouse scroll off suppresses its wheel-to-arrow conversion while preserving other scroll and mouse-reporting behavior. Turning that setting off suppresses framing but keeps paste sanitization, multiline confirmation, read-only and target checks. Capture changes apply at shell command boundaries; turning capture off erases unfinished active command data, and captured text or output can contain secrets. Idle inhibition is released when the job ends, the setting turns off, the pane becomes private, or the session ends; desktops without the freedesktop idle-inhibit service ignore the request. The setting never changes saved application preferences. It also overrides all seven desktop-notification categories and focused-pane delivery per session, falling back to saved application policy until set. The alert queue holds eight pending messages and reports overflow; live-pane alerts close on privacy or pane removal, while session-ended alerts remain one-shot. Review captures before exporting a local snapshot. Move rules to set priority and stop lower-priority actions. Recipes store definitions only; private mode and session exit clear runtime watch data."), "workspace-tools.md#output-local-files-and-portability"],
            [root.windowActions?.sessionShareAction, KI18n.i18nc("@info","Share the current graphical viewport with up to eight separately invited peers. For remote guests, first establish an authenticated SSH forward. Retained history is opt-in. Independently grant draft suggestions, revoke guests or pause the stream; resume only after reviewing the viewport. No remote keyboard control."), "workspace-tools.md#secure-session-sharing"],
            [root.windowActions?.projectToolsAction, KI18n.i18nc("@info","Discover Git worktrees, project issues, tmux, Screen and Zellij sessions. In tmux Control Workspace, review the live layout and explicitly enable direct input for one pane; copy mode has separate controls. Choose the exact provider account, resource or container for cloud sessions and logs. Review signed sandboxed extensions and their one-time proposed actions. Native and web console availability depends on installed providers."), "workspace-tools.md#projects-consoles-and-extensions"],
            [root.windowActions?.teamTransferAction, KI18n.i18nc("@info","Review and encrypt presets, layouts, snippets and hosts for sharing. Synchronize eligible launch profiles continuously across devices through a folder or your HTTPS relay account; recover missing profiles and review conflicting edits. Remember credentials only through the native keychain. Local credentials, environment and profile deletion do not propagate."), "workspace-tools.md#continuous-encrypted-profile-synchronization"],
            [root.windowActions?.credentialVaultAction, KI18n.i18nc("@info", "Store a credential in the system keychain, or retrieve it for a reviewed private pane. No clipboard or plaintext fallback."), "workspace-tools.md#native-credentials-and-team-workflows"],
            [root.windowActions?.sshAgentAction, KI18n.i18nc("@info", "Inspect the existing SSH agent's public fingerprints, then explicitly add/remove a key or lock/unlock the shared agent in a private terminal. kwiNG does not store passphrases or key material."), "workspace-tools.md#native-credentials-and-team-workflows"],
            [root.windowActions?.managedTunnelAction, KI18n.i18nc("@info", "Manage a window-owned local, SOCKS or reverse SSH tunnel. Requires a trusted host and noninteractive authentication. Explicit start/stop, diagnostics and forwarding status; no shell command or persistent secret."), "workspace-tools.md#managed-tunnel-reconnection"],
            [root.windowActions?.sshAction, KI18n.i18nc("@info", "Choose a destination, terminal, SFTP, Mosh or local tunnel. The installed client owns authentication and verification. Discovered configuration aliases do not prove a server's identity."), "workspace-tools.md#connection-and-console-providers"],
            [root.windowActions?.consoleToolsAction, KI18n.i18nc("@info", "Discover tmux sessions or enter a name. Configure recognized serial devices on Linux, macOS or Windows with the installed client, or explicitly opt in to unencrypted Telnet. Install missing providers separately."), "workspace-tools.md#connection-and-console-providers"],
            [root.windowActions?.remoteFilesAction, KI18n.i18nc("@info", "Browse explicit SFTP hosts, preview and review UTF-8 text edits, and plan file or directory transfers. Pause or retry interrupted files with verified staging bytes. Unfinished transfers recover when you reconnect to the same endpoint; review them and explicitly start the queue. Final destinations are never silently overwritten."), "workspace-tools.md#integrated-remote-tools"],
            [root.windowActions?.localFilesAction, KI18n.i18nc("@info", "Browse the local machine, preview bounded UTF-8 files, copy paths, and open a new local shell in a folder. The inline editor checks whether the original changed before replacing it."), "workspace-tools.md#output-local-files-and-portability"],
            [root.windowActions?.remoteSystemAction, KI18n.i18nc("@info", "Request fixed read-only Linux memory, filesystem, load and uptime metrics via trusted noninteractive SSH. Optional remote-user process listing and 15-second refresh stop when closed."), "workspace-tools.md#integrated-remote-tools"],
            [root.windowActions?.localSystemAction, KI18n.i18nc("@info", "Read local memory, volume, load and process snapshots. Process details exclude command-line arguments and environments; these are not remote server metrics."), "workspace-tools.md#output-local-files-and-portability"],
            [root.windowActions?.workflowTransferAction, KI18n.i18nc("@info", "Export snippets, SSH bookmarks, serial profiles, watches or runbooks as local JSON. Review and select exact additions or replacements. Import does not run commands or arm rules."), "workspace-tools.md#portable-reviewed-workflows"],
            [root.windowActions?.paneHistoryAction, KI18n.i18nc("@info", "Search full retained history across every open window or one window. Use case, whole word, regex and a marked command range, then preview and open an exact numbered match. Recent mode samples a smaller snapshot. Private and alternate-screen panes are excluded."), "workspace-tools.md#search-and-pane-privacy"],
            [root.windowActions?.groupInputAction, KI18n.i18nc("@info", "Review exact local or SSH recipients for one-shot paste and command submission, or choose all eligible panes in this window, the current tab, or currently visible panes, or choose a named tab group; then review and edit the exact broadcast recipients. SSH requires endpoint and remote-state acknowledgement. Remember confirmed group commands and named recipient sets in this window on request; live broadcast has Pause, Resume, Change Recipients and Stop controls."), "workspace-tools.md#search-and-pane-privacy"],
            [root.windowActions?.stopInputBroadcastAction, KI18n.i18nc("@info", "Immediately stop synchronized keyboard input to every other selected pane. Available while a broadcast is active and bound to Ctrl+Shift+Backspace."), "workspace-tools.md#search-and-pane-privacy"],
            [root.windowActions?.privatePaneAction, KI18n.i18nc("@info", "Private panes are excluded from cross-pane tools, automated capture, saved layouts and crash checkpoints. Enabling privacy also clears marks, output rules, the command timeline and captured output, stops recording and sharing, and leaves shell history, clipboard and saved recordings intact."), "workspace-tools.md#search-and-pane-privacy"],
            [root.windowActions?.toggleBackgroundOpacityAction, KI18n.i18nc("@info", "Temporarily make this pane opaque, then restore its launch preset or application opacity. This does not change saved settings."), "workspace-tools.md#output-local-files-and-portability"],
            [root.windowActions?.defaultFontSizeAction, KI18n.i18nc("@info", "Choose the default font size for windows, tabs and panes in Appearance. Keep the system font family or choose your own. Use System Size follows desktop size changes again."), "workspace-tools.md#font-and-window-size"],
            [root.windowActions?.saveFontSizeAction, KI18n.i18nc("@info", "Save the active pane’s displayed size as the default. Zoom is temporary until you save it. Reset Zoom returns a pane to the saved size."), "workspace-tools.md#font-and-window-size"],
            [root.windowActions?.settingsAction, KI18n.i18nc("@info", "Use appearance, behavior, presets and keyboard settings to tailor the terminal. Search actions and configured shortcuts with Ctrl+Shift+P or Find an Action, and pin frequently used actions with Alt+P or the bookmark button. In Keyboard settings, inspect exact and prefix conflicts or likely terminal shortcuts before saving; external bindings may not be known."), "workspace-tools.md#keyboard-and-accessibility"]
        ];
        const helpDialog = workflowHelpDialog.load();
        helpDialog.guideBase = docsBase;
        helpDialog.initialTopic = root.helpContext === root.windowActions?.projectToolsAction ? helpTopicFor(projectToolsDialog.item)
            : root.helpContext === root.windowActions?.remoteFilesAction ? helpTopicFor(remoteFilesDialog.item)
            : root.helpContext === root.windowActions?.focusToolbarAction ? "bells"
            : root.helpContext === root.windowActions?.credentialVaultAction ? "vault-paste"
            : root.helpContext === root.windowActions?.selectionModeAction ? "review"
            : root.helpContext?.objectName ?? "";
        helpDialog.referenceOnly = !!root.helpContext;
        helpDialog.topics = topics.map(item => ({
            id: item[0].objectName,
            label: item[0] === root.windowActions?.privatePaneAction ? KI18n.i18nc("@action", "Review Privacy…")
                : item[0] === root.windowActions?.quickTerminalAction || item[0] === root.windowActions?.selectionModeAction || item[0] === root.windowActions?.focusTabBarAction || item[0] === paneActions?.focusDivider ? item[0].text : "",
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
            newTab: String(root.windowActions?.newTabAction.shortcut || ""), tabs: String(root.windowActions?.searchTabsAction.shortcut || ""),
            splitRight: String(paneActions?.splitRight.shortcut || ""), splitBelow: String(paneActions?.splitBelow.shortcut || ""),
            palette: String(root.windowActions?.actionPickerAction.shortcut || "")
        };
        tour.open();
    }

    function showActionPicker(): void {
        root.loadPresetActions();
        const dialog = actionPickerLoader.load() as ActionPicker;
        const bindings = root.windowManager.appliedShortcutNames();
        const groups = [
            [KI18n.i18nc("@title:group", "Window and tabs"), [root.windowActions?.newWindowAction, root.windowActions?.quickTerminalAction, root.windowActions?.newTabAction, root.windowActions?.elevatedTabAction, root.windowActions?.elevatedSplitAction, root.windowActions?.protectedEditAction, root.windowActions?.duplicateTabAction, root.windowActions?.closeTabAction, root.windowActions?.focusTabBarAction, root.windowActions?.focusToolbarAction,
                root.windowActions?.renameTabAction, root.windowActions?.tabOptionsAction, root.windowActions?.tabBarOptionsAction, root.windowActions?.organizeTabsAction, root.windowActions?.nextTabAction, root.windowActions?.previousTabAction, root.windowActions?.lastUsedTabAction, root.windowActions?.lastUsedTabReverseAction, root.windowActions?.workspacesAction, root.windowActions?.previousWorkspaceAction, root.windowActions?.moveTabLeftAction,
                root.windowActions?.moveTabRightAction, root.windowActions?.detachTabAction, root.windowActions?.searchTabsAction, root.windowActions?.searchPanesAction, root.windowActions?.fullscreenAction,
                root.windowActions?.autoHideTabBarAction, root.windowActions?.focusModeAction].concat(root.windowActions?.numberedTabActions ?? [])],
            [KI18n.i18nc("@title:group", "Panes"), [paneActions?.splitRight, paneActions?.splitBelow,
                paneActions?.splitAutomatically, paneActions?.duplicate, paneActions?.close, paneActions?.maximize, paneActions?.equalize,
                paneActions?.detach, paneActions?.moveToTab, paneActions?.next, paneActions?.previous,
                paneActions?.nextPeer, paneActions?.previousPeer,
                paneActions?.focusLeft, paneActions?.focusRight, paneActions?.focusUp, paneActions?.focusDown,
                paneActions?.focusDivider, paneActions?.resizeLeft, paneActions?.resizeRight,
                paneActions?.resizeUp, paneActions?.resizeDown]],
            [KI18n.i18nc("@title:group", "Terminal"), [root.windowActions?.copyAction, root.windowActions?.pasteAction, root.windowActions?.pasteSelectionAction, root.windowActions?.pasteHistoryAction,
                root.windowActions?.selectAllAction, root.windowActions?.selectionModeAction, root.windowActions?.readOnlyAction, root.windowActions?.inputBufferAction, root.windowActions?.findAction, root.windowActions?.findNextAction,
                root.windowActions?.findPreviousAction, root.windowActions?.scrollLineUpAction, root.windowActions?.scrollLineDownAction, root.windowActions?.scrollPageUpAction, root.windowActions?.scrollPageDownAction,
                root.windowActions?.zoomInAction, root.windowActions?.zoomOutAction, root.windowActions?.resetZoomAction, root.windowActions?.defaultFontSizeAction, root.windowActions?.saveFontSizeAction,
                root.windowActions?.saveOutputAction, root.windowActions?.saveSelectedOutputAction, root.windowActions?.saveRedactedOutputAction, root.windowActions?.printSelectionAction, root.windowActions?.toggleBackgroundOpacityAction,
                root.windowActions?.clearHistoryAction, root.windowActions?.resetTerminalAction, root.windowActions?.previousPromptAction, root.windowActions?.nextPromptAction,
                root.windowActions?.copyCommandOutputAction, root.windowActions?.selectCommandOutputAction, root.windowActions?.openDirectoryAction, root.windowActions?.openLinkChooserAction, root.windowActions?.quickSelectAction, root.windowActions?.quickSelectWordsAction, root.windowActions?.monitorActivityAction,
                root.windowActions?.monitorSilenceAction, root.windowActions?.sessionDetailsAction, root.windowActions?.draftAction, root.windowActions?.runMacrosAction, root.windowActions?.sshAction, root.windowActions?.sshAgentAction, root.windowActions?.credentialVaultAction, root.windowActions?.managedTunnelAction, root.windowActions?.paneHistoryAction, root.windowActions?.privatePaneAction, root.windowActions?.activityOnceAction, root.windowActions?.silenceOnceAction, root.windowActions?.groupInputAction, root.windowActions?.consoleToolsAction, root.windowActions?.recordingsAction, root.windowActions?.commandTimelineAction, root.windowActions?.attentionHistoryAction, root.windowActions?.paneMarksAction, root.windowActions?.localFilesAction, root.windowActions?.remoteFilesAction, root.windowActions?.outputWatchesAction, root.windowActions?.workflowTransferAction, root.windowActions?.teamTransferAction, root.windowActions?.projectToolsAction, root.windowActions?.sessionShareAction, root.windowActions?.localSystemAction, root.windowActions?.remoteSystemAction]],
            [KI18n.i18nc("@title:group", "Presets"), presetActions.actions],
            [KI18n.i18nc("@title:group", "Application"), [root.windowActions?.settingsAction, root.windowActions?.notificationsAction,
                root.windowActions?.gettingStartedAction, root.windowActions?.workflowHelpAction, root.windowActions?.aboutAction, root.windowActions?.reportBugAction, root.windowActions?.applicationQuitAction]]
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
        if (root.windowActions?.runMacrosAction.enabled) {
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
                action: root.windowActions?.settingsAction ?? null, page: page, control: control, pinId: "",
                label: label, description: KI18n.i18nc("@info", "Settings · %1", pageTitles[page]),
                keywords: keywords, shortcuts: [], available: root.windowActions?.settingsAction.enabled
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
        addSetting("behavior", "autoRecoverWorkspacesSetting", KI18n.i18nc("@action", "Recover workspaces after a crash"), KI18n.i18nc("@info:keywords", "restore reopen windows tabs restart"));
        addSetting("behavior", "restoreLastLayoutOnStartupSetting", KI18n.i18nc("@action", "Restore last saved workspace"), KI18n.i18nc("@info:keywords", "layout startup reopen tabs windows"));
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
            workspace.activeContent.searchVisible = true;
            if (findBarLoader.source.toString().length === 0) {
                findBarLoader.setSource(Qt.resolvedUrl("TerminalSearchBar.qml"), {
                    terminal: Qt.binding(() => root.terminal),
                    visible: Qt.binding(() => root.findVisible),
                    width: Qt.binding(() => findBarLoader.width),
                    text: Qt.binding(() => workspace.activeContent ? workspace.activeContent.searchText : ""),
                    filters: Qt.binding(() => workspace.activeContent?.searchFilters ?? ({})),
                    tabBarAtTop: Qt.binding(() => root.appSettings.tabBarPosition !== AppSettings.Bottom),
                    allowWorkspaceSearch: true
                });
            }
            findBarLoader.active = true;
            const bar = findBarLoader.item;
            if (bar)
                bar.focusSearch();
        }
    }

    function hideFind(): void {
        if (workspace.activeContent)
            workspace.activeContent.searchVisible = false;

        const bar = findBarLoader.item;
        if (bar)
            bar.cancelPendingSearch();
        if (terminal)
            terminal.clearSearch();
        focusTerminal();
    }

    function switchTab(offset: int): void {
        if (root.sessionModel.count > 0) {
            const count = root.sessionModel.count;
            let index = root.sessionModel.currentIndex;
            for (let i = 0; i < count; ++i) {
                index = (index + offset + count) % count;
                if (!sessionTabs.folded[index]) break;
            }
            root.sessionModel.currentIndex = index;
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
            if (root.sessionModel.currentSession?.privatePane) {
                root.clearClipboardHistory(true);
                root.clearQuickSelectBuffersForPrivacy();
            }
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
            const bufferDialog = quickSelectBufferLoader.dialog as QuickSelectBufferDialog;
            if (bufferDialog?.visible && bufferDialog.targetSession !== root.sessionModel.currentSession)
                bufferDialog.reject();
            const multiActionDialog = quickSelectMultiActionLoader.dialog as QuickSelectMultiActionDialog;
            if (multiActionDialog?.visible && multiActionDialog.targetSession !== root.sessionModel.currentSession)
                multiActionDialog.reject();
            const saveDialog = quickSelectBufferSaveLoader.dialog as QuickSelectBufferSaveDialog;
            if (saveDialog?.visible && saveDialog.targetSession !== root.sessionModel.currentSession)
                saveDialog.reject();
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

        function onPrivilegeChanged(): void {
            const pending = pasteLoader.dialog as PasteDialog;
            if (pending?.visible && pending.reviewedContext !== root.currentSession?.contextRevision) {
                pending.reject();
                root.showPassiveNotification(KI18n.i18nc("@info", "Paste canceled because the terminal context changed."));
            }
            const history = clipboardHistoryLoader.dialog as ClipboardHistoryDialog;
            if (history?.visible && history.reviewedContext !== root.currentSession?.contextRevision)
                history.reject();
            const bufferDialog = quickSelectBufferLoader.dialog as QuickSelectBufferDialog;
            if (bufferDialog?.visible && bufferDialog.reviewedContext !== root.currentSession?.contextRevision)
                bufferDialog.reject();
            const actionDialog = quickSelectActionLoader.dialog as QuickSelectActionDialog;
            if (actionDialog?.visible && actionDialog.actionKind === "buffer")
                actionDialog.reject();
            const multiActionDialog = quickSelectMultiActionLoader.dialog as QuickSelectMultiActionDialog;
            if (multiActionDialog?.visible && multiActionDialog.actionEntries.some(action => action.kind === "buffer"))
                multiActionDialog.reject();
            const saveDialog = quickSelectBufferSaveLoader.dialog as QuickSelectBufferSaveDialog;
            if (saveDialog?.visible && saveDialog.reviewedContext !== root.currentSession?.contextRevision)
                saveDialog.reject();
        }

        function onPrivatePaneChanged(): void {
            if (root.currentSession?.privatePane) {
                root.clearClipboardHistory(true);
                root.clearQuickSelectBuffersForPrivacy();
            }
        }
    }

    Connections {
        target: root.terminal

        function onClipboardTextCopied(text: string): void {
            root.rememberClipboardHistory(text);
        }

        function onPasteAccepted(text: string): void {
            if (root.currentSession?.mayRememberPaste())
                root.rememberClipboardHistory(text);
        }
    }

    Connections {
        target: root.appSettings

        function onClipboardHistoryChanged(): void {
            const dialog = clipboardHistoryLoader.dialog as ClipboardHistoryDialog;
            if (dialog?.visible)
                dialog.entries = root.appSettings.clipboardHistory.slice();
        }
    }

    Loader {
        id: windowActionsLoader
        objectName: "windowActionsLoader"
        active: false
    }






    DialogLoader {
        id: tabOrganizer
        source: Qt.resolvedUrl("TabOrganizer.qml")
        initialProperties: ({
            windows: root.windowManager,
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

    function loadWindowActions(): void {
        if (windowActionsLoader.active || windowActionsLoader.item)
            return;

        windowActionsLoader.setSource(Qt.resolvedUrl("WindowActions.qml"), {
            appWindow: root,
            refs: ({
                attentionHistoryDialog: attentionHistoryDialog,
                commandTimelineDialog: commandTimelineDialog,
                consoleToolsDialog: consoleToolsDialog,
                credentialVaultDialog: credentialVaultDialog,
                detailsDialog: detailsDialog,
                draftDialog: draftDialog,
                findBarLoader: findBarLoader,
                gettingStartedDialog: gettingStartedDialog,
                groupInputDialog: groupInputDialog,
                localFilesDialog: localFilesDialog,
                localSystemDialog: localSystemDialog,
                managedTunnelDialog: managedTunnelDialog,
                managedTunnelsComponent: managedTunnelsComponent,
                marksDialog: marksDialog,
                menuButton: menuButton,
                outputWatchesDialog: outputWatchesDialog,
                paneHistoryDialog: paneHistoryDialog,
                presetMenuButton: presetMenuButton,
                projectToolsDialog: projectToolsDialog,
                recordingDialog: recordingDialog,
                redactedOutputDialog: redactedOutputDialog,
                remoteBrowserComponent: remoteBrowserComponent,
                remoteFilesDialog: remoteFilesDialog,
                remoteSystemDialog: remoteSystemDialog,
                sessionShareDialog: sessionShareDialog,
                sessionSharingComponent: sessionSharingComponent,
                sessionTabs: sessionTabs,
                sshAgentDialog: sshAgentDialog,
                sshDialog: sshDialog,
                stripMenuLoader: stripMenuLoader,
                tabMenuLoader: tabMenuLoader,
                teamTransferDialog: teamTransferDialog,
                terminalToolBar: terminalToolBar,
                traditionalMenuLoader: traditionalMenuLoader,
                workflowHelpDialog: workflowHelpDialog,
                workflowTransferDialog: workflowTransferDialog,
                workspacesDialog: workspacesDialog
            })
        });
        windowActionsLoader.active = true;
        paneActionsLoader.active = true;
    }










    Binding {
        target: root.windowActions?.moveTabLeftAction ?? null
        property: "text"
        when: root.tabsOnLeft || sessionTabs.reversed
        value: root.tabsOnLeft ? KI18n.i18nc("@action", "Move Tab Up") : KI18n.i18nc("@action", "Move Tab Right")
    }
    Binding {
        target: root.windowActions?.moveTabRightAction ?? null
        property: "text"
        when: root.tabsOnLeft || sessionTabs.reversed
        value: root.tabsOnLeft ? KI18n.i18nc("@action", "Move Tab Down") : KI18n.i18nc("@action", "Move Tab Left")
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


    DialogLoader {
        id: workflowTransferDialog
        source: Qt.resolvedUrl("WorkflowTransferDialog.qml")
        initialProperties: ({
            parent: Controls.Overlay.overlay,
            sessionModel: root.sessionModel,
        })
        returnFocusOnClose: true
    }


    DialogLoader {
        id: outputWatchesDialog
        source: Qt.resolvedUrl("OutputWatchesDialog.qml")
        initialProperties: ({
            parent: Controls.Overlay.overlay,
            session: root.currentSession,
            sessionModel: root.sessionModel,
            desktopIntegration: root.desktopIntegration,
        })
        beforeOpen: function(loaded) {
            loaded.session = root.currentSession;
            loaded.sessionModel = root.sessionModel;
            loaded.desktopIntegration = root.desktopIntegration;
        }
        returnFocusOnClose: true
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


    DialogLoader {
        id: groupInputDialog
        source: Qt.resolvedUrl("GroupInputDialog.qml")
        initialProperties: ({
            parent: Controls.Overlay.overlay,
            sessionModel: root.sessionModel,
        })
        returnFocusOnClose: true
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
                            workspace.activeContent.searchFilters = ({});
                            root.showFind();
                            root.search(true);
                        }
                    });
                }
            }
        }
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

    DialogLoader {
        id: workgroupsDialog
        source: Qt.resolvedUrl("WorkgroupsDialog.qml")
        initialProperties: ({ parent: Controls.Overlay.overlay, sessionModel: root.sessionModel, terminalPresets: root.terminalPresets })
        returnFocusOnClose: true
    }

    DialogLoader {
        id: workgroupReviewPromptLoader
        source: Qt.resolvedUrl("WorkgroupReviewPromptDialog.qml")
        initialProperties: ({ parent: Controls.Overlay.overlay, sessionModel: root.sessionModel })
        returnFocusOnClose: true
    }

    DialogLoader {
        id: workgroupGitNavigatorLoader
        source: Qt.resolvedUrl("WorkgroupGitNavigatorDialog.qml")
        initialProperties: ({ parent: Controls.Overlay.overlay, sessionModel: root.sessionModel })
        returnFocusOnClose: true
    }

    DialogLoader {
        id: workgroupClippingsLoader
        objectName: "workgroupClippingsDialogLoader"
        source: Qt.resolvedUrl("WorkgroupClippingsDialog.qml")
        initialProperties: ({ parent: Controls.Overlay.overlay, sessionModel: root.sessionModel })
        returnFocusOnClose: true
    }

    Connections {
        target: root.sessionModel
        function onWorkgroupReviewPromptRequested(session, name): void {
            if (!session || root.sessionModel.indexOf(session) < 0 || workgroupReviewPromptLoader.showing) return;
            workgroupReviewPromptLoader.load().openForWorkgroup(session, name);
        }
    }

    Connections {
        target: root.sessionModel
        function onWorkgroupClippingsRequested(session): void {
            if (!session || root.sessionModel.indexOf(session) < 0 || workgroupClippingsLoader.showing) return;
            workgroupClippingsLoader.load().openForSession(session);
        }
    }

    Connections {
        target: root.sessionModel
        function onWorkgroupGitNavigatorRequested(session): void {
            if (!session || root.sessionModel.indexOf(session) < 0 || workgroupGitNavigatorLoader.showing) return;
            workgroupGitNavigatorLoader.load().openForSession(session, "open");
        }
    }

    Connections {
        target: root.sessionModel
        function onWorkgroupGitNavigatorActionRequested(session, action): void {
            if (!session || root.sessionModel.indexOf(session) < 0) return;
            workgroupGitNavigatorLoader.load().openForSession(session, action);
        }
    }

    Instantiator {
        model: root.sessionModel.activePeerShortcuts

        delegate: Shortcut {
            required property var modelData

            sequence: modelData.sequence
            context: Qt.WindowShortcut
            enabled: root.terminalActionsEnabled
                && root.sessionModel.tabForSession(modelData.session) === root.sessionModel.currentTab

            onActivated: {
                const tab = root.sessionModel.tabForSession(modelData.session)
                if (tab && tab === root.sessionModel.currentTab) {
                    tab.setCurrentSession(modelData.session)
                    root.focusTerminal()
                }
            }
            onActivatedAmbiguously: root.showPassiveNotification(
                KI18n.i18nc("@info", "This Workgroup shortcut conflicts with another active shortcut."))
        }
    }

    Instantiator {
        model: root.sessionModel.activeWorkgroupToolbarShortcuts

        delegate: Shortcut {
            required property var modelData

            sequence: modelData.sequence
            context: Qt.WindowShortcut
            enabled: root.terminalActionsEnabled
                && root.sessionModel.tabForSession(modelData.session) === root.sessionModel.currentTab

            onActivated: {
                const tab = root.sessionModel.tabForSession(modelData.session)
                if (tab && tab === root.sessionModel.currentTab)
                    root.sessionModel.requestWorkgroupGitNavigatorAction(modelData.session, modelData.action)
            }
            onActivatedAmbiguously: root.showPassiveNotification(
                KI18n.i18nc("@info", "This Workgroup toolbar shortcut conflicts with another active shortcut."))
        }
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

    DialogLoader {
        id: commandTimelineDialog
        source: Qt.resolvedUrl("CommandTimelineDialog.qml")
        initialProperties: ({
            parent: Controls.Overlay.overlay,
            sessionModel: root.sessionModel,
        })
        returnFocusOnClose: true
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

    DialogLoader {
        id: sshAgentDialog
        source: Qt.resolvedUrl("SshAgentDialog.qml")
        initialProperties: ({
            parent: Controls.Overlay.overlay,
            sessionModel: root.sessionModel,
        })
        returnFocusOnClose: true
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

    DialogLoader {
        id: outputWatchAlertDialog
        objectName: "outputWatchAlertDialogLoader"
        source: Qt.resolvedUrl("OutputWatchAlertDialog.qml")
        initialProperties: ({
            parent: Controls.Overlay.overlay,
            sessionModel: root.sessionModel,
        })
        returnFocusOnClose: true
    }

    Connections {
        target: root.sessionModel
        function onOutputWatchCredentialVaultRequested(session, label): void {
            if (!session || root.sessionModel.indexOf(session) < 0) return;
            root.sessionModel.activateSession(session);
            const vaultDialog = credentialVaultDialog.load();
            if (vaultDialog) vaultDialog.openForWatch(label);
        }
        function onOutputWatchTextSendRequested(session, text): void {
            if (!session || root.sessionModel.indexOf(session) < 0 || session.privatePane || session.readOnly || !session.active || !text) {
                return;
            }
            root.sessionModel.activateSession(session);
            if (root.currentSession === session && root.terminal) {
                root.terminal.requestPaste(text);
            }
        }
        function onOutputWatchAlertRequested(session, title, message): void {
            if (session && root.sessionModel.indexOf(session) < 0) return;
            if (session) root.sessionModel.activateSession(session);
            const alertDialog = outputWatchAlertDialog.load();
            if (alertDialog) alertDialog.openForWatch(session, title, message);
        }
        function onOutputWatchAttentionRequested(): void {
            root.alert(0);
        }
        function onSessionRemoved(session): void {
            outputWatchAlertDialog.dialog?.discardSession(session);
        }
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

        Controls.MenuItem { action: root.windowActions?.newTabAction ?? null }
        Controls.MenuItem { action: root.windowActions?.elevatedTabAction ?? null }
        Controls.MenuItem { action: root.windowActions?.elevatedSplitAction ?? null }
        Controls.MenuItem { action: root.windowActions?.protectedEditAction ?? null }
        NewTabPresetMenu {}
        Controls.MenuItem { action: root.windowActions?.newWindowAction ?? null }
        Controls.MenuItem { action: root.windowActions?.quickTerminalAction ?? null }
        Controls.MenuSeparator {}
        Controls.MenuItem { action: root.windowActions?.workspacesAction ?? null }
        Controls.MenuItem {
            text: KI18n.i18nc("@action:inmenu", "Terminal Workgroups…")
            enabled: root.sessionModel.currentSession && !root.sessionModel.currentSession.privatePane
            onTriggered: (workgroupsDialog.load()).open()
        }
        Controls.MenuItem { action: root.windowActions?.previousWorkspaceAction ?? null }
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
        Controls.MenuItem { action: root.windowActions?.openDirectoryAction ?? null }
        Controls.MenuItem { action: root.windowActions?.localFilesAction ?? null }
        Controls.MenuItem { action: root.windowActions?.saveOutputAction ?? null }
        Controls.MenuItem { action: root.windowActions?.saveSelectedOutputAction ?? null }
        Controls.MenuItem { action: root.windowActions?.saveRedactedOutputAction ?? null }
        Controls.MenuItem { action: root.windowActions?.printSelectionAction ?? null }
        Controls.MenuSeparator {}
        Controls.MenuItem { action: root.windowActions?.closeTabAction ?? null }
    }

    component EditCommands: CommandMenu {
        title: KI18n.i18nc("@title:menu", "Edit")

        Controls.MenuItem { action: root.windowActions?.copyAction ?? null }
        Controls.MenuItem { action: root.windowActions?.pasteAction ?? null }
        Controls.MenuItem { action: root.windowActions?.pasteSelectionAction ?? null }
        Controls.MenuItem { action: root.windowActions?.pasteHistoryAction ?? null }
        Controls.MenuItem { action: root.windowActions?.draftAction ?? null }
        Controls.MenuItem { action: root.windowActions?.runMacrosAction ?? null }
        Controls.MenuSeparator {}
        Controls.MenuItem { action: root.windowActions?.selectAllAction ?? null }
        Controls.MenuItem { action: root.windowActions?.selectCommandOutputAction ?? null }
        Controls.MenuItem { action: root.windowActions?.selectionModeAction ?? null }
        Controls.MenuItem { action: root.windowActions?.readOnlyAction ?? null }
        Controls.MenuItem { action: root.windowActions?.inputBufferAction ?? null }
        Controls.MenuSeparator {}
        Controls.MenuItem { action: root.windowActions?.findAction ?? null }
        Controls.MenuItem { action: root.windowActions?.findNextAction ?? null }
        Controls.MenuItem { action: root.windowActions?.findPreviousAction ?? null }
        Controls.MenuItem { action: root.windowActions?.paneHistoryAction ?? null }
    }

    component ViewCommands: CommandMenu {
        title: KI18n.i18nc("@title:menu", "View")

        Controls.MenuItem { action: root.windowActions?.zoomInAction ?? null }
        Controls.MenuItem { action: root.windowActions?.zoomOutAction ?? null }
        Controls.MenuItem { action: root.windowActions?.resetZoomAction ?? null }
        Controls.MenuItem { action: root.windowActions?.toggleBackgroundOpacityAction ?? null; Accessible.description: enabled ? "" : root.actionUnavailableReason(root.windowActions?.toggleBackgroundOpacityAction) }
        Controls.MenuItem { action: root.windowActions?.defaultFontSizeAction ?? null }
        Controls.MenuItem { action: root.windowActions?.saveFontSizeAction ?? null }
        Controls.MenuSeparator {}
        Controls.MenuItem { action: root.windowActions?.fullscreenAction ?? null }
        Controls.MenuItem { action: root.windowActions?.autoHideTabBarAction ?? null }
        Controls.MenuItem { action: root.windowActions?.focusModeAction ?? null }
        Controls.MenuSeparator {}
        Controls.MenuItem { action: root.windowActions?.sessionDetailsAction ?? null }
        Controls.MenuItem { action: root.windowActions?.localSystemAction ?? null }
    }

    component TabsCommands: CommandMenu {
        title: KI18n.i18nc("@title:menu", "Tabs")

        Controls.MenuItem { action: root.windowActions?.duplicateTabAction ?? null; Accessible.description: enabled ? "" : root.actionUnavailableReason(root.windowActions?.duplicateTabAction) }
        Controls.MenuSeparator {}
        Controls.MenuItem { action: root.windowActions?.renameTabAction ?? null }
        Controls.MenuItem { action: root.windowActions?.tabOptionsAction ?? null }
        Controls.MenuItem { action: root.windowActions?.tabBarOptionsAction ?? null }
        Controls.MenuItem { action: root.windowActions?.organizeTabsAction ?? null }
        Controls.MenuItem { action: root.windowActions?.searchTabsAction ?? null }
        Controls.MenuSeparator {}
        Controls.MenuItem { action: root.windowActions?.nextTabAction ?? null }
        Controls.MenuItem { action: root.windowActions?.previousTabAction ?? null }
        Controls.MenuItem { action: root.windowActions?.lastUsedTabAction ?? null }
        Controls.MenuSeparator {}
        Controls.MenuItem { action: root.windowActions?.moveTabLeftAction ?? null }
        Controls.MenuItem { action: root.windowActions?.moveTabRightAction ?? null }
        Controls.MenuItem { action: root.windowActions?.detachTabAction ?? null }
    }

    component PanesCommands: CommandMenu {
        title: KI18n.i18nc("@title:menu", "Panes")

        Controls.MenuItem { action: paneActions?.splitRight; Accessible.description: enabled ? "" : root.actionUnavailableReason(paneActions?.splitRight) }
        Controls.MenuItem { action: paneActions?.splitBelow; Accessible.description: enabled ? "" : root.actionUnavailableReason(paneActions?.splitBelow) }
        Controls.MenuItem { action: paneActions?.splitAutomatically; Accessible.description: enabled ? "" : root.actionUnavailableReason(paneActions?.splitAutomatically) }
        Controls.MenuItem { action: paneActions?.duplicate; Accessible.description: enabled ? "" : root.actionUnavailableReason(paneActions?.duplicate) }
        Controls.MenuItem { action: paneActions?.nextPeer; Accessible.description: enabled ? "" : root.actionUnavailableReason(paneActions?.nextPeer) }
        Controls.MenuItem { action: paneActions?.previousPeer; Accessible.description: enabled ? "" : root.actionUnavailableReason(paneActions?.previousPeer) }
        Controls.MenuSeparator {}
        Controls.MenuItem { action: root.windowActions?.searchPanesAction ?? null; Accessible.description: enabled ? "" : root.actionUnavailableReason(root.windowActions?.searchPanesAction) }
        Controls.MenuItem { action: paneActions?.maximize; Accessible.description: enabled ? "" : root.actionUnavailableReason(paneActions?.maximize) }
        Controls.MenuItem { action: paneActions?.equalize; Accessible.description: enabled ? "" : root.actionUnavailableReason(paneActions?.equalize) }
        Controls.MenuSeparator {}
        Controls.MenuItem { action: paneActions?.resizeLeft; Accessible.description: enabled ? "" : root.actionUnavailableReason(paneActions?.resizeLeft) }
        Controls.MenuItem { action: paneActions?.resizeRight; Accessible.description: enabled ? "" : root.actionUnavailableReason(paneActions?.resizeRight) }
        Controls.MenuItem { action: paneActions?.resizeUp; Accessible.description: enabled ? "" : root.actionUnavailableReason(paneActions?.resizeUp) }
        Controls.MenuItem { action: paneActions?.resizeDown; Accessible.description: enabled ? "" : root.actionUnavailableReason(paneActions?.resizeDown) }
        Controls.MenuItem { action: paneActions?.focusDivider; Accessible.description: enabled ? "" : root.actionUnavailableReason(paneActions?.focusDivider) }
        Controls.MenuSeparator {}
        Controls.MenuItem { action: root.windowActions?.groupInputAction ?? null; Accessible.description: enabled ? "" : root.actionUnavailableReason(root.windowActions?.groupInputAction) }
        Controls.MenuItem { action: root.windowActions?.stopInputBroadcastAction ?? null; Accessible.description: enabled ? "" : root.actionUnavailableReason(root.windowActions?.stopInputBroadcastAction) }
        Controls.MenuItem { action: root.windowActions?.privatePaneAction ?? null; Accessible.description: enabled ? "" : root.actionUnavailableReason(root.windowActions?.privatePaneAction) }
        Controls.MenuSeparator {}
        Controls.MenuItem { action: paneActions?.moveToTab; Accessible.description: enabled ? "" : root.actionUnavailableReason(paneActions?.moveToTab) }
        Controls.MenuItem { action: paneActions?.detach; Accessible.description: enabled ? "" : root.actionUnavailableReason(paneActions?.detach) }
        Controls.MenuItem { action: paneActions?.close; Accessible.description: enabled ? "" : root.actionUnavailableReason(paneActions?.close) }
    }

    component OutputCommands: CommandMenu {
        title: KI18n.i18nc("@title:menu", "Output")

        Controls.MenuItem { action: root.windowActions?.recordingsAction ?? null }
        Controls.MenuItem { action: root.windowActions?.commandTimelineAction ?? null }
        Controls.MenuItem { action: root.windowActions?.attentionHistoryAction ?? null }
        Controls.MenuItem { action: root.windowActions?.paneMarksAction ?? null }
        Controls.MenuItem { action: root.windowActions?.outputWatchesAction ?? null }
        Controls.MenuSeparator {}
        Controls.MenuItem { action: root.windowActions?.previousPromptAction ?? null }
        Controls.MenuItem { action: root.windowActions?.nextPromptAction ?? null }
        Controls.MenuItem { action: root.windowActions?.copyCommandOutputAction ?? null }
        Controls.MenuItem { action: root.windowActions?.openLinkChooserAction ?? null }
        Controls.MenuItem { action: root.windowActions?.quickSelectAction ?? null }
        Controls.MenuItem { action: root.windowActions?.quickSelectWordsAction ?? null }
        Controls.MenuSeparator {}
        Controls.MenuItem { action: root.windowActions?.monitorActivityAction ?? null }
        Controls.MenuItem { action: root.windowActions?.monitorSilenceAction ?? null }
        Controls.MenuItem { action: root.windowActions?.activityOnceAction ?? null }
        Controls.MenuItem { action: root.windowActions?.silenceOnceAction ?? null }
        Controls.MenuSeparator {}
        Controls.MenuItem { action: root.windowActions?.clearHistoryAction ?? null }
        Controls.MenuItem { action: root.windowActions?.resetTerminalAction ?? null }
    }

    component ToolsCommands: CommandMenu {
        title: KI18n.i18nc("@title:menu", "Tools")

        Controls.MenuItem { action: root.windowActions?.sshAction ?? null }
        Controls.MenuItem { action: root.windowActions?.managedTunnelAction ?? null }
        Controls.MenuItem { action: root.windowActions?.remoteFilesAction ?? null }
        Controls.MenuItem { action: root.windowActions?.remoteSystemAction ?? null }
        Controls.MenuSeparator {}
        Controls.MenuItem { action: root.windowActions?.consoleToolsAction ?? null }
        Controls.MenuItem { action: root.windowActions?.projectToolsAction ?? null }
        Controls.MenuSeparator {}
        Controls.MenuItem { action: root.windowActions?.sessionShareAction ?? null }
        Controls.MenuItem { action: root.windowActions?.teamTransferAction ?? null }
        Controls.MenuItem { action: root.windowActions?.workflowTransferAction ?? null }
    }

    component SettingsCommands: CommandMenu {
        title: KI18n.i18nc("@title:menu", "Settings")

        Controls.MenuItem { action: root.windowActions?.settingsAction ?? null }
        Controls.MenuItem { action: root.windowActions?.notificationsAction ?? null }
        Controls.MenuSeparator {}
        Controls.MenuItem { action: root.windowActions?.sshAgentAction ?? null }
        Controls.MenuItem { action: root.windowActions?.credentialVaultAction ?? null }
    }

    component HelpCommands: CommandMenu {
        title: KI18n.i18nc("@title:menu", "Help")

        Controls.MenuItem { action: root.windowActions?.focusTabBarAction ?? null }
        Controls.MenuItem { action: root.windowActions?.focusToolbarAction ?? null }
        Controls.MenuItem { action: root.windowActions?.gettingStartedAction ?? null }
        Controls.MenuItem { action: root.windowActions?.workflowHelpAction ?? null }
        Controls.MenuItem { action: root.windowActions?.reportBugAction ?? null }
        Controls.MenuItem { action: root.windowActions?.aboutAction ?? null }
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
            Controls.MenuItem { action: root.windowActions?.applicationQuitAction ?? null }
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
            Controls.MenuItem { action: root.windowActions?.actionPickerAction ?? null }
        }
    }

    Loader {
        active: Kirigami.Settings.hasPlatformMenuBar && !root.focusMode

        sourceComponent: Platform.MenuBar {
            window: root

            Platform.Menu {
                title: KI18n.i18nc("@title:menu", "File")
                NativeMenuItem { action: root.windowActions?.newTabAction ?? null }
                NativeMenuItem { action: root.windowActions?.elevatedTabAction ?? null }
                NativeMenuItem { action: root.windowActions?.elevatedSplitAction ?? null }
                NativeMenuItem { action: root.windowActions?.protectedEditAction ?? null }
                Platform.Menu {
                    id: nativePresetsMenu

                    title: KI18n.i18nc("@title:menu", "New Tab with Preset")
                    onAboutToShow: root.loadPresetActions()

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
                NativeMenuItem { action: root.windowActions?.newWindowAction ?? null }
                NativeMenuItem { action: root.windowActions?.quickTerminalAction ?? null }
                Platform.MenuSeparator {}
                NativeMenuItem { action: root.windowActions?.workspacesAction ?? null }
                Platform.MenuItem {
                    text: KI18n.i18nc("@action:inmenu", "Terminal Workgroups…")
                    enabled: root.terminalActionsEnabled && root.sessionModel.currentSession && !root.sessionModel.currentSession.privatePane
                    onTriggered: (workgroupsDialog.load()).open()
                }
                NativeMenuItem { action: root.windowActions?.previousWorkspaceAction ?? null }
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
                NativeMenuItem { action: root.windowActions?.openDirectoryAction ?? null }
                NativeMenuItem { action: root.windowActions?.localFilesAction ?? null }
                NativeMenuItem { action: root.windowActions?.saveOutputAction ?? null }
                NativeMenuItem { action: root.windowActions?.saveSelectedOutputAction ?? null }
                NativeMenuItem { action: root.windowActions?.saveRedactedOutputAction ?? null }
                NativeMenuItem { action: root.windowActions?.printSelectionAction ?? null }
                Platform.MenuSeparator {}
                NativeMenuItem { action: root.windowActions?.closeTabAction ?? null }
                NativeMenuItem { action: root.windowActions?.applicationQuitAction ?? null; role: Platform.MenuItem.QuitRole }
            }

            NativeMenu {
                title: KI18n.i18nc("@title:menu", "Edit")
                actions: [root.windowActions?.copyAction, root.windowActions?.pasteAction, root.windowActions?.pasteSelectionAction, root.windowActions?.pasteHistoryAction, root.windowActions?.draftAction, root.windowActions?.runMacrosAction, root.windowActions?.menuSeparator,
                          root.windowActions?.selectAllAction, root.windowActions?.selectionModeAction, root.windowActions?.readOnlyAction, root.windowActions?.inputBufferAction, root.windowActions?.menuSeparator,
                          root.windowActions?.findAction, root.windowActions?.findNextAction, root.windowActions?.findPreviousAction, root.windowActions?.paneHistoryAction]
            }

            NativeMenu {
                title: KI18n.i18nc("@title:menu", "View")
                actions: [root.windowActions?.zoomInAction, root.windowActions?.zoomOutAction, root.windowActions?.resetZoomAction, root.windowActions?.toggleBackgroundOpacityAction, root.windowActions?.defaultFontSizeAction, root.windowActions?.saveFontSizeAction, root.windowActions?.menuSeparator,
                          root.windowActions?.fullscreenAction, root.windowActions?.autoHideTabBarAction, root.windowActions?.focusModeAction, root.windowActions?.menuSeparator,
                          root.windowActions?.sessionDetailsAction, root.windowActions?.localSystemAction]
            }

            NativeMenu {
                title: KI18n.i18nc("@title:menu", "Tabs")
                actions: [root.windowActions?.duplicateTabAction, root.windowActions?.renameTabAction, root.windowActions?.tabOptionsAction, root.windowActions?.tabBarOptionsAction, root.windowActions?.organizeTabsAction, root.windowActions?.searchTabsAction, root.windowActions?.menuSeparator,
                          root.windowActions?.nextTabAction, root.windowActions?.previousTabAction, root.windowActions?.lastUsedTabAction, root.windowActions?.menuSeparator,
                          root.windowActions?.moveTabLeftAction, root.windowActions?.moveTabRightAction, root.windowActions?.detachTabAction]
            }

            NativeMenu {
                title: KI18n.i18nc("@title:menu", "Panes")
                actions: []

                NativeMenuItem { action: paneActions?.splitRight; Accessible.description: enabled ? "" : root.actionUnavailableReason(paneActions?.splitRight) }
                NativeMenuItem { action: paneActions?.splitBelow; Accessible.description: enabled ? "" : root.actionUnavailableReason(paneActions?.splitBelow) }
                NativeMenuItem { action: paneActions?.splitAutomatically; Accessible.description: enabled ? "" : root.actionUnavailableReason(paneActions?.splitAutomatically) }
                NativeMenuItem { action: paneActions?.duplicate; Accessible.description: enabled ? "" : root.actionUnavailableReason(paneActions?.duplicate) }
                Platform.MenuSeparator {}
                NativeMenuItem { action: root.windowActions?.searchPanesAction ?? null; Accessible.description: enabled ? "" : root.actionUnavailableReason(root.windowActions?.searchPanesAction) }
                NativeMenuItem { action: paneActions?.maximize; Accessible.description: enabled ? "" : root.actionUnavailableReason(paneActions?.maximize) }
                NativeMenuItem { action: paneActions?.equalize; Accessible.description: enabled ? "" : root.actionUnavailableReason(paneActions?.equalize) }
                Platform.MenuSeparator {}
                NativeMenuItem { action: paneActions?.resizeLeft; Accessible.description: enabled ? "" : root.actionUnavailableReason(paneActions?.resizeLeft) }
                NativeMenuItem { action: paneActions?.resizeRight; Accessible.description: enabled ? "" : root.actionUnavailableReason(paneActions?.resizeRight) }
                NativeMenuItem { action: paneActions?.resizeUp; Accessible.description: enabled ? "" : root.actionUnavailableReason(paneActions?.resizeUp) }
                NativeMenuItem { action: paneActions?.resizeDown; Accessible.description: enabled ? "" : root.actionUnavailableReason(paneActions?.resizeDown) }
                NativeMenuItem { action: paneActions?.focusDivider; Accessible.description: enabled ? "" : root.actionUnavailableReason(paneActions?.focusDivider) }
                Platform.MenuSeparator {}
                NativeMenuItem { action: root.windowActions?.groupInputAction ?? null; Accessible.description: enabled ? "" : root.actionUnavailableReason(root.windowActions?.groupInputAction) }
                NativeMenuItem { action: root.windowActions?.stopInputBroadcastAction ?? null; Accessible.description: enabled ? "" : root.actionUnavailableReason(root.windowActions?.stopInputBroadcastAction) }
                NativeMenuItem { action: root.windowActions?.privatePaneAction ?? null; Accessible.description: enabled ? "" : root.actionUnavailableReason(root.windowActions?.privatePaneAction) }
                Platform.MenuSeparator {}
                NativeMenuItem { action: paneActions?.moveToTab; Accessible.description: enabled ? "" : root.actionUnavailableReason(paneActions?.moveToTab) }
                NativeMenuItem { action: paneActions?.detach; Accessible.description: enabled ? "" : root.actionUnavailableReason(paneActions?.detach) }
                NativeMenuItem { action: paneActions?.close; Accessible.description: enabled ? "" : root.actionUnavailableReason(paneActions?.close) }
            }

            NativeMenu {
                title: KI18n.i18nc("@title:menu", "Output")
                actions: [root.windowActions?.recordingsAction, root.windowActions?.commandTimelineAction, root.windowActions?.attentionHistoryAction, root.windowActions?.paneMarksAction, root.windowActions?.outputWatchesAction, root.windowActions?.menuSeparator,
                          root.windowActions?.previousPromptAction, root.windowActions?.nextPromptAction, root.windowActions?.copyCommandOutputAction, root.windowActions?.selectCommandOutputAction, root.windowActions?.openLinkChooserAction, root.windowActions?.quickSelectAction, root.windowActions?.quickSelectWordsAction, root.windowActions?.menuSeparator,
                          root.windowActions?.monitorActivityAction, root.windowActions?.monitorSilenceAction, root.windowActions?.activityOnceAction, root.windowActions?.silenceOnceAction, root.windowActions?.menuSeparator,
                          root.windowActions?.clearHistoryAction, root.windowActions?.resetTerminalAction]
            }

            NativeMenu {
                title: KI18n.i18nc("@title:menu", "Tools")
                actions: [root.windowActions?.sshAction, root.windowActions?.managedTunnelAction, root.windowActions?.remoteFilesAction, root.windowActions?.remoteSystemAction, root.windowActions?.menuSeparator,
                          root.windowActions?.consoleToolsAction, root.windowActions?.projectToolsAction, root.windowActions?.menuSeparator,
                          root.windowActions?.sessionShareAction, root.windowActions?.teamTransferAction, root.windowActions?.workflowTransferAction]
            }

            Platform.Menu {
                title: KI18n.i18nc("@title:menu", "Settings")
                NativeMenuItem { action: root.windowActions?.settingsAction ?? null; role: Platform.MenuItem.PreferencesRole }
                NativeMenuItem { action: root.windowActions?.notificationsAction ?? null }
                Platform.MenuSeparator {}
                NativeMenuItem { action: root.windowActions?.sshAgentAction ?? null }
                NativeMenuItem { action: root.windowActions?.credentialVaultAction ?? null }
            }

            Platform.Menu {
                title: KI18n.i18nc("@title:menu", "Help")
                NativeMenuItem { action: root.windowActions?.actionPickerAction ?? null }
                NativeMenuItem { action: root.windowActions?.focusTabBarAction ?? null }
                NativeMenuItem { action: root.windowActions?.focusToolbarAction ?? null }
                NativeMenuItem { action: root.windowActions?.gettingStartedAction ?? null }
                NativeMenuItem { action: root.windowActions?.workflowHelpAction ?? null }
                NativeMenuItem { action: root.windowActions?.reportBugAction ?? null }
                NativeMenuItem { action: root.windowActions?.aboutAction ?? null; role: Platform.MenuItem.AboutRole }
            }
        }
    }

    Connections {
        target: root.desktopIntegration

        function onWindowBlockedChanged(): void {
            root.focusTerminal();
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

    Loader {
        id: settingsView
        objectName: "settingsView"
        active: false

        property string pendingModule: ""
        readonly property var configViewItem: item?.configViewItem

        function openWindow(defaultModule: string): void {
            pendingModule = defaultModule;
            if (item)
                item.openWindow(defaultModule);
            else {
                if (source.toString().length === 0) {
                    setSource(Qt.resolvedUrl("SettingsViewHost.qml"), {
                        appWindow: root,
                        wallpaperLoader: wallpaperLoader
                    });
                }
                active = true;
            }
        }

        onLoaded: item.openWindow(pendingModule)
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
                        action: root.windowActions?.newTabAction ?? null
                        objectName: "newTabButton"
                        Accessible.name: root.windowActions?.newTabAction?.text ?? KI18n.i18nc("@action:button", "New Tab")

                        // Terminal Alt keys are reserved for explicitly configured shortcuts.
                        Kirigami.MnemonicData.enabled: false
                        display: Controls.AbstractButton.IconOnly
                        icon.width: Kirigami.Units.iconSizes.small
                        icon.height: Kirigami.Units.iconSizes.small
                        Controls.ToolTip.text: root.windowActions?.newTabAction.text + (root.windowActions?.newTabAction.shortcut ? " (" + root.windowActions?.newTabAction.shortcut + ")" : "")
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
                        Controls.ToolTip.text: !root.useLocalMenuBar && root.windowActions?.menuAction.shortcut ? text + " (" + root.windowActions?.menuAction.shortcut + ")" : text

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

                            Controls.MenuItem { action: root.windowActions?.actionPickerAction ?? null }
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
                            Controls.MenuItem { action: root.windowActions?.applicationQuitAction ?? null }
                        }
                    }
                }
            }

            // Use the same tab strip and actions in the toolbar and sidebar.
            TerminalTabs {
                id: sessionTabs
                renameShortcut: String(root.windowActions?.renameTabAction.shortcut || "")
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

                onNewTabRequested: root.windowActions?.newTabAction.trigger()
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
                    Accessible.role: Accessible.Splitter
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

                Loader {
                    id: inputBroadcastStatusLoader
                    objectName: "inputBroadcastStatusLoader"
                    Layout.fillWidth: true
                    visible: root.sessionModel.inputBroadcastActive || root.sessionModel.inputBroadcastStatus.length > 0
                    active: (root.sessionModel.inputBroadcastActive || root.sessionModel.inputBroadcastStatus.length > 0) || item !== null
                    sourceComponent: Kirigami.InlineMessage {
                        objectName: "inputBroadcastStatusMessage"
                        visible: root.sessionModel.inputBroadcastActive || root.sessionModel.inputBroadcastStatus.length > 0
                        type: root.sessionModel.inputBroadcastPaused ? Kirigami.MessageType.Warning
                            : root.sessionModel.inputBroadcastActive ? Kirigami.MessageType.Information : Kirigami.MessageType.Error
                        text: root.sessionModel.inputBroadcastActive
                            ? root.sessionModel.inputBroadcastStatus + " "
                                + KI18n.i18nc("@info", "Recipients: %1", root.inputBroadcastRecipientSummary)
                            : root.sessionModel.inputBroadcastStatus
                        Accessible.role: Accessible.StatusBar
                        Accessible.name: text
                        onTextChanged: if (visible && text.length > 0) Accessible.announce(text, Accessible.Polite)
                        actions: [
                            Kirigami.Action {
                                text: root.sessionModel.inputBroadcastPaused
                                    ? KI18n.i18nc("@action", "Resume")
                                    : KI18n.i18nc("@action", "Pause")
                                visible: root.sessionModel.inputBroadcastActive
                                onTriggered: root.sessionModel.inputBroadcastPaused
                                    ? root.sessionModel.resumeInputBroadcast() : root.sessionModel.pauseInputBroadcast()
                            },
                            Kirigami.Action {
                                text: KI18n.i18nc("@action", "Change Recipients")
                                visible: root.sessionModel.inputBroadcastActive
                                onTriggered: {
                                    root.sessionModel.pauseInputBroadcast();
                                    groupInputDialog.load().open();
                                }
                            },
                            Kirigami.Action {
                                text: KI18n.i18nc("@action", "Stop Broadcast")
                                visible: root.sessionModel.inputBroadcastActive
                                onTriggered: root.sessionModel.stopInputBroadcast()
                            },
                            Kirigami.Action {
                                text: KI18n.i18nc("@action", "Dismiss")
                                visible: !root.sessionModel.inputBroadcastActive
                                onTriggered: root.sessionModel.stopInputBroadcast("")
                            }
                        ]
                    }
                }

                Loader {
                    id: inputBufferStatusLoader
                    objectName: "inputBufferStatusLoader"
                    Layout.fillWidth: true
                    visible: root.currentSession?.inputBuffering ?? false
                    active: (root.currentSession?.inputBuffering ?? false) || item !== null
                    sourceComponent: Kirigami.InlineMessage {
                        objectName: "inputBufferStatusMessage"
                        visible: root.currentSession?.inputBuffering ?? false
                        type: Kirigami.MessageType.Warning
                        text: root.currentSession?.inputBufferOverflowed
                            ? KI18n.i18nc("@info", "Input buffer is full. New input is blocked until you send or discard the buffered bytes.")
                            : KI18n.i18nc("@info", "Input is held for this pane in memory (%1 bytes). Sending releases it exactly as typed.", root.currentSession?.bufferedInputBytes ?? 0)
                        actions: [
                            Kirigami.Action {
                                text: KI18n.i18nc("@action", "Send buffered input")
                                enabled: root.currentSession?.state === TerminalComponents.Session.Running
                                    && !root.currentSession?.readOnly
                                onTriggered: root.currentSession?.setInputBuffering(false)
                            },
                            Kirigami.Action {
                                text: KI18n.i18nc("@action", "Discard")
                                onTriggered: root.currentSession?.discardInputBuffer()
                            }
                        ]
                    }
                }

                Loader {
                    id: recordingStatusLoader
                    objectName: "recordingStatusLoader"
                    Layout.fillWidth: true
                    visible: root.currentSession?.recording ?? false
                    active: (root.currentSession?.recording ?? false) || item !== null
                    sourceComponent: Kirigami.InlineMessage {
                        objectName: "recordingStatusMessage"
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
                }

                Loader {
                    id: sessionSharingStatusLoader
                    objectName: "sessionSharingStatusLoader"
                    Layout.fillWidth: true
                    visible: (root.sessionSharing?.hosting ?? false) || (root.sessionSharing?.joining ?? false)
                    active: ((root.sessionSharing?.hosting ?? false) || (root.sessionSharing?.joining ?? false)) || item !== null
                    sourceComponent: Kirigami.InlineMessage {
                        objectName: "sessionSharingStatusMessage"
                        visible: (root.sessionSharing?.hosting ?? false) || (root.sessionSharing?.joining ?? false)
                        type: Kirigami.MessageType.Warning
                        text: root.sessionSharing?.paused ? KI18n.i18nc("@info","Session sharing paused — no new screen or text is being sent") : root.sessionSharing?.hosting ? KI18n.i18nc("@info", "Session sharing active — terminal graphics and text may be visible to guests") : KI18n.i18nc("@info", "Connected to a shared terminal")
                        actions: [
                            Kirigami.Action { text: KI18n.i18nc("@action", "Review"); onTriggered: sessionShareDialog.load().open() },
                            Kirigami.Action { text: KI18n.i18nc("@action", "Stop"); onTriggered: root.sessionSharing?.stop() }
                        ]
                    }
                }

                Loader {
                    id: recoveryStatusLoader
                    objectName: "recoveryStatusLoader"
                    Layout.fillWidth: true
                    visible: root.pendingRecovery.length > 0
                    active: root.pendingRecovery.length > 0 || item !== null
                    sourceComponent: Kirigami.InlineMessage {
                        objectName: "recoveryStatusMessage"
                        visible: root.pendingRecovery.length > 0
                        text: KI18n.i18nc("@info", "A workspace from an interrupted session is available.")
                        actions: [
                            Kirigami.Action {
                                text: KI18n.i18nc("@action", "Review recovery")
                                onTriggered: {
                                    (workspacesDialog.load()).openRecovery(root.pendingRecovery);
                                    root.pendingRecovery = "";
                                }
                            },
                            Kirigami.Action {
                                text: KI18n.i18nc("@action", "Later")
                                onTriggered: root.pendingRecovery = ""
                            }
                        ]
                    }
                }

                Loader {
                    id: reconnectStatusLoader
                    objectName: "reconnectStatusLoader"
                    Layout.fillWidth: true
                    visible: (root.currentSession?.reconnectStatus.length ?? 0) > 0
                    active: ((root.currentSession?.reconnectStatus.length ?? 0) > 0) || item !== null
                    sourceComponent: Kirigami.InlineMessage {
                        objectName: "reconnectStatusMessage"
                        visible: (root.currentSession?.reconnectStatus.length ?? 0) > 0
                        type: root.currentSession?.canRetryReconnect ? Kirigami.MessageType.Warning : Kirigami.MessageType.Information
                        text: root.currentSession?.reconnectStatus ?? ""
                        actions: [Kirigami.Action {
                            text: KI18n.i18nc("@action", "Retry now")
                            visible: root.currentSession?.canRetryReconnect ?? false
                            onTriggered: root.currentSession?.retryReconnect()
                        }, Kirigami.Action {
                            text: KI18n.i18nc("@action", "Disable reconnect")
                            onTriggered: root.currentSession?.cancelReconnect()
                        }]
                    }
                }

                Loader {
                    id: findBarLoader

                    objectName: "terminalSearchBarLoader"
                    active: false
                    asynchronous: false
                    Layout.fillWidth: true
                }

                Connections {
                    target: findBarLoader.item

                    function onFiltersEdited(options): void {
                        if (workspace.activeContent)
                            workspace.activeContent.searchFilters = options;
                    }

                    function onQueryEdited(query): void {
                        if (workspace.activeContent)
                            workspace.activeContent.searchText = query;
                    }

                    function onWorkspaceSearchRequested(): void {
                        const bar = findBarLoader.item;
                        if (!bar)
                            return;
                        const historyDialog = paneHistoryDialog.load();
                        historyDialog.initialQuery = bar.text;
                        historyDialog.initialFilters = bar.filters;
                        historyDialog.open();
                    }

                    function onCloseRequested(): void {
                        root.hideFind();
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
                onPasteConfirmationRequested: (origin, text, multiline, controlCodes, large) => {
                    const pasteDialog = pasteLoader.load() as PasteDialog;
                    if (pasteDialog.visible || origin !== root.currentSession) return;
                    pasteDialog.targetSession = origin;
                    pasteDialog.reviewedContext = origin.contextRevision;
                    pasteDialog.reviewedMode = origin.pasteContext();
                    pasteDialog.pasteContent = text;
                    pasteDialog.multiline = multiline;
                    pasteDialog.controlCodes = controlCodes;
                    pasteDialog.large = large;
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
                        action: root.windowActions?.copyAction ?? null
                    }

                    Controls.MenuItem {
                        action: root.windowActions?.copyCommandOutputAction ?? null
                    }

                    Controls.MenuItem {
                        action: root.windowActions?.selectCommandOutputAction ?? null
                    }

                    Controls.MenuItem {
                        action: root.windowActions?.pasteAction ?? null
                    }

                    Controls.MenuItem {
                        action: root.windowActions?.selectAllAction ?? null
                    }

                    Controls.MenuSeparator {}

                    Controls.MenuItem {
                        action: root.windowActions?.findAction ?? null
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
                        action: root.windowActions?.openDirectoryAction ?? null
                    }

                    Controls.MenuItem {
                        action: root.windowActions?.tabOptionsAction ?? null
                        visible: !root.tabBarVisible
                        enabled: visible && action.enabled
                        height: visible ? implicitHeight : 0
                    }

                    Controls.MenuItem {
                        action: root.windowActions?.tabBarOptionsAction ?? null
                        visible: !root.tabBarVisible
                        enabled: visible && action.enabled
                        height: visible ? implicitHeight : 0
                    }

                    Controls.MenuSeparator {}

                    Controls.Menu {
                        title: KI18n.i18nc("@title:menu", "Font Size")
                        Controls.MenuItem { action: root.windowActions?.zoomInAction ?? null }
                        Controls.MenuItem { action: root.windowActions?.zoomOutAction ?? null }
                        Controls.MenuItem { action: root.windowActions?.resetZoomAction ?? null }
                        Controls.MenuSeparator {}
                        Controls.MenuItem { action: root.windowActions?.defaultFontSizeAction ?? null }
                        Controls.MenuItem { action: root.windowActions?.saveFontSizeAction ?? null }
                    }

                    Controls.MenuItem {
                        objectName: "contextConfigureAction"
                        action: root.windowActions?.settingsAction ?? null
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

        function loadSourceIfActive(): void {
            if (active && source.toString().length === 0) {
                setSource(Qt.resolvedUrl("TerminalKeyToolBar.qml"), {
                    objectName: "terminalKeyToolBar",
                    y: -1,
                    terminal: Qt.binding(() => root.terminal)
                });
            }
        }

        onActiveChanged: loadSourceIfActive()
        Component.onCompleted: loadSourceIfActive()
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

    function reviewElevation(mode: int): void {
        const preferences = root.sessionModel.elevationSettings();
        elevationDialog.mode = mode;
        elevationDialog.origin = root.currentSession;
        elevationDialog.revision = root.currentSession?.contextRevision ?? "";
        elevationUser.text = "root";
        protectedFile.clear();
        elevationProvider.currentIndex = Math.max(0, elevationProvider.model.indexOf(preferences.provider));
        elevationAccent.checked = preferences.accent;
        elevationDialog.open();
    }

    Controls.Dialog {
        id: elevationDialog
        parent: Controls.Overlay.overlay
        anchors.centerIn: parent
        modal: true
        width: Math.min(parent.width - 24, Kirigami.Units.gridUnit * 31)
        property int mode: 0
        property TerminalSession origin: null
        property string revision
        readonly property bool editing: mode === 2
        readonly property string file: editing ? protectedFile.text : ""
        readonly property var argv: editing && !file.length ? []
            : root.sessionModel.elevationCommand(elevationProvider.currentText, elevationUser.text, file)
        title: editing ? KI18n.i18nc("@title:window", "Edit Protected File")
            : mode === 1 ? KI18n.i18nc("@title:window", "New Elevated Split") : KI18n.i18nc("@title:window", "New Elevated Tab")
        contentItem: ColumnLayout {
            Controls.Label {
                Layout.fillWidth: true
                wrapMode: Text.Wrap
                text: KI18n.i18nc("@info", "Open a private session on this computer. Authentication and access are controlled by the system, even if the current pane is remote.")
            }
            Controls.ComboBox {
                id: elevationProvider
                visible: !elevationDialog.editing
                model: ["auto", "run0", "sudo", "doas"]
                Accessible.name: KI18n.i18nc("@label", "Preferred local elevation provider")
                Layout.fillWidth: true
            }
            Controls.TextField {
                id: elevationUser
                placeholderText: KI18n.i18nc("@label", "Target account")
                Accessible.name: placeholderText
                Layout.fillWidth: true
                maximumLength: 64
            }
            Controls.TextField {
                id: protectedFile
                visible: elevationDialog.editing
                placeholderText: KI18n.i18nc("@label", "Absolute local file path for sudoedit")
                Accessible.name: placeholderText
                Layout.fillWidth: true
                maximumLength: 4096
            }
            Controls.CheckBox {
                id: elevationAccent
                text: KI18n.i18nc("@option:check", "Highlight privilege changes with an accent border")
            }
            Controls.Label {
                Layout.fillWidth: true
                wrapMode: Text.WrapAnywhere
                textFormat: Text.PlainText
                text: elevationDialog.argv.length ? JSON.stringify(elevationDialog.argv)
                    : KI18n.i18nc("@info", "Check the account and path, or choose an installed provider.")
            }
        }
        footer: Controls.DialogButtonBox {
            standardButtons: Controls.DialogButtonBox.Cancel
            Controls.Button {
                text: KI18n.i18nc("@action:button", "Open Locally")
                enabled: elevationDialog.argv.length > 0 && elevationDialog.origin === root.currentSession
                    && elevationDialog.revision === (root.currentSession?.contextRevision ?? "")
                Controls.DialogButtonBox.buttonRole: Controls.DialogButtonBox.AcceptRole
            }
        }
        onOpened: elevationUser.forceActiveFocus()
        onAccepted: {
            if (origin !== root.currentSession || revision !== (root.currentSession?.contextRevision ?? "")
                    || !root.sessionModel.openElevation(elevationProvider.currentText, elevationUser.text, file, mode === 1, elevationAccent.checked, argv))
                root.showPassiveNotification(KI18n.i18nc("@info", "The target or provider changed. Review the local request again."));
        }
        onClosed: {
            protectedFile.clear();
            elevationUser.clear();
            root.focusTerminal();
        }
    }

    component PasteDialog: Kirigami.PromptDialog {
        id: pasteDialog

        objectName: "pasteConfirmation"

        property string reviewedContext
        property string reviewedMode
        property string pasteContent
        property bool multiline: false
        property bool controlCodes: false
        property bool large: false
        property int page: 0
        property bool stripEnding: false
        readonly property string approved: targetSession
            ? targetSession.sanitizedPasteText(stripEnding ? pasteContent.replace(/[\r\n]+$/, "") : pasteContent) : ""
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
        title: KI18n.i18nc("@title:window", "Review Paste")
        footer: PromptDialogFooter {
            id: pasteDialogFooter

            onRejected: pasteDialog.reject()

            action: Kirigami.Action {
                text: KI18n.i18nc("@action:button", "Paste")
                icon.name: "edit-paste"

                enabled: pasteDialog.approved.length > 0 && pasteDialog.targetSession?.contextRevision === pasteDialog.reviewedContext && !!pasteDialog.targetSession && !pasteDialog.targetSession.readOnly
                onTriggered: pasteDialog.accept()
            }

            leadingComponent: Controls.CheckBox {
                objectName: "pasteDoNotAskAgain"
                text: KI18n.i18nc("@option:check", "Do not ask again")
                visible: pasteDialog.multiline && !pasteDialog.controlCodes && !pasteDialog.large
                    && !pasteDialog.targetSession?.privilegeBoundary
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
                text: (pasteDialog.targetSession?.privilegeBoundary ? pasteDialog.targetSession.privilegeLabel + " · " : "")
                        + KI18n.i18nc("@info", "Pasting into “%1” may run commands.", TextFormatting.escapeBidiControls(pasteDialog.targetSession?.title ?? ""))
                    + " " + KI18n.i18ncp("@info", "%1 line.", "%1 lines.", pasteDialog.lineCount)
                maximumLineCount: 3
                elide: Text.ElideMiddle
                wrapMode: Text.WordWrap
            }

            Controls.Label {
                Layout.fillWidth: true
                visible: pasteDialog.controlCodes || pasteDialog.large
                textFormat: Text.PlainText
                text: [pasteDialog.controlCodes ? KI18n.i18nc("@info", "Terminal control characters will be removed before pasting.") : "",
                    pasteDialog.large ? KI18n.i18nc("@info", "This paste is larger than 16 KiB and may take time to process.") : ""]
                    .filter(reason => reason.length > 0).join(" ")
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
            if (!targetSession || !root.terminal || targetSession !== root.terminal.session
                    || targetSession.contextRevision !== reviewedContext || targetSession.pasteContext() !== reviewedMode) {
                root.showPassiveNotification(KI18n.i18nc("@info", "Paste canceled because the terminal context changed."));
            } else {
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
            multiline = false;
            controlCodes = false;
            large = false;
            targetSession = null;
        }

        onRejected: {
            pasteContent = "";
            multiline = false;
            controlCodes = false;
            large = false;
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
        property string reviewedContext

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
                text: KI18n.i18nc("@option:check", "Remember copies and pastes here")
                checked: root.clipboardHistoryEnabled
                onToggled: root.clipboardHistoryEnabled = checked
            }

            Controls.CheckBox {
                objectName: "persistClipboardHistoryCheckBox"
                text: KI18n.i18nc("@option:check", "Keep on this device after restart")
                enabled: !root.appSettings.isPersistClipboardHistoryImmutable
                checked: root.appSettings.persistClipboardHistory
                Accessible.description: KI18n.i18nc("@info:accessibility", "Stores up to 20 copied or pasted values in the local kwiNG settings file. Turning this off removes saved history.")
                onToggled: {
                    root.appSettings.persistClipboardHistory = checked;
                    if (!root.appSettings.saveChanges())
                        root.showPassiveNotification(KI18n.i18nc("@info", "Clipboard history settings could not be saved."));
                }
            }

            Item { Layout.fillWidth: true }

            Controls.Button {
                objectName: "clearClipboardHistoryButton"
                text: KI18n.i18nc("@action:button", "Clear History")
                icon.name: "edit-clear-history"
                enabled: clipboardHistoryDialog.entries.length > 0
                onClicked: {
                    root.appSettings.clearClipboardHistory();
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
            Controls.MenuItem { action: root.windowActions?.newTabAction ?? null }
            NewTabPresetMenu {}
            Controls.MenuItem {
                text: KI18n.i18nc("@action:inmenu", "Recently Closed Tabs and Panes…")
                icon.name: "edit-undo"
                enabled: root.sessionModel.closedTabs.length > 0
                onTriggered: root.organizeTabs(null, "recent")
            }
            Controls.MenuSeparator {}
            Controls.MenuItem { action: root.windowActions?.searchTabsAction ?? null }
            Controls.MenuItem { action: root.windowActions?.organizeTabsAction ?? null }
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
            Controls.MenuItem { action: root.windowActions?.autoHideTabBarAction ?? null }
        }
    }

    Loader {
        id: tabColorLoader
        objectName: "tabColorLoader"
        active: false
        source: Qt.resolvedUrl("TabColorDialog.qml")
        function choose(tab: TerminalTab): void {
            active = true;
            item.targetTab = tab;
            item.selectedColor = tab.tabColor || root.Kirigami.Theme.highlightColor;
            item.open();
        }
    }

    Connections {
        target: tabColorLoader.item

        function onColorChosen(tab: TerminalTab, selectedColor: var): void {
            if (tab && root.sessionModel.indexOfTab(tab) >= 0)
                tab.tabColor = selectedColor.toString();
            root.focusTerminal();
        }

        function onDismissed(): void { root.focusTerminal(); }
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
                    ? !root.windowActions?.runMacrosAction.enabled || root.sessionModel.currentPaneId() !== macro.pane : !action.enabled)) {
                    const blocker = source && source === root.currentSession && root.terminalActionsEnabled
                        ? root.actionUnavailableReason(macro ? root.windowActions?.runMacrosAction : action) : "";
                    root.showPassiveNotification(blocker || KI18n.i18nc("@info", "The action or pane changed. Open Find an Action and choose again."));
                    return;
                }
                if (macro && root.terminalActionsEnabled && root.windowActions?.runMacrosAction.enabled && root.sessionModel.currentPaneId() === macro.pane) {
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
                        const variables = session.outputWatchUserVariables ?? ({ });
                        const variableNames = Object.keys(variables).sort();
                        const variableSummary = variableNames.length > 0
                            ? variableNames.map(name => name + " = " + variables[name]).join("\n")
                            : KI18n.i18nc("@info", "None");
                        return [
                            KI18n.i18nc("@info", "Title: %1", session.title),
                            KI18n.i18nc("@info", "Preset: %1", session.currentPresetName),
                            KI18n.i18nc("@info", "Local account: %1", session.localUserName + "@" + session.localHostName),
                            KI18n.i18nc("@info", "SSH process: %1", session.hasSshInfo ? session.sshUserName + "@" + session.sshHostName + ":" + session.sshPort : KI18n.i18nc("@info", "Not detected")),
                            KI18n.i18nc("@info", "Reported directory: %1", session.workingDirectory),
                            KI18n.i18nc("@info", "Program: %1", session.launchedProgramName),
                            KI18n.i18nc("@info", "Foreground process: %1", session.foregroundCommandName),
                            KI18n.i18nc("@info", "Session variables set by output watches: %1", variableSummary),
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

    DialogLoader {
        id: quickSelectActionLoader
        sourceComponent: QuickSelectActionDialog {}
    }

    DialogLoader {
        id: quickSelectMultiActionLoader
        sourceComponent: QuickSelectMultiActionDialog {}
    }

    DialogLoader {
        id: quickSelectBufferSaveLoader
        sourceComponent: QuickSelectBufferSaveDialog {}
    }

    DialogLoader {
        id: quickSelectBufferLoader
        sourceComponent: QuickSelectBufferDialog {}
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

    component QuickSelectActionDialog: Kirigami.PromptDialog {
        id: quickSelectActionDialog

        objectName: "quickSelectActionReview"
        property var targetSession: null
        property var entry: null
        property string actionName: ""
        property string actionKind: "url"
        property string actionConfiguration: ""
        property var targetUrl: null
        property string program: ""
        property var commandArguments: []
        property string handlerPayload: ""
        property string bufferName: ""

        parent: Controls.Overlay.overlay
        preferredWidth: Kirigami.Units.gridUnit * 34
        closePolicy: Controls.Popup.CloseOnEscape
        title: KI18n.i18nc("@title:window", "Review Quick Select Action")
        footer: PromptDialogFooter {
            onRejected: quickSelectActionDialog.reject()

            action: Kirigami.Action {
                objectName: "runReviewedQuickSelectActionButton"
                text: quickSelectActionDialog.actionKind === "url" ? KI18n.i18nc("@action:button", "Open URL")
                    : quickSelectActionDialog.actionKind === "command" ? KI18n.i18nc("@action:button", "Run Command")
                    : quickSelectActionDialog.actionKind === "handler" ? KI18n.i18nc("@action:button", "Run Handler")
                    : quickSelectActionDialog.actionKind === "primary" ? KI18n.i18nc("@action:button", "Copy to Primary Selection")
                    : quickSelectActionDialog.actionKind === "clipboard" ? KI18n.i18nc("@action:button", "Copy to Clipboard")
                    : KI18n.i18nc("@action:button", "Save Named Buffer")
                icon.name: ["command", "handler"].includes(quickSelectActionDialog.actionKind) ? "system-run"
                    : quickSelectActionDialog.actionKind === "buffer" ? "document-save" : "edit-copy"
                enabled: quickSelectActionDialog.targetSession === root.currentSession && !root.desktopIntegration.windowBlocked
                    && (quickSelectActionDialog.actionKind === "url" ? !!quickSelectActionDialog.targetUrl
                        : ["command", "handler"].includes(quickSelectActionDialog.actionKind) ? quickSelectActionDialog.program.length > 0 : true)

                onTriggered: root.openQuickSelectAction(quickSelectActionDialog)
            }
        }

        ColumnLayout {
            Layout.fillWidth: true
            spacing: Kirigami.Units.largeSpacing

            Controls.Label {
                Layout.fillWidth: true
                text: KI18n.i18nc("@info", "Review the selected terminal text and the action destination or program arguments before continuing.")
                wrapMode: Text.WordWrap
            }

            Controls.Label {
                objectName: "quickSelectActionName"
                Layout.fillWidth: true
                text: KI18n.i18nc("@label", "Action: %1", quickSelectActionDialog.actionName)
                textFormat: Text.PlainText
                wrapMode: Text.WordWrap
            }

            Controls.Label {
                objectName: "quickSelectActionTarget"
                Layout.fillWidth: true
                text: KI18n.i18nc("@label", "Selected target: %1", TextFormatting.escapeBidiControls(quickSelectActionDialog.entry?.text ?? ""))
                textFormat: Text.PlainText
                wrapMode: Text.WrapAnywhere
                Accessible.name: text
            }

            Controls.Label {
                objectName: "quickSelectActionResolvedUrl"
                Layout.fillWidth: true
                visible: quickSelectActionDialog.actionKind === "url"
                text: KI18n.i18nc("@label", "Resolved URL: %1", quickSelectActionDialog.targetUrl?.toString() ?? "")
                textFormat: Text.PlainText
                wrapMode: Text.WrapAnywhere
                Accessible.name: text
            }

            Controls.Label {
                objectName: "quickSelectActionResolvedCommand"
                Layout.fillWidth: true
                visible: ["command", "handler"].includes(quickSelectActionDialog.actionKind)
                text: quickSelectActionDialog.actionKind === "handler"
                    ? KI18n.i18nc("@label", "Handler program and arguments: %1", JSON.stringify([quickSelectActionDialog.program].concat(quickSelectActionDialog.commandArguments)))
                    : KI18n.i18nc("@label", "Program and arguments: %1", JSON.stringify([quickSelectActionDialog.program].concat(quickSelectActionDialog.commandArguments)))
                textFormat: Text.PlainText
                wrapMode: Text.WrapAnywhere
                Accessible.name: text
            }

            Controls.Label {
                Layout.fillWidth: true
                visible: quickSelectActionDialog.actionKind === "handler"
                text: KI18n.i18nc("@info", "After you confirm, kwiNG sends the reviewed JSON to this program’s standard input. It contains each selected target, type, screen position, optional link destination and custom pattern index, and named captures. Use only a program you trust. No shell is used; handlers are unavailable in private or privileged panes.")
                wrapMode: Text.WordWrap
            }

            Controls.ScrollView {
                objectName: "quickSelectHandlerPayloadReview"
                Layout.fillWidth: true
                Layout.preferredHeight: Kirigami.Units.gridUnit * 8
                visible: quickSelectActionDialog.actionKind === "handler"
                Controls.TextArea {
                    text: quickSelectActionDialog.handlerPayload
                    textFormat: TextEdit.PlainText
                    wrapMode: TextEdit.WrapAnywhere
                    readOnly: true
                    selectByMouse: true
                    Accessible.name: KI18n.i18nc("@label", "Exact JSON sent to the handler")
                }
            }

            Controls.Label {
                objectName: "quickSelectActionClipboardDestination"
                Layout.fillWidth: true
                visible: ["primary", "clipboard", "buffer"].includes(quickSelectActionDialog.actionKind)
                text: quickSelectActionDialog.actionKind === "primary" ? KI18n.i18nc("@label", "Destination: Primary selection")
                    : quickSelectActionDialog.actionKind === "clipboard" ? KI18n.i18nc("@label", "Destination: System clipboard")
                    : KI18n.i18nc("@label", "Destination: Named buffer %1", quickSelectActionDialog.bufferName)
                textFormat: Text.PlainText
                wrapMode: Text.WrapAnywhere
                Accessible.name: text
            }

            Controls.Label {
                objectName: "quickSelectBufferOverwriteNotice"
                Layout.fillWidth: true
                visible: quickSelectActionDialog.actionKind === "buffer"
                    && root.desktopIntegration.quickSelectBuffer(quickSelectActionDialog.bufferName).length > 0
                text: KI18n.i18nc("@info", "Saving this target replaces the existing contents of the named buffer.")
                wrapMode: Text.WordWrap
                Accessible.name: text
            }
        }

        onClosed: {
            targetSession = null;
            entry = null;
            actionName = "";
            actionConfiguration = "";
            actionKind = "url";
            targetUrl = null;
            program = "";
            commandArguments = [];
            handlerPayload = "";
            bufferName = "";
            root.focusTerminal();
        }
    }

    component QuickSelectBufferDelegate: Controls.ItemDelegate {
        required property var modelData
        required property var ownerDialog

        text: modelData.name
        Accessible.description: KI18n.i18nc("@info:accessibility", "Paste this temporary named buffer through the normal terminal paste review.")
        onClicked: root.pasteQuickSelectBuffer(ownerDialog, modelData.name)
    }

    component QuickSelectMultiActionDelegate: Controls.CheckDelegate {
        required property var modelData
        required property var ownerDialog

        width: ListView.view.width
        text: modelData.name
        enabled: !["buffer", "handler"].includes(modelData.kind)
            || (!ownerDialog.targetSession?.privatePane && !ownerDialog.targetSession?.privilegeBoundary)
        checked: ownerDialog.selectedActionNames.includes(modelData.name)
        Accessible.description: enabled ? root.quickSelectActionSummary(modelData)
            : modelData.kind === "handler"
                ? KI18n.i18nc("@info:accessibility", "Custom handlers are unavailable in private or privileged panes.")
                : KI18n.i18nc("@info:accessibility", "Named buffers are unavailable in private or privileged panes.")
        contentItem: ColumnLayout {
            spacing: Kirigami.Units.smallSpacing
            Controls.Label {
                Layout.fillWidth: true
                text: modelData.name
                font.weight: Font.DemiBold
                textFormat: Text.PlainText
                wrapMode: Text.WrapAnywhere
            }
            Controls.Label {
                Layout.fillWidth: true
                text: root.quickSelectActionSummary(modelData)
                textFormat: Text.PlainText
                wrapMode: Text.WrapAnywhere
                font: Kirigami.Theme.smallFont
            }
        }
        onToggled: ownerDialog.setActionSelected(modelData.name, checked)
    }

    component QuickSelectMultiActionDialog: Kirigami.PromptDialog {
        id: quickSelectMultiActionDialog

        objectName: "quickSelectMultiActionReview"
        property var targetSession: null
        property var entry: null
        property var actionEntries: []
        property var selectedActionNames: []
        property var batchEntries: []
        property string batchJoiner: "newline"
        property int batchSelectedIndex: 1
        property string batchTrailingSpace: "auto"
        property string actionDefinitionSignature: ""
        readonly property string selectedHandlerPayload: {
            const selected = actionEntries.find(action => action.kind === "handler" && selectedActionNames.includes(action.name));
            return selected?.handlerPayload ?? "";
        }

        function setActionSelected(name: string, selected: bool): void {
            if (selected) {
                if (!selectedActionNames.includes(name))
                    selectedActionNames = [...selectedActionNames, name];
            } else {
                selectedActionNames = selectedActionNames.filter(actionName => actionName !== name);
            }
        }

        parent: Controls.Overlay.overlay
        height: Math.min(Kirigami.Units.gridUnit * 28, parent.height - topMargin - bottomMargin)
        preferredWidth: Kirigami.Units.gridUnit * 42
        closePolicy: Controls.Popup.CloseOnEscape
        title: batchEntries.length > 0
            ? KI18n.i18nc("@title:window", "Review Actions for Selected Targets")
            : KI18n.i18nc("@title:window", "Review Quick Select Actions")
        footer: PromptDialogFooter {
            onRejected: quickSelectMultiActionDialog.reject()

            action: Kirigami.Action {
                objectName: "runReviewedQuickSelectActionsButton"
                text: quickSelectMultiActionDialog.batchEntries.length > 0
                    ? KI18n.i18nc("@action:button", "Run on Selected Targets")
                    : KI18n.i18nc("@action:button", "Run Selected Actions")
                icon.name: "system-run"
                enabled: quickSelectMultiActionDialog.targetSession === root.currentSession
                    && quickSelectMultiActionDialog.selectedActionNames.length > 0 && !root.desktopIntegration.windowBlocked
                onTriggered: root.runQuickSelectActions(quickSelectMultiActionDialog)
            }
        }

        ColumnLayout {
            Layout.fillWidth: true
            spacing: Kirigami.Units.largeSpacing

            Controls.Label {
                Layout.fillWidth: true
                text: quickSelectMultiActionDialog.batchEntries.length > 0
                    ? KI18n.i18nc("@info", "Choose destinations for the reviewed joined target batch. Template actions appear only when their referenced captures are available for every selected target; a handler receives each target’s own captures. Each action runs once in settings order; earlier effects remain if a later action fails.")
                    : KI18n.i18nc("@info", "Choose actions for this target. Destinations, direct command arguments and handler programs are shown below. Actions run in settings order; earlier effects remain if a later action fails.")
                wrapMode: Text.WordWrap
            }

            Controls.Label {
                objectName: "quickSelectMultiActionTarget"
                Layout.fillWidth: true
                text: quickSelectMultiActionDialog.batchEntries.length > 0
                    ? KI18n.i18nc("@label", "Joined text for %1 selected targets: %2", quickSelectMultiActionDialog.batchEntries.length,
                                  TextFormatting.escapeBidiControls(quickSelectMultiActionDialog.entry?.text ?? ""))
                    : KI18n.i18nc("@label", "Selected target: %1", TextFormatting.escapeBidiControls(quickSelectMultiActionDialog.entry?.text ?? ""))
                textFormat: Text.PlainText
                wrapMode: Text.WrapAnywhere
                Accessible.name: text
            }

            ListView {
                id: quickSelectMultiActionList
                objectName: "quickSelectMultiActionList"
                Layout.fillWidth: true
                Layout.preferredHeight: Math.min(Kirigami.Units.gridUnit * (quickSelectMultiActionDialog.selectedHandlerPayload.length > 0 ? 12 : 18),
                                                 Math.max(Kirigami.Units.gridUnit * 6, contentHeight))
                clip: true
                model: quickSelectMultiActionDialog.actionEntries
                delegate: QuickSelectMultiActionDelegate {
                    ownerDialog: quickSelectMultiActionDialog
                }
                Controls.ScrollBar.vertical: Controls.ScrollBar {}
            }

            Controls.ScrollView {
                objectName: "quickSelectMultiHandlerPayloadReview"
                Layout.fillWidth: true
                Layout.preferredHeight: Kirigami.Units.gridUnit * 6
                visible: quickSelectMultiActionDialog.selectedHandlerPayload.length > 0
                Controls.TextArea {
                    text: quickSelectMultiActionDialog.selectedHandlerPayload
                    textFormat: TextEdit.PlainText
                    wrapMode: TextEdit.WrapAnywhere
                    readOnly: true
                    selectByMouse: true
                    Accessible.name: KI18n.i18nc("@label", "Exact JSON sent to the selected handler")
                }
            }
        }

        onClosed: {
            targetSession = null;
            entry = null;
            actionEntries = [];
            selectedActionNames = [];
            batchEntries = [];
            batchJoiner = "newline";
            batchSelectedIndex = 1;
            batchTrailingSpace = "auto";
            actionDefinitionSignature = "";
            root.focusTerminal();
        }
    }

    component QuickSelectBufferSaveDialog: Kirigami.PromptDialog {
        id: quickSelectBufferSaveDialog

        objectName: "quickSelectBufferSaveReview"
        property var targetSession: null
        property var selectedEntries: []
        property string reviewedText: ""
        property string reviewedContext: ""
        property string selectedJoiner: "newline"
        property int selectedIndex: 1
        property string selectedTrailingSpace: "auto"
        property alias bufferName: quickSelectBufferSaveName.text
        readonly property bool validBufferName: /^[A-Za-z0-9_-]{1,64}$/.test(bufferName)

        parent: Controls.Overlay.overlay
        preferredWidth: Kirigami.Units.gridUnit * 40
        closePolicy: Controls.Popup.CloseOnEscape
        title: KI18n.i18nc("@title:window", "Save Quick Select Batch to a Named Buffer")
        footer: PromptDialogFooter {
            onRejected: quickSelectBufferSaveDialog.reject()

            action: Kirigami.Action {
                objectName: "saveQuickSelectBatchBufferButton"
                text: KI18n.i18nc("@action:button", "Save Named Buffer")
                icon.name: "document-save"
                enabled: quickSelectBufferSaveDialog.targetSession === root.currentSession
                    && quickSelectBufferSaveDialog.validBufferName && quickSelectBufferSaveDialog.reviewedText.length > 0
                    && !quickSelectBufferSaveDialog.targetSession?.privatePane
                    && !quickSelectBufferSaveDialog.targetSession?.privilegeBoundary && !root.desktopIntegration.windowBlocked
                onTriggered: root.saveQuickSelectBatchBuffer(quickSelectBufferSaveDialog)
            }
        }

        ColumnLayout {
            Layout.fillWidth: true
            spacing: Kirigami.Units.largeSpacing

            Controls.Label {
                Layout.fillWidth: true
                text: KI18n.i18nc("@info", "Review the exact text produced by the selected batch joiner. Bidi controls appear escaped in this preview. Saving an existing name replaces its contents.")
                wrapMode: Text.WordWrap
            }

            Controls.TextField {
                id: quickSelectBufferSaveName
                objectName: "quickSelectBatchBufferName"
                Layout.fillWidth: true
                Accessible.name: KI18n.i18nc("@label", "Named buffer name")
                Accessible.description: KI18n.i18nc("@info:accessibility", "Use 1 to 64 ASCII letters, numbers, hyphens or underscores.")
                placeholderText: KI18n.i18nc("@info:placeholder", "Buffer name")
            }

            Controls.Label {
                Layout.fillWidth: true
                visible: quickSelectBufferSaveDialog.validBufferName
                    && root.desktopIntegration.quickSelectBuffer(quickSelectBufferSaveDialog.bufferName).length > 0
                text: KI18n.i18nc("@info", "This replaces the current contents of buffer %1.", quickSelectBufferSaveDialog.bufferName)
                wrapMode: Text.WordWrap
            }

            Controls.Label {
                Layout.fillWidth: true
                text: KI18n.i18nc("@label", "Joined targets")
                font.weight: Font.DemiBold
            }

            Controls.TextArea {
                objectName: "quickSelectBatchBufferTextPreview"
                Layout.fillWidth: true
                Layout.preferredHeight: Kirigami.Units.gridUnit * 8
                text: TextFormatting.escapeBidiControls(quickSelectBufferSaveDialog.reviewedText)
                textFormat: TextEdit.PlainText
                wrapMode: TextEdit.WrapAnywhere
                readOnly: true
                Accessible.name: KI18n.i18nc("@label", "Reviewed joined target text")
            }
        }

        onClosed: {
            targetSession = null;
            selectedEntries = [];
            reviewedText = "";
            reviewedContext = "";
            selectedJoiner = "newline";
            selectedIndex = 1;
            selectedTrailingSpace = "auto";
            bufferName = "";
            root.focusTerminal();
        }
    }

    component QuickSelectBufferDialog: KirigamiDialogs.SearchDialog {
        id: quickSelectBufferDialog

        objectName: "quickSelectBufferDialog"
        property var entries: []
        property var targetSession: null
        property string reviewedContext: ""

        parent: Controls.Overlay.overlay
        height: Math.min(Kirigami.Units.gridUnit * 20, parent.height - topMargin - bottomMargin)
        title: KI18n.i18nc("@title:window", "Paste a Named Quick Select Buffer")
        model: {
            const query = text.toLocaleLowerCase();
            if (query.length === 0) return entries;
            return entries.filter(entry => entry.name.toLocaleLowerCase().includes(query));
        }
        searchFieldPlaceholderText: KI18n.i18nc("@info:placeholder", "Search temporary named buffers…")
        emptyText: KI18n.i18nc("@info", "No named buffers are available. Add a Buffer action in Quick Select settings first.")

        delegate: QuickSelectBufferDelegate {
            ownerDialog: quickSelectBufferDialog
        }

        footer: RowLayout {
            Controls.Label {
                Layout.fillWidth: true
                text: KI18n.i18nc("@info", "Buffers stay in memory and clear when you enter a private pane.")
                wrapMode: Text.WordWrap
            }

            Controls.Button {
                objectName: "clearQuickSelectBuffersButton"
                text: KI18n.i18nc("@action:button", "Clear All")
                icon.name: "edit-clear-history"
                enabled: quickSelectBufferDialog.entries.length > 0
                onClicked: {
                    root.desktopIntegration.clearQuickSelectBuffers();
                    quickSelectBufferDialog.entries = [];
                    quickSelectBufferDialog.text = "";
                }
            }
        }

        onAccepted: {
            if (currentItem)
                root.pasteQuickSelectBuffer(quickSelectBufferDialog, (currentItem as QuickSelectBufferDelegate).modelData.name);
        }

        onClosed: {
            entries = [];
            targetSession = null;
            reviewedContext = "";
            text = "";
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
        property string selectedTrailingSpace: "auto"
        property string selectedKind: "all"
        property int selectedIndex: 1
        property int selectedActionIndex: 0
        readonly property var actions: root.appSettings.parseQuickSelectActions(root.appSettings.quickSelectActions)
        readonly property int activeActionIndex: Math.max(0, Math.min(selectedActionIndex, actions.length - 1))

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
                selectedIndex = selectedEntries.length > 0 ? Math.min(selectedIndex, selectedEntries.length) : 1;
                return;
            }
            if (selectedEntries.length >= 64) {
                root.showPassiveNotification(KI18n.i18nc("@info", "Quick Select can batch up to 64 targets."));
                return;
            }
            selectedEntries = [...selectedEntries, entry];
            selectedIndex = Math.min(selectedIndex, selectedEntries.length);
        }

        function selectedText(): string {
            return root.quickSelectBatchOutputText(selectedEntries, selectedJoiner, selectedIndex, selectedTrailingSpace);
        }

        parent: Controls.Overlay.overlay
        height: Math.min(Kirigami.Units.gridUnit * 20, parent.height - topMargin - bottomMargin)
        model: {
            const candidates = entries.filter(entry => root.quickSelectKindMatches(entry, selectedKind));
            const query = text.toLocaleLowerCase();
            if (query.length === 0) return candidates;
            const hintMatches = candidates.filter(entry => entry.hint.toLocaleLowerCase().startsWith(query));
            return hintMatches.length > 0 ? hintMatches : candidates.filter(entry => entry.text.toLocaleLowerCase().includes(query));
        }
        searchFieldPlaceholderText: KI18n.i18nc("@info:placeholder", "Type a hint to copy, uppercase it to insert, or filter visible text…")
        emptyText: entries.length === 0 ? KI18n.i18nc("@info", "No quick-select targets are visible.")
            : selectedKind === "all" ? KI18n.i18nc("@info", "No matching targets.") : KI18n.i18nc("@info", "No targets of this type match.")

        delegate: QuickSelectDelegate {
            ownerDialog: quickSelectDialog
        }

        footer: ColumnLayout {
            Controls.ComboBox {
                objectName: "quickSelectTargetKind"
                Layout.fillWidth: true
                model: root.quickSelectKindOptions
                textRole: "label"
                valueRole: "value"
                currentIndex: model.findIndex(option => option.value === quickSelectDialog.selectedKind)
                Accessible.name: KI18n.i18nc("@label", "Filter Quick Select targets by type")
                onActivated: quickSelectDialog.selectedKind = currentValue
            }

            Controls.ComboBox {
                objectName: "quickSelectActionPicker"
                Layout.fillWidth: true
                visible: quickSelectDialog.actions.length > 1
                model: quickSelectDialog.actions
                textRole: "name"
                valueRole: "configuration"
                currentIndex: quickSelectDialog.activeActionIndex
                Accessible.name: KI18n.i18nc("@label", "Quick Select action")
                onActivated: quickSelectDialog.selectedActionIndex = currentIndex
            }

            Controls.DialogButtonBox {
                Layout.fillWidth: true
                Controls.ComboBox {
                    objectName: "quickSelectBatchJoiner"
                    Controls.DialogButtonBox.buttonRole: Controls.DialogButtonBox.ActionRole
                    visible: quickSelectDialog.selectedEntries.length > 1
                    model: root.quickSelectJoinerOptions
                    textRole: "label"
                    valueRole: "value"
                    currentIndex: model.findIndex(option => option.value === quickSelectDialog.selectedJoiner)
                    Accessible.name: KI18n.i18nc("@label", "Join selected targets with")

                    onActivated: quickSelectDialog.selectedJoiner = currentValue
                }

                Controls.ComboBox {
                    objectName: "quickSelectBatchTrailingSpace"
                    Controls.DialogButtonBox.buttonRole: Controls.DialogButtonBox.ActionRole
                    visible: quickSelectDialog.selectedEntries.length > 0
                    model: root.quickSelectTrailingSpaceOptions
                    textRole: "label"
                    valueRole: "value"
                    currentIndex: model.findIndex(option => option.value === quickSelectDialog.selectedTrailingSpace)
                    Accessible.name: KI18n.i18nc("@label", "Trailing space after selected targets")

                    onActivated: quickSelectDialog.selectedTrailingSpace = currentValue
                }

                Controls.SpinBox {
                    objectName: "quickSelectBatchIndex"
                    Controls.DialogButtonBox.buttonRole: Controls.DialogButtonBox.ActionRole
                    visible: quickSelectDialog.selectedEntries.length > 1 && quickSelectDialog.selectedJoiner === "index"
                    from: 1
                    to: Math.max(1, quickSelectDialog.selectedEntries.length)
                    value: Math.min(quickSelectDialog.selectedIndex, to)
                    Accessible.name: KI18n.i18nc("@label", "Target number in screen order")
                    Accessible.description: KI18n.i18nc("@info:accessibility", "Choose a 1-based position from the selected targets in screen order.")
                    onValueModified: quickSelectDialog.selectedIndex = value
                }

                MenuButton {
                    objectName: "quickSelectBatchMenuButton"
                    Controls.DialogButtonBox.buttonRole: Controls.DialogButtonBox.ActionRole
                    visible: quickSelectDialog.selectedEntries.length > 0
                    enabled: visible && quickSelectDialog.targetSession === root.currentSession && !root.desktopIntegration.windowBlocked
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
                            objectName: "copyQuickSelectTargetsToPrimaryButton"
                            text: KI18n.i18nc("@action:menu", "Copy Selected to Primary Selection")
                            icon.name: "edit-copy"
                            onTriggered: root.copyQuickSelectBatchToPrimary(quickSelectDialog)
                        }

                        Controls.MenuItem {
                            objectName: "runQuickSelectBatchActionsButton"
                            text: KI18n.i18nc("@action:menu", "Run Actions on Selected…")
                            icon.name: "system-run"
                            visible: quickSelectDialog.actions.length > 0
                            enabled: quickSelectDialog.targetSession === root.currentSession
                                && !root.desktopIntegration.windowBlocked
                            onTriggered: root.reviewQuickSelectBatchActions(quickSelectDialog)
                        }

                        Controls.MenuItem {
                            objectName: "saveQuickSelectTargetsToBufferButton"
                            text: KI18n.i18nc("@action:menu", "Save Selected to Named Buffer…")
                            icon.name: "document-save"
                            enabled: quickSelectDialog.targetSession === root.currentSession
                                && !quickSelectDialog.targetSession?.privatePane && !quickSelectDialog.targetSession?.privilegeBoundary
                            onTriggered: root.reviewQuickSelectBatchBuffer(quickSelectDialog)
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
                    objectName: "copyQuickSelectTargetToPrimaryButton"
                    Controls.DialogButtonBox.buttonRole: Controls.DialogButtonBox.ActionRole
                    visible: quickSelectDialog.currentItem !== null
                    enabled: visible && quickSelectDialog.targetSession === root.currentSession
                    text: KI18n.i18nc("@action:button", "Copy to Primary")
                    icon.name: "edit-copy"
                    onClicked: root.copyQuickSelectPrimarySelection((quickSelectDialog.currentItem as QuickSelectDelegate).modelData)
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
                    objectName: "reviewQuickSelectActionButton"
                    Controls.DialogButtonBox.buttonRole: Controls.DialogButtonBox.ActionRole
                    visible: quickSelectDialog.currentItem !== null && quickSelectDialog.actions.length > 0
                    enabled: visible && quickSelectDialog.targetSession === root.currentSession && !root.desktopIntegration.windowBlocked
                        && quickSelectDialog.activeActionIndex < quickSelectDialog.actions.length
                    text: KI18n.i18nc("@action:button", "Use Quick Select Action…")
                    icon.name: "system-run"

                    onClicked: root.reviewQuickSelectAction((quickSelectDialog.currentItem as QuickSelectDelegate).modelData, quickSelectDialog.activeActionIndex)
                }

                Controls.Button {
                    objectName: "reviewQuickSelectMultipleActionsButton"
                    Controls.DialogButtonBox.buttonRole: Controls.DialogButtonBox.ActionRole
                    visible: quickSelectDialog.currentItem !== null && quickSelectDialog.actions.length > 1
                    enabled: visible && quickSelectDialog.targetSession === root.currentSession && !root.desktopIntegration.windowBlocked
                    text: KI18n.i18nc("@action:button", "Use Multiple Actions…")
                    icon.name: "system-run"
                    Accessible.description: KI18n.i18nc("@info:accessibility", "Choose and review several configured actions for the selected target.")
                    onClicked: root.reviewQuickSelectActions((quickSelectDialog.currentItem as QuickSelectDelegate).modelData)
                }

                Controls.Button {
                    objectName: "insertQuickSelectTargetButton"
                    Controls.DialogButtonBox.buttonRole: Controls.DialogButtonBox.ActionRole
                    enabled: quickSelectDialog.currentItem !== null && quickSelectDialog.targetSession === root.currentSession && !quickSelectDialog.targetSession?.readOnly
                    text: KI18n.i18nc("@action:button", "Insert into Terminal")
                    icon.name: "go-next"

                    onClicked: root.insertQuickSelectHint((quickSelectDialog.currentItem as QuickSelectDelegate).modelData)
                }

                Controls.Button {
                    objectName: "pasteQuickSelectBufferButton"
                    Controls.DialogButtonBox.buttonRole: Controls.DialogButtonBox.ActionRole
                    visible: root.desktopIntegration.quickSelectBufferNames.length > 0
                    enabled: visible && quickSelectDialog.targetSession === root.currentSession
                        && !quickSelectDialog.targetSession?.readOnly && !quickSelectDialog.targetSession?.privatePane
                        && !quickSelectDialog.targetSession?.privilegeBoundary
                    text: KI18n.i18nc("@action:button", "Paste Named Buffer…")
                    icon.name: "edit-paste"
                    onClicked: root.showQuickSelectBuffers(quickSelectDialog)
                }
            }
        }

        onAccepted: {
            const candidates = entries.filter(entry => root.quickSelectKindMatches(entry, selectedKind));
            const exactHintIndex = candidates.findIndex(entry => entry.hint === text);
            if (exactHintIndex >= 0) {
                root.chooseQuickSelectHint(candidates[exactHintIndex]);
                return;
            }
            const uppercaseIndex = root.quickSelectUppercaseTargetIndex(candidates, text);
            if (uppercaseIndex >= 0) {
                root.chooseQuickSelectHint(candidates[uppercaseIndex], true);
                return;
            }
            if (currentItem)
                root.chooseQuickSelectHint((currentItem as QuickSelectDelegate).modelData);
        }

        onClosed: {
            entries = [];
            selectedEntries = [];
            selectedJoiner = "newline";
            selectedKind = "all";
            selectedActionIndex = 0;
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

    property var saveDialog: null
    function outputSaveDialog(): var {
        if (!saveDialog) {
            const component = Qt.createComponent(Qt.resolvedUrl("OutputSaveDialog.qml"), Component.PreferSynchronous);
            if (component.status !== Component.Ready) {
                console.warn(component.errorString());
                return null;
            }
            saveDialog = component.createObject(root, {appWindow: root});
        }
        return saveDialog;
    }
}
