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
# Builds REXX.EXE, Regina REXX, with the DOS64 SDK: the release in third_party/regina with DOS64's patch, its
# configuration and its layer on DOS64's API (D220).

cmake_minimum_required(VERSION 3.25)
project(rexx LANGUAGES C)

get_filename_component(DOS64_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/../.." ABSOLUTE)

# Regina's sources are at the top of its release: the C files and headers, and the lexer's skeleton.
set(SOURCE "${DOS64_ROOT}/third_party/regina")
file(GLOB DIRECTORIES RELATIVE "${SOURCE}" "${SOURCE}/*.c" "${SOURCE}/*.h" "${SOURCE}/*.skl")
set(PATCHES "${CMAKE_CURRENT_SOURCE_DIR}/patches")
set(DESTINATION "${CMAKE_CURRENT_BINARY_DIR}/regina")
include("${DOS64_ROOT}/cmake/PrepareImportedSource.cmake")
file(GLOB rexx_patches CONFIGURE_DEPENDS "${PATCHES}/*.patch")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${rexx_patches} "${SOURCE}/UPSTREAM.md")

# The interpreter as Regina's makefiles build rexx: its library, without threads, with the generic OS layer and the
# external queue, then its main program.
set(sources funcs builtin error variable interprt debug dbgfuncs memory parsing files misc unxfuncs arxfuncs
            cmsfuncs os2funcs shell rexxext stack tracing interp cmath convert strengs library strmath signals
            macros envir expr mt_notmt instore yaccsrc lexsrc options os_other wrappers extstack rexxbif mygetopt rexx
            nosaa)
list(TRANSFORM sources PREPEND "${DESTINATION}/")
list(TRANSFORM sources APPEND ".c")

add_executable(rexx dos64.c rexxdump.c rxutil.c ${sources})
target_include_directories(rexx PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}" "${CMAKE_CURRENT_SOURCE_DIR}/include"
                                        "${DESTINATION}")
target_compile_definitions(rexx PRIVATE HAVE_CONFIG_H DOS)
# Regina's own code, as it is: its warnings are its maintainers'.
set_source_files_properties(${sources} PROPERTIES COMPILE_OPTIONS "-w")
set_target_properties(rexx PROPERTIES OUTPUT_NAME REXX SUFFIX ".EXE" C_STANDARD 17)