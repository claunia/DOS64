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

# mvstrings.c includes maxview_res.h, the header SRSC generates from maxview.srs (D344), so the host build
# compiles the script too — SRSC asks for --rsrc or --coff as well, whose binary is a byproduct here.
set(maxview_header "${CMAKE_CURRENT_BINARY_DIR}/maxview_res.h")

add_custom_command(
    OUTPUT "${maxview_header}" "${CMAKE_CURRENT_BINARY_DIR}/maxview_res.bin"
    COMMAND $<TARGET_FILE:srsc> "${maxview}/maxview.srs"
            --rsrc "${CMAKE_CURRENT_BINARY_DIR}/maxview_res.bin"
            --header "${maxview_header}"
    DEPENDS "${maxview}/maxview.srs" srsc
    WORKING_DIRECTORY "${maxview}"
    COMMENT "Compiling MAXVIEW's resource header for the host tests"
    VERBATIM)

add_custom_target(maxview_res_header DEPENDS "${maxview_header}")

# MAXVIEW's system theme: ui_theme_from_system()'s mapping of the host's sap_theme (D269).
dos64_add_unit_test(maxview_theme_tests SOURCES theme_tests.cpp "${maxview}/schemes.c")
target_include_directories(maxview_theme_tests PRIVATE "${maxview}" "${sdk}/sapphire/include")

# The pure rules of the panes under the host's windows (D253).
dos64_add_unit_test(maxview_panes_tests SOURCES panes_tests.cpp)
target_include_directories(maxview_panes_tests PRIVATE "${maxview}" "${sdk}/sapphire/include")

# The desktop's own layout (D402): the Computer icon's cell and hit test, and the rectangle the windows
# float at over the background, pure helpers in desktop.h.
dos64_add_unit_test(maxview_desktop_icon_tests SOURCES desktop_icon_tests.cpp desktop_float_tests.cpp)
target_include_directories(maxview_desktop_icon_tests PRIVATE "${maxview}" "${sdk}/sapphire/include")

# The item kinds: which names are programs, documents and folders (D343). items.c reads its information
# line's texts from STRINGTABLE 1 (mvstrings.c), so the test links the loader and the SDK bindings and
# generates maxview_res.h like the theme tests do; the tests never call items_info(), so no strings are
# loaded.
dos64_add_unit_test(maxview_items_tests SOURCES items_tests.cpp "${maxview}/items.c"
                    "${maxview}/mvstrings.c" "${sdk}/sapphire/sapphire.c")
target_include_directories(maxview_items_tests PRIVATE "${maxview}" "${PROJECT_SOURCE_DIR}/lib/fs/include"
                                                       "${PROJECT_SOURCE_DIR}/lib/nls/include"
                                                       "${sdk}/sapphire/include"
                                                       "${CMAKE_CURRENT_BINARY_DIR}")
add_dependencies(maxview_items_tests maxview_res_header)

# The menu resource against the commands: maxview.srs's MENU statements carry commands.h's CMD_* values, named in
# trailing comments, and the bar's titles in the order main.c's menu_item() expects (D344).
dos64_add_unit_test(maxview_menu_tests SOURCES menu_tests.cpp)
target_compile_definitions(maxview_menu_tests PRIVATE MAXVIEW_DIR="${maxview}")

# The icons: maxview.srs's DATA statements against icons.c's resource tables (named in trailing
# comments on both sides, so the two never drift apart), and icons_load()/icons_draw() through the
# SDK bindings against a fake host that serves the compiled resources (D344).
dos64_add_unit_test(maxview_icons_tests SOURCES icons_tests.cpp resource_server.cpp
                    "${maxview}/icons.c"
                    "${maxview}/mvstrings.c"
                    "${sdk}/sapphire/sapphire.c")
target_include_directories(maxview_icons_tests PRIVATE "${maxview}" "${sdk}/sapphire/include"
                                                       "${CMAKE_CURRENT_BINARY_DIR}")
target_compile_definitions(maxview_icons_tests PRIVATE MAXVIEW_DIR="${maxview}"
                                                       MAXVIEW_RES_BIN="${CMAKE_CURRENT_BINARY_DIR}/maxview_res.bin")
add_dependencies(maxview_icons_tests maxview_res_header)

# MAXVIEW.INI's windows list: any number of [WindowN] sections read and written back (D253). settings.c
# needs the programs list (apps.c), which asks items.c about names; items.c reads its texts from
# STRINGTABLE 1 (mvstrings.c), so the test generates maxview_res.h like the items tests do.
dos64_add_unit_test(maxview_settings_tests SOURCES settings_windows_tests.cpp
                    "${maxview}/settings.c"
                    "${maxview}/apps.c"
                    "${maxview}/groups.c"
                    "${maxview}/items.c"
                    "${maxview}/mvstrings.c"
                    "${sdk}/sapphire/sapphire.c")
target_include_directories(maxview_settings_tests PRIVATE "${maxview}" "${PROJECT_SOURCE_DIR}/lib/fs/include"
                                                          "${PROJECT_SOURCE_DIR}/lib/nls/include"
                                                          "${sdk}/sapphire/include"
                                                          "${CMAKE_CURRENT_BINARY_DIR}")
add_dependencies(maxview_settings_tests maxview_res_header)

# The program groups: the first-start groups, the lookup and the [GroupN] keys (groups.c asks mvstrings.c
# for its texts, so the test generates maxview_res.h like the items tests do and points mv_strings at them).
dos64_add_unit_test(maxview_groups_tests SOURCES groups_tests.cpp
                    "${maxview}/groups.c"
                    "${maxview}/mvstrings.c"
                    "${sdk}/sapphire/sapphire.c")
target_include_directories(maxview_groups_tests PRIVATE "${maxview}" "${sdk}/sapphire/include"
                                                        "${CMAKE_CURRENT_BINARY_DIR}")
add_dependencies(maxview_groups_tests maxview_res_header)

# The tree of folders: finding a folder opens the way to it, looking one up among those shown opens nothing.
dos64_add_unit_test(maxview_tree_tests SOURCES tree_tests.cpp "${maxview}/tree.c")
target_include_directories(maxview_tree_tests PRIVATE "${maxview}")

# The programs list defaults: Sapphire programs (.APP/.ACC) take no parameters, so they run at once (D343).
# apps.c asks items.c about names, which reads its texts from STRINGTABLE 1 (mvstrings.c), so the test
# generates maxview_res.h like the items tests do.
dos64_add_unit_test(maxview_apps_tests SOURCES apps_defaults_tests.cpp
                    "${maxview}/apps.c"
                    "${maxview}/items.c"
                    "${maxview}/mvstrings.c"
                    "${sdk}/sapphire/sapphire.c")
target_include_directories(maxview_apps_tests PRIVATE "${maxview}" "${PROJECT_SOURCE_DIR}/lib/fs/include"
                                                       "${PROJECT_SOURCE_DIR}/lib/nls/include"
                                                       "${sdk}/sapphire/include"
                                                       "${CMAKE_CURRENT_BINARY_DIR}")
add_dependencies(maxview_apps_tests maxview_res_header)
