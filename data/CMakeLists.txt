# SPDX-FileCopyrightText: 2026 Eike Hein <hein@kde.org>
# SPDX-License-Identifier: BSD-2-Clause

set(CMAKE_POSITION_INDEPENDENT_CODE ON)

include(ECMInstallIcons)

qt_add_resources(kwi-core kwi_notification_data
    PREFIX "/knotifications6"
    BASE "${CMAKE_CURRENT_SOURCE_DIR}"
    FILES kwi.notifyrc)

set_source_files_properties(icons/sc-apps-io.github.snapetech_org.kwing.svg PROPERTIES
    QT_RESOURCE_ALIAS io.github.snapetech_org.kwing.svg)
set_source_files_properties(icons/index.theme PROPERTIES
    QT_RESOURCE_ALIAS hicolor/index.theme)

foreach(size IN ITEMS 16 22 24 32 48)
    set_source_files_properties(icons/${size}-apps-io.github.snapetech_org.kwing.png PROPERTIES
        QT_RESOURCE_ALIAS hicolor/${size}x${size}/apps/io.github.snapetech_org.kwing.png)
endforeach()

qt_add_resources(kwi-core kwi_tab_emblems
    PREFIX "/icons"
    BASE "${CMAKE_CURRENT_SOURCE_DIR}/icons"
    FILES icons/tab-bell.svg icons/tab-pin.svg
        icons/tabs/applications-development.svg
        icons/tabs/document-open-recent.svg
        icons/tabs/emblem-favorite.svg
        icons/tabs/folder.svg
        icons/tabs/network-server.svg
        icons/tabs/overflow-menu.svg
        icons/tabs/security-high.svg
        icons/tabs/tools-media-optical-burn.svg)

qt_add_resources(kwi-core kwi_icon_data
    PREFIX "/icons"
    FILES icons/sc-apps-io.github.snapetech_org.kwing.svg icons/index.theme
        icons/16-apps-io.github.snapetech_org.kwing.png icons/22-apps-io.github.snapetech_org.kwing.png
        icons/24-apps-io.github.snapetech_org.kwing.png icons/32-apps-io.github.snapetech_org.kwing.png
        icons/48-apps-io.github.snapetech_org.kwing.png)

if(BUILD_APP)
    install(FILES color-schemes/Chocula.colors DESTINATION ${KDE_INSTALL_DATADIR}/color-schemes)
    install(FILES wallpaper-position.js DESTINATION "${KDE_INSTALL_DATADIR}/kwi")
    configure_file(io.github.snapetech_org.kwing.desktop.in io.github.snapetech_org.kwing.desktop @ONLY)
    configure_file(io.github.snapetech_org.kwing.metainfo.xml.in io.github.snapetech_org.kwing.metainfo.xml @ONLY)
    install(PROGRAMS "${CMAKE_CURRENT_BINARY_DIR}/io.github.snapetech_org.kwing.desktop" DESTINATION ${KDE_INSTALL_APPDIR})
    install(FILES "${CMAKE_CURRENT_BINARY_DIR}/io.github.snapetech_org.kwing.metainfo.xml" DESTINATION ${KDE_INSTALL_METAINFODIR})

    qt_add_resources(kwi kwi_license
        PREFIX "/kwi/licenses"
        BASE "${PROJECT_SOURCE_DIR}/LICENSES"
        FILES "${PROJECT_SOURCE_DIR}/LICENSES/LicenseRef-KDE-Accepted-GPL.txt")
endif()

install(FILES kwi.notifyrc DESTINATION ${KDE_INSTALL_KNOTIFYRCDIR})

configure_file("${PROJECT_SOURCE_DIR}/logo.png" 256-apps-io.github.snapetech_org.kwing.png COPYONLY)
ecm_install_icons(ICONS
    icons/sc-apps-io.github.snapetech_org.kwing.svg
    icons/16-apps-io.github.snapetech_org.kwing.png
    icons/22-apps-io.github.snapetech_org.kwing.png
    icons/24-apps-io.github.snapetech_org.kwing.png
    icons/32-apps-io.github.snapetech_org.kwing.png
    icons/48-apps-io.github.snapetech_org.kwing.png
    "${CMAKE_CURRENT_BINARY_DIR}/256-apps-io.github.snapetech_org.kwing.png"
    DESTINATION ${KDE_INSTALL_ICONDIR})
