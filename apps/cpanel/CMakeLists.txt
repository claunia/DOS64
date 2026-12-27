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
# Builds CPANEL.APP, the control panel as a Sapphire .APP (D409). The PE subsystem is 5341h ("SA"),
# which COMMAND.COM does not run: SAPPHIRE.EXE loads it with DOS64_SYS_LOAD_MODULE. The standard crt1.o
# is left out (-nostartfiles); sapcrt1.cpp calls app_main(api) instead.

cmake_minimum_required(VERSION 3.25)
project(cpanel LANGUAGES C CXX)

set(sdk "${CMAKE_CURRENT_SOURCE_DIR}/../../sdk")
set(lib "${CMAKE_CURRENT_SOURCE_DIR}/../../lib")

add_executable(cpanel main.c categories.c command.c dialog.c disks.c display.c energy.c hardware.c loader.c mouse.c
                      network.c regional.c screen.c serial.c settings.c startup.c strings.c system.c theme.c time.c
                      vdm.c
                      "${CMAKE_CURRENT_SOURCE_DIR}/../configure/edit.c"
                      "${CMAKE_CURRENT_SOURCE_DIR}/../configure/vdmtable.c"
                      "${sdk}/sapphire/sapphire.c" "${sdk}/sapphire/resource.c" "${sdk}/sapphire/sapcrt1.cpp"
                      "${lib}/base/src/crc32.c" "${lib}/base/src/string.c"
                      "${lib}/efiboot/src/efiboot.c" "${lib}/efiboot/src/esp.c"
                      "${lib}/fs/src/aliases.c" "${lib}/fs/src/fat.c" "${lib}/fs/src/fat_format.c"
                      "${lib}/fs/src/format_common.c" "${lib}/fs/src/fs.c" "${lib}/fs/src/names.c"
                      "${lib}/fs/src/path.c" "${lib}/hwmatch/src/catalog.c" "${lib}/hwmatch/src/dos64.c"
                      "${lib}/hwmatch/src/hwids.c"
                      "${lib}/nls/src/codepages.c" "${lib}/nls/src/console.c"
                      "${lib}/nls/src/country.c" "${lib}/nls/src/dbcs.c" "${lib}/nls/src/dbcsfile.c"
                      "${lib}/nls/src/nls.c" "${lib}/part/src/part.c" "${lib}/part/src/security.c"
                      "${lib}/shell/src/directives.c" "${lib}/shell/src/ini.c" "${lib}/shell/src/prompt.c"
                      "${lib}/usb/src/storage_quirks.c" "${lib}/wificfg/src/edit.c" "${lib}/wificfg/src/line.c")
target_include_directories(cpanel PRIVATE "${sdk}/sapphire" "${sdk}/sapphire/include"
                                          "${sdk}/libdos64/include" "${lib}/base/include"
                                          "${lib}/efiboot/include" "${lib}/fs/include" "${lib}/hwmatch/include"
                                          "${lib}/nls/include" "${lib}/wificfg/include"
                                          "${lib}/part/include" "${lib}/shell/include" "${lib}/usb/include"
                                          "${CMAKE_CURRENT_SOURCE_DIR}/../../kernel/include"
                                          "${CMAKE_CURRENT_BINARY_DIR}")
target_compile_options(cpanel PRIVATE -Wall -Wextra -Wno-missing-field-initializers)
target_link_options(cpanel PRIVATE -nostartfiles -Wl,--subsystem,0x5341 -Wl,--entry,dos64_sap_start)
set_target_properties(cpanel PROPERTIES OUTPUT_NAME CPANEL SUFFIX ".APP" C_STANDARD 17 CXX_STANDARD 17)

# CPANEL's resources (D409): cpanel.srs compiled by the host's SRSC into a COFF object with the .rsrc
# section, linked into the program as any object, and the generated header of the resource numbers on the
# include path. DOS64_SRSC is passed by the outer build (apps/CMakeLists.txt).
if(NOT DOS64_SRSC)
    message(FATAL_ERROR "cpanel: DOS64_SRSC is not set; build CPANEL through the outer build (apps/CMakeLists.txt)")
endif()

set(cpanel_coff "${CMAKE_CURRENT_BINARY_DIR}/cpanel_res.obj")
set(cpanel_header "${CMAKE_CURRENT_BINARY_DIR}/cpanel_res.h")
set(cpanel_icons
    "${CMAKE_CURRENT_SOURCE_DIR}/../icons/nlsfunc.svg"
    "${CMAKE_CURRENT_SOURCE_DIR}/../icons/clock.svg"
    "${CMAKE_CURRENT_SOURCE_DIR}/../icons/mode.svg"
    "${CMAKE_CURRENT_SOURCE_DIR}/../icons/sysinfo.svg"
    "${CMAKE_CURRENT_SOURCE_DIR}/icons/loader.svg"
    "${CMAKE_CURRENT_SOURCE_DIR}/../icons/installhw.svg"
    "${CMAKE_CURRENT_SOURCE_DIR}/../icons/net.svg"
    "${CMAKE_CURRENT_SOURCE_DIR}/icons/serial.svg"
    "${CMAKE_CURRENT_SOURCE_DIR}/../icons/fdisk.svg"
    "${CMAKE_CURRENT_SOURCE_DIR}/../icons/vdm.svg"
    "${CMAKE_CURRENT_SOURCE_DIR}/../icons/command.svg"
    "${CMAKE_CURRENT_SOURCE_DIR}/icons/startup.svg"
    "${CMAKE_CURRENT_SOURCE_DIR}/icons/theme.svg"
    "${CMAKE_CURRENT_SOURCE_DIR}/icons/display.svg"
    "${CMAKE_CURRENT_SOURCE_DIR}/icons/mouse.svg"
    "${CMAKE_CURRENT_SOURCE_DIR}/icons/energy.svg")

add_custom_command(
    OUTPUT "${cpanel_coff}" "${cpanel_header}"
    COMMAND "${DOS64_SRSC}" "${CMAKE_CURRENT_SOURCE_DIR}/cpanel.srs"
            --coff "${cpanel_coff}"
            --header "${cpanel_header}"
    DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/cpanel.srs" "${DOS64_SRSC}" ${cpanel_icons}
    WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}"
    COMMENT "Compiling CPANEL's resources"
    VERBATIM)

add_custom_target(cpanel_resources DEPENDS "${cpanel_coff}" "${cpanel_header}")

set_source_files_properties("${cpanel_coff}" PROPERTIES EXTERNAL_OBJECT TRUE GENERATED TRUE)
target_sources(cpanel PRIVATE "${cpanel_coff}")
add_dependencies(cpanel cpanel_resources)