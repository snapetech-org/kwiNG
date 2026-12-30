# SPDX-FileCopyrightText: 2026 Eike Hein <hein@kde.org>
# SPDX-License-Identifier: BSD-2-Clause

include(ECMAddTests)
find_program(DBUS_RUN_SESSION_EXECUTABLE dbus-run-session REQUIRED)
set(private_bus_config ${CMAKE_CURRENT_SOURCE_DIR}/cli-session-bus.conf)

function(kwi_add_test_program name)
    add_executable(${name} ${name}.cpp)
    target_link_libraries(${name} PRIVATE Qt6::Test ${ARGN})
    target_compile_definitions(${name} PRIVATE QT_FORCE_ASSERTS)
    ecm_mark_as_test(${name})
endfunction()

function(kwi_add_application_test name)
    kwi_add_test_program(${name} ${ARGN})
    add_test(NAME ${name} COMMAND ${DBUS_RUN_SESSION_EXECUTABLE} -- $<TARGET_FILE:${name}>)
endfunction()

set(policy_tests automationgrantstoretest clipboardhistorystoretest containerparsingtest containerregistrytest launchsettingstest terminalpresetstest terminalsettingstest sessionmodeltest terminaltabtest)
foreach(test IN LISTS policy_tests)
    kwi_add_application_test(${test} kwi-core)
endforeach()
target_link_libraries(sessionmodeltest PRIVATE KF6::CoreAddons Qt6::Network)
add_test(NAME workflowfeatures COMMAND ${DBUS_RUN_SESSION_EXECUTABLE} -- $<TARGET_FILE:sessionmodeltest>
    paneLookupUsesStableIdentity tabOrganizationAndSafeReopen managedTunnelLifecycle remoteFileUrlAndQueuePolicy commandTimelineSemantics remoteSystemSnapshotPolicy sshAgentPolicy liveSshAgentLifecycle credentialVaultPolicy teamRelayPolicy continuousProfileSync savedAccountPolicy projectIntegrationPolicy tmuxControlPolicy sandboxExtensionPolicy sessionSharingPolicy workflowStoreAndDraftPolicy workspaceReviewAndRestore
    crossPaneSearchAndOneShotWatch groupInputPreflight groupInputSubmit groupInputKeyboardBroadcast recordingPrivacyAndReplay indexedReplayCheckpoints recordingRedactionExport marksAndExitWatch localFileReviewAndConflict outputRulePrivacyAndCooldown workflowImportReview sshHostGroupsAndSavedRoute knownHostTrustInventoryAndRemoval runbookExecutionRecovery runbookGraphRollback runbookParametersAndParallel localSystemSnapshot sixelPreferenceAppliesToExistingSessions)
set_tests_properties(workflowfeatures PROPERTIES TIMEOUT 60 LABELS "integration;workflow" ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
add_test(NAME sessionmodel-managedTunnelRecipes COMMAND ${DBUS_RUN_SESSION_EXECUTABLE} --config-file=${private_bus_config}
    -- $<TARGET_FILE:sessionmodeltest> managedTunnelRecipes)
set_tests_properties(sessionmodel-managedTunnelRecipes PROPERTIES TIMEOUT 30 LABELS "integration;workflow;tunnels" ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
add_test(NAME sessionmodel-confirmMultipleTabsBeforeClose COMMAND ${DBUS_RUN_SESSION_EXECUTABLE} -- $<TARGET_FILE:sessionmodeltest> confirmsMultipleTabsBeforeClosingWindow)
set_tests_properties(sessionmodel-confirmMultipleTabsBeforeClose PROPERTIES TIMEOUT 60 LABELS "integration;application" ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
add_test(NAME sessionmodel-batchClosePreservesPinnedTabs COMMAND ${DBUS_RUN_SESSION_EXECUTABLE} -- $<TARGET_FILE:sessionmodeltest> closesOtherAndFollowingTabsPreservingPins)
set_tests_properties(sessionmodel-batchClosePreservesPinnedTabs PROPERTIES TIMEOUT 60 LABELS "integration;application" ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
add_test(NAME remote-workflows-live COMMAND ${DBUS_RUN_SESSION_EXECUTABLE} -- $<TARGET_FILE:sessionmodeltest> liveRemoteWorkflows)
set_tests_properties(remote-workflows-live PROPERTIES TIMEOUT 150 LABELS "integration;remote" ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
add_test(NAME remote-group-input-live COMMAND ${DBUS_RUN_SESSION_EXECUTABLE} -- $<TARGET_FILE:sessionmodeltest> groupInputRemoteKeyboardBroadcast)
set_tests_properties(remote-group-input-live PROPERTIES TIMEOUT 60 LABELS "integration;remote;broadcast" ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
set_tests_properties(${policy_tests} PROPERTIES TIMEOUT 60 ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
set_tests_properties(launchsettingstest PROPERTIES LABELS "unit;launch")
set_tests_properties(terminalpresetstest PROPERTIES LABELS "integration;settings")
set_tests_properties(terminalsettingstest PROPERTIES LABELS "unit;settings")
set_tests_properties(sessionmodeltest PROPERTIES LABELS "integration;application")
set_tests_properties(terminaltabtest PROPERTIES LABELS "unit;application")

if(BUILD_APP)
    # Desktop services activated by GUI tests can outlive the test and hold CTest's output pipes open.
    add_executable(applicationtest applicationtest.cpp)
    target_link_libraries(applicationtest PRIVATE Qt6::Test kwi-ui Qt6::Widgets KirigamiApp)
    target_compile_definitions(applicationtest PRIVATE QT_FORCE_ASSERTS)
    ecm_mark_as_test(applicationtest)
    foreach(workflow IN ITEMS keyboardTabsAndSearch actionPicker keyboardPanes keyboardShortcutModes keyboardRouteInspectorLayers livePaneHistorySearch windowsTerminalPresetImportReview kittyPresetImportReview tabbySshProfileImportReview termiusCsvHostImportReview openSshConfigHostImportReview windowsTerminalDesktopWallpaperSource windowsTerminalIntenseTextStyle windowsTerminalBuiltInPaletteCatalog terminalThemeImport ghosttyLightDarkThemeImport kittyAutomaticThemeImport closePaneButton detachPreservesSession pastePreview gettingStartedTour desktopWallpaperFallback desktopWallpaperPreferences desktopWallpaperReuse automationSettingsCreateAndRevokeFocusGrant groupInputKeyboardBroadcastReview)
        add_test(NAME application-${workflow}
            COMMAND ${DBUS_RUN_SESSION_EXECUTABLE} --config-file=${private_bus_config} -- $<TARGET_FILE:applicationtest> ${workflow})
        set_tests_properties(application-${workflow} PROPERTIES
            TIMEOUT 60 LABELS "integration;application;gui" RESOURCE_LOCK kwi_gui)
    endforeach()

    kwi_add_test_program(windowmanagertest kwi-ui Qt6::Widgets KirigamiApp KF6::I18nQml)
    add_test(NAME windowmanagertest COMMAND ${DBUS_RUN_SESSION_EXECUTABLE}
        --config-file=${private_bus_config} -- $<TARGET_FILE:windowmanagertest>)
    set_tests_properties(windowmanagertest PROPERTIES TIMEOUT 90 LABELS "integration;application;gui" RESOURCE_LOCK kwi_gui)

    add_test(NAME windowmanager-privatePaneAutomation COMMAND ${DBUS_RUN_SESSION_EXECUTABLE}
        --config-file=${private_bus_config} -- $<TARGET_FILE:windowmanagertest> privatePaneAutomation)
    add_test(NAME windowmanager-fullWorkspaceHistorySearch COMMAND ${DBUS_RUN_SESSION_EXECUTABLE}
        --config-file=${private_bus_config} -- $<TARGET_FILE:windowmanagertest> fullWorkspaceHistorySearch)
    add_test(NAME windowmanager-workflowDialogs COMMAND ${DBUS_RUN_SESSION_EXECUTABLE}
        --config-file=${private_bus_config} -- $<TARGET_FILE:windowmanagertest> workflowDialogs)
    add_test(NAME windowmanager-pasteTabConversionPrompt COMMAND ${DBUS_RUN_SESSION_EXECUTABLE}
        --config-file=${private_bus_config} -- $<TARGET_FILE:windowmanagertest> pasteTabConversionPrompt)
    add_test(NAME windowmanager-nativeMarkdownSelectionPreview COMMAND ${DBUS_RUN_SESSION_EXECUTABLE}
        --config-file=${private_bus_config} -- $<TARGET_FILE:windowmanagertest> nativeMarkdownSelectionPreview)
    add_test(NAME windowmanager-terminalFileTransferQueue COMMAND ${DBUS_RUN_SESSION_EXECUTABLE}
        --config-file=${private_bus_config} -- $<TARGET_FILE:windowmanagertest> terminalFileTransferQueue)
    add_test(NAME windowmanager-clipboardHistoryScopes COMMAND ${DBUS_RUN_SESSION_EXECUTABLE}
        --config-file=${private_bus_config} -- $<TARGET_FILE:windowmanagertest> clipboardHistoryScopes)
    add_test(NAME windowmanager-workspaceSetRoundTrip COMMAND ${DBUS_RUN_SESSION_EXECUTABLE}
        --config-file=${private_bus_config} -- $<TARGET_FILE:windowmanagertest> workspaceSetRoundTrip)
    add_test(NAME windowmanager-workspaceSetLiveSwitch COMMAND ${DBUS_RUN_SESSION_EXECUTABLE}
        --config-file=${private_bus_config} -- $<TARGET_FILE:windowmanagertest> workspaceSetLiveSwitch)
    add_test(NAME windowmanager-workspaceSetCrashRecovery COMMAND ${DBUS_RUN_SESSION_EXECUTABLE}
        --config-file=${private_bus_config} -- $<TARGET_FILE:windowmanagertest> workspaceSetCrashRecovery)
    add_test(NAME windowmanager-tabWidthModesAndCompactGeometry COMMAND ${DBUS_RUN_SESSION_EXECUTABLE}
        --config-file=${private_bus_config} -- $<TARGET_FILE:windowmanagertest> tabWidthModesAndCompactGeometry)
    add_test(NAME windowmanager-newTabPositionBehavior COMMAND ${DBUS_RUN_SESSION_EXECUTABLE}
        --config-file=${private_bus_config} -- $<TARGET_FILE:windowmanagertest> newTabPositionBehavior)
    add_test(NAME windowmanager-tabVisibilityInFullscreen COMMAND ${DBUS_RUN_SESSION_EXECUTABLE}
        --config-file=${private_bus_config} -- $<TARGET_FILE:windowmanagertest> tabVisibilityInFullscreen)
    add_test(NAME windowmanager-multiTabCloseConfirmationDialog COMMAND ${DBUS_RUN_SESSION_EXECUTABLE}
        --config-file=${private_bus_config} -- $<TARGET_FILE:windowmanagertest> multiTabCloseConfirmationDialog)
    add_test(NAME windowmanager-alwaysOnTopPreferenceAppliesToWindows COMMAND ${DBUS_RUN_SESSION_EXECUTABLE}
        --config-file=${private_bus_config} -- $<TARGET_FILE:windowmanagertest> alwaysOnTopPreferenceAppliesToWindows)
    add_test(NAME windowmanager-activeTerminalWindowTitlePreference COMMAND ${DBUS_RUN_SESSION_EXECUTABLE}
        --config-file=${private_bus_config} -- $<TARGET_FILE:windowmanagertest> activeTerminalWindowTitlePreference)
    add_test(NAME windowmanager-tabRowAcrylicMaterial COMMAND ${DBUS_RUN_SESSION_EXECUTABLE}
        --config-file=${private_bus_config} -- $<TARGET_FILE:windowmanagertest> tabRowAcrylicMaterial)
    add_test(NAME windowmanager-newTabPresetMenuFolders COMMAND ${DBUS_RUN_SESSION_EXECUTABLE}
        --config-file=${private_bus_config} -- $<TARGET_FILE:windowmanagertest> newTabPresetMenuFolders)
    add_test(NAME windowmanager-applicationMenu COMMAND ${DBUS_RUN_SESSION_EXECUTABLE}
        --config-file=${private_bus_config} -- $<TARGET_FILE:windowmanagertest> applicationMenuStaysVisible)

    if(KWI_EMBEDDED_CLOUD_WEB)
        kwi_add_application_test(cloudwebtest kwi-ui Qt6::Widgets Qt6::WebEngineQuick KF6::I18nQml)
        set_tests_properties(cloudwebtest PROPERTIES TIMEOUT 45 LABELS "integration;application;webengine" RESOURCE_LOCK kwi_gui)
    endif()
    kwi_add_test_program(clitest kwi-core KF6::ConfigCore Qt6::DBus)
    target_include_directories(clitest PRIVATE "${PROJECT_SOURCE_DIR}/src")
    target_compile_definitions(clitest PRIVATE KWI_EXECUTABLE_PATH="$<TARGET_FILE:kwi>")
    add_dependencies(clitest kwi)
    add_test(NAME clitest COMMAND ${DBUS_RUN_SESSION_EXECUTABLE}
        --config-file=${private_bus_config} -- $<TARGET_FILE:clitest>)
    add_test(NAME windowmanager-shortcutRouteDiagnostics COMMAND ${DBUS_RUN_SESSION_EXECUTABLE}
        --config-file=${private_bus_config} -- $<TARGET_FILE:windowmanagertest> shortcutRouteDiagnostics)
    add_test(NAME windowmanager-applicationShortcutReleasePhase COMMAND ${DBUS_RUN_SESSION_EXECUTABLE}
        --config-file=${private_bus_config} -- $<TARGET_FILE:windowmanagertest> applicationShortcutReleasePhase)
    set_tests_properties(clitest windowmanager-shortcutRouteDiagnostics windowmanager-applicationShortcutReleasePhase windowmanager-fullWorkspaceHistorySearch windowmanager-privatePaneAutomation windowmanager-workflowDialogs windowmanager-pasteTabConversionPrompt windowmanager-nativeMarkdownSelectionPreview windowmanager-terminalFileTransferQueue windowmanager-clipboardHistoryScopes windowmanager-workspaceSetRoundTrip windowmanager-workspaceSetLiveSwitch windowmanager-workspaceSetCrashRecovery windowmanager-tabWidthModesAndCompactGeometry windowmanager-newTabPositionBehavior windowmanager-tabVisibilityInFullscreen windowmanager-multiTabCloseConfirmationDialog windowmanager-alwaysOnTopPreferenceAppliesToWindows windowmanager-activeTerminalWindowTitlePreference windowmanager-tabRowAcrylicMaterial windowmanager-newTabPresetMenuFolders windowmanager-applicationMenu
        PROPERTIES TIMEOUT 60 LABELS "integration;application;gui" RESOURCE_LOCK kwi_gui
        ENVIRONMENT "QT_QPA_PLATFORM=offscreen;QT_QUICK_BACKEND=software")
endif()

if(BUILD_KPART)
    kwi_add_test_program(kpartplugintest Qt6::Widgets KF6::Parts KF6::I18n KF6::Pty)
    add_test(NAME kpartplugintest COMMAND ${DBUS_RUN_SESSION_EXECUTABLE}
        --config-file=${private_bus_config} -- $<TARGET_FILE:kpartplugintest>)
    target_compile_definitions(kpartplugintest PRIVATE KWI_PART_PLUGIN_PATH="$<TARGET_FILE:kwipart>")
    add_dependencies(kpartplugintest kwipart)
    set_tests_properties(kpartplugintest PROPERTIES TIMEOUT 60 LABELS "integration;kpart;gui" RESOURCE_LOCK kwi_gui
        ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
endif()

get_property(application_tests DIRECTORY PROPERTY TESTS)
set_tests_properties(${application_tests} PROPERTIES
    ENVIRONMENT_MODIFICATION
        "QML_IMPORT_PATH=path_list_prepend:${PROJECT_BINARY_DIR}/libs/kwi-terminal/src/qml;LD_LIBRARY_PATH=path_list_prepend:$<TARGET_FILE_DIR:kwi-terminal>;XDG_DATA_DIRS=path_list_prepend:${KWI_TEST_DATA_DIR};LANGUAGE=set:en")
