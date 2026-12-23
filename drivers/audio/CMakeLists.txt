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
# The audio drivers: loadable .SYS files built with the SDK, in \DOS64 for DEVICE= or DEVLOAD (D163).

if(DOS64_BUILD_SDK)
    foreach(entry ac97:AC97 hda:HDA usbaudio:USBAUDIO btaudio:BTAUDIO)
        string(REPLACE ":" ";" entry "${entry}")
        list(GET entry 0 driver)
        list(GET entry 1 name)
        dos64_add_sdk_program(audio-${driver} "${CMAKE_CURRENT_SOURCE_DIR}/${driver}" ${name}.SYS)
        dos64_stage_file(FILE "${DOS64_SDK_DIR}/programs/audio-${driver}/${name}.SYS" DESTINATION DOS64/${name}.SYS
                         DEPENDS sdk-program-audio-${driver})
    endforeach()
endif()