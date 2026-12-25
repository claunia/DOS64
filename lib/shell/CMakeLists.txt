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
# The 4DOS-compatible shell's portable parts, for COMMAND.COM and the host tests.
#
# Only the C standard library is used, as COMMAND.COM is a program built with the SDK; the target build does not build
# this library itself.

add_library(dos64_shell STATIC
    src/alias.c
    src/attrib.c
    src/boxes.c
    src/colors.c
    src/condition.c
    src/descript.c
    src/directives.c
    src/edit.c
    src/encoding.c
    src/eval.c
    src/expand.c
    src/functions.c
    src/ini.c
    src/keys.c
    src/madealias.c
    src/parse.c
    src/prompt.c
    src/ranges.c
    src/redirect.c
    src/search.c
    src/select.c)
target_include_directories(dos64_shell PUBLIC include)
target_link_libraries(dos64_shell PUBLIC dos64_fs dos64_nls)