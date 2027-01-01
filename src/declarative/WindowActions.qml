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
import org.kde.kirigamiaddons.settings as Settings
import io.github.snapetech_org.kwing
import io.github.snapetech_org.kwing.terminal as TerminalComponents

Item {
    id: windowActionLayer
    objectName: "windowActionLayer"
    property var appWindow: null
    property var refs: ({})
    visible: false
    width: 0
    height: 0
    readonly property var items: ({
        newWindowAction: newWindowAction,
        newTabAction: newTabAction,
        elevatedTabAction: elevatedTabAction,
        elevatedSplitAction: elevatedSplitAction,
        protectedEditAction: protectedEditAction,

        duplicateTabAction: duplicateTabAction,
        closeTabAction: closeTabAction,
        quickTerminalAction: quickTerminalAction,
        organizeTabsAction: organizeTabsAction,
        tabOptionsAction: tabOptionsAction,
        tabBarOptionsAction: tabBarOptionsAction,
        renameTabAction: renameTabAction,
        nextTabAction: nextTabAction,
        previousTabAction: previousTabAction,
        lastUsedTabAction: lastUsedTabAction,
        lastUsedTabReverseAction: lastUsedTabReverseAction,
        moveTabLeftAction: moveTabLeftAction,
        moveTabRightAction: moveTabRightAction,
        detachTabAction: detachTabAction,
        focusTabBarAction: focusTabBarAction,
        focusToolbarAction: focusToolbarAction,
        searchTabsAction: searchTabsAction,
        actionPickerAction: actionPickerAction,
        searchPanesAction: searchPanesAction,
        localSystemAction: localSystemAction,
        workflowTransferAction: workflowTransferAction,
        outputWatchesAction: outputWatchesAction,
        localFilesAction: localFilesAction,
        paneMarksAction: paneMarksAction,
        recordingsAction: recordingsAction,
        groupInputAction: groupInputAction,
        stopInputBroadcastAction: stopInputBroadcastAction,
        paneHistoryAction: paneHistoryAction,
        privatePaneAction: privatePaneAction,
        activityOnceAction: activityOnceAction,
        silenceOnceAction: silenceOnceAction,
        draftAction: draftAction,
        runMacrosAction: runMacrosAction,
        workspacesAction: workspacesAction,
        previousWorkspaceAction: previousWorkspaceAction,
        consoleToolsAction: consoleToolsAction,
        commandTimelineAction: commandTimelineAction,
        attentionHistoryAction: attentionHistoryAction,
        remoteSystemAction: remoteSystemAction,
        remoteFilesAction: remoteFilesAction,
        sshAgentAction: sshAgentAction,
        credentialVaultAction: credentialVaultAction,
        teamTransferAction: teamTransferAction,
        projectToolsAction: projectToolsAction,
        sessionShareAction: sessionShareAction,
        managedTunnelAction: managedTunnelAction,
        sshAction: sshAction,
        sessionDetailsAction: sessionDetailsAction,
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
        selectCommandOutputAction: selectCommandOutputAction,
        openDirectoryAction: openDirectoryAction,
        openLinkChooserAction: openLinkChooserAction,
        quickSelectAction: quickSelectAction,
        quickSelectWordsAction: quickSelectWordsAction,
        readOnlyAction: readOnlyAction,
        inputBufferAction: inputBufferAction,
        toggleBackgroundOpacityAction: toggleBackgroundOpacityAction,
        monitorActivityAction: monitorActivityAction,
        monitorSilenceAction: monitorSilenceAction,
        fullscreenAction: fullscreenAction,
        focusModeAction: focusModeAction,
        zoomInAction: zoomInAction,
        zoomOutAction: zoomOutAction,
        resetZoomAction: resetZoomAction,
        defaultFontSizeAction: defaultFontSizeAction,
        saveFontSizeAction: saveFontSizeAction,
        autoHideTabBarAction: autoHideTabBarAction,
        settingsAction: settingsAction,
        notificationsAction: notificationsAction,
        menuAction: menuAction,
        applicationQuitAction: applicationQuitAction,
        workflowHelpAction: workflowHelpAction,
        gettingStartedAction: gettingStartedAction,
        aboutAction: aboutAction,
        reportBugAction: reportBugAction,
        menuSeparator: menuSeparator,
        numberedTabActions: numberedTabs.actions
    })

    // Keep numbered tab shortcut objects with the deferred per-window actions.
    Instantiator {
        id: numberedTabs
        model: 9
        readonly property list<Kirigami.Action> actions: Array.from({length: count}, (_, index) => objectAt(index))

        delegate: Kirigami.Action {
            required property int index

            objectName: "switchToTab" + (index + 1) + "Action"
            AC.ActionCollection.collection: "io.github.snapetech_org.kwing.tabs"
            AC.ActionCollection.action: "tab_" + (index + 1)
            enabled: windowActionLayer.appWindow.terminalActionsEnabled && index < windowActionLayer.appWindow.sessionModel.count

            onTriggered: {
                windowActionLayer.appWindow.sessionModel.currentIndex = index;
                windowActionLayer.appWindow.focusTerminal();
            }
        }
    }

    Kirigami.Action {
        id: newWindowAction

        objectName: "newWindowAction"
        AC.ActionCollection.collection: "io.github.snapetech_org.kwing.tabs"
        AC.ActionCollection.action: "new_window"
        enabled: appWindow.terminalActionsEnabled

        onTriggered: appWindow.sessionModel.newWindow()
    }

    Kirigami.Action {
        id: newTabAction

        objectName: "newTabAction"
        AC.ActionCollection.collection: "io.github.snapetech_org.kwing.tabs"
        AC.ActionCollection.action: "new_tab"
        enabled: appWindow.terminalActionsEnabled

        onTriggered: {
            appWindow.sessionModel.newTab();
            appWindow.focusTerminal();
        }
    }

    Kirigami.Action {
        id: elevatedTabAction
        objectName: "elevatedTabAction"
        AC.ActionCollection.collection: "io.github.snapetech_org.kwing.tabs"
        AC.ActionCollection.action: "elevated_tab"
        enabled: appWindow.terminalActionsEnabled && Qt.platform.os !== "windows"
        onTriggered: appWindow.reviewElevation(0)
    }

    Kirigami.Action {
        id: elevatedSplitAction
        objectName: "elevatedSplitAction"
        AC.ActionCollection.collection: "io.github.snapetech_org.kwing.tabs"
        AC.ActionCollection.action: "elevated_split"
        enabled: appWindow.terminalActionsEnabled && Qt.platform.os !== "windows"
        onTriggered: appWindow.reviewElevation(1)
    }

    Kirigami.Action {
        id: protectedEditAction
        objectName: "protectedEditAction"
        AC.ActionCollection.collection: "io.github.snapetech_org.kwing.tabs"
        AC.ActionCollection.action: "protected_edit"
        enabled: appWindow.terminalActionsEnabled && Qt.platform.os !== "windows"
        onTriggered: appWindow.reviewElevation(2)
    }

    Kirigami.Action {
        id: duplicateTabAction

        objectName: "duplicateTabAction"
        AC.ActionCollection.collection: "io.github.snapetech_org.kwing.tabs"
        AC.ActionCollection.action: "duplicate_tab"
        enabled: appWindow.terminalActionsEnabled && !!appWindow.currentSession && !appWindow.currentSession.privatePane

        onTriggered: {
            appWindow.sessionModel.newTab();
            appWindow.focusTerminal();
        }
    }

    Kirigami.Action {
        id: closeTabAction

        objectName: "closeTabAction"
        AC.ActionCollection.collection: "io.github.snapetech_org.kwing.tabs"
        AC.ActionCollection.action: "close_tab"
        enabled: appWindow.terminalActionsEnabled && appWindow.sessionModel.count > 0 && !appWindow.sessionModel.currentTab?.pinned

        onTriggered: appWindow.sessionModel.closeTab(appWindow.sessionModel.currentIndex)
    }

    Kirigami.Action {
        id: quickTerminalAction
        objectName: "quickTerminalAction"
        text: appWindow.quickTerminalWindow ? KI18n.i18nc("@action:inmenu", "Minimize Quick Terminal") : KI18n.i18nc("@action:inmenu", "Summon Quick Terminal")
        icon.name: "utilities-terminal"
        enabled: appWindow.terminalActionsEnabled
        onTriggered: {
            if (appWindow.quickTerminalWindow) appWindow.windowManager.minimizeQuickTerminal();
            else appWindow.windowManager.summonQuickTerminal();
        }
    }

    Kirigami.Action {
        id: organizeTabsAction
        objectName: "organizeTabsAction"
        text: KI18n.i18nc("@action:inmenu", "Organize Tabs…")
        icon.name: "view-list-details"
        enabled: appWindow.terminalActionsEnabled
        onTriggered: appWindow.organizeTabs(appWindow.sessionModel.currentTab, "all")
    }

    Kirigami.Action {
        id: tabOptionsAction
        objectName: "tabOptionsAction"
        AC.ActionCollection.collection: "io.github.snapetech_org.kwing.tabs"
        AC.ActionCollection.action: "tab_options"
        enabled: appWindow.terminalActionsEnabled && !!appWindow.currentTab
        onTriggered: refs.tabMenuLoader.showFor(appWindow.currentTab, appWindow.tabBarVisible ? refs.sessionTabs.selectedButton : refs.menuButton)
    }

    Kirigami.Action {
        id: tabBarOptionsAction
        objectName: "tabBarOptionsAction"
        AC.ActionCollection.collection: "io.github.snapetech_org.kwing.tabs"
        AC.ActionCollection.action: "tab_bar_options"
        enabled: appWindow.terminalActionsEnabled
        onTriggered: (refs.stripMenuLoader.load() as Controls.Menu).popup(refs.menuButton, 0, refs.menuButton.height)
    }

    Kirigami.Action {
        id: renameTabAction

        objectName: "renameTabAction"
        AC.ActionCollection.collection: "io.github.snapetech_org.kwing.tabs"
        AC.ActionCollection.action: "rename_tab"
        enabled: appWindow.terminalActionsEnabled && appWindow.currentSession

        onTriggered: appWindow.showRename(appWindow.sessionModel.currentTab)
    }

    Kirigami.Action {
        id: nextTabAction

        objectName: "nextTabAction"
        AC.ActionCollection.collection: "io.github.snapetech_org.kwing.tabs"
        AC.ActionCollection.action: "next_tab"
        enabled: appWindow.terminalActionsEnabled && appWindow.sessionModel.count > 1

        onTriggered: appWindow.switchTab(1)
    }

    Kirigami.Action {
        id: previousTabAction

        objectName: "previousTabAction"
        AC.ActionCollection.collection: "io.github.snapetech_org.kwing.tabs"
        AC.ActionCollection.action: "previous_tab"
        enabled: appWindow.terminalActionsEnabled && appWindow.sessionModel.count > 1

        onTriggered: appWindow.switchTab(-1)
    }

    Kirigami.Action {
        id: lastUsedTabAction

        objectName: "lastUsedTabAction"
        AC.ActionCollection.collection: "io.github.snapetech_org.kwing.tabs"
        AC.ActionCollection.action: "last_used_tab"
        enabled: appWindow.terminalActionsEnabled && appWindow.sessionModel.count > 1

        onTriggered: {
            appWindow.sessionModel.activateLastUsed();
            appWindow.focusTerminal();
        }
    }

    Kirigami.Action {
        id: lastUsedTabReverseAction

        objectName: "lastUsedTabReverseAction"
        AC.ActionCollection.collection: "io.github.snapetech_org.kwing.tabs"
        AC.ActionCollection.action: "last_used_tab_reverse"
        enabled: appWindow.terminalActionsEnabled && appWindow.sessionModel.count > 1

        onTriggered: {
            appWindow.sessionModel.activateLastUsed(true);
            appWindow.focusTerminal();
        }
    }

    Kirigami.Action {
        id: moveTabLeftAction

        objectName: "moveTabLeftAction"
        AC.ActionCollection.collection: "io.github.snapetech_org.kwing.tabs"
        AC.ActionCollection.action: "move_tab_left"
        enabled: appWindow.terminalActionsEnabled && appWindow.sessionModel.currentIndex > (appWindow.currentTab?.pinned ? 0 : appWindow.sessionModel.pinnedCount)

        onTriggered: appWindow.sessionModel.moveTab(appWindow.sessionModel.currentIndex, appWindow.sessionModel.currentIndex - 1)
    }

    Kirigami.Action {
        id: moveTabRightAction

        objectName: "moveTabRightAction"
        AC.ActionCollection.collection: "io.github.snapetech_org.kwing.tabs"
        AC.ActionCollection.action: "move_tab_right"
        enabled: appWindow.terminalActionsEnabled && !!appWindow.currentTab
                 && appWindow.sessionModel.currentIndex + 1 < (appWindow.currentTab.pinned ? appWindow.sessionModel.pinnedCount : appWindow.sessionModel.count)

        onTriggered: appWindow.sessionModel.moveTab(appWindow.sessionModel.currentIndex, appWindow.sessionModel.currentIndex + 1)
    }

    Kirigami.Action {
        id: detachTabAction

        objectName: "detachTabAction"
        AC.ActionCollection.collection: "io.github.snapetech_org.kwing.tabs"
        AC.ActionCollection.action: "detach_tab"
        enabled: appWindow.terminalActionsEnabled && appWindow.sessionModel.count > 1

        onTriggered: appWindow.sessionModel.detachTab(appWindow.sessionModel.currentIndex)
    }

    Kirigami.Action {
        id: focusTabBarAction
        objectName: "focusTabBarAction"
        AC.ActionCollection.collection: "io.github.snapetech_org.kwing.tabs"
        AC.ActionCollection.action: "focus_tabs"
        enabled: appWindow.terminalActionsEnabled && appWindow.tabBarVisible
        onTriggered: refs.sessionTabs.focusCurrentTab()
    }

    Kirigami.Action {
        id: focusToolbarAction
        objectName: "focusToolbarAction"
        AC.ActionCollection.collection: "io.github.snapetech_org.kwing.tabs"
        AC.ActionCollection.action: "focus_toolbar"
        enabled: appWindow.terminalActionsEnabled && refs.terminalToolBar.visible
        onTriggered: refs.presetMenuButton.forceActiveFocus(Qt.ShortcutFocusReason)
    }

    Kirigami.Action {
        id: searchTabsAction

        objectName: "searchTabsAction"
        AC.ActionCollection.collection: "io.github.snapetech_org.kwing.tabs"
        AC.ActionCollection.action: "search_tabs"
        enabled: appWindow.terminalActionsEnabled

        onTriggered: appWindow.showChooser(false)
    }

    Kirigami.Action {
        id: actionPickerAction
        objectName: "actionPickerAction"
        AC.ActionCollection.collection: "io.github.snapetech_org.kwing.tabs"
        AC.ActionCollection.action: "action_picker"
        enabled: appWindow.terminalActionsEnabled
        onTriggered: appWindow.showActionPicker()
    }

    Kirigami.Action {
        id: searchPanesAction
        objectName: "searchPanesAction"
        AC.ActionCollection.collection: "io.github.snapetech_org.kwing.tabs"
        AC.ActionCollection.action: "search_panes"
        enabled: appWindow.terminalActionsEnabled
        onTriggered: appWindow.showPanePicker(false)
    }

    Kirigami.Action {
        id: localSystemAction
        objectName: "localSystemAction"
        AC.ActionCollection.collection: "io.github.snapetech_org.kwing.terminal"
        AC.ActionCollection.action: "local_system"
        enabled: appWindow.terminalActionsEnabled
        onTriggered: refs.localSystemDialog.load().open()
    }

    Kirigami.Action {
        id: workflowTransferAction
        objectName: "workflowTransferAction"
        AC.ActionCollection.collection: "io.github.snapetech_org.kwing.terminal"
        AC.ActionCollection.action: "workflow_transfer"
        enabled: appWindow.terminalActionsEnabled
        onTriggered: refs.workflowTransferDialog.load().open()
    }

    Kirigami.Action {
        id: outputWatchesAction
        objectName: "outputWatchesAction"
        AC.ActionCollection.collection: "io.github.snapetech_org.kwing.terminal"
        AC.ActionCollection.action: "output_watches"
        enabled: appWindow.terminalActionsEnabled && !!appWindow.currentSession && !appWindow.currentSession.privatePane
        onTriggered: refs.outputWatchesDialog.load().open()
    }

    Kirigami.Action {
        id: localFilesAction
        objectName: "localFilesAction"
        AC.ActionCollection.collection: "io.github.snapetech_org.kwing.terminal"
        AC.ActionCollection.action: "local_files"
        enabled: appWindow.terminalActionsEnabled
        onTriggered: refs.localFilesDialog.load().open()
    }

    Kirigami.Action {
        id: paneMarksAction
        objectName: "paneMarksAction"
        AC.ActionCollection.collection: "io.github.snapetech_org.kwing.terminal"
        AC.ActionCollection.action: "pane_marks"
        enabled: appWindow.terminalActionsEnabled && !!appWindow.currentSession && !appWindow.currentSession.privatePane
        onTriggered: refs.marksDialog.load().open()
    }

    Kirigami.Action {
        id: recordingsAction
        objectName: "recordingsAction"
        AC.ActionCollection.collection: "io.github.snapetech_org.kwing.terminal"
        AC.ActionCollection.action: "recordings"
        enabled: appWindow.terminalActionsEnabled
        onTriggered: refs.recordingDialog.load().open()
    }

    Kirigami.Action {
        id: groupInputAction
        objectName: "groupInputAction"
        AC.ActionCollection.collection: "io.github.snapetech_org.kwing.panes"
        AC.ActionCollection.action: "group_input"
        enabled: appWindow.terminalActionsEnabled && !!appWindow.currentSession
        onTriggered: refs.groupInputDialog.load().open()
    }

    Kirigami.Action {
        id: stopInputBroadcastAction
        objectName: "stopInputBroadcastAction"
        AC.ActionCollection.collection: "io.github.snapetech_org.kwing.panes"
        AC.ActionCollection.action: "stop_input_broadcast"
        enabled: !!appWindow && appWindow.sessionModel.inputBroadcastActive
        onTriggered: appWindow.sessionModel.stopInputBroadcast()
    }

    Kirigami.Action {
        id: paneHistoryAction
        objectName: "paneHistoryAction"
        AC.ActionCollection.collection: "io.github.snapetech_org.kwing.terminal"
        AC.ActionCollection.action: "pane_history_search"
        enabled: appWindow.terminalActionsEnabled
        onTriggered: {
            const historyDialog = refs.paneHistoryDialog.load();
            historyDialog.initialQuery = "";
            historyDialog.open();
        }
    }

    Kirigami.Action {
        id: privatePaneAction
        objectName: "privatePaneAction"
        AC.ActionCollection.collection: "io.github.snapetech_org.kwing.terminal"
        AC.ActionCollection.action: "private_pane"
        enabled: appWindow.terminalActionsEnabled && !!appWindow.currentSession && !appWindow.currentSession.elevationPrivate
        checkable: true
        checked: appWindow.currentSession?.privatePane ?? false
        onTriggered: {
            checked = Qt.binding(() => appWindow.currentSession?.privatePane ?? false);
            appWindow.reviewPane("privacy");
        }
    }

    Kirigami.Action {
        id: activityOnceAction
        AC.ActionCollection.collection: "io.github.snapetech_org.kwing.terminal"
        AC.ActionCollection.action: "activity_once"
        enabled: appWindow.terminalActionsEnabled && !!appWindow.currentSession && appWindow.currentSession.active && !appWindow.currentSession.finished
        checkable: true
        checked: appWindow.currentSession?.activityOnce ?? false
        onTriggered: appWindow.currentSession.activityOnce = !appWindow.currentSession.activityOnce
    }

    Kirigami.Action {
        id: silenceOnceAction
        AC.ActionCollection.collection: "io.github.snapetech_org.kwing.terminal"
        AC.ActionCollection.action: "silence_once"
        enabled: appWindow.terminalActionsEnabled && !!appWindow.currentSession && appWindow.currentSession.active && !appWindow.currentSession.finished
        checkable: true
        checked: appWindow.currentSession?.silenceOnce ?? false
        onTriggered: appWindow.currentSession.silenceOnce = !appWindow.currentSession.silenceOnce
    }

    Kirigami.Action {
        id: draftAction
        objectName: "draftAction"
        AC.ActionCollection.collection: "io.github.snapetech_org.kwing.terminal"
        AC.ActionCollection.action: "command_draft"
        enabled: appWindow.terminalActionsEnabled && !!appWindow.currentSession
        onTriggered: refs.draftDialog.load().open()
    }

    Kirigami.Action {
        id: runMacrosAction
        objectName: "runMacrosAction"
        AC.ActionCollection.collection: "io.github.snapetech_org.kwing.terminal"
        AC.ActionCollection.action: "run_macros"
        enabled: appWindow.terminalActionsEnabled && !!appWindow.currentSession && !appWindow.currentSession.privatePane && !appWindow.currentSession.alternateScreen && !appWindow.currentSession.privilegeBoundary
        onTriggered: (refs.draftDialog.load()).openExecution()
    }

    Kirigami.Action {
        id: workspacesAction
        objectName: "workspacesAction"
        AC.ActionCollection.collection: "io.github.snapetech_org.kwing.tabs"
        AC.ActionCollection.action: "workspaces"
        enabled: appWindow.terminalActionsEnabled
        onTriggered: (refs.workspacesDialog.load()).openWorkspace("")
    }

    Kirigami.Action {
        id: previousWorkspaceAction
        objectName: "previousWorkspaceAction"
        AC.ActionCollection.collection: "io.github.snapetech_org.kwing.tabs"
        AC.ActionCollection.action: "previous_workspace"
        enabled: appWindow.terminalActionsEnabled
        onTriggered: appWindow.windowManager.switchPreviousWorkspace()
    }

    Kirigami.Action {
        id: consoleToolsAction
        objectName: "consoleToolsAction"
        AC.ActionCollection.collection: "io.github.snapetech_org.kwing.tabs"
        AC.ActionCollection.action: "console_tools"
        enabled: appWindow.terminalActionsEnabled
        onTriggered: refs.consoleToolsDialog.load().open()
    }

    Kirigami.Action {
        id: commandTimelineAction
        objectName: "commandTimelineAction"
        text: KI18n.i18nc("@action:inmenu", "Command Timeline…")
        icon.name: "view-history"
        enabled: appWindow.terminalActionsEnabled && !!appWindow.currentSession && !appWindow.currentSession.privatePane
        onTriggered: {
            const timelineDialog = refs.commandTimelineDialog.load();
            timelineDialog.session = appWindow.currentSession;
            timelineDialog.open();
        }
    }

    Kirigami.Action {
        id: attentionHistoryAction
        objectName: "attentionHistoryAction"
        text: KI18n.i18nc("@action:inmenu", "Attention History…")
        icon.name: "notifications"
        enabled: !appWindow.desktopIntegration.windowBlocked && !refs.attentionHistoryDialog.showing && appWindow.desktopIntegration.attentionHistory.length > 0
        onTriggered: refs.attentionHistoryDialog.load().open()
    }

    Kirigami.Action {
        id: remoteSystemAction
        objectName: "remoteSystemAction"
        text: KI18n.i18nc("@action:inmenu", "Remote Linux System…")
        icon.name: "network-server"
        enabled: appWindow.terminalActionsEnabled
        onTriggered: refs.remoteSystemDialog.load().open()
    }

    Kirigami.Action {
        id: remoteFilesAction
        objectName: "remoteFilesAction"
        icon.name: "folder-remote"
        text: appWindow.remoteBrowser?.transferring ? KI18n.i18nc("@action:inmenu", "Remote Files (transferring)…")
            : KI18n.i18nc("@action:inmenu", "Remote Files (SFTP)…")
        enabled: appWindow.terminalActionsEnabled
        onTriggered: {
            if (!appWindow.remoteBrowser) appWindow.remoteBrowser = refs.remoteBrowserComponent.createObject(appWindow) as RemoteFiles;
            if (appWindow.remoteBrowser) refs.remoteFilesDialog.load().open();
        }
    }

    Kirigami.Action {
        id: sshAgentAction
        objectName: "sshAgentAction"
        text: KI18n.i18nc("@action:inmenu", "SSH Key Agent…")
        icon.name: "dialog-password"
        enabled: appWindow.terminalActionsEnabled
        onTriggered: refs.sshAgentDialog.load().open()
    }

    Kirigami.Action {
        id: credentialVaultAction
        objectName: "credentialVaultAction"
        text: KI18n.i18nc("@action:inmenu", "Credential Vault…")
        icon.name: "password-show-off"
        enabled: appWindow.terminalActionsEnabled
        onTriggered: refs.credentialVaultDialog.load().open()
    }

    Kirigami.Action {
        id: teamTransferAction
        objectName: "teamTransferAction"
        text: appWindow.continuousProfileSync.active || appWindow.accountProfileSync.active ? KI18n.i18nc("@action:inmenu", "Encrypted Team Workflows (sync active)…") : KI18n.i18nc("@action:inmenu", "Encrypted Team Workflows…")
        icon.name: "document-encrypt"
        enabled: appWindow.terminalActionsEnabled
        onTriggered: refs.teamTransferDialog.load().open()
    }

    Kirigami.Action {
        id: projectToolsAction
        objectName: "projectToolsAction"
        text: KI18n.i18nc("@action:inmenu", "Projects, Consoles & Extensions…")
        icon.name: "folder-development"
        enabled: appWindow.terminalActionsEnabled
        onTriggered: refs.projectToolsDialog.load().open()
    }

    Kirigami.Action {
        id: sessionShareAction
        objectName: "sessionShareAction"
        text: appWindow.sessionSharing?.hosting || appWindow.sessionSharing?.joining ? KI18n.i18nc("@action:inmenu", "Session Sharing (active)…") : KI18n.i18nc("@action:inmenu", "Secure Session Sharing…")
        icon.name: "network-workgroup"
        enabled: appWindow.terminalActionsEnabled
        onTriggered: {
            if (!appWindow.sessionSharing) appWindow.sessionSharing = refs.sessionSharingComponent.createObject(appWindow) as SessionShare;
            if (appWindow.sessionSharing) refs.sessionShareDialog.load().open();
        }
    }

    Kirigami.Action {
        id: managedTunnelAction
        objectName: "managedTunnelAction"
        icon.name: "network-connect"
        text: (appWindow.managedTunnels?.activeCount ?? 0) > 0 ? KI18n.i18nc("@action:inmenu", "Managed SSH Tunnels (%1 active)…", appWindow.managedTunnels.activeCount)
            : KI18n.i18nc("@action:inmenu", "Managed SSH Tunnels…")
        enabled: appWindow.terminalActionsEnabled
        onTriggered: {
            if (!appWindow.managedTunnels) appWindow.managedTunnels = refs.managedTunnelsComponent.createObject(appWindow) as ManagedTunnels;
            if (appWindow.managedTunnels) refs.managedTunnelDialog.load().open();
        }
    }

    Kirigami.Action {
        id: sshAction
        objectName: "sshAction"
        AC.ActionCollection.collection: "io.github.snapetech_org.kwing.tabs"
        AC.ActionCollection.action: "ssh_connections"
        enabled: appWindow.terminalActionsEnabled
        onTriggered: refs.sshDialog.load().open()
    }

    Kirigami.Action {
        id: sessionDetailsAction
        objectName: "sessionDetailsAction"
        AC.ActionCollection.collection: "io.github.snapetech_org.kwing.terminal"
        AC.ActionCollection.action: "session_details"
        enabled: appWindow.terminalActionsEnabled && !!appWindow.currentSession
        onTriggered: refs.detailsDialog.load().open()
    }

    Kirigami.Action {
        id: copyAction

        objectName: "copyAction"
        AC.ActionCollection.collection: "io.github.snapetech_org.kwing.terminal"
        AC.ActionCollection.action: "copy"
        enabled: appWindow.terminalActionsEnabled && appWindow.terminal.hasSelection

        onTriggered: appWindow.terminal.copy()
    }

    Kirigami.Action {
        id: pasteAction

        objectName: "pasteAction"
        AC.ActionCollection.collection: "io.github.snapetech_org.kwing.terminal"
        AC.ActionCollection.action: "paste"
        enabled: appWindow.terminalActionsEnabled && appWindow.currentSession && appWindow.currentSession.active && !appWindow.currentSession.readOnly

        onTriggered: appWindow.terminal.paste()
    }

    Kirigami.Action {
        id: pasteSelectionAction

        objectName: "pasteSelectionAction"
        AC.ActionCollection.collection: "io.github.snapetech_org.kwing.terminal"
        AC.ActionCollection.action: "paste_selection"
        enabled: appWindow.terminalActionsEnabled && appWindow.currentSession && appWindow.currentSession.active && !appWindow.currentSession.readOnly

        onTriggered: appWindow.terminal.pasteSelection()
    }

    Kirigami.Action {
        id: pasteHistoryAction

        objectName: "pasteHistoryAction"
        AC.ActionCollection.collection: "io.github.snapetech_org.kwing.terminal"
        AC.ActionCollection.action: "paste_history"
        enabled: appWindow.terminalActionsEnabled && !!appWindow.currentSession && !appWindow.currentSession.privatePane && !appWindow.currentSession.privilegeBoundary

        onTriggered: appWindow.showClipboardHistory()
    }

    Kirigami.Action {
        id: selectAllAction

        objectName: "selectAllAction"
        AC.ActionCollection.collection: "io.github.snapetech_org.kwing.terminal"
        AC.ActionCollection.action: "select_all"
        enabled: appWindow.terminalActionsEnabled

        onTriggered: appWindow.terminal.selectAll()
    }

    Kirigami.Action {
        id: selectionModeAction

        objectName: "selectionModeAction"
        AC.ActionCollection.collection: "io.github.snapetech_org.kwing.terminal"
        AC.ActionCollection.action: "selection_mode"
        enabled: appWindow.terminalActionsEnabled
        checkable: true
        checked: appWindow.terminal && appWindow.terminal.keyboardSelectionMode

        onTriggered: {
            appWindow.terminal.toggleSelectionMode();
            appWindow.focusTerminal();
        }
    }

    Kirigami.Action {
        id: saveOutputAction

        objectName: "saveOutputAction"
        AC.ActionCollection.collection: "io.github.snapetech_org.kwing.terminal"
        AC.ActionCollection.action: "save_output"
        enabled: appWindow.terminalActionsEnabled && appWindow.currentSession

        onTriggered: {
            const saveDialog = appWindow.outputSaveDialog();
            if (!saveDialog) return;
            saveDialog.targetSession = appWindow.currentSession;
            saveDialog.selectionRevision = "";
            saveDialog.open();
        }
    }

    Kirigami.Action {
        id: saveSelectedOutputAction
        objectName: "saveSelectedOutputAction"
        AC.ActionCollection.collection: "io.github.snapetech_org.kwing.terminal"
        AC.ActionCollection.action: "save_selected_output"
        enabled: appWindow.terminalActionsEnabled && !!appWindow.currentSession && !!appWindow.terminal?.hasSelection
        onTriggered: {
            const revision = appWindow.desktopIntegration.selectionExportRevision(appWindow.currentSession);
            if (revision.length === 0) return;
            const saveDialog = appWindow.outputSaveDialog();
            if (!saveDialog) return;
            saveDialog.targetSession = appWindow.currentSession;
            saveDialog.selectionRevision = revision;
            saveDialog.open();
        }
    }

    Kirigami.Action {
        id: saveRedactedOutputAction
        objectName: "saveRedactedOutputAction"
        AC.ActionCollection.collection: "io.github.snapetech_org.kwing.terminal"
        AC.ActionCollection.action: "save_redacted_output"
        enabled: appWindow.terminalActionsEnabled && !!appWindow.currentSession && !appWindow.currentSession.privatePane
        onTriggered: {
            let revision = "";
            let selectionNote = "";
            if (appWindow.terminal?.hasSelection) {
                revision = appWindow.desktopIntegration.selectionExportRevision(appWindow.currentSession);
                if (revision.length === 0) {
                    selectionNote = KI18n.i18nc("@info", "The selection could not be reviewed. You can still preview retained history.");
                    appWindow.desktopIntegration.clearError();
                }
            }
            const dialog = refs.redactedOutputDialog.load();
            dialog.session = appWindow.currentSession;
            dialog.selectionRevision = revision;
            dialog.open();
            dialog.message = selectionNote;
        }
    }

    Kirigami.Action {
        id: printSelectionAction
        objectName: "printSelectionAction"
        AC.ActionCollection.collection: "io.github.snapetech_org.kwing.terminal"
        AC.ActionCollection.action: "print_selection"
        enabled: appWindow.terminalActionsEnabled && !!appWindow.currentSession && !appWindow.currentSession.privatePane && !!appWindow.terminal?.hasSelection
        onTriggered: {
            const revision = appWindow.desktopIntegration.selectionExportRevision(appWindow.currentSession);
            if (revision.length > 0) appWindow.desktopIntegration.printSelectedText(appWindow.currentSession, revision);
            appWindow.focusTerminal();
        }
    }

    Kirigami.Action {
        id: clearHistoryAction

        objectName: "clearHistoryAction"
        AC.ActionCollection.collection: "io.github.snapetech_org.kwing.terminal"
        AC.ActionCollection.action: "clear_history"
        enabled: appWindow.terminalActionsEnabled && appWindow.currentSession

        onTriggered: appWindow.reviewPane("clear")
    }

    Kirigami.Action {
        id: resetTerminalAction

        objectName: "resetTerminalAction"
        AC.ActionCollection.collection: "io.github.snapetech_org.kwing.terminal"
        AC.ActionCollection.action: "reset_terminal"
        enabled: appWindow.terminalActionsEnabled && appWindow.currentSession

        onTriggered: appWindow.reviewPane("reset")
    }

    Kirigami.Action {
        id: findAction

        objectName: "findAction"
        AC.ActionCollection.collection: "io.github.snapetech_org.kwing.terminal"
        AC.ActionCollection.action: "find"
        enabled: appWindow.terminalActionsEnabled

        onTriggered: appWindow.showFind()
    }

    Kirigami.Action {
        id: findNextAction

        objectName: "findNextAction"
        AC.ActionCollection.collection: "io.github.snapetech_org.kwing.terminal"
        AC.ActionCollection.action: "edit_find_next"
        enabled: appWindow.terminalActionsEnabled && appWindow.findVisible && refs.findBarLoader.item?.activeFocus && (refs.findBarLoader.item?.text.length ?? 0) > 0

        onTriggered: appWindow.search(true)
    }

    Kirigami.Action {
        id: findPreviousAction

        objectName: "findPreviousAction"
        AC.ActionCollection.collection: "io.github.snapetech_org.kwing.terminal"
        AC.ActionCollection.action: "edit_find_prev"
        enabled: appWindow.terminalActionsEnabled && appWindow.findVisible && refs.findBarLoader.item?.activeFocus && (refs.findBarLoader.item?.text.length ?? 0) > 0

        onTriggered: appWindow.search(false)
    }

    Kirigami.Action {
        id: scrollLineUpAction

        objectName: "scrollLineUpAction"
        AC.ActionCollection.collection: "io.github.snapetech_org.kwing.terminal"
        AC.ActionCollection.action: "scroll_line_up"
        enabled: appWindow.historyScrollActionsEnabled

        onTriggered: appWindow.terminal.scrollLines(-1)
    }

    Kirigami.Action {
        id: scrollLineDownAction

        objectName: "scrollLineDownAction"
        AC.ActionCollection.collection: "io.github.snapetech_org.kwing.terminal"
        AC.ActionCollection.action: "scroll_line_down"
        enabled: appWindow.historyScrollActionsEnabled

        onTriggered: appWindow.terminal.scrollLines(1)
    }

    Kirigami.Action {
        id: scrollPageUpAction

        objectName: "scrollPageUpAction"
        AC.ActionCollection.collection: "io.github.snapetech_org.kwing.terminal"
        AC.ActionCollection.action: "scroll_page_up"
        enabled: appWindow.historyScrollActionsEnabled

        onTriggered: appWindow.terminal.scrollPages(-1)
    }

    Kirigami.Action {
        id: scrollPageDownAction

        objectName: "scrollPageDownAction"
        AC.ActionCollection.collection: "io.github.snapetech_org.kwing.terminal"
        AC.ActionCollection.action: "scroll_page_down"
        enabled: appWindow.historyScrollActionsEnabled

        onTriggered: appWindow.terminal.scrollPages(1)
    }

    Kirigami.Action {
        id: previousPromptAction

        objectName: "previousPromptAction"
        AC.ActionCollection.collection: "io.github.snapetech_org.kwing.terminal"
        AC.ActionCollection.action: "previous_prompt"
        enabled: appWindow.terminalActionsEnabled && appWindow.currentSession

        onTriggered: appWindow.currentSession.scrollPrompt(-1)
    }

    Kirigami.Action {
        id: nextPromptAction

        objectName: "nextPromptAction"
        AC.ActionCollection.collection: "io.github.snapetech_org.kwing.terminal"
        AC.ActionCollection.action: "next_prompt"
        enabled: appWindow.terminalActionsEnabled && appWindow.currentSession

        onTriggered: appWindow.currentSession.scrollPrompt(1)
    }

    Kirigami.Action {
        id: copyCommandOutputAction

        objectName: "copyCommandOutputAction"
        AC.ActionCollection.collection: "io.github.snapetech_org.kwing.terminal"
        AC.ActionCollection.action: "copy_command_output"
        enabled: appWindow.terminalActionsEnabled && appWindow.currentSession

        onTriggered: {
            if (!appWindow.terminal.copyCommandOutput())
                appWindow.showPassiveNotification(KI18n.i18nc("@info", "No command output is marked by the shell in retained history."));
        }
    }

    Kirigami.Action {
        id: selectCommandOutputAction

        objectName: "selectCommandOutputAction"
        AC.ActionCollection.collection: "io.github.snapetech_org.kwing.terminal"
        AC.ActionCollection.action: "select_command_output"
        enabled: appWindow.terminalActionsEnabled && appWindow.currentSession && !appWindow.currentSession.alternateScreen

        onTriggered: {
            if (!appWindow.terminal.selectCommandOutput())
                appWindow.showPassiveNotification(KI18n.i18nc("@info", "No marked command output is available in retained history."));
        }
    }

    Kirigami.Action {
        id: openDirectoryAction

        objectName: "openDirectoryAction"
        AC.ActionCollection.collection: "io.github.snapetech_org.kwing.terminal"
        AC.ActionCollection.action: "open_directory"
        enabled: appWindow.terminalActionsEnabled && appWindow.currentSession

        onTriggered: appWindow.desktopIntegration.openCurrentDirectory(appWindow.currentSession)
    }

    Kirigami.Action {
        id: openLinkChooserAction

        objectName: "openLinkChooserAction"
        AC.ActionCollection.collection: "io.github.snapetech_org.kwing.terminal"
        AC.ActionCollection.action: "open_link_chooser"
        enabled: appWindow.terminalActionsEnabled

        onTriggered: appWindow.showChooser(true)
    }

    Kirigami.Action {
        id: quickSelectAction

        objectName: "quickSelectAction"
        AC.ActionCollection.collection: "io.github.snapetech_org.kwing.terminal"
        AC.ActionCollection.action: "quick_select_text"
        enabled: appWindow.terminalActionsEnabled

        onTriggered: appWindow.showQuickSelect(false)
    }

    Kirigami.Action {
        id: quickSelectWordsAction

        objectName: "quickSelectWordsAction"
        AC.ActionCollection.collection: "io.github.snapetech_org.kwing.terminal"
        AC.ActionCollection.action: "quick_select_words"
        enabled: appWindow.terminalActionsEnabled

        onTriggered: appWindow.showQuickSelect(true)
    }

    Kirigami.Action {
        id: readOnlyAction

        objectName: "readOnlyAction"
        AC.ActionCollection.collection: "io.github.snapetech_org.kwing.terminal"
        AC.ActionCollection.action: "read_only"
        enabled: appWindow.terminalActionsEnabled && appWindow.currentSession
        checkable: true
        checked: appWindow.currentSession ? appWindow.currentSession.readOnly : false

        onTriggered: appWindow.currentSession.readOnly = !appWindow.currentSession.readOnly
    }

    Kirigami.Action {
        id: inputBufferAction

        objectName: "inputBufferAction"
        AC.ActionCollection.collection: "io.github.snapetech_org.kwing.terminal"
        AC.ActionCollection.action: "toggle_input_buffering"
        text: appWindow.currentSession?.inputBuffering
            ? KI18n.i18nc("@action", "Stop Buffering and Send")
            : KI18n.i18nc("@action", "Buffer Typed Input")
        enabled: appWindow.terminalActionsEnabled && appWindow.currentSession?.state === TerminalComponents.Session.Running
            && !appWindow.currentSession?.readOnly && !appWindow.currentSession?.privatePane
        checkable: true
        checked: appWindow.currentSession?.inputBuffering ?? false
        Accessible.description: checked
            ? KI18n.i18nc("@info:accessibility", "%1 bytes are held in this pane", appWindow.currentSession?.bufferedInputBytes ?? 0)
            : ""

        onTriggered: {
            const session = appWindow.currentSession;
            if (session) session.setInputBuffering(!session.inputBuffering);
        }
    }

    Kirigami.Action {
        id: toggleBackgroundOpacityAction

        objectName: "toggleBackgroundOpacityAction"
        AC.ActionCollection.collection: "io.github.snapetech_org.kwing.terminal"
        AC.ActionCollection.action: "toggle_background_opacity"
        enabled: appWindow.terminalActionsEnabled && appWindow.currentSession
            && (appWindow.currentSession.backgroundTransparencySuppressed || appWindow.configuredBackgroundOpacity < 1)
        checkable: true
        checked: appWindow.currentSession && !appWindow.currentSession.backgroundTransparencySuppressed && appWindow.configuredBackgroundOpacity < 1

        onTriggered: appWindow.currentSession.toggleBackgroundTransparency()
    }

    Kirigami.Action {
        id: monitorActivityAction

        objectName: "monitorActivityAction"
        AC.ActionCollection.collection: "io.github.snapetech_org.kwing.terminal"
        AC.ActionCollection.action: "monitor_activity"
        enabled: appWindow.terminalActionsEnabled && appWindow.currentSession && appWindow.currentSession.active
        checkable: true
        checked: appWindow.currentSession ? appWindow.currentSession.monitorActivity : false

        onTriggered: appWindow.currentSession.monitorActivity = !appWindow.currentSession.monitorActivity
    }

    Kirigami.Action {
        id: monitorSilenceAction

        objectName: "monitorSilenceAction"
        AC.ActionCollection.collection: "io.github.snapetech_org.kwing.terminal"
        AC.ActionCollection.action: "monitor_silence"
        enabled: appWindow.terminalActionsEnabled && appWindow.currentSession && appWindow.currentSession.active
        checkable: true
        checked: appWindow.currentSession ? appWindow.currentSession.monitorSilence : false

        onTriggered: appWindow.currentSession.monitorSilence = !appWindow.currentSession.monitorSilence
    }

    Kirigami.Action {
        id: fullscreenAction

        objectName: "fullscreenAction"
        AC.ActionCollection.collection: "io.github.snapetech_org.kwing.tabs"
        AC.ActionCollection.action: "fullscreen"
        enabled: appWindow.terminalActionsEnabled
        checkable: true
        checked: appWindow.visibility === Window.FullScreen

        onTriggered: appWindow.desktopIntegration.toggleFullScreen()
    }

    Kirigami.Action {
        id: focusModeAction

        objectName: "focusModeAction"
        AC.ActionCollection.collection: "io.github.snapetech_org.kwing.tabs"
        AC.ActionCollection.action: "focus_mode"
        enabled: appWindow.terminalActionsEnabled
        checkable: true
        checked: appWindow.focusMode

        onTriggered: {
            appWindow.focusMode = checked;
            appWindow.focusTerminal();
        }
    }

    Kirigami.Action {
        id: zoomInAction

        objectName: "zoomInAction"
        AC.ActionCollection.collection: "io.github.snapetech_org.kwing.terminal"
        AC.ActionCollection.action: "view_zoom_in"
        enabled: appWindow.terminalActionsEnabled

        onTriggered: appWindow.terminal.zoomIn()
    }

    Kirigami.Action {
        id: zoomOutAction

        objectName: "zoomOutAction"
        AC.ActionCollection.collection: "io.github.snapetech_org.kwing.terminal"
        AC.ActionCollection.action: "view_zoom_out"
        enabled: appWindow.terminalActionsEnabled

        onTriggered: appWindow.terminal.zoomOut()
    }

    Kirigami.Action {
        id: resetZoomAction

        objectName: "resetZoomAction"
        AC.ActionCollection.collection: "io.github.snapetech_org.kwing.terminal"
        AC.ActionCollection.action: "reset_zoom"
        enabled: appWindow.terminalActionsEnabled

        onTriggered: appWindow.terminal.resetZoom()
    }

    Kirigami.Action {
        id: defaultFontSizeAction
        objectName: "defaultFontSizeAction"
        AC.ActionCollection.collection: "io.github.snapetech_org.kwing.terminal"
        AC.ActionCollection.action: "default_font_size"
        enabled: appWindow.terminalActionsEnabled
        onTriggered: {
            appWindow.settingsTarget = "fontSizeSetting";
            appWindow.openSettings("appearance");
        }
    }

    Kirigami.Action {
        id: saveFontSizeAction
        objectName: "saveFontSizeAction"
        AC.ActionCollection.collection: "io.github.snapetech_org.kwing.terminal"
        AC.ActionCollection.action: "save_font_size"
        enabled: appWindow.terminalActionsEnabled && !appWindow.appSettings.fontSizeLocked
            && (appWindow.appSettings.followsSystemFontSize || appWindow.terminal.effectiveFontPointSize !== appWindow.appSettings.fontPointSize)

        onTriggered: {
            const points = appWindow.terminal.effectiveFontPointSize;
            if (appWindow.appSettings.saveFontSize(points)) {
                appWindow.showPassiveNotification(KI18n.i18nc("@info", "Default font size saved: %1 pt", points.toLocaleString(Qt.locale(), 'f', 1)));
            } else {
                appWindow.showPassiveNotification(KI18n.i18nc("@info", "Could not save the default font size. Check your configuration file permissions."));
            }
            appWindow.focusTerminal();
        }
    }

    Kirigami.Action {
        id: autoHideTabBarAction

        objectName: "autoHideTabBarAction"
        AC.ActionCollection.collection: "io.github.snapetech_org.kwing.tabs"
        AC.ActionCollection.action: "auto_hide_tab_bar"
        enabled: appWindow.terminalActionsEnabled && !appWindow.appSettings.isAutoHideTabBarImmutable
        checkable: true
        checked: appWindow.appSettings.autoHideTabBar

        onTriggered: {
            appWindow.appSettings.autoHideTabBar = checked;
            appWindow.appSettings.saveChanges();
            appWindow.focusTerminal();
        }
    }

    Kirigami.Action {
        id: settingsAction

        objectName: "settingsAction"
        AC.ActionCollection.collection: "org.kde.globalactions"
        AC.ActionCollection.action: AC.StandardActionData.Preferences
        enabled: appWindow.terminalActionsEnabled

        onTriggered: appWindow.openSettings("")
    }

    Kirigami.Action {
        id: notificationsAction

        objectName: "notificationsAction"
        AC.ActionCollection.collection: "org.kde.globalactions"
        AC.ActionCollection.action: "options_configure_notifications"
        // Remove these suppressions when KNotifications adds qmltypes for this singleton.
        enabled: appWindow.terminalActionsEnabled && KNotification.NotificationConfiguration.isAvailable // qmllint disable unresolved-type missing-property

        onTriggered: KNotification.NotificationConfiguration.show() // qmllint disable unresolved-type missing-property
    }

    Kirigami.Action {
        id: menuAction

        objectName: "menuAction"
        AC.ActionCollection.collection: "org.kde.globalactions"
        AC.ActionCollection.action: "menu"
        enabled: appWindow.terminalActionsEnabled

        onTriggered: {
            if (appWindow.useLocalMenuBar) {
                appWindow.revealTraditionalMenu();
                const menuBar = refs.traditionalMenuLoader.item;
                menuBar?.fileMenu.open();
            } else {
                refs.menuButton.openMenu();
            }
        }
    }

    Kirigami.Action {
        id: applicationQuitAction

        objectName: "quitAction"
        AC.ActionCollection.collection: "org.kde.globalactions"
        AC.ActionCollection.action: "quit"
        enabled: appWindow.terminalActionsEnabled

        onTriggered: appWindow.sessionModel.closeApplication()
    }

    Kirigami.Action {
        objectName: "findActionAction"
        AC.ActionCollection.collection: "org.kde.globalactions"
        AC.ActionCollection.action: "FindAction"
        enabled: appWindow.terminalActionsEnabled
    }

    Kirigami.Action {
        objectName: "configureShortcutsAction"
        AC.ActionCollection.collection: "org.kde.globalactions"
        AC.ActionCollection.action: AC.StandardActionData.KeyBindings
        enabled: appWindow.terminalActionsEnabled
    }

    Kirigami.Action {
        id: workflowHelpAction
        objectName: "workflowHelpAction"
        AC.ActionCollection.collection: "org.kde.globalactions"
        AC.ActionCollection.action: "workflow_help"
        enabled: !appWindow.desktopIntegration.windowBlocked && !refs.workflowHelpDialog.showing
        onTriggered: appWindow.showWorkflowHelp()
    }

    Kirigami.Action {
        id: gettingStartedAction
        objectName: "gettingStartedAction"
        AC.ActionCollection.collection: "org.kde.globalactions"
        AC.ActionCollection.action: "getting_started"
        enabled: !appWindow.desktopIntegration.windowBlocked && !refs.gettingStartedDialog.showing
        onTriggered: appWindow.showGettingStarted()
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

}
