# SPDX-License-Identifier: BSD-2-Clause
# Run in a Visual Studio developer environment after Qt deploy. Collect direct
# and transitive external (KDE, Ghostty, OpenSSL, etc.) PE imports from the SDK.
if(NOT DEFINED STAGE OR NOT DEFINED SDK)
    message(FATAL_ERROR "Require STAGE and SDK")
endif()
file(GLOB_RECURSE dlls "${STAGE}/*.dll")
file(GLOB_RECURSE exes "${STAGE}/*.exe")
file(GET_RUNTIME_DEPENDENCIES
    EXECUTABLES ${exes} LIBRARIES ${dlls}
    DIRECTORIES "${STAGE}/bin" "${SDK}/bin"
    RESOLVED_DEPENDENCIES_VAR resolved
    UNRESOLVED_DEPENDENCIES_VAR unresolved
    CONFLICTING_DEPENDENCIES_PREFIX conflicts
    PRE_EXCLUDE_REGEXES "^api-ms-win-" "^ext-ms-win-"
    POST_EXCLUDE_REGEXES "[/\\\\][Ss]ystem32[/\\\\]" "[/\\\\][Ss]ys[Ww][Oo][Ww]64[/\\\\]")
if(unresolved OR conflicts_FILENAMES)
    message(FATAL_ERROR "Unresolved/conflicting native dependencies: ${unresolved}; ${conflicts_FILENAMES}")
endif()
foreach(dependency IN LISTS resolved)
    file(TO_CMAKE_PATH "${dependency}" dependency)
    cmake_path(IS_PREFIX STAGE "${dependency}" NORMALIZE in_stage)
    cmake_path(IS_PREFIX SDK "${dependency}" NORMALIZE in_sdk)
    if(NOT in_stage)
        if(NOT in_sdk)
            message(FATAL_ERROR "Non-SDK dependency must be explicitly packaged: ${dependency}")
        endif()
        file(COPY "${dependency}" DESTINATION "${STAGE}/bin")
    endif()
endforeach()
