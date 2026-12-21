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
# Tests of SETUP's partition layout, installation and boot entries, built from its own sources and lib/efiboot's, on
# disks and UEFI variables held in memory.

set(setup "${PROJECT_SOURCE_DIR}/apps/setup")

dos64_add_unit_test(setup_tests
                    SOURCES cache_tests.cpp efiboot_tests.cpp layout_tests.cpp install_tests.cpp "${setup}/cache.c"
                            "${setup}/install.c" "${setup}/layout.c" "${PROJECT_SOURCE_DIR}/lib/efiboot/src/efiboot.c"
                    LIBRARIES dos64_fs dos64_part dos64_pkg)
target_include_directories(setup_tests PRIVATE "${setup}" "${PROJECT_SOURCE_DIR}/tests/unit/fs"
                                               "${PROJECT_SOURCE_DIR}/lib/efiboot/include"
                                               "${PROJECT_SOURCE_DIR}/sdk/libdos64/include"
                                               "${PROJECT_SOURCE_DIR}/kernel/include")

# The in-memory image of lib/fs's tests, which names their images' directory; these tests make their own.
target_compile_definitions(setup_tests PRIVATE DOS64_FS_IMAGES="")