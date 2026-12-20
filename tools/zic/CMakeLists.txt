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
# zic, IANA's time zone compiler, from third_party/tz (public domain), which compiles the zones of IANA's database to
# the TZif files of \DOS64\ZONEINFO (D255). Its version.h and tzdir.h, which tz's Makefile writes, are written here.

set(tz "${PROJECT_SOURCE_DIR}/third_party/tz")
set(generated "${CMAKE_CURRENT_BINARY_DIR}/include")

file(STRINGS "${tz}/NEWS" release REGEX "^Release [0-9]+[a-z]" LIMIT_COUNT 1)
string(REGEX REPLACE "^Release ([0-9]+[a-z]).*" "\\1" release "${release}")

file(WRITE "${generated}/version.h"
     "static char const PKGVERSION[] = \"(tzcode) \";\n"
     "static char const TZVERSION[] = \"${release}\";\n"
     "static char const REPORT_BUGS_TO[] = \"tz@iana.org\";\n")
file(WRITE "${generated}/tzdir.h"
     "#ifndef TZDEFAULT\n# define TZDEFAULT \"/etc/localtime\"\n#endif\n"
     "#ifndef TZDIR\n# define TZDIR \"/usr/share/zoneinfo\"\n#endif\n")

add_executable(zic "${tz}/zic.c")
target_include_directories(zic PRIVATE "${generated}" "${tz}")
target_compile_options(zic PRIVATE -w)
set(DOS64_TZ_RELEASE "${release}" CACHE INTERNAL "")