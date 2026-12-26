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
# Unit tests of CONFIGURE's edits of CONFIG.SYS and AUTOEXEC.BAT (apps/configure/edit.c), which make no system call.

set(configure "${PROJECT_SOURCE_DIR}/apps/configure")
set(lib "${PROJECT_SOURCE_DIR}/lib")

dos64_add_unit_test(configure_tests SOURCES edit_tests.cpp topic_tests.cpp theme_tests.cpp
                    "${configure}/edit.c"
                    "${configure}/theme.c"
                    "${lib}/sapphire/src/theme.c"
                    "${lib}/sapphire/src/colours.c")
target_include_directories(configure_tests PRIVATE "${configure}" "${lib}/sapphire/src" "${lib}/tui/include")
target_compile_definitions(configure_tests PRIVATE CONFIGURE_SOURCES="${configure}")

# CONFIGURE's table of the VDM's settings must be what tools/vdm/gen_settings.py makes of the listing VDM /SETTINGS
# wrote, kept in tools/vdm/settings.txt (D263): a table edited by hand, or a listing changed without the table, fails.
find_program(DOS64_PYTHON NAMES python3 REQUIRED)
add_test(NAME configure_vdm_table
    COMMAND "${DOS64_PYTHON}" "${PROJECT_SOURCE_DIR}/tools/vdm/gen_settings.py" --check
            "${PROJECT_SOURCE_DIR}/tools/vdm/settings.txt" "${configure}/vdmtable.c")