# SPDX-FileCopyrightText: 2026 Eike Hein <hein@kde.org>
# SPDX-License-Identifier: BSD-2-Clause

# Keep Konsole's GPL palettes as installed data, separate from the LGPL library.
set(kwi_stock_color_schemes
    color-schemes/BlackOnLightYellow.colorscheme
    color-schemes/BlackOnRandomLight.colorscheme
    color-schemes/BlackOnWhite.colorscheme
    color-schemes/BlueOnBlack.colorscheme
    color-schemes/Breeze.colorscheme
    color-schemes/Campbell.colorscheme
    color-schemes/DarkPastels.colorscheme
    color-schemes/ForgeDarkHighContrast.colorscheme
    color-schemes/ForgeLightHighContrast.colorscheme
    color-schemes/GreenOnBlack.colorscheme
    color-schemes/Linux.colorscheme
    color-schemes/RedOnBlack.colorscheme
    color-schemes/Solarized.colorscheme
    color-schemes/SolarizedLight.colorscheme
    color-schemes/WhiteOnBlack.colorscheme)
install(FILES ${kwi_stock_color_schemes}
    DESTINATION ${KDE_INSTALL_DATADIR}/kwi/color-schemes/stock)

# Windows Terminal's built-in palette catalog is distributed as native stock schemes.
set(kwi_windows_terminal_color_schemes
    color-schemes/WindowsTerminal-CGA.colorscheme
    color-schemes/WindowsTerminal-Campbell-Powershell.colorscheme
    color-schemes/WindowsTerminal-Campbell.colorscheme
    color-schemes/WindowsTerminal-Dark.colorscheme
    color-schemes/WindowsTerminal-Dimidium.colorscheme
    color-schemes/WindowsTerminal-IBM-5153.colorscheme
    color-schemes/WindowsTerminal-One-Half-Dark.colorscheme
    color-schemes/WindowsTerminal-One-Half-Light.colorscheme
    color-schemes/WindowsTerminal-Ottosson.colorscheme
    color-schemes/WindowsTerminal-Solarized-Dark.colorscheme
    color-schemes/WindowsTerminal-Solarized-Light.colorscheme
    color-schemes/WindowsTerminal-Tango-Dark.colorscheme
    color-schemes/WindowsTerminal-Tango-Light.colorscheme
    color-schemes/WindowsTerminal-VSCode-Dark-Modern.colorscheme
    color-schemes/WindowsTerminal-VSCode-Light-Modern.colorscheme
    color-schemes/WindowsTerminal-Vintage.colorscheme)
install(FILES ${kwi_windows_terminal_color_schemes}
    DESTINATION ${KDE_INSTALL_DATADIR}/kwi/color-schemes/stock)

# Install the named entry for applications that explicitly opt in to TERM=xterm-kwi.
# Keep the normal launch environment compatible with hosts without this entry.
find_program(KWI_TIC_EXECUTABLE NAMES tic)
if(KWI_TIC_EXECUTABLE)
    set(kwi_terminfo_source "${CMAKE_CURRENT_SOURCE_DIR}/terminfo/kwi.terminfo")
    set(kwi_terminfo_dir "${CMAKE_CURRENT_BINARY_DIR}/terminfo-build")
    set(kwi_terminfo_stamp "${CMAKE_CURRENT_BINARY_DIR}/kwi-terminfo.stamp")
    add_custom_command(
        OUTPUT "${kwi_terminfo_stamp}"
        COMMAND "${CMAKE_COMMAND}" -E make_directory "${kwi_terminfo_dir}"
        COMMAND "${KWI_TIC_EXECUTABLE}" -x -o "${kwi_terminfo_dir}" "${kwi_terminfo_source}"
        COMMAND "${CMAKE_COMMAND}" -E touch "${kwi_terminfo_stamp}"
        DEPENDS "${kwi_terminfo_source}"
        COMMENT "Compiling Kwi terminfo"
        VERBATIM)
    add_custom_target(kwi-terminfo ALL DEPENDS "${kwi_terminfo_stamp}")
    add_dependencies(kwi-terminal kwi-terminfo)
    install(DIRECTORY "${kwi_terminfo_dir}/" DESTINATION "${KDE_INSTALL_DATADIR}/terminfo")
endif()

qt_add_resources(kwi-terminal kwi_host_process_scripts
    PREFIX "/kwi/process"
    BASE "${CMAKE_CURRENT_SOURCE_DIR}/process"
    FILES
        process/resolve-command.sh
        process/inspect-process.sh
        process/cleanup-process.sh)
