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
# Unit tests of the Bluetooth controllers' vendor setups (D377), built from their own sources: the kernel's list of the
# controllers that need one and its reading of whether one runs its firmware, BTINTEL.SYS's TLVs, files' names, .sfi
# and .ddc from linux-firmware's files, and BTRTL.SYS's chips and patches cut from linux-firmware's rtl_bt files.

set(bluetooth "${PROJECT_SOURCE_DIR}/drivers/bluetooth")
set(firmware "${PROJECT_SOURCE_DIR}/third_party/linux-firmware")

dos64_add_unit_test(btfw_tests SOURCES vendorid_tests.cpp btintel_tests.cpp btrtl_tests.cpp "${bluetooth}/vendorid.c"
                                       "${bluetooth}/btintel/fw.c" "${bluetooth}/btrtl/fw.c")
target_include_directories(btfw_tests PRIVATE "${bluetooth}")
target_compile_definitions(btfw_tests PRIVATE IBT_DIR="${firmware}/intel" RTL_BT_DIR="${firmware}/rtl_bt")