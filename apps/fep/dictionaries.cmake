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
# FEP's input method dictionaries, FEPJA.DIC, FEPKO.DIC and FEPZH.DIC, made from SKK-JISYO and Unihan: the target
# build puts them in \DOS64 (apps/CMakeLists.txt), and the host's unit tests read them (tests/unit/ime).

find_program(DOS64_PYTHON NAMES python3 REQUIRED)

set(DOS64_IME_DIR "${CMAKE_BINARY_DIR}/ime" CACHE INTERNAL "")
set(dictionaries "${DOS64_IME_DIR}/FEPJA.DIC" "${DOS64_IME_DIR}/FEPKO.DIC" "${DOS64_IME_DIR}/FEPZH.DIC")
set(skk "${PROJECT_SOURCE_DIR}/third_party/skk-jisyo/SKK-JISYO.ML")
set(unihan "${PROJECT_SOURCE_DIR}/third_party/unihan/Unihan_FEP.txt")

add_custom_command(OUTPUT ${dictionaries}
    COMMAND "${CMAKE_COMMAND}" -E make_directory "${DOS64_IME_DIR}"
    COMMAND "${DOS64_PYTHON}" "${PROJECT_SOURCE_DIR}/tools/nls/gen_ime.py" --skk "${skk}" --unihan "${unihan}"
            --output "${DOS64_IME_DIR}"
    DEPENDS "${PROJECT_SOURCE_DIR}/tools/nls/gen_ime.py" "${PROJECT_SOURCE_DIR}/tools/nls/codepages.py" "${skk}"
            "${unihan}"
    COMMENT "Generating the input methods' dictionaries"
    VERBATIM)
add_custom_target(dos64_ime_dictionaries DEPENDS ${dictionaries})