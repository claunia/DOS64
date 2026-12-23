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
# state machine and its pace.

set(btaudio "${PROJECT_SOURCE_DIR}/drivers/audio/btaudio")

dos64_add_unit_test(btaudio_tests SOURCES sbc_tests.cpp avdtp_tests.cpp avrcp_tests.cpp a2dp_tests.cpp pace_tests.cpp
                                           "${btaudio}/sbc.c" "${btaudio}/avdtp.c" "${btaudio}/avrcp.c"
                                           "${btaudio}/a2dp.c" "${btaudio}/pace.c")
target_include_directories(btaudio_tests PRIVATE "${btaudio}")
target_compile_definitions(btaudio_tests PRIVATE BTAUDIO_DATA="${CMAKE_CURRENT_SOURCE_DIR}/data")

# The Hands-Free Profile's mSBC (D384).
target_sources(btaudio_tests PRIVATE msbc_tests.cpp "${btaudio}/msbc.c")

# The Hands-Free Profile's Audio Gateway (D384).
target_sources(btaudio_tests PRIVATE hfp_tests.cpp "${btaudio}/hfp.c")

# The Hands-Free Profile's 16 kHz halved and 8 kHz doubled for CVSD (D384).
target_sources(btaudio_tests PRIVATE hfprate_tests.cpp "${btaudio}/hfprate.c")