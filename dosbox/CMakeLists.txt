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
# DOSBox Staging integration (VDM).

# The VDM, built with the SDK as its users build programs (D003, D085, D087): DOSBox Staging's core, from the
# submodule with DOS64's patches, and DOS64's frontend. It lives in C:\DOS64\VDM, with the resources DOSBox loads
# from beside its executable, its settings (VDM.INI) and DOSBox Staging's license.
if(DOS64_BUILD_SDK)
    dos64_add_sdk_program(vdm "${CMAKE_CURRENT_SOURCE_DIR}/vdm" VDM.EXE)
    dos64_stage_file(FILE "${DOS64_SDK_DIR}/programs/vdm/VDM.EXE" DESTINATION DOS64/VDM/VDM.EXE
                     DEPENDS sdk-program-vdm)

    set(dosbox "${PROJECT_SOURCE_DIR}/third_party/dosbox-staging")

    dos64_stage_file(FILE "${dosbox}/LICENSE" DESTINATION DOS64/VDM/LICENSE.TXT)

    # The licenses of the libraries the VDM links besides DOSBox's own (D172).
    dos64_stage_file(FILE "${PROJECT_SOURCE_DIR}/third_party/fluidsynth/LICENSE" DESTINATION DOS64/VDM/FLUIDSYN.TXT)
    dos64_stage_file(FILE "${PROJECT_SOURCE_DIR}/third_party/munt/mt32emu/COPYING.LESSER.txt"
                     DESTINATION DOS64/VDM/MT32EMU.TXT)
    dos64_stage_file(FILE "${PROJECT_SOURCE_DIR}/third_party/gcem/LICENSE" DESTINATION DOS64/VDM/GCEM.TXT)
    dos64_stage_file(FILE "${dosbox}/src/libs/riffcpp/LICENSE" DESTINATION DOS64/VDM/RIFFCPP.TXT)

    # FluidSynth's General MIDI sound font, GeneralUser GS, and its license, in the soundfonts directory beside VDM.EXE
    # where DOSBox looks for sound fonts. The MT-32's ROMs are the user's, in mt32-roms beside it (README.md).
    set(generaluser "${PROJECT_SOURCE_DIR}/third_party/generaluser-gs")
    dos64_stage_file(FILE "${generaluser}/GeneralUser-GS.sf2" DESTINATION DOS64/VDM/soundfonts/GeneralUser-GS.sf2)
    dos64_stage_file(FILE "${generaluser}/documentation/LICENSE.txt" DESTINATION DOS64/VDM/soundfonts/LICENSE.TXT)

    # Its 32 MB, with the SDK's \DEV, outgrow 512 MiB on exFAT, whose clusters are 32 KiB at that size.
    dos64_require_disk_size(640)

    # The VDM's settings, which beside VDM.EXE also make DOSBox keep its configuration there.
    dos64_stage_file(FILE "${CMAKE_CURRENT_SOURCE_DIR}/vdm/VDM.INI" DESTINATION DOS64/VDM/VDM.INI)

    # The Unicode and code page mappings, the FreeDOS fonts and keyboard layouts, the drives DOSBox mounts itself and
    # the disk noises; not the shaders, mapper files, translations or the web server's files, which the VDM does
    # not use.
    foreach(resource disk-noises drives freedos-cpi freedos-keyboard mapping mapping-freedos.org mapping-unicode.org
                     mapping-wikipedia.org)
        file(GLOB_RECURSE files RELATIVE "${dosbox}/resources/${resource}" "${dosbox}/resources/${resource}/*")
        list(FILTER files EXCLUDE REGEX "(^|/)meson\\.build$")

        foreach(file IN LISTS files)
            dos64_stage_file(FILE "${dosbox}/resources/${resource}/${file}"
                             DESTINATION "DOS64/VDM/RESOURCES/${resource}/${file}")
        endforeach()
    endforeach()
endif()