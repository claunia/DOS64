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
# Builds DEBUG.EXE with the DOS64 SDK, with its x86 decoder and assembler, its readers of debugging information, and
# lib/tui for its full-screen view.

cmake_minimum_required(VERSION 3.25)
project(debug LANGUAGES C CXX)

get_filename_component(DOS64_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/../.." ABSOLUTE)

# LLVM's Itanium demangler, imported in third_party/llvm-demangle, shows C++ names; demangle.cpp gives it to DEBUG's C
# (D379). It needs nothing of the C++ libraries but operator new and delete and std::terminate, which demangle.cpp
# gives with the C library's malloc, free and abort: DEBUG links as a C program, without libc++, libc++abi and
# libunwind, which would double its size and bring libc++abi's own copy of the demangler.
set(demangle "${DOS64_ROOT}/third_party/llvm-demangle")
set(lib "${DOS64_ROOT}/lib")
set(CMAKE_CXX_IMPLICIT_LINK_LIBRARIES "")

add_executable(debug debug.c apx.c assemble.c bp.c cfi.c dbgfind.c dbginfo.c decode.c demangle.cpp dwarf.c dwexpr.c
                     dwline.c dwsym.c dwtype.c expr.c inspect.c pdb.c pefile.c source.c srclist.c srcpos.c stack.c step.c
                     tables.c vex.c view.c viewlay.c vregs.c watch.c
                     "${demangle}/lib/Demangle/ItaniumDemangle.cpp"
                     "${lib}/base/src/string.c"
                     "${lib}/nls/src/codepages.c"
                     "${lib}/nls/src/console.c"
                     "${lib}/nls/src/dbcs.c"
                     "${lib}/nls/src/dbcsfile.c"
                     "${lib}/nls/src/nls.c"
                     "${lib}/tui/backend/dos64.c"
                     "${lib}/tui/src/dialog.c"
                     "${lib}/tui/src/menu.c"
                     "${lib}/tui/src/screen.c"
                     "${lib}/tui/src/views.c")
target_include_directories(debug PRIVATE "${demangle}/include" "${lib}/base/include" "${lib}/nls/include"
                                         "${lib}/tui/include")
target_compile_options(debug PRIVATE $<$<COMPILE_LANGUAGE:C>:-Wall -Wextra -Wno-missing-field-initializers>)
target_compile_options(debug PRIVATE $<$<COMPILE_LANGUAGE:CXX>:-fno-exceptions -fno-rtti>)
target_compile_definitions(debug PRIVATE $<$<COMPILE_LANGUAGE:CXX>:NDEBUG DOS64_DEBUG_NO_CXX_LIBRARY>)
set_target_properties(debug PROPERTIES OUTPUT_NAME DEBUG SUFFIX ".EXE" C_STANDARD 17 CXX_STANDARD 17 LINKER_LANGUAGE C)