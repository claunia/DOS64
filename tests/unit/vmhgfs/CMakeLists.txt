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
# Unit tests for VMHGFS.IFS (drivers/vmware): the backdoor's guest RPC channel and the HGFS client against a fake
# virtual machine, and VMHGFS.IFS through the kernel's router against it.

set(vmware "${PROJECT_SOURCE_DIR}/drivers/vmware")

dos64_add_unit_test(hgfs_tests
    SOURCES hgfs_tests.cpp "${vmware}/guestrpc.c" "${vmware}/hgfs.c"
    LIBRARIES dos64_base)
target_include_directories(hgfs_tests PRIVATE "${vmware}")

# VMHGFS.IFS through the kernel's router, made from its exports as the kernel makes a loaded FSD, with drivers/fs's
# adapter; the test gives the FSH_* helpers and dos64k_* functions the driver and the router call, and the backdoor's
# port the fake virtual machine's.
set(kernel "${PROJECT_SOURCE_DIR}/kernel")

dos64_add_unit_test(vmhgfsifs_tests
    SOURCES vmhgfsifs_tests.cpp "${vmware}/vmhgfs.c" "${vmware}/guestrpc.c" "${vmware}/hgfs.c" "${vmware}/hgfsfs.c"
            "${kernel}/src/fs/ifs.c" "${PROJECT_SOURCE_DIR}/drivers/fs/fsd.c"
    LIBRARIES dos64_base dos64_fs)
target_include_directories(vmhgfsifs_tests PRIVATE "${vmware}" "${kernel}/src" "${kernel}/include"
                                                   "${PROJECT_SOURCE_DIR}/drivers/fs")
target_compile_definitions(vmhgfsifs_tests PRIVATE DOS64_KERNEL_BUILD=1 VMHGFS_TEST_PORT=1)
target_compile_options(vmhgfsifs_tests PRIVATE -fdeclspec -Wno-ignored-attributes)