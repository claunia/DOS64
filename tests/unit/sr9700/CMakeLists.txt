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
# Unit tests of SR9700.SYS, built from the driver's own sources: the chip's start and receiver through a fake of its
# control requests, the frames of a bulk IN transfer, the header of a frame sent, and the interrupt endpoint's status.

set(usbnet "${PROJECT_SOURCE_DIR}/drivers/net/usbnet")

dos64_add_unit_test(sr9700_tests SOURCES sr9700_tests.cpp "${usbnet}/sr9700chip.c")
target_include_directories(sr9700_tests PRIVATE "${usbnet}")