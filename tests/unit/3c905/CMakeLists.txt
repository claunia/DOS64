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
# Unit tests of 3C905.SYS, built from the driver's own sources: the interrupt causes left enabled, on a fake of the
# EtherLink XL's interrupt line, which hostError holds up until a reset.

set(tc905 "${PROJECT_SOURCE_DIR}/drivers/net/3c905")

dos64_add_unit_test(3c905_tests SOURCES 3c905_tests.cpp "${tc905}/3c905chip.c")
target_include_directories(3c905_tests PRIVATE "${tc905}")