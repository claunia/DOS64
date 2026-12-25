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
# Builds MAXVIEW.APP, DOS64's graphical shell as a Sapphire .APP (D343, D403).
# Drawing and events go to SAPPHIRE.EXE through the compatibility layer (sap_compat.c),
# which carries MAXVIEW's gfx_* and input_* calls over the Sapphire bindings (sdk/sapphire).
# The PE subsystem is 5341h ("SA"), which COMMAND.COM does not run: SAPPHIRE.EXE loads it
# with DOS64_SYS_LOAD_MODULE.

cmake_minimum_required(VERSION 3.25)
project(maxview LANGUAGES C)

set(lib "${CMAKE_CURRENT_SOURCE_DIR}/../../lib")
set(sdk "${CMAKE_CURRENT_SOURCE_DIR}/../../sdk")

# Names the code page does not spell are shown by their aliases, with lib/shell's listings, as DIR shows them; wildcards
# match as the kernel's searches do, with lib/fs's names.c.
add_executable(maxview app_entry.c main.c sap_compat.c accessory.c apps.c calc.c clockface.c configure.c fs.c grid.c
                       icons.c items.c ops.c password.c schemes.c settings.c tree.c ui.c view.c
                       "${lib}/base/src/string.c" "${lib}/fs/src/names.c"
                       "${lib}/nls/src/codepages.c" "${lib}/nls/src/dbcs.c" "${lib}/nls/src/dbcsfile.c"
                       "${lib}/nls/src/nls.c" "${lib}/shell/src/encoding.c" "${lib}/shell/src/listing.c"
                       "${sdk}/sapphire/sapphire.c" "${sdk}/libdos64/pipe.c")
target_include_directories(maxview PRIVATE "${lib}/base/include" "${lib}/fs/include" "${lib}/nls/include"
                                           "${lib}/shell/include"
                                           "${sdk}/sapphire" "${sdk}/sapphire/include"
                                           "${sdk}/libdos64/include"
                                           "${CMAKE_CURRENT_SOURCE_DIR}/../../kernel/include")
target_compile_options(maxview PRIVATE -Wall -Wextra -Wno-missing-field-initializers)
# The sapphire subsystem (5341h) marks this as a .APP only SAPPHIRE.EXE loads (D343).
target_link_options(maxview PRIVATE -Wl,--subsystem,0x5341 -Wl,--entry,app_main)
set_target_properties(maxview PROPERTIES OUTPUT_NAME MAXVIEW SUFFIX ".APP" C_STANDARD 17)
