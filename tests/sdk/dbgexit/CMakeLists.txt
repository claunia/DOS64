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
# Builds the programs of M29's exit scenario with the DOS64 SDK, without optimisation: EXITC.EXE, a C program, and
# EXITCXX.EXE, a C++ program, both calling EXITDLL.DLL, with DWARF in them; and the same three again as EXITCP.EXE,
# EXITCXXP.EXE and EXITDLLP.DLL, with CodeView in PDB files beside them.

cmake_minimum_required(VERSION 3.25)
project(dbgexit LANGUAGES C CXX)

# suffix: "" for the builds with DWARF, P for those with PDB files.
foreach(suffix "" P)
    add_library(exitdll${suffix} SHARED exitdll.c)
    set_target_properties(exitdll${suffix} PROPERTIES OUTPUT_NAME EXITDLL${suffix} SUFFIX ".DLL")

    add_executable(exitc${suffix} exitc.c)
    add_executable(exitcxx${suffix} exitcxx.cpp)
    target_link_libraries(exitc${suffix} PRIVATE exitdll${suffix})
    target_link_libraries(exitcxx${suffix} PRIVATE exitdll${suffix})

    foreach(target exitdll${suffix} exitc${suffix} exitcxx${suffix})
        string(TOUPPER ${target} name)
        target_compile_options(${target} PRIVATE -Wall -Wextra -g -O0)
        set_target_properties(${target} PROPERTIES C_STANDARD 17 CXX_STANDARD 17)

        if(NOT target STREQUAL "exitdll${suffix}")
            set_target_properties(${target} PROPERTIES OUTPUT_NAME ${name} SUFFIX ".EXE")
        endif()

        # CodeView, in a PDB beside the image, which its debug directory names.
        if(suffix STREQUAL "P")
            target_compile_options(${target} PRIVATE -gcodeview)
            target_link_options(${target} PRIVATE "LINKER:--pdb=${CMAKE_CURRENT_BINARY_DIR}/${name}.PDB")
        endif()
    endforeach()
endforeach()