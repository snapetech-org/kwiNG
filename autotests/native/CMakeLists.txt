# SPDX-FileCopyrightText: 2026 SnapeTech contributors
# SPDX-License-Identifier: BSD-2-Clause
add_executable(nativeactivationtest nativeactivationtest.cpp ../../src/NativeActivation.cpp ../../src/NativeActivation.h)
target_link_libraries(nativeactivationtest PRIVATE Qt6::Core Qt6::Network Qt6::Test)
target_include_directories(nativeactivationtest PRIVATE ../../src)
add_test(NAME native-activation COMMAND nativeactivationtest)
set_tests_properties(native-activation PROPERTIES TIMEOUT 25 LABELS "integration;platform")
