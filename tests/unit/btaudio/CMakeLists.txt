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
# Unit tests of BTAUDIO.SYS, built from the driver's own pure sources: the SBC encoder, against a decoder of the test's
# own proven on FFmpeg's frames (data/), AVDTP's signalling and media packets, AVRCP's absolute volume, the stream's
# state machine and its pace; AT commands and the Headset profile's audio gateway; and LE Audio's: the LC3 codec,
# liblc3 built as the driver builds it, and the Basic Audio Profile's client over the kernel's GATT client (D386).

set(btaudio "${PROJECT_SOURCE_DIR}/drivers/audio/btaudio")

dos64_add_unit_test(btaudio_tests SOURCES sbc_tests.cpp avdtp_tests.cpp avrcp_tests.cpp a2dp_tests.cpp pace_tests.cpp
                                           headset_tests.cpp "${btaudio}/sbc.c" "${btaudio}/avdtp.c"
                                           "${btaudio}/avrcp.c" "${btaudio}/a2dp.c" "${btaudio}/pace.c"
                                           "${btaudio}/at.c" "${btaudio}/hsp.c")
target_include_directories(btaudio_tests PRIVATE "${btaudio}")
target_compile_definitions(btaudio_tests PRIVATE BTAUDIO_DATA="${CMAKE_CURRENT_SOURCE_DIR}/data")

# The Hands-Free Profile's mSBC (D384).
target_sources(btaudio_tests PRIVATE msbc_tests.cpp "${btaudio}/msbc.c")

# The Hands-Free Profile's Audio Gateway (D384).
target_sources(btaudio_tests PRIVATE hfp_tests.cpp "${btaudio}/hfp.c")

# The Hands-Free Profile's 16 kHz halved and 8 kHz doubled for CVSD (D384).
target_sources(btaudio_tests PRIVATE hfprate_tests.cpp "${btaudio}/hfprate.c")

set(liblc3 "${PROJECT_SOURCE_DIR}/third_party/liblc3")
file(GLOB liblc3_sources "${liblc3}/src/*.c")
add_library(btaudio_liblc3 STATIC ${liblc3_sources})
target_include_directories(btaudio_liblc3 PUBLIC "${liblc3}/include")
target_compile_definitions(btaudio_liblc3 PUBLIC LC3_PLUS=0 LC3_PLUS_HR=0)
set_target_properties(btaudio_liblc3 PROPERTIES C_STANDARD 11)

dos64_add_unit_test(btaudio_lc3_tests SOURCES lc3_tests.cpp LIBRARIES btaudio_liblc3 m)
target_include_directories(btaudio_lc3_tests PRIVATE "${btaudio}")

dos64_add_unit_test(btaudio_leaudio_tests SOURCES bap_tests.cpp leiso_tests.cpp "${btaudio}/bap.c" "${btaudio}/leiso.c"
                                                  "${PROJECT_SOURCE_DIR}/drivers/bluetooth/att.c"
                                                  "${PROJECT_SOURCE_DIR}/drivers/bluetooth/gatt.c")
target_include_directories(btaudio_leaudio_tests PRIVATE "${btaudio}" "${PROJECT_SOURCE_DIR}/drivers/bluetooth"
                                                         "${PROJECT_SOURCE_DIR}/tests/unit")