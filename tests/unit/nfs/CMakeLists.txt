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
# Unit tests for NFS.IFS's protocols and NFS.INI (drivers/nfs), built for the host.

set(nfs "${PROJECT_SOURCE_DIR}/drivers/nfs")

dos64_add_unit_test(nfs_tests
    SOURCES nfs3_tests.cpp nfsini_tests.cpp nlm_tests.cpp oncrpc_tests.cpp rpcbind_tests.cpp xdr_tests.cpp
            "${nfs}/mount.c" "${nfs}/nfs3.c" "${nfs}/nfsini.c" "${nfs}/nlm.c" "${nfs}/oncrpc.c" "${nfs}/rpcbind.c"
            "${nfs}/xdr.c"
    LIBRARIES dos64_base)
target_include_directories(nfs_tests PRIVATE "${nfs}" "${PROJECT_SOURCE_DIR}/kernel/include")

# The errors are <dos64/ifs.h>'s, which declares the kernel's exports, whose __declspec the host has no use for.
target_compile_definitions(nfs_tests PRIVATE DOS64_KERNEL_BUILD=1)
target_compile_options(nfs_tests PRIVATE -fdeclspec -Wno-ignored-attributes)