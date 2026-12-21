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
# Unit tests for lib/usb, and for USB Attached SCSI's IUs, built from the driver's own drivers/usb/uas_iu.c.

set(usb_drivers "${PROJECT_SOURCE_DIR}/drivers/usb")

dos64_add_unit_test(usb_tests SOURCES hid_tests.cpp storage_tests.cpp uas_tests.cpp usb_tests.cpp
                                      "${usb_drivers}/uas_iu.c" LIBRARIES dos64_usb)
target_include_directories(usb_tests PRIVATE "${usb_drivers}")