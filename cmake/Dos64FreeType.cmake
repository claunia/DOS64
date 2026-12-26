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
# MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the
# GNU General Public License for more details.
#
# You should have received a copy of the GNU General Public License
# along with this program.  If not, see <https://www.gnu.org/licenses/>.
#
#
# Builds the vendored FreeType (third_party/freetype, FTL license) once per build tree and sets
# DOS64_FREETYPE_TARGET to its target name. Only SAPPHIRE.EXE (apps/sapphire) and the host unit
# tests (lib/sapphire, host builds only) use it: the SDK bindings that .APP programs link never
# see FreeType, so no program carries a font rasterizer (D269, D403). No external compression or
# shaping library is taken; the vendored config registers only the TrueType driver and the smooth
# renderer (see third_party/freetype/UPSTREAM.md).

function(dos64_freetype)
    if(TARGET freetype)
        set(DOS64_FREETYPE_TARGET freetype PARENT_SCOPE)
        return()
    endif()

    set(FT_DISABLE_ZLIB     TRUE CACHE BOOL "DOS64: FreeType without zlib"     FORCE)
    set(FT_DISABLE_BZIP2    TRUE CACHE BOOL "DOS64: FreeType without bzip2"    FORCE)
    set(FT_DISABLE_PNG      TRUE CACHE BOOL "DOS64: FreeType without png"      FORCE)
    set(FT_DISABLE_HARFBUZZ TRUE CACHE BOOL "DOS64: FreeType without harfbuzz" FORCE)
    set(FT_DISABLE_BROTLI   TRUE CACHE BOOL "DOS64: FreeType without brotli"   FORCE)

    # FreeType's own install rules must never run: its headers and library must not land in the
    # SDK sysroot, where a program's build could find them and link them into a .APP (D403).
    set(SKIP_INSTALL_ALL TRUE CACHE BOOL "DOS64: never install FreeType anywhere" FORCE)

    add_subdirectory("${CMAKE_CURRENT_FUNCTION_LIST_DIR}/../third_party/freetype"
                     "${CMAKE_BINARY_DIR}/third_party/freetype")

    set(DOS64_FREETYPE_TARGET freetype PARENT_SCOPE)
endfunction()
