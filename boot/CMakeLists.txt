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
#
# UEFI loader, installed as \EFI\BOOT\BOOTX64.EFI.

dos64_add_efi_application(bootx64
    src/bmp.c
    src/codepage.c
    src/config.c
    src/efi.c
    src/exit.c
    src/file.c
    src/gop.c
    src/info.c
    src/kernel.c
    src/log.c
    src/logo.c
    src/main.c
    src/memory_map.c
    src/paging.c
    src/volume.c)
target_include_directories(bootx64 PRIVATE include)
target_link_libraries(bootx64 PRIVATE dos64_base dos64_fs dos64_nls dos64_pe)
set_target_properties(bootx64 PROPERTIES OUTPUT_NAME BOOTX64)

dos64_stage_file(TARGET bootx64 DESTINATION EFI/BOOT/BOOTX64.EFI)
# The start-up logo, \LOGO.SYS, a BMP as MS-DOS 7's, from DOS64's logo (D271).
find_program(DOS64_PYTHON NAMES python3 REQUIRED)

set(logo_png "${PROJECT_SOURCE_DIR}/docs/logo/dos64-600.png")
set(logo_bmp "${CMAKE_CURRENT_BINARY_DIR}/LOGO.SYS")

add_custom_command(OUTPUT "${logo_bmp}"
    COMMAND "${DOS64_PYTHON}" -I "${PROJECT_SOURCE_DIR}/tools/logo/mklogo.py" "${logo_png}" "${logo_bmp}"
    DEPENDS "${PROJECT_SOURCE_DIR}/tools/logo/mklogo.py" "${logo_png}"
    COMMENT "Making the start-up logo"
    VERBATIM)
add_custom_target(dos64_logo DEPENDS "${logo_bmp}")

dos64_stage_file(FILE "${logo_bmp}" DESTINATION LOGO.SYS DEPENDS dos64_logo)