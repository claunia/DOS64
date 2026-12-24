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
# Unit tests for DEBUG's readers of debugging information (apps/debug), and of its breakpoints, conditions, stepping
# by line and source listing, built for the host, on the images in images/ that the SDK built.

set(debug "${PROJECT_SOURCE_DIR}/apps/debug")
set(demangle "${PROJECT_SOURCE_DIR}/third_party/llvm-demangle")

dos64_add_unit_test(dbginfo_tests SOURCES pefile_tests.cpp dwarf_tests.cpp lines_tests.cpp symbols_tests.cpp
                                          source_tests.cpp types_tests.cpp pdb_tests.cpp expr_tests.cpp
                                          stack_tests.cpp conditions_tests.cpp breakpoint_tests.cpp stepping_tests.cpp
                                          srclist_tests.cpp
                                          "${debug}/dbgfind.c" "${debug}/source.c" "${debug}/pdb.c"
                                          "${debug}/dwexpr.c" "${debug}/dwtype.c" "${debug}/expr.c" "${debug}/stack.c"
                                          "${debug}/inspect.c" "${debug}/cfi.c" "${debug}/bp.c" "${debug}/srcpos.c"
                                          "${debug}/srclist.c"
                                          "${debug}/pefile.c" "${debug}/dwarf.c" "${debug}/dbginfo.c"
                                          "${debug}/dwline.c" "${debug}/dwsym.c" "${debug}/demangle.cpp"
                                          "${demangle}/lib/Demangle/ItaniumDemangle.cpp")
target_include_directories(dbginfo_tests PRIVATE "${debug}" "${demangle}/include")
target_compile_definitions(dbginfo_tests PRIVATE DOS64_DBGINFO_IMAGES="${CMAKE_CURRENT_SOURCE_DIR}/images")