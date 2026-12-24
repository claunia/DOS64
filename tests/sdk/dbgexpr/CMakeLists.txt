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
# Builds DBGEXPR.EXE and DBGEXPRX.EXE with the DOS64 SDK, with debugging information: a C and a C++ program that call
# TESTDLL.DLL, on which DEBUG's call stack and expressions are tried. TESTDLL.DLL is the one of tests/programs, staged
# in \TESTS: testdll.c here only gives the programs its import library, under its name, and is not staged.

cmake_minimum_required(VERSION 3.25)
project(dbgexpr LANGUAGES C CXX)

add_library(testdll SHARED testdll.c)
set_target_properties(testdll PROPERTIES OUTPUT_NAME TESTDLL)

add_executable(dbgexpr dbgexpr.c)
add_executable(dbgexprx dbgexprx.cpp)

foreach(program dbgexpr dbgexprx)
    string(TOUPPER ${program} name)
    target_link_libraries(${program} PRIVATE testdll)
    target_compile_options(${program} PRIVATE -Wall -Wextra -O0)
    set_target_properties(${program} PROPERTIES OUTPUT_NAME ${name} SUFFIX ".EXE" C_STANDARD 17 CXX_STANDARD 17)
endforeach()