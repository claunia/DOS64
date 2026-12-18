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
# Included by GNU make's project: makes the sources MAKE.EXE is built from, a copy of the imported release's src/
# with DOS64's patches (apps/make/patches) applied. The copy is made again only when the release or the patches
# change.
#
#   SOURCE: third_party/make; PATCHES: apps/make/patches; DESTINATION: the directory for src/

find_program(PATCH_PROGRAM patch REQUIRED)

file(GLOB patches "${PATCHES}/*.patch")
list(SORT patches)

# The release is known by its UPSTREAM.md, which changes when it is imported again.
file(SHA256 "${SOURCE}/UPSTREAM.md" state)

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
            message(FATAL_ERROR "${patch} does not apply to GNU make")
        endif()
    endforeach()

    file(WRITE "${stamp}" "${state}")
endif()