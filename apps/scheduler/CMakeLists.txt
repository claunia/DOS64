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
# SCHEDULER, DOS64's program scheduler (D236): its calendar, with lib/tui, and its resident part; Browse shows names the
# code page does not spell by their aliases, with lib/shell's listings, as DIR shows them.

cmake_minimum_required(VERSION 3.25)
project(scheduler LANGUAGES C)

set(lib "${CMAKE_CURRENT_SOURCE_DIR}/../../lib")

add_executable(scheduler
    calendar.c
    main.c
    schedule.c
    "${lib}/base/src/string.c"
    "${lib}/nls/src/codepages.c"
    "${lib}/nls/src/console.c"
    "${lib}/nls/src/dbcs.c"
    "${lib}/nls/src/dbcsfile.c"
    "${lib}/nls/src/nls.c"
    "${lib}/shell/src/encoding.c"
    "${lib}/shell/src/listing.c"
    "${lib}/tui/backend/dos64.c"
    "${lib}/tui/src/dialog.c"
    "${lib}/tui/src/menu.c"
    "${lib}/tui/src/screen.c"
    "${lib}/tui/src/views.c")
target_include_directories(scheduler PRIVATE "${lib}/base/include" "${lib}/nls/include" "${lib}/shell/include"
                                             "${lib}/tui/include" "${CMAKE_CURRENT_SOURCE_DIR}")
target_compile_options(scheduler PRIVATE -Wall -Wextra -Wno-missing-field-initializers)
set_target_properties(scheduler PROPERTIES OUTPUT_NAME SCHEDULER SUFFIX ".EXE" C_STANDARD 17)