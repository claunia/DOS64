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
# Unit tests for AFP.IFS's protocols (drivers/afp): CAST-128, DSI, FPGetSrvrInfo, the logons, the volume, directory,
# file and fork calls and the names, built for the host.

set(afp "${PROJECT_SOURCE_DIR}/drivers/afp")

dos64_add_unit_test(afp_tests
    SOURCES afpcall_tests.cpp afpsrv_tests.cpp cast128_tests.cpp dhx_tests.cpp dsi_tests.cpp logon_tests.cpp
            "${afp}/afpcall.c" "${afp}/afpname.c" "${afp}/afpsrv.c" "${afp}/cast128.c" "${afp}/dsi.c" "${afp}/logon.c"
    LIBRARIES dos64_base dos64_nls dos64_smb)
target_include_directories(afp_tests PRIVATE "${afp}")