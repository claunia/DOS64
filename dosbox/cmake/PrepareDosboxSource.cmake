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
# Script mode (cmake -P), or included by the VDM's project: makes the DOSBox Staging sources the VDM is built from,
# a copy of the submodule's src/ with DOS64's patches (dosbox/patches) applied, and FluidSynth's in the same way
# with dosbox/patches/fluidsynth. The copy is made again only when the submodule's commit or the patches change.
#
#   -DSOURCE=<the submodule> -DPATCHES=<its patches' directory> -DDESTINATION=<directory for src/>

find_program(PATCH_PROGRAM patch REQUIRED)

file(GLOB patches "${PATCHES}/*.patch")
list(SORT patches)

execute_process(COMMAND git -C "${SOURCE}" rev-parse HEAD OUTPUT_VARIABLE commit OUTPUT_STRIP_TRAILING_WHITESPACE)

set(state "${commit}")

foreach(patch IN LISTS patches)
    file(SHA256 "${patch}" hash)
    string(APPEND state "\n${hash}")
endforeach()

set(stamp "${DESTINATION}/.dos64-prepared")
set(have "")

if(EXISTS "${stamp}")
    file(READ "${stamp}" have)
endif()

if(NOT have STREQUAL state)
    file(REMOVE_RECURSE "${DESTINATION}")
    file(MAKE_DIRECTORY "${DESTINATION}")
    file(COPY "${SOURCE}/src" DESTINATION "${DESTINATION}")

    foreach(patch IN LISTS patches)
        execute_process(COMMAND "${PATCH_PROGRAM}" -s -p1 -d "${DESTINATION}" -i "${patch}" RESULT_VARIABLE result)

        if(NOT result EQUAL 0)
            message(FATAL_ERROR "${patch} does not apply to ${SOURCE} at ${commit}")
        endif()
    endforeach()

    file(WRITE "${stamp}" "${state}")
endif()