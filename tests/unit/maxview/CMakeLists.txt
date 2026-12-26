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
# MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the
# GNU General Public License for more details.
#
# You should have received a copy of the GNU General Public License
# along with this program. If not, see <https://www.gnu.org/licenses/>.
#
# Unit tests for MAXVIEW, built for the host. The older test files in this directory are stale — they
# reference sources that have moved — and are not built; theme_tests.cpp covers the system theme.

set(maxview "${PROJECT_SOURCE_DIR}/apps/maxview")
set(sdk "${PROJECT_SOURCE_DIR}/sdk")

# MAXVIEW's system theme: schemes.c through the SDK bindings against a fake host (D269, D403).
dos64_add_unit_test(maxview_theme_tests SOURCES theme_tests.cpp
                    "${maxview}/schemes.c"
                    "${sdk}/sapphire/sapphire.c")
target_include_directories(maxview_theme_tests PRIVATE "${maxview}" "${sdk}/sapphire/include")

# The pure rules of the panes under the host's windows (D253).
dos64_add_unit_test(maxview_panes_tests SOURCES panes_tests.cpp)
target_include_directories(maxview_panes_tests PRIVATE "${maxview}" "${sdk}/sapphire/include")

# The item kinds: which names are programs, documents and folders (D343).
dos64_add_unit_test(maxview_items_tests SOURCES items_tests.cpp "${maxview}/items.c")
target_include_directories(maxview_items_tests PRIVATE "${maxview}" "${PROJECT_SOURCE_DIR}/lib/fs/include"
                                                       "${PROJECT_SOURCE_DIR}/lib/nls/include")

# The menu resource against the commands: maxview.srs's MENU statements carry commands.h's CMD_* values, named in
# trailing comments, and the bar's titles in the order main.c's menu_item() expects (D344).
dos64_add_unit_test(maxview_menu_tests SOURCES menu_tests.cpp)
target_compile_definitions(maxview_menu_tests PRIVATE MAXVIEW_DIR="${maxview}")
