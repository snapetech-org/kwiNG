# SPDX-FileCopyrightText: 2026 Eike Hein <hein@kde.org>
# SPDX-License-Identifier: BSD-2-Clause

add_library(ghostty-qt STATIC
    Terminal.cpp Terminal.h
    Frame.h
    Unicode.cpp Unicode.h
    QtInput.cpp QtInput_p.h
    LegacyGraphics.cpp LegacyGraphics.h
    Search.cpp Search.h Search_p.h
    HistoryReader.cpp HistoryReader.h HistoryReader_p.h
)
set_target_properties(ghostty-qt PROPERTIES POSITION_INDEPENDENT_CODE ON)
target_include_directories(ghostty-qt PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")
target_link_libraries(ghostty-qt PUBLIC Qt6::Core Qt6::Gui PRIVATE Ghostty::Vt)
target_compile_definitions(ghostty-qt PRIVATE QT_NO_KEYWORDS)

include(CheckCXXSourceCompiles)
include(CMakePushCheckState)
cmake_push_check_state(RESET)
set(CMAKE_REQUIRED_LIBRARIES Ghostty::Vt)
check_cxx_source_compiles([=[
#include <ghostty/vt.h>
int main() {
    auto option = GHOSTTY_TERMINAL_OPT_PROGRAM_STATUS;
    GhosttyTerminalProgramStatus event{};
    return static_cast<int>(option) + static_cast<int>(event.state);
}
]=] KWI_GHOSTTY_PROGRAM_STATUS_AVAILABLE)
cmake_pop_check_state()
if(KWI_GHOSTTY_PROGRAM_STATUS_AVAILABLE)
    target_compile_definitions(ghostty-qt PRIVATE KWI_GHOSTTY_HAS_PROGRAM_STATUS)
endif()
