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
# Builds CONFIGURE.EXE with the DOS64 SDK, and with it lib/tui, lib/nls, lib/hwmatch, lib/shell and lib/efiboot.

cmake_minimum_required(VERSION 3.25)
project(configure LANGUAGES C)

set(lib "${CMAKE_CURRENT_SOURCE_DIR}/../../lib")

add_executable(configure
    command.c
    configure.c
    country.c
    disks.c
    edit.c
    hardware.c
    loader.c
    network.c
    screen.c
    serial.c
    startup.c
    system.c
    theme.c
    time.c
    vdm.c
    vdmtable.c
    "${lib}/base/src/crc32.c"
    "${lib}/base/src/string.c"
    "${lib}/efiboot/src/efiboot.c"
    "${lib}/efiboot/src/esp.c"
    "${lib}/fs/src/aliases.c"
    "${lib}/fs/src/fat.c"
    "${lib}/fs/src/fat_format.c"
    "${lib}/fs/src/format_common.c"
    "${lib}/fs/src/fs.c"
    "${lib}/fs/src/names.c"
    "${lib}/fs/src/path.c"
    "${lib}/hwmatch/src/catalog.c"
    "${lib}/hwmatch/src/dos64.c"
    "${lib}/hwmatch/src/hwids.c"
    "${lib}/nls/src/codepages.c"
    "${lib}/nls/src/console.c"
    "${lib}/nls/src/country.c"
    "${lib}/nls/src/dbcs.c"
    "${lib}/nls/src/dbcsfile.c"
    "${lib}/nls/src/nls.c"
    "${lib}/part/src/part.c"
    "${lib}/part/src/security.c"
    "${lib}/sapphire/src/colours.c"
    "${lib}/sapphire/src/theme.c"
    "${lib}/shell/src/directives.c"
    "${lib}/shell/src/ini.c"
    "${lib}/shell/src/prompt.c"
    "${lib}/tui/backend/dos64.c"
    "${lib}/tui/src/dialog.c"
    "${lib}/tui/src/menu.c"
    "${lib}/tui/src/screen.c"
    "${lib}/usb/src/storage_quirks.c"
    "${lib}/wificfg/src/edit.c"
    "${lib}/wificfg/src/line.c")
target_include_directories(configure PRIVATE "${lib}/base/include" "${lib}/efiboot/include" "${lib}/fs/include"
                                             "${lib}/hwmatch/include" "${lib}/nls/include" "${lib}/part/include"
                                             "${lib}/sapphire/src" "${lib}/shell/include" "${lib}/tui/include"
                                             "${lib}/usb/include"
                                             "${lib}/wificfg/include" "${CMAKE_CURRENT_SOURCE_DIR}")
target_compile_options(configure PRIVATE -Wall -Wextra -Wno-missing-field-initializers)
set_target_properties(configure PROPERTIES OUTPUT_NAME CONFIGURE SUFFIX ".EXE" C_STANDARD 17)