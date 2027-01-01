# SPDX-FileCopyrightText: 2026 Eike Hein <hein@kde.org>
# SPDX-License-Identifier: BSD-2-Clause

set(_kwi_shell_dir "${PROJECT_SOURCE_DIR}/integrations/shell")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
    "${_kwi_shell_dir}/bash.sh" "${_kwi_shell_dir}/zsh.zsh" "${_kwi_shell_dir}/fish.fish"
    "${_kwi_shell_dir}/powershell.ps1" "${_kwi_shell_dir}/nushell.nu" "${_kwi_shell_dir}/elvish.elv"
    "${_kwi_shell_dir}/tcsh.tcsh" "${_kwi_shell_dir}/xonsh.xsh")
file(READ "${_kwi_shell_dir}/bash.sh" KWI_BASH_HOOK)
file(READ "${_kwi_shell_dir}/zsh.zsh" KWI_ZSH_HOOK)
file(READ "${_kwi_shell_dir}/fish.fish" KWI_FISH_HOOK)
file(READ "${_kwi_shell_dir}/powershell.ps1" KWI_POWERSHELL_HOOK)
file(READ "${_kwi_shell_dir}/nushell.nu" KWI_NUSHELL_HOOK)
file(READ "${_kwi_shell_dir}/elvish.elv" KWI_ELVISH_HOOK)
file(READ "${_kwi_shell_dir}/tcsh.tcsh" KWI_TCSH_HOOK)
file(READ "${_kwi_shell_dir}/xonsh.xsh" KWI_XONSH_HOOK)
configure_file("${_kwi_shell_dir}/hooks.h.in" "${CMAKE_CURRENT_BINARY_DIR}/ShellHooks.generated.h" @ONLY)

add_library(kwi-core STATIC
    TerminalSession.cpp
    TabModel.cpp
    WorkflowStore.cpp WorkflowStore.h RunbookRunner.cpp RunbookRunner.h
    RecordingStore.cpp RecordingStore.h
    DirectoryPage.h LocalFiles.cpp LocalFiles.h
    LocalSystem.cpp LocalSystem.h
    ConsoleProbe.cpp ConsoleProbe.h
    ManagedTunnels.cpp ManagedTunnels.h SshProxyHelper.cpp SshProxyHelper.h
    RemoteFiles.cpp RemoteFiles.h ResumableSftp.cpp ResumableSftp.h
    CommandTimeline.cpp CommandTimeline.h
    RemoteSystem.cpp RemoteSystem.h
    SshAgent.cpp SshAgent.h
    CredentialVault.cpp CredentialVault.h
    TeamTransfer.cpp TeamTransfer.h
    TeamSyncClient.cpp TeamSyncClient.h ProfileSync.cpp ProfileSync.h AccountProfileSync.cpp AccountProfileSync.h
    ProjectTools.cpp ProjectTools.h SandboxExtension.cpp SandboxExtension.h TmuxControl.cpp TmuxControl.h
    SessionShare.cpp SessionShare.h ShareFrame.cpp ShareFrame.h
    containers/ContainerDetector.h containers/ContainerInfo.cpp
    containers/ContainerRegistry.cpp containers/ShellContainerDetector.cpp
    containers/ToolboxDetector.cpp containers/DistroboxDetector.cpp containers/KapsuleDetector.cpp
    TerminalTab.cpp PaneNode.cpp
    RunningCommandCheck.cpp
    DesktopIntegration.cpp
    settings/TerminalSettings.cpp settings/SettingsConstraints_p.h
    settings/LaunchSettings.cpp
    settings/TerminalPresets.cpp
    settings/PresetEditor.cpp
    settings/TerminalPaletteModel.cpp
)
kconfig_add_kcfg_files(kwi-core GENERATE_MOC settings/TerminalPreferences.kcfgc)
install(FILES settings/kwi.kcfg DESTINATION ${KDE_INSTALL_KCFGDIR})
target_include_directories(kwi-core PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}" "${CMAKE_CURRENT_BINARY_DIR}")
target_link_libraries(kwi-core
    PUBLIC Qt6::Core Qt6::Gui Qt6::QmlIntegration KF6::ConfigCore KF6::ConfigGui
        KF6::I18n kwi-terminal
    PRIVATE ghostty-qt Qt6::Concurrent Qt6::Network Qt6::Widgets Qt6::PrintSupport KF6::CoreAddons KF6::KIOCore KF6::KIOGui KF6::Notifications KF6::WindowSystem)
if(TARGET KF6::GlobalAccel)
    target_link_libraries(kwi-core PRIVATE KF6::GlobalAccel)
    target_compile_definitions(kwi-core PRIVATE KWI_HAVE_GLOBAL_ACCEL)
endif()
if(TARGET kwing-envelope)
    target_link_libraries(kwi-core PRIVATE kwing-envelope)
    target_compile_definitions(kwi-core PRIVATE KWI_HAVE_ENVELOPE)
endif()
if(TARGET kwing-native-credential)
    target_link_libraries(kwi-core PRIVATE kwing-native-credential)
endif()
target_compile_definitions(kwi-core PRIVATE TRANSLATION_DOMAIN="kwi")
if(KWI_EMBEDDED_CLOUD_WEB)
    target_compile_definitions(kwi-core PRIVATE KWI_EMBEDDED_CLOUD_WEB)
endif()

set_target_properties(kwi-core PROPERTIES POSITION_INDEPENDENT_CODE ON)

add_library(kwi-ui STATIC)
# Release builders can pin the online manual to a published tag or commit.
set(_kwi_default_guide "main")
if("$ENV{GITHUB_REF_TYPE}" STREQUAL "tag" AND "$ENV{GITHUB_REF_NAME}" MATCHES "^v[0-9]+[.][0-9]+[.][0-9]+([.-][A-Za-z0-9.-]+)?$")
    set(_kwi_default_guide "$ENV{GITHUB_REF_NAME}")
endif()
set(KWI_GUIDE_REVISION "${_kwi_default_guide}" CACHE STRING "Published revision for documentation links")
if(NOT KWI_GUIDE_REVISION MATCHES "^[a-zA-Z0-9._-]+$")
    message(FATAL_ERROR "Invalid guide revision")
endif()
target_compile_definitions(kwi-ui PRIVATE KWI_GUIDE_REVISION="${KWI_GUIDE_REVISION}")

set(kwi_qml_files
    declarative/TerminalPane.qml
    declarative/WorkspaceTextArea.qml
    declarative/TerminalSearchBar.qml
    declarative/TerminalSearchField.qml
    declarative/TerminalKeyToolBar.qml
    declarative/+org.kde.union/TerminalSearchField.qml
    declarative/components/PromptDialogFooter.qml
    declarative/components/WebShortcutMenu.qml
    declarative/settings/AppearanceSettings.qml
    declarative/settings/BehaviorSettings.qml
    declarative/settings/ColorSchemeCatalog.qml
    declarative/settings/ColorSchemeBrowser.qml
    declarative/settings/ColorSchemeEditor.qml
    declarative/settings/PresetsSettings.qml
    declarative/settings/SettingsMenuButton.qml
    declarative/settings/SettingsPage.qml
    declarative/settings/TerminalSettings.qml)

set(kwi_ui_sources
    ui/LinkActions.cpp ui/LinkActions.h
    ui/QuickTerminalShortcutPortal.cpp ui/QuickTerminalShortcutPortal.h
    ui/TabIcons.cpp ui/TabIcons.h
    ui/TextFormatting.cpp ui/TextFormatting.h
    settings/WindowColorSchemes.cpp settings/WindowColorSchemes.h
    ui/WebShortcutModel.cpp ui/WebShortcutModel.h)

set_source_files_properties(declarative/+org.kde.union/TerminalSearchField.qml
    PROPERTIES QT_QML_SKIP_QMLDIR_ENTRY TRUE)

if(BUILD_APP)
    set(kwi_ui_resources declarative/PlasmaWallpaperImage.qml)
    set_source_files_properties(${kwi_ui_resources} PROPERTIES QT_RESOURCE_ALIAS PlasmaWallpaperImage.qml)
    list(APPEND kwi_qml_files
        declarative/ActionDefinitions.qml
        declarative/Main.qml
        declarative/TabColorDialog.qml
        declarative/OutputSaveDialog.qml
        declarative/WindowActions.qml
        declarative/GettingStartedDialog.qml
        declarative/GuideFailure.qml
        declarative/CommandDraft.qml
        declarative/SettingsViewHost.qml
        declarative/RunbookExecutionDialog.qml
        declarative/SshConnections.qml
        declarative/WorkspacesDialog.qml
        declarative/WorkgroupsDialog.qml
        declarative/WorkgroupReviewPromptDialog.qml
        declarative/WorkgroupGitNavigatorDialog.qml
        declarative/WorkgroupClippingsDialog.qml
        declarative/WorkgroupToolbarItemsEditor.qml
        declarative/PaneHistorySearch.qml
        declarative/GroupInputDialog.qml
        declarative/ConsoleTools.qml
        declarative/RecordingDialog.qml
        declarative/PaneMarksDialog.qml
        declarative/DirectoryPager.qml
        declarative/LocalFilesDialog.qml
        declarative/OutputWatchesDialog.qml
        declarative/WorkflowTransferDialog.qml
        declarative/LocalSystemDialog.qml
        declarative/WorkflowHelpDialog.qml
        declarative/WorkspaceList.qml
        declarative/TabOrganizer.qml
        declarative/TabContextMenu.qml
        declarative/TabPopupMenu.qml
        declarative/TabOptionsButton.qml
        declarative/ManagedTunnelDialog.qml
        declarative/RemoteFilesDialog.qml
        declarative/CommandTimelineDialog.qml
        declarative/AttentionHistoryDialog.qml
        declarative/OutputWatchAlertDialog.qml
        declarative/RedactedOutputDialog.qml
        declarative/RemoteSystemDialog.qml
        declarative/SshAgentDialog.qml
        declarative/CredentialVaultDialog.qml
        declarative/TeamTransferDialog.qml
        declarative/TeamSyncDialog.qml
        declarative/ProfileSyncDialog.qml
        declarative/AccountProfileSyncDialog.qml
        declarative/ProjectToolsDialog.qml
        declarative/TmuxControlDialog.qml
        declarative/SessionShareDialog.qml
        declarative/TerminalWorkspace.qml
        declarative/PaneContent.qml
        declarative/PaneDrag.qml
        declarative/PaneDropArea.qml
        declarative/PaneTree.qml
        declarative/PaneHeader.qml
        declarative/PaneActions.qml
        declarative/SessionProgress.qml
        declarative/WallpaperBackground.qml
        declarative/TabCloseButton.qml
        declarative/AccentedTabButton.qml
        declarative/BellIndicator.qml
        declarative/TerminalTabButton.qml
        declarative/TerminalTabs.qml
        declarative/+org.kde.desktop/TabCloseButton.qml
        declarative/+org.kde.union/TabCloseButton.qml
        declarative/components/NativeMenu.qml
        declarative/components/NativeMenuItem.qml
        declarative/components/LinkMenuItems.qml
        declarative/settings/KeyboardSettings.qml)
    list(APPEND kwi_ui_sources
        WindowManager.h WindowManager.cpp WorkspaceHistorySearch.h WorkspaceHistorySearch.cpp
        ui/DesktopWallpaper.h ui/DesktopWallpaper.cpp
        ui/NativeTabClose.cpp ui/NativeTabClose.h ui/SharedScreenView.cpp ui/SharedScreenView.h ui/TmuxPaneView.cpp ui/TmuxPaneView.h)
    set_source_files_properties(
        declarative/+org.kde.desktop/TabCloseButton.qml
        declarative/+org.kde.union/TabCloseButton.qml
        PROPERTIES QT_QML_SKIP_QMLDIR_ENTRY TRUE)
endif()

if(BUILD_KPART)
    list(APPEND kwi_qml_files declarative/EmbeddedTerminal.qml)
endif()

if(KWI_EMBEDDED_CLOUD_WEB)
    list(APPEND kwi_qml_files declarative/CloudWebConsole.qml)
endif()
foreach(qml_file IN LISTS kwi_qml_files)
    file(RELATIVE_PATH qml_name "${CMAKE_CURRENT_SOURCE_DIR}/declarative" "${CMAKE_CURRENT_SOURCE_DIR}/${qml_file}")
    set_source_files_properties("${qml_file}" PROPERTIES QT_RESOURCE_ALIAS "${qml_name}")
endforeach()

set(kwi_qmltc_options)
if(KWI_ENABLE_QMLTC)
    # Compile QML types with qmltc when their imports have complete metadata.
    # Qt Quick Controls and Kirigami expose optional imports that qmltc cannot
    # process, and qmltc cannot inherit from a QML type in another module.
    foreach(qml_file IN LISTS kwi_qml_files)
        file(STRINGS "${CMAKE_CURRENT_SOURCE_DIR}/${qml_file}" qmltc_unsupported_imports
            REGEX "^import (QtQuick[.]Controls|org[.]kde[.]kirigami)")
        if(qmltc_unsupported_imports
           OR qml_file STREQUAL "declarative/TerminalPane.qml"
           OR qml_file STREQUAL "declarative/TerminalWorkspace.qml"
           OR qml_file STREQUAL "declarative/TabColorDialog.qml"
           OR qml_file STREQUAL "declarative/OutputSaveDialog.qml")
            set_source_files_properties("${qml_file}" PROPERTIES QT_QML_SKIP_TYPE_COMPILER TRUE)
        endif()
    endforeach()
    set_source_files_properties(
        declarative/+org.kde.desktop/TabCloseButton.qml
        PROPERTIES QT_QMLTC_FILE_BASENAME desktop_TabCloseButton)
    set_source_files_properties(
        declarative/+org.kde.union/TabCloseButton.qml
        PROPERTIES QT_QMLTC_FILE_BASENAME union_TabCloseButton)
    set_source_files_properties(
        declarative/+org.kde.union/TerminalSearchField.qml
        PROPERTIES QT_QMLTC_FILE_BASENAME union_TerminalSearchField)
    list(APPEND kwi_qmltc_options
        ENABLE_TYPE_COMPILER
        IMPORT_PATH "${CMAKE_BINARY_DIR}/libs/kwi-terminal/src/qml")
endif()

qt_add_qml_module(kwi-ui
    URI io.github.snapetech_org.kwing
    OUTPUT_TARGETS kwi_ui_generated_targets
    RESOURCE_PREFIX "/qt/qml"
    OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/qml/io/github/snapetech_org/kwing"
    CLASS_NAME KwiTerminalPlugin
    ${kwi_qmltc_options}
    QML_FILES ${kwi_qml_files}
    RESOURCES ${kwi_ui_resources}
    DEPENDENCIES TARGET kwi-terminal
    SOURCES ${kwi_ui_sources}
)
qt_generate_foreign_qml_types(kwi-core kwi-ui)

set_target_properties(kwi-ui kwi-uiplugin ${kwi_ui_generated_targets}
    PROPERTIES POSITION_INDEPENDENT_CODE ON)

# Link the generated plugin import object into each host.
target_link_libraries(kwi-ui INTERFACE kwi-uiplugin)
target_compile_definitions(kwi-ui PRIVATE TRANSLATION_DOMAIN="kwi")
target_link_libraries(kwi-ui PUBLIC kwi-core Qt6::Quick
    PRIVATE Qt6::QuickControls2 Qt6::Widgets Qt6::DBus Qt6::GuiPrivate KF6::CoreAddons KF6::GuiAddons KF6::KIOWidgets KF6::I18nQml KF6::Kirigami KF6::KirigamiPlatform KF6::WindowSystem KF6::ColorScheme)
if(KWI_ENABLE_QMLTC)
    target_link_libraries(kwi-ui PRIVATE
        Qt6::QmlPrivate
        Qt6::QuickPrivate
        Qt6::QuickEffectsPrivate
        Qt6::QuickTemplates2Private)
    # Qt 6.12 private qmltc headers use `emit` even when QT_NO_KEYWORDS is set.
    target_compile_definitions(kwi-ui PRIVATE emit=Q_EMIT)
endif()
target_include_directories(kwi-ui PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}" PRIVATE settings ui)

if(BUILD_APP)
    target_link_libraries(kwi-ui PRIVATE KF6::KirigamiActionCollection)
    qt_add_executable(kwi main.cpp NativeActivation.cpp NativeActivation.h TerminalAutomation.cpp TerminalAutomation.h)
    set_target_properties(kwi PROPERTIES OUTPUT_NAME "${KWI_EXECUTABLE}")
    target_link_libraries(kwi PRIVATE kwi-ui Qt6::DBus Qt6::Network Qt6::Widgets KirigamiApp KF6::CoreAddons
        KF6::ColorScheme KF6::I18nQml KF6::Kirigami KF6::WindowSystem)
    if(KWI_EMBEDDED_CLOUD_WEB)
        target_link_libraries(kwi PRIVATE Qt6::WebEngineQuick)
        target_compile_definitions(kwi PRIVATE KWI_EMBEDDED_CLOUD_WEB)
        target_link_libraries(kwi-ui PRIVATE Qt6::WebEngineQuick)
    endif()
    if(NOT WIN32 AND NOT APPLE)
        target_link_libraries(kwi PRIVATE KF6::DBusAddons)
    endif()
    if(APPLE)
        # Apple bundle IDs cannot contain underscores. Keep the Linux/QML ID
        # unchanged and assign a stable valid identifier for native bundles.
        set_target_properties(kwi PROPERTIES MACOSX_BUNDLE TRUE
            MACOSX_BUNDLE_GUI_IDENTIFIER "io.github.snapetech-org.kwing"
            MACOSX_BUNDLE_BUNDLE_NAME "${KWI_DISPLAY_NAME}"
            MACOSX_BUNDLE_BUNDLE_VERSION "${PROJECT_VERSION}"
            MACOSX_BUNDLE_SHORT_VERSION_STRING "${PROJECT_VERSION}")
    elseif(WIN32)
        set_target_properties(kwi PROPERTIES WIN32_EXECUTABLE TRUE)
        enable_language(RC)
        configure_file("${PROJECT_SOURCE_DIR}/packaging/native/windows-version.rc.in" "${CMAKE_CURRENT_BINARY_DIR}/kwing-version.rc" @ONLY)
        target_sources(kwi PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/kwing-version.rc")
    endif()
    if(WIN32 OR APPLE)
        include(ECMAddAppIcon)
        configure_file("${PROJECT_SOURCE_DIR}/logo.png" "${CMAKE_CURRENT_BINARY_DIR}/256-apps-kwing.png" COPYONLY)
        ecm_add_app_icon(kwi ICONS
            "${PROJECT_SOURCE_DIR}/data/icons/16-apps-io.github.snapetech_org.kwing.png"
            "${PROJECT_SOURCE_DIR}/data/icons/32-apps-io.github.snapetech_org.kwing.png"
            "${PROJECT_SOURCE_DIR}/data/icons/48-apps-io.github.snapetech_org.kwing.png"
            "${CMAKE_CURRENT_BINARY_DIR}/256-apps-kwing.png"
            OUTFILE_BASENAME kwing)
    endif()
    target_include_directories(kwi PRIVATE "${PROJECT_BINARY_DIR}")
    if(KWI_PACKAGE_NATIVE)
        install(TARGETS kwi RUNTIME DESTINATION bin BUNDLE DESTINATION .)
        qt_generate_deploy_qml_app_script(TARGET kwi OUTPUT_SCRIPT kwi_deployment)
        install(SCRIPT "${kwi_deployment}")
    else()
        install(TARGETS kwi ${KDE_INSTALL_TARGETS_DEFAULT_ARGS})
    endif()
endif()

if(BUILD_KPART)
    add_library(kwi-part-implementation STATIC
        kpart/Part.cpp kpart/PresetProperties.cpp
        ui/TerminalWidget.h ui/TerminalWidget.cpp
        ui/SettingsDialog.h ui/SettingsDialog.cpp)
    target_link_libraries(kwi-part-implementation
        PUBLIC kwi-ui Qt6::QuickWidgets Qt6::DBus KF6::Parts KF6::XmlGui KF6::WidgetsAddons
        PRIVATE KF6::I18nQml KF6::KIOWidgets KF6::ColorScheme KF6::IconThemes KF6::GuiAddons)
    target_compile_definitions(kwi-part-implementation PRIVATE TRANSLATION_DOMAIN="kwi")
    set_target_properties(kwi-part-implementation PROPERTIES POSITION_INDEPENDENT_CODE ON)

    configure_file(kpart/kwipart.json.in kwipart.json @ONLY)

    kcoreaddons_add_plugin(kwipart SOURCES kpart/Plugin.cpp
        INSTALL_NAMESPACE "kf6/parts")
    target_include_directories(kwipart PRIVATE "${CMAKE_CURRENT_BINARY_DIR}")
    target_link_libraries(kwipart PRIVATE kwi-part-implementation)
endif()
