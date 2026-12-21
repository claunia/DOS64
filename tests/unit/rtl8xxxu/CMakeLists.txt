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
# Unit tests of RTL8XXXU.SYS, built from the driver's own sources: the chip's identification, its EFUSE ROM, its
# firmware's files and header, its transmit power, the choice of its programs, the frames of a bulk IN transfer and
# those the chip decrypted, the descriptor of a frame sent and of one it encrypts, and the CAM's keys, for the
# RTL8188C, RTL8192C and RTL8188E.

set(rtl8xxxu "${PROJECT_SOURCE_DIR}/drivers/net/wifi/rtl8xxxu")

dos64_add_unit_test(rtl8xxxu_tests SOURCES cam_tests.cpp ht_tests.cpp rom_tests.cpp rx_tests.cpp tx_tests.cpp
                                           "${rtl8xxxu}/cam.c" "${rtl8xxxu}/ht.c" "${rtl8xxxu}/rom.c" "${rtl8xxxu}/rx.c"
                                           "${rtl8xxxu}/tables.c" "${rtl8xxxu}/tx.c")
target_include_directories(rtl8xxxu_tests PRIVATE "${rtl8xxxu}" "${PROJECT_SOURCE_DIR}/kernel/include")
# ht.c takes <dos64/driver.h>'s access point and HT capabilities, whose functions' __declspec the host has no use for.
target_compile_options(rtl8xxxu_tests PRIVATE -fdeclspec -Wno-ignored-attributes)
target_compile_definitions(rtl8xxxu_tests
                           PRIVATE RTLWIFI_DIR="${PROJECT_SOURCE_DIR}/third_party/linux-firmware/rtlwifi")