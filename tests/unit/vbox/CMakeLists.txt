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
# Unit tests for VBOXSF.IFS (drivers/vbox): the VMM device's requests, HGCM's calls and the shared folders service's,
# against a fake VMM device, built for the host.

set(vbox "${PROJECT_SOURCE_DIR}/drivers/vbox")

dos64_add_unit_test(vbox_tests
    SOURCES hgcm_tests.cpp "${vbox}/hgcm.c" "${vbox}/shflcall.c"
    LIBRARIES dos64_base)
target_include_directories(vbox_tests PRIVATE "${vbox}")