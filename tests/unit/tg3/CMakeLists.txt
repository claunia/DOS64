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
# Unit tests of TG3.SYS, built from the driver's own sources: the interrupt's decisions, on a fake of the Tigon3's
# INTA, which mailbox 0 masks and which a status block written while masked does not raise again.

set(tg3 "${PROJECT_SOURCE_DIR}/drivers/net/tg3")

dos64_add_unit_test(tg3_tests SOURCES tg3_tests.cpp "${tg3}/tg3chip.c")
target_include_directories(tg3_tests PRIVATE "${tg3}")