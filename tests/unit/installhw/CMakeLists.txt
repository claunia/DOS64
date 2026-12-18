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
#
# Tests of INSTALLHW.EXE's reading of drivers' hardware and of CONFIG.SYS, built from its own sources.

set(installhw "${PROJECT_SOURCE_DIR}/apps/installhw")

dos64_add_unit_test(installhw_tests SOURCES installhw_tests.cpp "${installhw}/config.c" "${installhw}/hwids.c")
target_include_directories(installhw_tests PRIVATE "${installhw}" "${PROJECT_SOURCE_DIR}/kernel/include")