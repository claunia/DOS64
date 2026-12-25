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
# Unit tests for AFP.IFS's protocols (drivers/afp): CAST-128, DSI, FPGetSrvrInfo, the logons (Microsoft's UAMs among
# them), the volume, directory, file and fork calls and the names, built for the host.

set(afp "${PROJECT_SOURCE_DIR}/drivers/afp")

dos64_add_unit_test(afp_tests
    SOURCES afpcall_tests.cpp afpsrv_tests.cpp cast128_tests.cpp dhx_tests.cpp dsi_tests.cpp logon_tests.cpp
            msuam_tests.cpp
            "${afp}/afpcall.c" "${afp}/afpname.c" "${afp}/afpsrv.c" "${afp}/cast128.c" "${afp}/dsi.c" "${afp}/logon.c"
    LIBRARIES dos64_base dos64_nls dos64_smb)
target_include_directories(afp_tests PRIVATE "${afp}")

# The names of AFP 2's Japanese servers need code page 932's pairs, from the DBCS.SYS the build makes.
add_dependencies(afp_tests dos64_dbcs_sys)
target_compile_definitions(afp_tests PRIVATE "DOS64_DBCS_SYS=\"${DOS64_DBCS_SYS}\"")

# AFP.IFS through the kernel's router, made from its exports as the kernel makes a loaded FSD, with drivers/fs's
# adapter; the test gives the FSH_* helpers and dos64k_* functions the driver and the router call, its TCP the fake
# server's.
set(kernel "${PROJECT_SOURCE_DIR}/kernel")

dos64_add_unit_test(afpifs_tests
    SOURCES afpifs_tests.cpp "${afp}/afp.c" "${afp}/afpcall.c" "${afp}/afpfs.c" "${afp}/afpname.c" "${afp}/afpsrv.c"
            "${afp}/cast128.c" "${afp}/dsi.c" "${afp}/logon.c" "${kernel}/src/fs/ifs.c"
            "${PROJECT_SOURCE_DIR}/drivers/fs/fsd.c"
    LIBRARIES dos64_base dos64_fs dos64_nls dos64_smb)
target_include_directories(afpifs_tests PRIVATE "${afp}" "${kernel}/src" "${kernel}/include"
                                                "${PROJECT_SOURCE_DIR}/drivers/fs")
target_compile_definitions(afpifs_tests PRIVATE DOS64_KERNEL_BUILD=1)
target_compile_options(afpifs_tests PRIVATE -fdeclspec -Wno-ignored-attributes)