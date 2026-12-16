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
# lib/nls: code pages, Unicode and case folding, and country data.

add_library(dos64_nls STATIC src/codepages.c src/console.c src/country.c src/dbcs.c src/font.c src/nls.c)
target_include_directories(dos64_nls PUBLIC include)

if(NOT DOS64_HOST)
    dos64_target_no_simd(dos64_nls)
endif()

# Reading DBCS.SYS from a file needs a C library: programs build src/dbcsfile.c themselves, and the host tests here.
if(DOS64_HOST)
    add_library(dos64_nls_file STATIC src/dbcsfile.c)
    target_link_libraries(dos64_nls_file PUBLIC dos64_nls)
endif()

# DOS64's COUNTRY.SYS, made from tools/nls/countries.txt; the target build puts it in \DOS64, the unit tests read it.
find_program(DOS64_PYTHON NAMES python3 REQUIRED)
set(DOS64_COUNTRY_SYS "${CMAKE_CURRENT_BINARY_DIR}/COUNTRY.SYS" CACHE INTERNAL "")
set(tools "${PROJECT_SOURCE_DIR}/tools/nls")

file(GLOB_RECURSE mappings CONFIGURE_DEPENDS "${PROJECT_SOURCE_DIR}/third_party/codepages/*")

add_custom_command(OUTPUT "${DOS64_COUNTRY_SYS}"
    COMMAND "${DOS64_PYTHON}" "${tools}/gen_country.py" --input "${tools}/countries.txt" --output "${DOS64_COUNTRY_SYS}"
    DEPENDS "${tools}/gen_country.py" "${tools}/countries.txt" "${tools}/codepages.py" ${mappings}
    COMMENT "Generating COUNTRY.SYS"
    VERBATIM)
add_custom_target(dos64_country_sys DEPENDS "${DOS64_COUNTRY_SYS}")

# DBCS.SYS: the characters of two bytes of the double-byte code pages (nls_dbcs), too large to be built in.
set(DOS64_DBCS_SYS "${CMAKE_CURRENT_BINARY_DIR}/DBCS.SYS" CACHE INTERNAL "")

add_custom_command(OUTPUT "${DOS64_DBCS_SYS}"
    COMMAND "${DOS64_PYTHON}" "${tools}/gen_dbcs.py" --output "${DOS64_DBCS_SYS}"
    DEPENDS "${tools}/gen_dbcs.py" "${tools}/codepages.py"
    COMMENT "Generating DBCS.SYS"
    VERBATIM)
add_custom_target(dos64_dbcs_sys DEPENDS "${DOS64_DBCS_SYS}")

# DBCSFONT.SYS: the console's glyphs for the double-byte code pages (nls_font), from GNU Unifont (D056).
set(DOS64_DBCS_FONT "${CMAKE_CURRENT_BINARY_DIR}/DBCSFONT.SYS" CACHE INTERNAL "")
set(unifont "${PROJECT_SOURCE_DIR}/third_party/unifont")

add_custom_command(OUTPUT "${DOS64_DBCS_FONT}"
    COMMAND "${DOS64_PYTHON}" "${tools}/gen_dbcs_font.py" --unifont "${unifont}" --output "${DOS64_DBCS_FONT}"
    DEPENDS "${tools}/gen_dbcs_font.py" "${tools}/codepages.py" "${unifont}/unifont-dbcs.hex"
            "${unifont}/unifont_jp-932.hex"
    COMMENT "Generating DBCSFONT.SYS"
    VERBATIM)
add_custom_target(dos64_dbcs_font DEPENDS "${DOS64_DBCS_FONT}")

if(COMMAND dos64_stage_file)
    dos64_stage_file(FILE "${DOS64_COUNTRY_SYS}" DESTINATION DOS64/COUNTRY.SYS DEPENDS dos64_country_sys)
    dos64_stage_file(FILE "${DOS64_DBCS_SYS}" DESTINATION DOS64/DBCS.SYS DEPENDS dos64_dbcs_sys)
    dos64_stage_file(FILE "${DOS64_DBCS_FONT}" DESTINATION DOS64/DBCSFONT.SYS DEPENDS dos64_dbcs_font)
endif()