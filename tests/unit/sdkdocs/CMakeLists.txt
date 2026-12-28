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
# The SDK's reference against <dos64.h> and <dos64/tls.h>: every function has its entry in docs/sdk or is listed as
# pending, and no entry names a function the headers do not have (D273); and every IOCTL function of <ioctl.h> is named
# in it (D302).

dos64_add_unit_test(sdk_reference_tests SOURCES sdk_reference_tests.cpp)
target_compile_definitions(sdk_reference_tests PRIVATE
    "DOS64_HEADER=\"${PROJECT_SOURCE_DIR}/sdk/libdos64/include/dos64.h\""
    "DOS64_SYSCALLS_HEADER=\"${PROJECT_SOURCE_DIR}/kernel/include/dos64/syscalls.h\""
    "DOS64_TLS_HEADER=\"${PROJECT_SOURCE_DIR}/sdk/tls/include/dos64/tls.h\""
    "DOS64_IOCTL_HEADER=\"${PROJECT_SOURCE_DIR}/kernel/include/ioctl.h\""
    "DOS64_SDK_DOCS=\"${PROJECT_SOURCE_DIR}/docs/sdk\""
    "DOS64_LIBDOS64_SOURCES=\"${PROJECT_SOURCE_DIR}/sdk/libdos64\"")

# The DOS64 C Library Reference against the C library's entry points: every one has its entry in docs/clib or is listed
# as pending, and no entry names a function the library does not have (D273).
dos64_add_unit_test(clib_reference_tests SOURCES clib_reference_tests.cpp)
target_compile_definitions(clib_reference_tests PRIVATE
    "DOS64_LIBC_ENTRYPOINTS=\"${PROJECT_SOURCE_DIR}/sdk/libc/overlay/config/dos64/entrypoints.txt\""
    "DOS64_CLIB_DOCS=\"${PROJECT_SOURCE_DIR}/docs/clib\"")

# The DDK's reference against <dos64/driver.h> and <dos64/ifs.h>: every function has its entry in docs/ddk or is listed
# as pending, and no entry names a function the headers do not have (D273); every structure is named in it.
dos64_add_unit_test(ddk_reference_tests SOURCES ddk_reference_tests.cpp)
target_compile_definitions(ddk_reference_tests PRIVATE
    "DOS64_DRIVER_HEADER=\"${PROJECT_SOURCE_DIR}/kernel/include/dos64/driver.h\""
    "DOS64_IFS_HEADER=\"${PROJECT_SOURCE_DIR}/kernel/include/dos64/ifs.h\""
    "DOS64_DDK_DOCS=\"${PROJECT_SOURCE_DIR}/docs/ddk\"")

# The text-mode user interface guide's reference against <tui/tui.h> and <tui/dos64.h>: every function has its entry in
# docs/tui or is listed as pending, and no entry names a function the headers do not have (D273).
dos64_add_unit_test(tui_reference_tests SOURCES tui_reference_tests.cpp)
set(tui_headers "${PROJECT_SOURCE_DIR}/lib/tui/include/tui")
target_compile_definitions(tui_reference_tests PRIVATE
    "DOS64_TUI_HEADERS=\"${tui_headers}/tui.h\", \"${tui_headers}/dos64.h\""
    "DOS64_TUI_DOCS=\"${PROJECT_SOURCE_DIR}/docs/tui\"")

# The Sapphire Developer's Guide's reference against <sapphire/sapphire.h> and the headers beside it: every function of
# the bindings has its entry in docs/sapdev or is listed as pending, and no entry names a function they do not have
# (D273).
dos64_add_unit_test(sapphire_reference_tests SOURCES sapphire_reference_tests.cpp)
set(sapphire_headers "${PROJECT_SOURCE_DIR}/sdk/sapphire/include/sapphire")
target_compile_definitions(sapphire_reference_tests PRIVATE
    "DOS64_SAPPHIRE_HEADERS=\"${sapphire_headers}/sapphire.h\", \"${sapphire_headers}/draw.h\", \"${sapphire_headers}/window.h\", \"${sapphire_headers}/control.h\", \"${sapphire_headers}/resource.h\", \"${sapphire_headers}/theme.h\", \"${sapphire_headers}/clipboard.h\", \"${sapphire_headers}/selector.h\""
    "DOS64_SAPDEV_DOCS=\"${PROJECT_SOURCE_DIR}/docs/sapdev\"")