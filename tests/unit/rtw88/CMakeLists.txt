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
# Unit tests of RTW88.SYS, built from the driver's own sources: the chip's identification, its EFUSE, its firmware's
# header, the power sequences, the tables and their conditions, the transmit power, the queues, the frames of a bulk IN
# transfer and those the chip decrypted, the descriptors of the frames sent and of those it encrypts, port 0's settings
# for a scan and a station, the security engine's CAM and configuration, the channels' widths, and the firmware's rate
# adaptation of the access point, its H2C commands and its reports.

set(rtw88 "${PROJECT_SOURCE_DIR}/drivers/net/wifi/rtw88")

dos64_add_unit_test(rtw88_tests SOURCES chip_tests.cpp phy_tests.cpp port_tests.cpp ra_tests.cpp rx_tests.cpp
                                        sec_tests.cpp tx_tests.cpp "${rtw88}/chip.c" "${rtw88}/phy.c" "${rtw88}/port.c"
                                        "${rtw88}/ra.c" "${rtw88}/rx.c" "${rtw88}/sec.c" "${rtw88}/tables.c"
                                        "${rtw88}/tx.c")
target_include_directories(rtw88_tests PRIVATE "${rtw88}" "${PROJECT_SOURCE_DIR}/kernel/include")
# ra.c takes <dos64/driver.h>'s Wi-Fi structures, whose functions' __declspec the host has no use for.
target_compile_options(rtw88_tests PRIVATE -fdeclspec -Wno-ignored-attributes)
target_compile_definitions(rtw88_tests PRIVATE RTW88_DIR="${PROJECT_SOURCE_DIR}/third_party/linux-firmware/rtw88")