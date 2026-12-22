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
# Unit tests of the kernel's 802.11 layer (net/wifi), built for the host: management frames, the networks heard, the
# scan's steps, joining, data frames, WPA2 and WPA3-Personal's keys and handshakes, SAE, CCMP, BIP and protected
# management frames, with the host's mbedTLS; the networks NET.CFG saves, which it joins by itself; the bands, the
# regulatory country, 802.11ax and 6 GHz; and WIFITEST's PSK of a passphrase.

set(net "${PROJECT_SOURCE_DIR}/net")

dos64_add_unit_test(wifi_tests
    SOURCES autojoin_tests.cpp band_tests.cpp bss_tests.cpp ccmp_tests.cpp data_tests.cpp frame_tests.cpp
            he_tests.cpp join_tests.cpp pmf_tests.cpp psk_tests.cpp reorder_tests.cpp sae_tests.cpp scan_tests.cpp
            sta_tests.cpp wpa3_tests.cpp wpa_tests.cpp
            "${PROJECT_SOURCE_DIR}/tests/sdk/wifitest/psk.c"
            "${net}/wifi/autojoin.c" "${net}/wifi/band.c" "${net}/wifi/blockack.c" "${net}/wifi/bss.c"
            "${net}/wifi/ccmp.c" "${net}/wifi/crypto.c" "${net}/wifi/data.c" "${net}/wifi/frame.c" "${net}/wifi/he.c"
            "${net}/wifi/keys.c" "${net}/wifi/pmf.c" "${net}/wifi/reorder.c" "${net}/wifi/sae.c" "${net}/wifi/scan.c"
            "${net}/wifi/sta.c" "${net}/wifi/wpa.c"
            "${net}/core/addr.c" "${net}/core/netcfg.c"
    LIBRARIES dos64_base dos64_mbedtls_full dos64_wificfg)
target_include_directories(wifi_tests PRIVATE "${net}/include" "${PROJECT_SOURCE_DIR}/kernel/include"
                                              "${PROJECT_SOURCE_DIR}/tests/sdk/wifitest")
# keys.c, blockack.c and their tests take <dos64/driver.h>'s Wi-Fi device, whose functions' __declspec the host has no
# use for.
target_compile_options(wifi_tests PRIVATE -fdeclspec -Wno-ignored-attributes)