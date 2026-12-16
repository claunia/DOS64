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
# lib/ime: the input methods of the double-byte code pages (D060), and their dictionaries.

add_library(dos64_ime STATIC src/dict.c src/hangul.c src/ime.c src/kana.c src/zhuyin.c)
target_include_directories(dos64_ime PUBLIC include)

if(NOT DOS64_HOST)
    dos64_target_no_simd(dos64_ime)
endif()

# FEPJA.DIC, FEPKO.DIC and FEPZH.DIC, made from SKK-JISYO and Unihan: the target build puts them in \DOS64, the unit
# tests read them.
find_program(DOS64_PYTHON NAMES python3 REQUIRED)
set(DOS64_IME_DIR "${CMAKE_CURRENT_BINARY_DIR}" CACHE INTERNAL "")
set(dictionaries "${DOS64_IME_DIR}/FEPJA.DIC" "${DOS64_IME_DIR}/FEPKO.DIC" "${DOS64_IME_DIR}/FEPZH.DIC")
set(skk "${PROJECT_SOURCE_DIR}/third_party/skk-jisyo/SKK-JISYO.ML")
set(unihan "${PROJECT_SOURCE_DIR}/third_party/unihan/Unihan_FEP.txt")

add_custom_command(OUTPUT ${dictionaries}
    COMMAND "${DOS64_PYTHON}" "${PROJECT_SOURCE_DIR}/tools/nls/gen_ime.py" --skk "${skk}" --unihan "${unihan}"
            --output "${DOS64_IME_DIR}"
    DEPENDS "${PROJECT_SOURCE_DIR}/tools/nls/gen_ime.py" "${PROJECT_SOURCE_DIR}/tools/nls/codepages.py" "${skk}"
            "${unihan}"
    COMMENT "Generating the input methods' dictionaries"
    VERBATIM)
add_custom_target(dos64_ime_dictionaries DEPENDS ${dictionaries})

if(COMMAND dos64_stage_file)
    foreach(name FEPJA FEPKO FEPZH)
        dos64_stage_file(FILE "${DOS64_IME_DIR}/${name}.DIC" DESTINATION DOS64/${name}.DIC
                         DEPENDS dos64_ime_dictionaries)
    endforeach()
endif()