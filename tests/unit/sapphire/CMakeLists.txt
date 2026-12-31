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
# Unit tests for lib/sapphire.

dos64_add_unit_test(sapphire_tests SOURCES draw_tests.cpp window_tests.cpp control_tests.cpp theme_tests.cpp resource_tests.cpp font_tests.cpp bitmap_font_tests.cpp LIBRARIES dos64_sapphire)
target_include_directories(sapphire_tests PRIVATE "${PROJECT_SOURCE_DIR}/lib/sapphire/src")
# The font tests read the TrueType fonts of third_party/fonts, wherever ctest runs them from.
target_compile_definitions(sapphire_tests PRIVATE DOS64_SOURCE_DIR="${PROJECT_SOURCE_DIR}")

# The bindings' argument marshaling: host_api.c against recording host_* stubs, without lib/sapphire.
# attr_layout_lib.c and attr_layout_sdk.c export the host's and the SDK's sap_text_attr layouts for the
# mirror test, so the two headers cannot drift apart unnoticed (D403).
dos64_add_unit_test(host_api_tests SOURCES host_api_tests.cpp attr_layout_lib.c attr_layout_sdk.c
                    theme_layout_lib.c theme_layout_sdk.c
                    "${PROJECT_SOURCE_DIR}/apps/sapphire/host_api.c")
target_include_directories(host_api_tests PRIVATE "${PROJECT_SOURCE_DIR}/sdk/sapphire/include"
                           "${PROJECT_SOURCE_DIR}/apps/sapphire"
                           "${PROJECT_SOURCE_DIR}/lib/sapphire/src")

# The system theme as SAPPHIRE.INI keeps it: theme_ini.c against temporary files.
dos64_add_unit_test(theme_ini_tests SOURCES theme_ini_tests.cpp
                    "${PROJECT_SOURCE_DIR}/apps/sapphire/theme_ini.c"
                    LIBRARIES dos64_sapphire)
target_include_directories(theme_ini_tests PRIVATE "${PROJECT_SOURCE_DIR}/apps/sapphire"
                           "${PROJECT_SOURCE_DIR}/lib/sapphire/src")

# The host's alert layout: alert.c's wrap against a fake measurer, and the icon drawn on a test surface.
dos64_add_unit_test(alert_tests SOURCES alert_tests.cpp
                    "${PROJECT_SOURCE_DIR}/apps/sapphire/alert.c"
                    LIBRARIES dos64_sapphire)
target_include_directories(alert_tests PRIVATE "${PROJECT_SOURCE_DIR}/apps/sapphire"
                           "${PROJECT_SOURCE_DIR}/lib/sapphire/src")

# The host's clipboard store: clipboard.c's offer, enumeration and get.
dos64_add_unit_test(clipboard_tests SOURCES clipboard_tests.cpp
                    "${PROJECT_SOURCE_DIR}/apps/sapphire/clipboard.c")
target_include_directories(clipboard_tests PRIVATE "${PROJECT_SOURCE_DIR}/apps/sapphire")

# The host's accessory list: accessories.c's names and filtering. The directory scan needs
# dos64_find_* and is verified in a booted VM, so accessories_scan.c is left out.
dos64_add_unit_test(accessories_tests SOURCES accessories_tests.cpp
                    "${PROJECT_SOURCE_DIR}/apps/sapphire/accessories.c")
target_include_directories(accessories_tests PRIVATE "${PROJECT_SOURCE_DIR}/apps/sapphire"
                           "${PROJECT_SOURCE_DIR}/kernel/include")

# The host's file selector logic: selector.c's patterns and paths. The directory scan needs
# dos64_find_* and is verified in a booted VM, so selector_scan.c is left out.
dos64_add_unit_test(selector_tests SOURCES selector_tests.cpp
                    "${PROJECT_SOURCE_DIR}/apps/sapphire/selector.c")
target_include_directories(selector_tests PRIVATE "${PROJECT_SOURCE_DIR}/apps/sapphire")

# The host's input routing decision: route.c's priority order, pure so it is tested here and verified
# in a booted VM with several programs at once.
dos64_add_unit_test(route_tests SOURCES route_tests.cpp
                    "${PROJECT_SOURCE_DIR}/apps/sapphire/route.c")
target_include_directories(route_tests PRIVATE "${PROJECT_SOURCE_DIR}/apps/sapphire")

# The flush cascade: zorder.c's pick of the windows above a drawn one that a flush covers.
dos64_add_unit_test(zorder_tests SOURCES zorder_tests.cpp
                    "${PROJECT_SOURCE_DIR}/apps/sapphire/zorder.c"
                    LIBRARIES dos64_sapphire)

# The host's bitmaps: bitmap.c's bitmaps in colour, of one colour and off the screen, and the copy between surfaces.
dos64_add_unit_test(bitmap_tests SOURCES bitmap_tests.cpp
                    "${PROJECT_SOURCE_DIR}/apps/sapphire/bitmap.c"
                    LIBRARIES dos64_sapphire)
target_include_directories(bitmap_tests PRIVATE "${PROJECT_SOURCE_DIR}/apps/sapphire"
                           "${PROJECT_SOURCE_DIR}/lib/sapphire/src")

# The host's fonts: fonts.c's fonts of uploaded cells and of font files, and a text rasterized into a buffer.
dos64_add_unit_test(fonts_tests SOURCES fonts_tests.cpp
                    "${PROJECT_SOURCE_DIR}/apps/sapphire/fonts.c"
                    LIBRARIES dos64_sapphire)
target_include_directories(fonts_tests PRIVATE "${PROJECT_SOURCE_DIR}/apps/sapphire"
                           "${PROJECT_SOURCE_DIR}/lib/sapphire/src")
# The background a repainted pull-down keeps (D527): pure logic, compiled from the program's directory.
dos64_add_unit_test(menu_save_tests SOURCES menu_save_tests.cpp
                    "${PROJECT_SOURCE_DIR}/apps/sapphire/menu_save.c")
target_include_directories(menu_save_tests PRIVATE "${PROJECT_SOURCE_DIR}/apps/sapphire")

# The TrueType test reads a font of third_party/fonts, wherever ctest runs it from.
target_compile_definitions(fonts_tests PRIVATE DOS64_SOURCE_DIR="${PROJECT_SOURCE_DIR}")

# The bindings' surfaces: sapphire.c's drawing calls against a recording host table, on the screen and on a bitmap.
dos64_add_unit_test(surface_tests SOURCES surface_tests.cpp
                    "${PROJECT_SOURCE_DIR}/sdk/sapphire/sapphire.c")
target_include_directories(surface_tests PRIVATE "${PROJECT_SOURCE_DIR}/sdk/sapphire/include")

# The wobble of a dragged window: wobble.h's spring.
dos64_add_unit_test(wobble_tests SOURCES wobble_tests.cpp)
target_include_directories(wobble_tests PRIVATE "${PROJECT_SOURCE_DIR}/apps/sapphire")

# The SDK's resource loaders: resource.c's MENU and DIALOG parsers against hand-built payloads, corrupt data
# refused, and the wrappers against a recording sap_resource_data stub (sapphire.c is not linked, so the test
# provides the only definition).
dos64_add_unit_test(resource_load_tests SOURCES resource_load_tests.cpp
                    "${PROJECT_SOURCE_DIR}/sdk/sapphire/resource.c")
target_include_directories(resource_load_tests PRIVATE "${PROJECT_SOURCE_DIR}/sdk/sapphire/include")
target_include_directories(zorder_tests PRIVATE "${PROJECT_SOURCE_DIR}/apps/sapphire"
                           "${PROJECT_SOURCE_DIR}/lib/sapphire/src")


# The host's icon rendering: svg.c's check, nanosvg's gradients, and every icon of apps/icons rasterized.
dos64_add_unit_test(svg_tests SOURCES svg_tests.cpp
                    "${PROJECT_SOURCE_DIR}/apps/sapphire/svg.c"
                    LIBRARIES dos64_sapphire)
target_include_directories(svg_tests PRIVATE "${PROJECT_SOURCE_DIR}/apps/sapphire"
                           "${PROJECT_SOURCE_DIR}/lib/sapphire/src"
                           "${PROJECT_SOURCE_DIR}/third_party/nanosvg"
                           "${PROJECT_SOURCE_DIR}/third_party/stb")
target_compile_definitions(svg_tests PRIVATE "DOS64_ICONS_DIR=\"${PROJECT_SOURCE_DIR}/apps/icons\""
                           "DOS64_MAXVIEW_ICONS_DIR=\"${PROJECT_SOURCE_DIR}/apps/maxview/icons\"")