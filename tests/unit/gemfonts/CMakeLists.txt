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
# This program is distributed in the hope that it will be useful,
# but WITHOUT ANY WARRANTY; without even the implied warranty of
# MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the GNU
# General Public License for more details.
#
# You should have received a copy of the GNU General Public License
# along with this program. If not, see <https://www.gnu.org/licenses/>.
#
# Tests of gemfonts, the converter of GEM's bitmap fonts to Sapphire's .SBF format, run as a
# subprocess on the real fonts of third_party/gem-fonts, with the outputs loaded back through
# lib/sapphire's own loader.

dos64_add_unit_test(gemfonts_tests
                    SOURCES gemfonts_tests.cpp
                    LIBRARIES dos64_sapphire)
target_compile_definitions(gemfonts_tests PRIVATE
                           GEMFONTS_PATH="$<TARGET_FILE:gemfonts>"
                           GEM_FONTS_DIR="${CMAKE_SOURCE_DIR}/third_party/gem-fonts")
target_include_directories(gemfonts_tests PRIVATE "${PROJECT_SOURCE_DIR}/lib/sapphire/src")
add_dependencies(gemfonts_tests gemfonts)
