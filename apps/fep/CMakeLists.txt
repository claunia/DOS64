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
# Builds FEP.EXE with the DOS64 SDK, with lib/ime and the parts of lib/nls it converts characters with.

cmake_minimum_required(VERSION 3.25)
project(fep LANGUAGES C)

set(lib "${CMAKE_CURRENT_SOURCE_DIR}/../../lib")

add_executable(fep fep.c "${lib}/ime/src/dict.c" "${lib}/ime/src/hangul.c" "${lib}/ime/src/ime.c"
                   "${lib}/ime/src/kana.c" "${lib}/ime/src/zhuyin.c" "${lib}/nls/src/codepages.c"
                   "${lib}/nls/src/dbcs.c" "${lib}/nls/src/nls.c")
target_include_directories(fep PRIVATE "${lib}/ime/include" "${lib}/nls/include" "${lib}/base/include")
target_compile_options(fep PRIVATE -Wall -Wextra)
set_target_properties(fep PROPERTIES OUTPUT_NAME FEP SUFFIX ".EXE" C_STANDARD 17)