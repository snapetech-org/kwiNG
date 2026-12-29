# SPDX-FileCopyrightText: 2026 Eike Hein <hein@kde.org>
# SPDX-License-Identifier: BSD-2-Clause

cmake_minimum_required(VERSION 3.28)
project(kwi VERSION 0.3.81 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

set(QT_MIN_VERSION 6.11)
set(KF_MIN_VERSION 6.29)
set(KWI_DISPLAY_NAME "kwiNG")
set(KWI_APP_ID "io.github.snapetech_org.kwing")
set(KWI_ORGANIZATION_DOMAIN "snapetech_org.github.io")
set(KWI_EXECUTABLE "kwing")
set(KWI_PROJECT_LICENSE "GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL")

find_package(ECM ${KF_MIN_VERSION} REQUIRED NO_MODULE)
list(APPEND CMAKE_MODULE_PATH ${ECM_MODULE_PATH} "${CMAKE_CURRENT_SOURCE_DIR}/cmake")
include(KDEInstallDirs6)
include(KDECMakeSettings NO_POLICY_SCOPE)
include(KDECompilerSettings NO_POLICY_SCOPE)
include(ECMFindQmlModule)
include(ECMSetupVersion)
include(ECMQmlModule)
include(ECMGenerateQDoc)
include(GenerateExportHeader)
include(FeatureSummary)

option(BUILD_APP "Build the Kwi application" ON)
option(KWI_ENABLE_QMLTC "Compile qmltc-supported UI components to C++" OFF)
option(KWI_EMBEDDED_CLOUD_WEB "Build the optional isolated Qt WebEngine cloud console" OFF)
if(KWI_EMBEDDED_CLOUD_WEB AND NOT BUILD_APP)
    message(FATAL_ERROR "Embedded cloud web consoles require the desktop application")
endif()
option(KWI_PACKAGE_NATIVE "Install a deployable native Windows/macOS desktop tree" OFF)
if(KWI_PACKAGE_NATIVE AND NOT (WIN32 OR APPLE))
    message(FATAL_ERROR "Native packaging is supported on Windows and macOS only")
endif()
if(WIN32 OR APPLE)
    set(_kwi_portable_default ON)
    set(_kwi_kpart_default OFF)
else()
    set(_kwi_portable_default OFF)
    set(_kwi_kpart_default ON)
endif()
option(BUILD_KPART "Build the Kwi terminal KPart" ${_kwi_kpart_default})
option(KWI_NATIVE_PORTABLE_PTY "Use the native ConPTY/POSIX PTY transport rather than KDE's Unix host process adapter" ${_kwi_portable_default})
if(KWI_NATIVE_PORTABLE_PTY AND BUILD_KPART)
    message(FATAL_ERROR "The KPart external-master protocol is not supported by the portable native PTY backend; configure with -DBUILD_KPART=OFF.")
endif()

if(BUILD_TESTING)
    find_package(Qt6 ${QT_MIN_VERSION} REQUIRED COMPONENTS Test QuickTest)
    include(ECMAddTests)
    set(KWI_TEST_DATA_DIR "${PROJECT_BINARY_DIR}/autotest-data")
endif()

find_package(Qt6 ${QT_MIN_VERSION} REQUIRED COMPONENTS
    Core Gui GuiPrivate Quick Qml QmlIntegration QuickControls2 Concurrent DBus Network
    ShaderTools)
if(KWI_ENABLE_QMLTC)
    find_package(Qt6 ${QT_MIN_VERSION} REQUIRED COMPONENTS
        QmlPrivate QuickPrivate QuickEffectsPrivate QuickTemplates2Private)
endif()
find_package(KF6 ${KF_MIN_VERSION} REQUIRED COMPONENTS
    CoreAddons Config GuiAddons I18n Kirigami)
if(NOT KWI_NATIVE_PORTABLE_PTY)
    find_package(KF6 ${KF_MIN_VERSION} REQUIRED COMPONENTS Pty)
endif()

if(BUILD_APP OR BUILD_KPART)
    find_package(Qt6 ${QT_MIN_VERSION} REQUIRED COMPONENTS Widgets Svg PrintSupport)
    find_package(KF6 ${KF_MIN_VERSION} REQUIRED COMPONENTS KIO Notifications WindowSystem ColorScheme)
    find_package(KF6KirigamiAddons 1.11 REQUIRED)
endif()

if(KWI_EMBEDDED_CLOUD_WEB)
    find_package(Qt6 ${QT_MIN_VERSION} REQUIRED COMPONENTS WebEngineQuick)
endif()
if(BUILD_APP)
    if(NOT WIN32 AND NOT APPLE)
        find_package(KF6 ${KF_MIN_VERSION} REQUIRED COMPONENTS DBusAddons GlobalAccel)
    endif()
    find_package(KF6KirigamiAppComponents 1.1 REQUIRED)
endif()

if(BUILD_KPART)
    find_package(Qt6 ${QT_MIN_VERSION} REQUIRED COMPONENTS QuickWidgets)
    find_package(KF6 ${KF_MIN_VERSION} REQUIRED COMPONENTS Parts XmlGui WidgetsAddons IconThemes)
endif()

find_package(Ghostty 1.1.0 REQUIRED)

qt_policy(SET QTP0004 NEW)
qt_policy(SET QTP0005 NEW)

if(BUILD_APP OR BUILD_KPART)
    ecm_find_qmlmodule(QtQuick.Dialogs REQUIRED)
    ecm_find_qmlmodule(org.kde.kirigami.forms REQUIRED)
    ecm_find_qmlmodule(org.kde.desktop REQUIRED)
endif()

if(BUILD_APP)
    ecm_find_qmlmodule(Qt.labs.platform REQUIRED)
    ecm_find_qmlmodule(org.kde.coreaddons REQUIRED)
    ecm_find_qmlmodule(org.kde.kirigami.dialogs REQUIRED)
    ecm_find_qmlmodule(org.kde.kirigami.delegates REQUIRED)
    ecm_find_qmlmodule(org.kde.kirigami.actioncollection REQUIRED)
    ecm_find_qmlmodule(org.kde.kirigamiaddons.settings REQUIRED)
    ecm_find_qmlmodule(org.kde.kitemmodels REQUIRED)
    ecm_find_qmlmodule(org.kde.notification REQUIRED)
endif()

ecm_setup_version(PROJECT VARIABLE_PREFIX KWI
    VERSION_HEADER "${CMAKE_CURRENT_BINARY_DIR}/kwi-version.h")

add_subdirectory(platform)
add_subdirectory(libs/ghostty-qt)
add_subdirectory(libs/ghostty-qt-quick)
add_subdirectory(libs/kwi-terminal)

if(BUILD_APP OR BUILD_KPART)
    file(TO_CMAKE_PATH "${KDE_INSTALL_FULL_QMLDIR}" KWI_QML_IMPORT_DIR)
    configure_file(src/kwi-config.h.in kwi-config.h @ONLY)
    add_subdirectory(src)
    add_subdirectory(data)

    if(BUILD_TESTING)
        add_subdirectory(autotests/native)
        if(NOT WIN32 AND NOT APPLE)
            add_subdirectory(autotests)
        endif()
    endif()
endif()

ki18n_install(po)

include(KDEClangFormat)
file(GLOB_RECURSE ALL_CLANG_FORMAT_SOURCE_FILES
    autotests/*.cpp autotests/*.h
    src/*.cpp src/*.h
    libs/*.cpp libs/*.h)
kde_clang_format(${ALL_CLANG_FORMAT_SOURCE_FILES})
add_custom_target(format DEPENDS clang-format)

feature_summary(WHAT ALL FATAL_ON_MISSING_REQUIRED_PACKAGES)
