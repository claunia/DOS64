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
# IANA's database as one text file, tzdata.zi, which libc++'s <chrono> reads for its time zones (D275), made as tz's
# Makefile makes it: ziguard.awk joins the regions in the main data form, and zishrink.awk compacts them under a
# version line. Run as a script with TZ (the tz sources), AWK and OUTPUT (the file to write).

file(STRINGS "${TZ}/NEWS" release REGEX "^Release [0-9]+[a-z]" LIMIT_COUNT 1)
string(REGEX REPLACE "^Release ([0-9]+[a-z]).*" "\\1" release "${release}")

set(regions africa antarctica asia australasia europe northamerica southamerica etcetera factory backward)
list(JOIN regions " " region_names)

execute_process(COMMAND "${AWK}" -v DATAFORM=main -v PACKRATDATA= -v PACKRATLIST= -f ziguard.awk ${regions}
                WORKING_DIRECTORY "${TZ}" OUTPUT_FILE "${OUTPUT}.main" RESULT_VARIABLE result)

if(result)
    message(FATAL_ERROR "ziguard.awk failed: ${result}")
endif()

execute_process(COMMAND "${CMAKE_COMMAND}" -E env LC_ALL=C "${AWK}" -v dataform=main
                        "-v" "deps=ziguard.awk ${region_names} zishrink.awk" -v redo=posix_right -v "version=${release}"
                        -f "${TZ}/zishrink.awk" "${OUTPUT}.main"
                WORKING_DIRECTORY "${TZ}" OUTPUT_FILE "${OUTPUT}" RESULT_VARIABLE result)
file(REMOVE "${OUTPUT}.main")

if(result)
    message(FATAL_ERROR "zishrink.awk failed: ${result}")
endif()