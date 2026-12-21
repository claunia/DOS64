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
# The VDM's demos in C:\DEMOS (D094), from third_party/: Turbo C 2.01 in C:\DEMOS\TC, laid out as its INSTALL program
# lays it out on a hard disk, and the Wolfenstein 3D shareware episode in C:\DEMOS\WOLF3D. Their files are
# unmodified. DOS64's own are README.TXT, and Turbo C's settings for C:\DEMOS\TC, which INSTALL and the integrated
# environment write: TURBOC.CFG for TCC and TCCONFIG.TC for TC.

# The demos target stages them all, and nothing else: what this directory adds to the files staged before it.
get_property(staged_before GLOBAL PROPERTY DOS64_STAGE_TARGETS)

set(turboc "${PROJECT_SOURCE_DIR}/third_party/turboc")
set(wolf3d "${PROJECT_SOURCE_DIR}/third_party/wolf3d")

# Stages every file matching <patterns> under <source> into <destination>.
function(dos64_stage_demo_files source destination)
    file(GLOB files RELATIVE "${source}" ${ARGN})

    foreach(file IN LISTS files)
        dos64_stage_file(FILE "${source}/${file}" DESTINATION "${destination}/${file}")
    endforeach()
endfunction()

dos64_stage_file(FILE "${CMAKE_CURRENT_SOURCE_DIR}/README.TXT" DESTINATION DEMOS/README.TXT)

# The programs, help, documentation and graphics drivers, with the settings.
dos64_stage_demo_files("${turboc}/Disk2" DEMOS/TC "${turboc}/Disk2/*")
dos64_stage_demo_files("${turboc}/unpacked/BGI" DEMOS/TC "${turboc}/unpacked/BGI/*")

foreach(file README README.COM TCHELP.TCH THELP.COM THELP.DOC OBJXREF.COM HELLO.C)
    dos64_stage_file(FILE "${turboc}/Disk1/${file}" DESTINATION DEMOS/TC/${file})
endforeach()

dos64_stage_file(FILE "${turboc}/Disk3/TLIB.EXE" DESTINATION DEMOS/TC/TLIB.EXE)
dos64_stage_file(FILE "${CMAKE_CURRENT_SOURCE_DIR}/TURBOC.CFG" DESTINATION DEMOS/TC/TURBOC.CFG)
dos64_stage_file(FILE "${CMAKE_CURRENT_SOURCE_DIR}/TCCONFIG.TC" DESTINATION DEMOS/TC/TCCONFIG.TC)

# The headers, the startup code and the libraries of every memory model.
dos64_stage_demo_files("${turboc}/Disk3" DEMOS/TC/INCLUDE "${turboc}/Disk3/*.H")
dos64_stage_demo_files("${turboc}/Disk3/SYS" DEMOS/TC/INCLUDE/SYS "${turboc}/Disk3/SYS/*.H")
dos64_stage_demo_files("${turboc}/Disk1" DEMOS/TC/LIB "${turboc}/Disk1/*.LIB" "${turboc}/Disk1/*.OBJ")
dos64_stage_demo_files("${turboc}/Disk3" DEMOS/TC/LIB "${turboc}/Disk3/*.LIB" "${turboc}/Disk3/*.OBJ")

# The examples and the startup code's sources.
foreach(file GETOPT.C MATHERR.C SSIGNAL.C)
    dos64_stage_file(FILE "${turboc}/Disk1/${file}" DESTINATION DEMOS/TC/EXAMPLES/${file})
endforeach()

dos64_stage_demo_files("${turboc}/unpacked/EXAMPLES" DEMOS/TC/EXAMPLES "${turboc}/unpacked/EXAMPLES/*")
dos64_stage_demo_files("${turboc}/unpacked/MCALC" DEMOS/TC/EXAMPLES "${turboc}/unpacked/MCALC/*")
dos64_stage_demo_files("${turboc}/unpacked/STARTUP" DEMOS/TC/STARTUP "${turboc}/unpacked/STARTUP/*")

# Wolfenstein 3D's files, all of which make the legal shareware version, with its license.
dos64_stage_demo_files("${wolf3d}" DEMOS/WOLF3D "${wolf3d}/*.WL1" "${wolf3d}/*.EXE" "${wolf3d}/*.DOC"
                       "${wolf3d}/*.FRM")

get_property(demos GLOBAL PROPERTY DOS64_STAGE_TARGETS)
list(REMOVE_ITEM demos ${staged_before})
add_custom_target(demos DEPENDS ${demos})