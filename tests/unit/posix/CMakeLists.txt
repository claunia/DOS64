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
# Unit tests for the SDK's POSIX shim (sdk/libdos64/posix): fnmatch(), glob(), basename() and dirname(), built for
# the host. Only their own sources see the shim's headers, which would hide the host's from the rest; basename() and
# dirname() are renamed, as the host's C library declares them too.

add_library(dos64_posix_shim STATIC "${PROJECT_SOURCE_DIR}/sdk/libdos64/posix/fnmatch.c"
                                    "${PROJECT_SOURCE_DIR}/sdk/libdos64/posix/glob.c"
                                    "${PROJECT_SOURCE_DIR}/sdk/libdos64/posix/libgen.c")
target_include_directories(dos64_posix_shim BEFORE PRIVATE "${PROJECT_SOURCE_DIR}/sdk/libdos64/include")
target_compile_definitions(dos64_posix_shim PRIVATE basename=shim_basename dirname=shim_dirname)

dos64_add_unit_test(posix_tests SOURCES fnmatch_tests.cpp glob_tests.cpp libgen_tests.cpp LIBRARIES dos64_posix_shim)