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
# Unit tests of MD5DEEP's hashes and known hashes (apps/hashdeep/hashes.c and known.c), which make no system call:
# mbedTLS's hashes as lib/smb builds them for the host, and xxHash from its submodule.

set(hashdeep "${PROJECT_SOURCE_DIR}/apps/hashdeep")
set(xxhash "${PROJECT_SOURCE_DIR}/third_party/xxhash")

dos64_add_unit_test(hashdeep_tests SOURCES hashdeep_tests.cpp "${hashdeep}/hashes.c" "${hashdeep}/known.c"
                    "${xxhash}/xxhash.c" LIBRARIES dos64_mbedcrypto)
target_include_directories(hashdeep_tests PRIVATE "${hashdeep}" "${xxhash}")