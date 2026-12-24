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
# Tests of COMMAND.COM's usage texts, DOSKEY macros and command line splitting, built from its own sources, which
# they also read to find its internal commands.

set(command "${PROJECT_SOURCE_DIR}/apps/command")

dos64_add_unit_test(command_tests SOURCES usage_tests.cpp macros_tests.cpp split_tests.cpp "${command}/usage.c"
                    "${command}/macros.c" "${command}/split.c")
target_include_directories(command_tests PRIVATE "${command}")
target_compile_definitions(command_tests PRIVATE COMMAND_SOURCES="${command}")