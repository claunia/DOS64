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
# Builds WRITE.APP, Sapphire Write, a clean-room recreation of GEM Write 1.0's interface, as a Sapphire
# .APP after PAINT's pattern. The PE subsystem is 5341h ("SA"), which COMMAND.COM does not run:
# SAPPHIRE.EXE loads it with DOS64_SYS_LOAD_MODULE. The standard crt1.o is left out (-nostartfiles);
# sapcrt1.cpp calls app_main(api) instead. An additional program, staged in \APPS\WRITE with its own
# package (D247), not in the base system. PAINT's picture codec (apps/paint/img.c, pure logic) is
# compiled in for Insert Graphics... (D515); picimport.c reaches its header by a relative include, so
# PAINT's own headers stay off this target's include path.

cmake_minimum_required(VERSION 3.25)
project(write LANGUAGES C CXX)

set(sdk "${CMAKE_CURRENT_SOURCE_DIR}/../../sdk")

add_executable(write main.c doc.c fmt.c import.c inf.c picimport.c swd.c strings.c
                    "${CMAKE_CURRENT_SOURCE_DIR}/../paint/img.c"
                    "${sdk}/libdos64/dos64.c"
                    "${sdk}/sapphire/sapphire.c" "${sdk}/sapphire/resource.c" "${sdk}/sapphire/sapcrt1.cpp")
target_include_directories(write PRIVATE "${sdk}/sapphire" "${sdk}/sapphire/include"
                                         "${sdk}/libdos64/include"
                                         "${CMAKE_CURRENT_SOURCE_DIR}/../../kernel/include"
                                         "${CMAKE_CURRENT_BINARY_DIR}")
target_compile_options(write PRIVATE -Wall -Wextra -Wno-missing-field-initializers)
target_link_options(write PRIVATE -nostartfiles -Wl,--subsystem,0x5341 -Wl,--entry,dos64_sap_start)
set_target_properties(write PROPERTIES OUTPUT_NAME WRITE SUFFIX ".APP" C_STANDARD 17 CXX_STANDARD 17)

# WRITE's resources: write.srs compiled by the host's SRSC into a COFF object with the .rsrc section,
# linked into the program as any object, and the generated header of the resource numbers on the include
# path. DOS64_SRSC is passed by the outer build (apps/CMakeLists.txt).
if(NOT DOS64_SRSC)
    message(FATAL_ERROR "write: DOS64_SRSC is not set; build WRITE through the outer build (apps/CMakeLists.txt)")
endif()

set(write_coff "${CMAKE_CURRENT_BINARY_DIR}/write_res.obj")
set(write_header "${CMAKE_CURRENT_BINARY_DIR}/write_res.h")

add_custom_command(
    OUTPUT "${write_coff}" "${write_header}"
    COMMAND "${DOS64_SRSC}" "${CMAKE_CURRENT_SOURCE_DIR}/write.srs"
            --coff "${write_coff}"
            --header "${write_header}"
    DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/write.srs" "${DOS64_SRSC}"
            "${CMAKE_CURRENT_SOURCE_DIR}/../icons/write.svg"
    WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}"
    COMMENT "Compiling WRITE's resources"
    VERBATIM)

add_custom_target(write_resources DEPENDS "${write_coff}" "${write_header}")

set_source_files_properties("${write_coff}" PROPERTIES EXTERNAL_OBJECT TRUE GENERATED TRUE)
target_sources(write PRIVATE "${write_coff}")
add_dependencies(write write_resources)