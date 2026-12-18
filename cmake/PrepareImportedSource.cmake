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
# Included by the projects of imported programs built with the SDK (GNU make, NASM, ninja, libuv): makes the sources a
# program is built from, a copy of directories of the imported release with DOS64's patches applied. The copy is made
# again only when the release, known by its UPSTREAM.md or its submodule's commit, or the patches change.
#
#   SOURCE: the release in third_party; DIRECTORIES: its directories and files to copy; PATCHES: DOS64's patches;
#   DESTINATION: the directory of the copy; SUBDIRECTORY_PATCHES, optional: pairs of a subdirectory of the copy and a
#   directory of patches applied in it, after PATCHES, for a library the release bundles that has patches of its own

find_program(PATCH_PROGRAM patch REQUIRED)

file(GLOB patches "${PATCHES}/*.patch")
list(SORT patches)

# An imported release is known by its UPSTREAM.md, which changes when it is imported again; a submodule by its commit.
if(EXISTS "${SOURCE}/UPSTREAM.md")
    file(SHA256 "${SOURCE}/UPSTREAM.md" state)
else()
    execute_process(COMMAND git -C "${SOURCE}" rev-parse HEAD OUTPUT_VARIABLE state OUTPUT_STRIP_TRAILING_WHITESPACE)
endif()
string(APPEND state "\n${DIRECTORIES}")

foreach(patch IN LISTS patches)
    file(SHA256 "${patch}" hash)
    string(APPEND state "\n${hash}")
endforeach()

set(subdirectory_patches ${SUBDIRECTORY_PATCHES})
set(subdirectory_lists "")

while(subdirectory_patches)
    list(POP_FRONT subdirectory_patches subdirectory directory)
    file(GLOB more "${directory}/*.patch")
    list(SORT more)
    string(APPEND state "\n${subdirectory}")

    foreach(patch IN LISTS more)
        file(SHA256 "${patch}" hash)
        string(APPEND state "\n${hash}")
    endforeach()

    list(JOIN more "|" more)
    list(APPEND subdirectory_lists "${subdirectory}|${more}")
endwhile()

set(stamp "${DESTINATION}/.dos64-prepared")
set(have "")

if(EXISTS "${stamp}")
    file(READ "${stamp}" have)
endif()

if(NOT have STREQUAL state)
    file(REMOVE_RECURSE "${DESTINATION}")
    file(MAKE_DIRECTORY "${DESTINATION}")
    foreach(directory IN LISTS DIRECTORIES)
        file(COPY "${SOURCE}/${directory}" DESTINATION "${DESTINATION}")
    endforeach()

    foreach(patch IN LISTS patches)
        execute_process(COMMAND "${PATCH_PROGRAM}" -s -p1 -d "${DESTINATION}" -i "${patch}" RESULT_VARIABLE result)

        if(NOT result EQUAL 0)
            message(FATAL_ERROR "${patch} does not apply to ${SOURCE}")
        endif()
    endforeach()

    foreach(entry IN LISTS subdirectory_lists)
        string(REPLACE "|" ";" entry "${entry}")
        list(POP_FRONT entry subdirectory)

        foreach(patch IN LISTS entry)
            execute_process(COMMAND "${PATCH_PROGRAM}" -s -p1 -d "${DESTINATION}/${subdirectory}" -i "${patch}"
                            RESULT_VARIABLE result)

            if(NOT result EQUAL 0)
                message(FATAL_ERROR "${patch} does not apply to ${SOURCE}/${subdirectory}")
            endif()
        endforeach()
    endforeach()

    file(WRITE "${stamp}" "${state}")
endif()