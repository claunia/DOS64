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
# Unit tests for FEP's input methods (apps/fep), built for the host.

set(fep "${PROJECT_SOURCE_DIR}/apps/fep")

dos64_add_unit_test(ime_tests
    SOURCES dict_tests.cpp hangul_tests.cpp ime_tests.cpp kana_tests.cpp zhuyin_tests.cpp "${fep}/dict.c"
            "${fep}/hangul.c" "${fep}/ime.c" "${fep}/kana.c" "${fep}/zhuyin.c")
target_include_directories(ime_tests PRIVATE "${fep}")

# The input method tests read the dictionaries the build makes.
include("${fep}/dictionaries.cmake")
add_dependencies(ime_tests dos64_ime_dictionaries)
target_compile_definitions(ime_tests PRIVATE "DOS64_IME_DIR=\"${DOS64_IME_DIR}\"")