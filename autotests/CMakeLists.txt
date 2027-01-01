# SPDX-FileCopyrightText: 2026 Eike Hein <hein@kde.org>
# SPDX-License-Identifier: BSD-2-Clause

include(ECMAddTests)
find_program(DBUS_RUN_SESSION_EXECUTABLE dbus-run-session REQUIRED)
find_package(Python3 COMPONENTS Interpreter REQUIRED)
set(private_bus_config ${CMAKE_CURRENT_SOURCE_DIR}/cli-session-bus.conf)

add_test(NAME action-route-inventory
    COMMAND Python3::Interpreter ${PROJECT_SOURCE_DIR}/scripts/action-route-audit.py --check)
set_tests_properties(action-route-inventory PROPERTIES LABELS "static;application")

# The native suites always run. Add isolated keyboard tests where the optional
# matching Qt Python bindings are installed, without downloading dependencies.
execute_process(COMMAND "${Python3_EXECUTABLE}" -c "from PySide6.QtCore import qVersion; from PySide6 import QtQuick, QtTest; assert tuple(map(int, qVersion().split('.')[:2])) >= (6, 11)"
    RESULT_VARIABLE KWI_HAS_QT_TEST_BINDINGS OUTPUT_QUIET ERROR_QUIET)
if(KWI_HAS_QT_TEST_BINDINGS EQUAL 0)
    foreach(style Basic Fusion)
        add_test(NAME workspace-keyboard-${style}
            COMMAND Python3::Interpreter "${CMAKE_CURRENT_SOURCE_DIR}/workspaceaccessibility.py")
        set_tests_properties(workspace-keyboard-${style} PROPERTIES LABELS "gui;accessibility"
            ENVIRONMENT "QT_QPA_PLATFORM=offscreen;QT_QUICK_CONTROLS_STYLE=${style}")
    endforeach()
endif()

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

set(policy_tests terminalcontexttest containerparsingtest containerregistrytest launchsettingstest terminalpresetstest terminalsettingstest sessionmodeltest terminaltabtest)
foreach(test IN LISTS policy_tests)
    kwi_add_application_test(${test} kwi-core)
endforeach()
set_tests_properties(sessionmodeltest PROPERTIES TIMEOUT 180)
target_link_libraries(sessionmodeltest PRIVATE KF6::CoreAddons Qt6::DBus Qt6::Network)
add_test(NAME workflowfeatures COMMAND ${DBUS_RUN_SESSION_EXECUTABLE} -- $<TARGET_FILE:sessionmodeltest>
    paneLookupUsesStableIdentity tabOrganizationAndSafeReopen tabContextActions managedTunnelLifecycle remoteFileUrlAndQueuePolicy commandTimelineSemantics remoteSystemSnapshotPolicy sshAgentPolicy credentialVaultPolicy teamRelayPolicy continuousProfileSync savedAccountPolicy projectIntegrationPolicy tmuxControlPolicy sandboxExtensionPolicy sessionSharingPolicy workflowStoreAndDraftPolicy workspaceReviewAndRestore
    crossPaneSearchAndOneShotWatch groupInputPreflight groupInputSubmit groupCommandHistory savedInputRecipientSets inputRecipientSetPortableFiles inputRecipientTargetScopes recordingPrivacyAndReplay marksAndExitWatch localFileReviewAndConflict outputRulePrivacyAndCooldown workflowImportReview workgroupLifecycle workgroupToolbarItemsPersistPerSession workgroupDiffWaitsForChanges workgroupGitNavigatorAndFileCommand workgroupAutomaticReviewStartsOnIdle workgroupClippingsShareAndAutoSendOnce workgroupCodeReviewPromptIsShellQuoted runbookExecutionRecovery runbookGraphRollback runbookParametersAndParallel localSystemSnapshot sixelPreferenceAppliesToExistingSessions)
set_tests_properties(workflowfeatures PROPERTIES TIMEOUT 180 LABELS "integration;workflow" ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
add_test(NAME remote-workflows-live COMMAND ${DBUS_RUN_SESSION_EXECUTABLE} -- $<TARGET_FILE:sessionmodeltest> liveRemoteWorkflows)
set_tests_properties(remote-workflows-live PROPERTIES TIMEOUT 150 LABELS "integration;remote" ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
set_tests_properties(${policy_tests} PROPERTIES TIMEOUT 60 ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
set_tests_properties(launchsettingstest PROPERTIES LABELS "unit;launch")
set_tests_properties(terminalpresetstest PROPERTIES LABELS "integration;settings")
set_tests_properties(terminalsettingstest PROPERTIES LABELS "unit;settings")
set_tests_properties(sessionmodeltest PROPERTIES TIMEOUT 180 LABELS "integration;application")
set_tests_properties(terminaltabtest PROPERTIES LABELS "unit;application")

if(BUILD_APP)
    # Desktop services activated by GUI tests can outlive the test and hold CTest's output pipes open.
    add_executable(applicationtest applicationtest.cpp)
    target_link_libraries(applicationtest PRIVATE Qt6::Test kwi-ui Qt6::Widgets KirigamiApp)
    target_compile_definitions(applicationtest PRIVATE QT_FORCE_ASSERTS)
    ecm_mark_as_test(applicationtest)
    foreach(workflow IN ITEMS
            keyboardTabsAndSearch inputMethodComposition actionPicker
            startupStartsShellBeforeQml startupStartsRequestedCommandBeforeQml actionPickerFirstInput
            firstInputLatency firstShortcutLatency firstToolLatency firstSearchLatency secondWindowLatency secondWindowFirstShortcutLatency
            secondWindowActionsOnDemand presetActionsLoadAfterFirstFrame windowActionsLoadOnFirstUse keyToolBarLazyInitialization
            keyToolBarFirstUseLatency
            keyboardPanes closePaneButton detachPreservesSession pastePreview gettingStartedTour desktopWallpaperFallback
            desktopWallpaperPreferences desktopWallpaperReuse)
        add_test(NAME application-${workflow}
            COMMAND ${DBUS_RUN_SESSION_EXECUTABLE} --config-file=${private_bus_config} -- $<TARGET_FILE:applicationtest> ${workflow})
        set_tests_properties(application-${workflow} PROPERTIES
            TIMEOUT 60 LABELS "integration;application;gui" RESOURCE_LOCK kwi_gui
            ENVIRONMENT "QT_QPA_PLATFORM=offscreen;QT_QUICK_BACKEND=software")
    endforeach()

    kwi_add_test_program(windowmanagertest kwi-ui Qt6::DBus Qt6::Widgets KirigamiApp KF6::I18nQml KF6::GuiAddons KF6::Notifications)
    if(KWI_GHOSTTY_PROGRAM_STATUS_AVAILABLE)
        target_compile_definitions(windowmanagertest PRIVATE KWI_TEST_PROGRAM_STATUS)
    endif()
    add_test(NAME windowmanagertest COMMAND ${DBUS_RUN_SESSION_EXECUTABLE}
        --config-file=${private_bus_config} -- $<TARGET_FILE:windowmanagertest>)
    set_tests_properties(windowmanagertest PROPERTIES TIMEOUT 180 LABELS "integration;application;gui" RESOURCE_LOCK kwi_gui
        ENVIRONMENT "QT_QPA_PLATFORM=offscreen;QT_QUICK_BACKEND=software")

    add_test(NAME windowmanager-privatePaneAutomation COMMAND ${DBUS_RUN_SESSION_EXECUTABLE}
        --config-file=${private_bus_config} -- $<TARGET_FILE:windowmanagertest> privatePaneAutomation)
    add_test(NAME windowmanager-fullWorkspaceHistorySearch COMMAND ${DBUS_RUN_SESSION_EXECUTABLE}
        --config-file=${private_bus_config} -- $<TARGET_FILE:windowmanagertest> fullWorkspaceHistorySearch)
    add_test(NAME windowmanager-workflowDialogs COMMAND ${DBUS_RUN_SESSION_EXECUTABLE}
        --config-file=${private_bus_config} -- $<TARGET_FILE:windowmanagertest> workflowDialogs)
    add_test(NAME windowmanager-workspaceSetRoundTrip COMMAND ${DBUS_RUN_SESSION_EXECUTABLE}
        --config-file=${private_bus_config} -- $<TARGET_FILE:windowmanagertest> workspaceSetRoundTrip)
    add_test(NAME windowmanager-workspaceSetLiveSwitch COMMAND ${DBUS_RUN_SESSION_EXECUTABLE}
        --config-file=${private_bus_config} -- $<TARGET_FILE:windowmanagertest> workspaceSetLiveSwitch)
    add_test(NAME windowmanager-workspaceSetCrashRecovery COMMAND ${DBUS_RUN_SESSION_EXECUTABLE}
        --config-file=${private_bus_config} -- $<TARGET_FILE:windowmanagertest> workspaceSetCrashRecovery)
    add_test(NAME windowmanager-quickTerminalShortcutPortal COMMAND ${DBUS_RUN_SESSION_EXECUTABLE}
        --config-file=${private_bus_config} -- $<TARGET_FILE:windowmanagertest> quickTerminalShortcutPortal)
    add_test(NAME windowmanager-compactTabGeometry COMMAND ${DBUS_RUN_SESSION_EXECUTABLE}
        --config-file=${private_bus_config} -- $<TARGET_FILE:windowmanagertest> compactTabGeometry defaultFontSize searchPreferences tabBarWheel tabContextMenu tabColorDialogLoadsOnDemand bellIndicators bellBurst crossWindowPanePicker reviewPasteAndResizeTabs protectUnsavedWork)
    add_test(NAME windowmanager-tabIcons COMMAND ${DBUS_RUN_SESSION_EXECUTABLE}
        --config-file=${private_bus_config} -- $<TARGET_FILE:windowmanagertest> terminalTabIcons missingTabIconTheme)
    add_test(NAME windowmanager-applicationMenu COMMAND ${DBUS_RUN_SESSION_EXECUTABLE}
        --config-file=${private_bus_config} -- $<TARGET_FILE:windowmanagertest> applicationMenuStaysVisible
        terminalShortcutPriority shortcutRouteDiagnostics splitPreservesDialogFocus)

    if(KWI_EMBEDDED_CLOUD_WEB)
        kwi_add_application_test(cloudwebtest kwi-ui Qt6::Widgets Qt6::WebEngineQuick KF6::I18nQml)
        set_tests_properties(cloudwebtest PROPERTIES TIMEOUT 45 LABELS "integration;application;webengine" RESOURCE_LOCK kwi_gui
            ENVIRONMENT "QT_QPA_PLATFORM=offscreen;QT_QUICK_BACKEND=software")
    endif()
    kwi_add_test_program(clitest KF6::ConfigCore Qt6::DBus)
    target_include_directories(clitest PRIVATE "${PROJECT_SOURCE_DIR}/src")
    target_compile_definitions(clitest PRIVATE KWI_EXECUTABLE_PATH="$<TARGET_FILE:kwi>")
    add_dependencies(clitest kwi)
    add_test(NAME clitest COMMAND ${DBUS_RUN_SESSION_EXECUTABLE}
        --config-file=${private_bus_config} -- $<TARGET_FILE:clitest>)
    add_test(NAME windowmanager-shortcutRouteDiagnostics COMMAND ${DBUS_RUN_SESSION_EXECUTABLE}
        --config-file=${private_bus_config} -- $<TARGET_FILE:windowmanagertest> shortcutRouteDiagnostics)
    set_tests_properties(clitest windowmanager-shortcutRouteDiagnostics windowmanager-fullWorkspaceHistorySearch windowmanager-privatePaneAutomation windowmanager-workflowDialogs windowmanager-workspaceSetRoundTrip windowmanager-workspaceSetLiveSwitch windowmanager-workspaceSetCrashRecovery windowmanager-quickTerminalShortcutPortal windowmanager-compactTabGeometry windowmanager-tabIcons windowmanager-applicationMenu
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
