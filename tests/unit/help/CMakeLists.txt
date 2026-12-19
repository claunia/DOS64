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
# Tests of HELP's help file reader, built from its own sources, and of the topics: mkhelp.py checks every topic and
# link, and that every internal command and CONFIG.SYS directive has a topic (D193).

set(help "${PROJECT_SOURCE_DIR}/apps/help")

dos64_add_unit_test(help_tests SOURCES helpfile_tests.cpp "${help}/helpfile.c")
target_include_directories(help_tests PRIVATE "${help}")

find_program(DOS64_PYTHON NAMES python3 REQUIRED)
add_test(NAME help_topics
    COMMAND "${DOS64_PYTHON}" "${PROJECT_SOURCE_DIR}/tools/help/mkhelp.py" --topics "${help}/topics"
            --usage "${PROJECT_SOURCE_DIR}/apps/command/usage.c"
            --config "${PROJECT_SOURCE_DIR}/kernel/src/core/config.c"
            --output "${CMAKE_CURRENT_BINARY_DIR}/HELP.HLP")