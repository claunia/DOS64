# SPDX-License-Identifier: GPL-3.0-or-later
#
# Unit tests. Built in host mode only.

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

set(BUILD_GMOCK OFF CACHE BOOL "" FORCE)
set(INSTALL_GTEST OFF CACHE BOOL "" FORCE)
add_subdirectory("${PROJECT_SOURCE_DIR}/third_party/googletest" googletest EXCLUDE_FROM_ALL SYSTEM)

include(GoogleTest)

add_subdirectory(unit)