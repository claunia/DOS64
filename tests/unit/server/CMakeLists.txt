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
# Unit tests for SERVER.EXE's logons and SERVER.INI (apps/server), built for the host.

set(server "${PROJECT_SOURCE_DIR}/apps/server")

dos64_add_unit_test(server_tests SOURCES auth_tests.cpp config_tests.cpp "${server}/auth.c" "${server}/config.c"
                    LIBRARIES dos64_smb)
target_include_directories(server_tests PRIVATE "${server}")