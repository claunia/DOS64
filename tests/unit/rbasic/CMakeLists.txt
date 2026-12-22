# SPDX-License-Identifier: GPL-3.0-or-later
#
# This file is part of DOS64.
# Copyright (c) 2026 Natalia Portillo.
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
# Claunia's Rapid BASIC's unit tests (D319): every part of apps/rbasic but the IDE and the program's entry, which call
# DOS64, compiled from where it lives (D154). Each part's sources are its directory's .c files, and each test file here
# is a part's, so that parts written apart add theirs without touching this file.

set(rbasic "${PROJECT_SOURCE_DIR}/apps/rbasic")

file(GLOB_RECURSE rbasic_sources CONFIGURE_DEPENDS "${rbasic}/*.c")
list(FILTER rbasic_sources EXCLUDE REGEX "^${rbasic}/(ide|dos64)/|^${rbasic}/main\\.c$")
file(GLOB rbasic_tests CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/*.cpp")

dos64_add_unit_test(rbasic_tests SOURCES ${rbasic_tests} ${rbasic_sources})
target_include_directories(rbasic_tests PRIVATE "${rbasic}")
# Where the tests' BASIC programs and TANKS.BAS are: __FILE__ is relative when the build is inside the source tree, and
# the tests are listed from their build folder.
target_compile_definitions(rbasic_tests PRIVATE RBASIC_PROGRAMS="${CMAKE_CURRENT_SOURCE_DIR}/programs"
                                                DOS64_SOURCE_DIR="${PROJECT_SOURCE_DIR}")