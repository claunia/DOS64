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
# Builds MAXVIEW.APP, DOS64's graphical shell as a Sapphire .APP (D343, D403).
# Drawing and events go to SAPPHIRE.EXE through the compatibility layer (surface.c),
# which carries the surface context over the Sapphire bindings (sdk/sapphire).
# The PE subsystem is 5341h ("SA"), which COMMAND.COM does not run: SAPPHIRE.EXE loads it
# with DOS64_SYS_LOAD_MODULE.

cmake_minimum_required(VERSION 3.25)
project(maxview LANGUAGES C CXX)

set(lib "${CMAKE_CURRENT_SOURCE_DIR}/../../lib")
set(sdk "${CMAKE_CURRENT_SOURCE_DIR}/../../sdk")

# Names the code page does not spell are shown by their aliases, with lib/shell's listings, as DIR shows them; wildcards
# match as the kernel's searches do, with lib/fs's names.c.
# A .APP is its own format (D343, D403), neither an executable nor a DLL: SAPPHIRE.EXE loads it with
# DOS64_SYS_LOAD_MODULE and starts a thread at dos64_sap_start from sapcrt1.cpp, passing the pipe pair. The standard
# crt1.o is left out (-nostartfiles) because it calls main(); sapcrt1.cpp calls app_main(request, response) instead.
add_executable(maxview app_entry.c main.c event.c surface.c apps.c configure.c fs.c grid.c
                       icons.c items.c ops.c password.c peicon.c res.c schemes.c settings.c mvstrings.c tree.c view.c
                       "${lib}/base/src/string.c" "${lib}/fs/src/names.c"
                       "${lib}/nls/src/codepages.c" "${lib}/nls/src/dbcs.c" "${lib}/nls/src/dbcsfile.c"
                       "${lib}/nls/src/nls.c" "${lib}/shell/src/encoding.c" "${lib}/shell/src/listing.c"
                       "${sdk}/sapphire/sapphire.c" "${sdk}/sapphire/resource.c" "${sdk}/sapphire/sapcrt1.cpp")
target_include_directories(maxview PRIVATE "${lib}/base/include" "${lib}/fs/include" "${lib}/nls/include"
                                           "${lib}/shell/include"
                                           "${sdk}/sapphire" "${sdk}/sapphire/include"
                                           "${sdk}/libdos64/include"
                                           "${CMAKE_CURRENT_SOURCE_DIR}/../../kernel/include"
                                           "${CMAKE_CURRENT_BINARY_DIR}")
target_compile_options(maxview PRIVATE -Wall -Wextra -Wno-missing-field-initializers)
# The sapphire subsystem (5341h) marks this as a .APP only SAPPHIRE.EXE loads (D343).
target_link_options(maxview PRIVATE -nostartfiles -Wl,--subsystem,0x5341 -Wl,--entry,dos64_sap_start)
set_target_properties(maxview PROPERTIES OUTPUT_NAME MAXVIEW SUFFIX ".APP" C_STANDARD 17 CXX_STANDARD 17)

# MAXVIEW's resources (D344): maxview.srs compiled by the host's SRSC into a COFF object with the .rsrc section,
# linked into the program as any object, and the generated header of the resource numbers (maxview_res.h) on the
# include path. DOS64_SRSC is passed by the outer build (apps/CMakeLists.txt).
if(NOT DOS64_SRSC)
    message(FATAL_ERROR "maxview: DOS64_SRSC is not set; build MAXVIEW through the outer build (apps/CMakeLists.txt)")
endif()

set(maxview_coff "${CMAKE_CURRENT_BINARY_DIR}/maxview_res.obj")
set(maxview_header "${CMAKE_CURRENT_BINARY_DIR}/maxview_res.h")

add_custom_command(
    OUTPUT "${maxview_coff}" "${maxview_header}"
    COMMAND "${DOS64_SRSC}" "${CMAKE_CURRENT_SOURCE_DIR}/maxview.srs"
            --coff "${maxview_coff}"
            --header "${maxview_header}"
    DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/maxview.srs" "${DOS64_SRSC}"
            "${CMAKE_CURRENT_SOURCE_DIR}/icons/cpanel.svg"
            "${CMAKE_CURRENT_SOURCE_DIR}/icons/cpanel_inv.svg"
    WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}"
    COMMENT "Compiling MAXVIEW's resources"
    VERBATIM)

add_custom_target(maxview_resources DEPENDS "${maxview_coff}" "${maxview_header}")

set_source_files_properties("${maxview_coff}" PROPERTIES EXTERNAL_OBJECT TRUE GENERATED TRUE)
target_sources(maxview PRIVATE "${maxview_coff}")
add_dependencies(maxview maxview_resources)

# MAXVIEW.EXE, the console-subsystem stub (D343): the one exception COMMAND.COM runs. Typing MAXVIEW at the prompt
# starts SAPPHIRE.EXE with MAXVIEW.APP, as GEM's GEM.EXE started the Desktop.
add_executable(maxview_stub maxview_stub.c)
target_include_directories(maxview_stub PRIVATE "${sdk}/libdos64/include"
                                                 "${CMAKE_CURRENT_SOURCE_DIR}/../../kernel/include")
target_compile_options(maxview_stub PRIVATE -Wall -Wextra)
set_target_properties(maxview_stub PROPERTIES OUTPUT_NAME MAXVIEW SUFFIX ".EXE" C_STANDARD 17)
