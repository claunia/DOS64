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
# Builds PAINT.APP, Sapphire Paint, a clean-room recreation of GEM Paint 2.01's interface, as a Sapphire
# .APP after CPANEL's pattern (D409). The PE subsystem is 5341h ("SA"), which COMMAND.COM does not run:
# SAPPHIRE.EXE loads it with DOS64_SYS_LOAD_MODULE. The standard crt1.o is left out (-nostartfiles);
# sapcrt1.cpp calls app_main(api) instead. An additional program, staged in \APPS\PAINT with its own
# package (D247), not in the base system.

cmake_minimum_required(VERSION 3.25)
project(paint LANGUAGES C CXX)

set(sdk "${CMAKE_CURRENT_SOURCE_DIR}/../../sdk")

add_executable(paint main.c img.c pat.c tools.c strings.c
                    "${sdk}/sapphire/sapphire.c" "${sdk}/sapphire/resource.c" "${sdk}/sapphire/sapcrt1.cpp")
target_include_directories(paint PRIVATE "${sdk}/sapphire" "${sdk}/sapphire/include"
                                         "${CMAKE_CURRENT_SOURCE_DIR}/../../kernel/include"
                                         "${CMAKE_CURRENT_BINARY_DIR}")
target_compile_options(paint PRIVATE -Wall -Wextra -Wno-missing-field-initializers)
target_link_options(paint PRIVATE -nostartfiles -Wl,--subsystem,0x5341 -Wl,--entry,dos64_sap_start)
set_target_properties(paint PROPERTIES OUTPUT_NAME PAINT SUFFIX ".APP" C_STANDARD 17 CXX_STANDARD 17)

# PAINT's resources: paint.srs compiled by the host's SRSC into a COFF object with the .rsrc section,
# linked into the program as any object, and the generated header of the resource numbers on the include
# path. DOS64_SRSC is passed by the outer build (apps/CMakeLists.txt).
if(NOT DOS64_SRSC)
    message(FATAL_ERROR "paint: DOS64_SRSC is not set; build PAINT through the outer build (apps/CMakeLists.txt)")
endif()

set(paint_coff "${CMAKE_CURRENT_BINARY_DIR}/paint_res.obj")
set(paint_header "${CMAKE_CURRENT_BINARY_DIR}/paint_res.h")

add_custom_command(
    OUTPUT "${paint_coff}" "${paint_header}"
    COMMAND "${DOS64_SRSC}" "${CMAKE_CURRENT_SOURCE_DIR}/paint.srs"
            --coff "${paint_coff}"
            --header "${paint_header}"
    DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/paint.srs" "${DOS64_SRSC}"
            "${CMAKE_CURRENT_SOURCE_DIR}/../icons/paint.svg"
    WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}"
    COMMENT "Compiling PAINT's resources"
    VERBATIM)

add_custom_target(paint_resources DEPENDS "${paint_coff}" "${paint_header}")

set_source_files_properties("${paint_coff}" PROPERTIES EXTERNAL_OBJECT TRUE GENERATED TRUE)
target_sources(paint PRIVATE "${paint_coff}")
add_dependencies(paint paint_resources)