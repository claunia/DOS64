# SPDX-License-Identifier: GPL-3.0-or-later
#
# This file is part of DOS64.
# Copyright (c) 2026-2027 Natalia Portillo.
#
# This program is free software: you can redistribute it and/or modify
# it under the terms of the GNU General Public License as published by
# the Free Software Foundation, either version 3 of the License, or
# (at your option) any later version.
#
# This program is distributed in the hope that it will be useful, but
# WITHOUT ANY WARRANTY; without even the implied warranty of
# MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the GNU
# General Public License for more details.
#
# You should have received a copy of the GNU General Public License
# along with this program. If not, see <https://www.gnu.org/licenses/>.
#
# Builds EXPTEST.EXE with the DOS64 SDK, and EXPSUITE.EXE, Expat's own tests, as the runtime tests stage them.

cmake_minimum_required(VERSION 3.25)
project(exptest LANGUAGES C)

# CMake's own module, whose target's name is not that of Expat's own build below.
find_package(EXPAT MODULE REQUIRED)

add_executable(exptest exptest.c)
target_compile_options(exptest PRIVATE -Wall -Wextra)
target_link_libraries(exptest PRIVATE EXPAT::EXPAT)
set_target_properties(exptest PROPERTIES OUTPUT_NAME EXPTEST SUFFIX ".EXE" C_STANDARD 17)

# Expat's tests have the library's sources in them, built to be tested: DOS64's, as sdk/libraries/expat builds them.
get_filename_component(DOS64_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/../../.." ABSOLUTE)

set(SOURCE "${DOS64_ROOT}/third_party/expat/expat")
set(DIRECTORIES CMakeLists.txt ConfigureChecks.cmake cmake expat.pc.cmake expat_config.h.cmake gennmtab lib run.sh.in tests xmlwf)
set(PATCHES "${DOS64_ROOT}/sdk/libraries/expat/patches")
set(DESTINATION "${CMAKE_CURRENT_BINARY_DIR}/source")
include("${DOS64_ROOT}/cmake/PrepareImportedSource.cmake")
file(GLOB expat_patches CONFIGURE_DEPENDS "${PATCHES}/*.patch")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${expat_patches})

set(HAVE_OFF_T ON)
set(EXPAT_SHARED_LIBS OFF)
set(EXPAT_BUILD_TOOLS OFF)
set(EXPAT_BUILD_EXAMPLES OFF)
set(EXPAT_BUILD_TESTS ON)
set(EXPAT_BUILD_DOCS OFF)
set(EXPAT_ENABLE_INSTALL OFF)
add_subdirectory("${DESTINATION}" expat EXCLUDE_FROM_ALL)
set_target_properties(runtests PROPERTIES EXCLUDE_FROM_ALL OFF OUTPUT_NAME EXPSUITE SUFFIX ".EXE"
                                          RUNTIME_OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}")
add_custom_target(suite ALL DEPENDS runtests)