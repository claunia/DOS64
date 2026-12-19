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
# Writes the commits DOS64's packages are made from (D213), for mkpkg's --sources: "<commit> ." for the repository,
# "<commit> <path>" for each submodule, and "modified" when the tracked files have changes not committed. The file is
# written only when this changes, so that the packages are made again only then.
#
#   cmake -DROOT=<repository> -DOUTPUT=<file> -P SourceCommits.cmake

execute_process(COMMAND git -C "${ROOT}" rev-parse HEAD OUTPUT_VARIABLE head OUTPUT_STRIP_TRAILING_WHITESPACE
                RESULT_VARIABLE failed ERROR_QUIET)

if(failed)
    file(WRITE "${OUTPUT}.new" "")
else()
    execute_process(COMMAND git -C "${ROOT}" submodule status OUTPUT_VARIABLE submodules ERROR_QUIET)
    execute_process(COMMAND git -C "${ROOT}" status --porcelain --untracked-files=no OUTPUT_VARIABLE changes
                    ERROR_QUIET)

    set(text "${head} .\n")
    string(REPLACE "\n" ";" lines "${submodules}")

    foreach(line IN LISTS lines)
        # " <commit> <path> (<description>)", the first character telling whether it is checked out as recorded.
        if(line MATCHES "^.([0-9a-f]+) ([^ ]+)")
            string(APPEND text "${CMAKE_MATCH_1} ${CMAKE_MATCH_2}\n")
        endif()
    endforeach()

    if(NOT changes STREQUAL "")
        string(APPEND text "modified\n")
    endif()

    file(WRITE "${OUTPUT}.new" "${text}")
endif()

execute_process(COMMAND "${CMAKE_COMMAND}" -E copy_if_different "${OUTPUT}.new" "${OUTPUT}")
file(REMOVE "${OUTPUT}.new")