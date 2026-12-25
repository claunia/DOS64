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
# Builds COMMAND.COM, the 4DOS-compatible shell, with the DOS64 SDK, and lib/shell's sources with it.

cmake_minimum_required(VERSION 3.25)
project(command LANGUAGES C)

set(shell_library "${CMAKE_CURRENT_SOURCE_DIR}/../../lib/shell")
set(nls_library "${CMAKE_CURRENT_SOURCE_DIR}/../../lib/nls")
set(fs_library "${CMAKE_CURRENT_SOURCE_DIR}/../../lib/fs")
set(base_library "${CMAKE_CURRENT_SOURCE_DIR}/../../lib/base")

add_executable(command
    aliases.c
    batch.c
    builtins.c
    conditional.c
    configcmds.c
    copy.c
    country.c
    descriptions.c
    dir.c
    drawcmds.c
    dirs.c
    doskey.c
    envcmds.c
    environment.c
    ffind.c
    filecmds.c
    files.c
    functions.c
    history.c
    inputcmds.c
    lineinput.c
    list.c
    loops.c
    macros.c
    main.c
    misccmds.c
    output.c
    popup.c
    run.c
    settings.c
    split.c
    syscmds.c
    textcmds.c
    usage.c
    variables.c
    wrapcmds.c
    "${shell_library}/src/alias.c"
    "${shell_library}/src/attrib.c"
    "${shell_library}/src/boxes.c"
    "${shell_library}/src/colors.c"
    "${shell_library}/src/condition.c"
    "${shell_library}/src/descript.c"
    "${shell_library}/src/directives.c"
    "${shell_library}/src/edit.c"
    "${shell_library}/src/encoding.c"
    "${shell_library}/src/eval.c"
    "${shell_library}/src/expand.c"
    "${shell_library}/src/functions.c"
    "${shell_library}/src/ini.c"
    "${shell_library}/src/keys.c"
    "${shell_library}/src/listing.c"
    "${shell_library}/src/listmade.c"
    "${shell_library}/src/madealias.c"
    "${shell_library}/src/parse.c"
    "${shell_library}/src/prompt.c"
    "${shell_library}/src/ranges.c"
    "${shell_library}/src/redirect.c"
    "${shell_library}/src/search.c"
    "${shell_library}/src/select.c"
    "${fs_library}/src/names.c"
    "${base_library}/src/string.c"
    "${nls_library}/src/codepages.c"
    "${nls_library}/src/dbcs.c"
    "${nls_library}/src/dbcsfile.c"
    "${nls_library}/src/nls.c")
target_include_directories(command PRIVATE "${shell_library}/include" "${nls_library}/include" "${fs_library}/include"
                                           "${base_library}/include" "${CMAKE_CURRENT_SOURCE_DIR}")
# The command tables give only the fields an entry needs; the rest are zero.
target_compile_options(command PRIVATE -Wall -Wextra -Wno-missing-field-initializers)
set_target_properties(command PROPERTIES OUTPUT_NAME COMMAND SUFFIX ".COM" C_STANDARD 17)