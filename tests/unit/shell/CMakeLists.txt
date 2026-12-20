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
# Unit tests for lib/shell.

dos64_add_unit_test(shell_tests
    SOURCES
        alias_tests.cpp
        attrib_tests.cpp
        boxes_tests.cpp
        colors_tests.cpp
        condition_tests.cpp
        descript_tests.cpp
        directives_tests.cpp
        edit_tests.cpp
        encoding_tests.cpp
        eval_tests.cpp
        expand_tests.cpp
        functions_tests.cpp
        ini_tests.cpp
        keys_tests.cpp
        parse_tests.cpp
        prompt_tests.cpp
        ranges_tests.cpp
        search_tests.cpp
        select_tests.cpp
    LIBRARIES dos64_shell)