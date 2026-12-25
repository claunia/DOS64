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
# This program is distributed in the hope that it will be useful,
# but WITHOUT ANY WARRANTY; without even the implied warranty of
# MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the GNU
# General Public License for more details.
#
# You should have received a copy of the GNU General Public License
# along with this program. If not, see <https://www.gnu.org/licenses/>.
#
#
# Builds SAPPHIRE.EXE, the host of Sapphire, DOS64's library for graphical programs (D343, D402).
# The host links the components (lib/sapphire), never the bindings (sdk/sapphire): the bindings are what programs
# link, and they define the same public symbols. The host passes the sap_host_api function table to each .APP's
# entry point and calls it on the same thread (D343, D403): one thread, one address space, no pipes.

cmake_minimum_required(VERSION 3.25)
project(sapphire LANGUAGES C)

set(lib "${CMAKE_CURRENT_SOURCE_DIR}/../../lib")
set(sdk "${CMAKE_CURRENT_SOURCE_DIR}/../../sdk")

# Embeds the Atascii Basic TrueType font as a C header (D269).
# The font is SIL OFL 1.1, based on the Atari ST charset — GEM's origin platform.
set(FONT_TTF "${CMAKE_CURRENT_SOURCE_DIR}/../../third_party/fonts/Atascii-Basic.ttf")
set(FONT_HEADER "${CMAKE_CURRENT_BINARY_DIR}/font_data.h")

add_custom_command(
    OUTPUT "${FONT_HEADER}"
    COMMAND ${CMAKE_COMMAND} -DFONT_TTF="${FONT_TTF}" -DFONT_HEADER="${FONT_HEADER}"
            -P "${CMAKE_CURRENT_SOURCE_DIR}/embed_font.cmake"
    DEPENDS "${FONT_TTF}" "${CMAKE_CURRENT_SOURCE_DIR}/embed_font.cmake"
    COMMENT "Embedding Atascii Basic font"
)

add_executable(sapphire main.c host.c host_api.c input.c svg.c
                       "${lib}/sapphire/src/draw.c"
                       "${lib}/sapphire/src/window.c"
                       "${lib}/sapphire/src/control.c"
                       "${lib}/sapphire/src/resource.c"
                       "${lib}/sapphire/src/font.c"
                       "${FONT_HEADER}")
target_include_directories(sapphire PRIVATE "${lib}/sapphire/src"
                                          "${sdk}/sapphire/include"
                                          "${CMAKE_CURRENT_SOURCE_DIR}/../../kernel/include"
                                          "${CMAKE_CURRENT_SOURCE_DIR}/../../third_party/nanosvg"
                                          "${CMAKE_CURRENT_SOURCE_DIR}/../../third_party/stb"
                                          "${CMAKE_CURRENT_SOURCE_DIR}"
                                          "${CMAKE_CURRENT_BINARY_DIR}")
target_compile_options(sapphire PRIVATE -Wall -Wextra)
set_target_properties(sapphire PROPERTIES OUTPUT_NAME SAPPHIRE SUFFIX ".EXE" C_STANDARD 17)