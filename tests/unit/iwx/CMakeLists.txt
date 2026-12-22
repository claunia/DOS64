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
# Unit tests of IWX.SYS, built from the driver's own sources: the devices and their microcode, the microcode file and
# the platform NVM file, the NVM's channels, the commands built and the notifications read, and the station's commands
# and the access point's frames read, and 802.11n's, on 20 and on 40 MHz; wider channels, 6 GHz and 802.11ax; CCMP in
# the firmware, whose A-MSDUs put together again the 802.11 layer's own parser (net/wifi) reads; Block Ack sessions;
# the firmware's own scan; A-MPDUs sent.

set(iwx "${PROJECT_SOURCE_DIR}/drivers/net/wifi/iwx")

dos64_add_unit_test(iwx_tests
    SOURCES aggtx_tests.cpp ba_tests.cpp ccmp_tests.cpp cmd_tests.cpp fw_tests.cpp he_tests.cpp ht40_tests.cpp
            ht_tests.cpp nvm_tests.cpp rx_tests.cpp scan_tests.cpp station_tests.cpp "${iwx}/cmd.c" "${iwx}/fw.c"
            "${iwx}/nvm.c" "${iwx}/rx.c"
            "${PROJECT_SOURCE_DIR}/net/wifi/data.c"
    LIBRARIES dos64_base)
target_include_directories(iwx_tests PRIVATE "${iwx}" "${PROJECT_SOURCE_DIR}/net/include"
                                             "${PROJECT_SOURCE_DIR}/kernel/include")
target_compile_definitions(iwx_tests
                           PRIVATE IWLWIFI_DIR="${PROJECT_SOURCE_DIR}/third_party/linux-firmware/intel/iwlwifi")