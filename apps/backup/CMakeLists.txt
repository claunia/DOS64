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
# Builds BACKUP.EXE and RESTORE.EXE with the DOS64 SDK, with the backup files' format they share (D180), lib/copy's
# dates and lib/nls's code pages.

cmake_minimum_required(VERSION 3.25)
project(backup LANGUAGES C)

set(lib "${CMAKE_CURRENT_SOURCE_DIR}/../../lib")

add_executable(backup backup.c format.c "${lib}/copy/src/copy.c" "${lib}/nls/src/codepages.c" "${lib}/nls/src/dbcs.c"
    "${lib}/nls/src/dbcsfile.c" "${lib}/nls/src/nls.c" "${lib}/shell/src/encoding.c" "${lib}/shell/src/listing.c")
target_include_directories(backup PRIVATE "${lib}/copy/include" "${lib}/nls/include" "${lib}/shell/include")
target_compile_options(backup PRIVATE -Wall -Wextra)
set_target_properties(backup PROPERTIES OUTPUT_NAME BACKUP SUFFIX ".EXE" C_STANDARD 17)

add_executable(restore restore.c format.c "${lib}/base/src/string.c" "${lib}/copy/src/copy.c" "${lib}/fs/src/names.c"
    "${lib}/nls/src/codepages.c" "${lib}/nls/src/dbcs.c" "${lib}/nls/src/dbcsfile.c" "${lib}/nls/src/nls.c"
    "${lib}/shell/src/encoding.c" "${lib}/shell/src/listing.c" "${lib}/shell/src/listmade.c"
    "${lib}/shell/src/madealias.c")
target_include_directories(restore PRIVATE "${lib}/base/include" "${lib}/copy/include" "${lib}/fs/include"
                                           "${lib}/nls/include" "${lib}/shell/include")
target_compile_options(restore PRIVATE -Wall -Wextra)
set_target_properties(restore PROPERTIES OUTPUT_NAME RESTORE SUFFIX ".EXE" C_STANDARD 17)