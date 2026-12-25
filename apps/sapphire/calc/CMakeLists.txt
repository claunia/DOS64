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
# Builds CALC.ACC, Sapphire's Calculator accessory (D343).
# A .ACC is its own format, neither an executable nor a DLL: SAPPHIRE.EXE loads it with DOS64_SYS_LOAD_MODULE
# and starts a thread at dos64_sap_start from sapcrt1.cpp, passing the pipe pair. The standard crt1.o is left out
# (-nostartfiles) because it calls main(); sapcrt1.cpp calls app_main(request, response) instead.
# The PE subsystem is 5341h ("SA"), which COMMAND.COM does not run.

cmake_minimum_required(VERSION 3.25)
project(calc LANGUAGES C CXX)

set(sdk "${CMAKE_CURRENT_SOURCE_DIR}/../../../sdk")

add_executable(calc main.c calc.c
                       "${sdk}/sapphire/sapphire.c" "${sdk}/sapphire/sapcrt1.cpp" "${sdk}/libdos64/pipe.c")
target_include_directories(calc PRIVATE
                                           "${sdk}/sapphire" "${sdk}/sapphire/include"
                                           "${sdk}/libdos64/include"
                                           "${CMAKE_CURRENT_SOURCE_DIR}/../../../kernel/include")
target_compile_options(calc PRIVATE -Wall -Wextra -Wno-missing-field-initializers)
target_link_options(calc PRIVATE -nostartfiles -Wl,--subsystem,0x5341 -Wl,--entry,dos64_sap_start)
set_target_properties(calc PROPERTIES OUTPUT_NAME CALC SUFFIX ".ACC" C_STANDARD 17 CXX_STANDARD 17)
