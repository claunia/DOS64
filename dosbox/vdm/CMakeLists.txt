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
# The VDM: DOSBox Staging built with the DOS64 SDK, as a program of its own (D003). Its core is compiled from the
# submodule as it is, without the features D085 leaves out, against SDL2's headers, whose functions the VDM's
# backends give.

cmake_minimum_required(VERSION 3.25)
project(vdm LANGUAGES C CXX)

get_filename_component(DOS64_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/../.." ABSOLUTE)
include("${DOS64_ROOT}/dosbox/cmake/VdmLibraries.cmake")

set(sdl2 "${DOS64_ROOT}/third_party/sdl2")

# DOSBox's sources with DOS64's patches, made again when the submodule or the patches change.
set(dosbox "${CMAKE_CURRENT_BINARY_DIR}/dosbox-staging")
set(SOURCE "${DOS64_ROOT}/third_party/dosbox-staging")
set(PATCHES "${DOS64_ROOT}/dosbox/patches")
set(DESTINATION "${dosbox}")
include("${DOS64_ROOT}/dosbox/cmake/PrepareDosboxSource.cmake")
file(GLOB dosbox_patches CONFIGURE_DEPENDS "${PATCHES}/*.patch")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${dosbox_patches})

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_C_STANDARD 11)

configure_file(dosbox_config.h.in "${CMAKE_CURRENT_BINARY_DIR}/include/dosbox_config.h")

# DOSBox's sources, less what D085 leaves out and what DOS64's frontend replaces: the SDL GUI, its mapper and renderers,
# the debugger, the web server, capture, IPX, slirp and the modems, the Sound Canvas synthesizer, CLAP plugins, SHOWPIC
# and the platforms' own code, POSIX's file functions included: the VDM has its own on DOS64's API (fs_utils_dos64.cpp,
# D111).
file(GLOB_RECURSE core_sources RELATIVE "${dosbox}/src" "${dosbox}/src/*.cpp")
list(FILTER core_sources EXCLUDE REGEX
     "^(libs|gui|debugger|webserver|capture|platform|audio/clap)/|^hardware/network/ipx|^network/ethernet_slirp")
list(REMOVE_ITEM core_sources
     dos/programs/showpic.cpp
     dos/cdrom_ioctl_linux.cpp
     dos/cdrom_win32.cpp
     hardware/serialport/misc_util.cpp
     hardware/serialport/nullmodem.cpp
     hardware/serialport/softmodem.cpp
     midi/soundcanvas.cpp
     midi/midi_alsa.cpp
     midi/midi_coremidi.cpp
     midi/midi_coreaudio.cpp
     midi/midi_win32.cpp
     misc/fs_utils_posix.cpp
     misc/fs_utils_win32.cpp
     misc/fs_utils_macos.cpp
     misc/cross_win32.cpp)
list(TRANSFORM core_sources PREPEND "${dosbox}/src/")

# The libraries in DOSBox's tree that the core uses.
file(GLOB residfp_sources "${dosbox}/src/libs/residfp/*.cpp" "${dosbox}/src/libs/residfp/resample/*.cpp")
set(bundled_sources
    "${dosbox}/src/libs/ESFMu/esfm.c"
    "${dosbox}/src/libs/ESFMu/esfm_registers.c"
    "${dosbox}/src/libs/YM7128B_emu/YM7128B_emu.c"
    "${dosbox}/src/libs/decoders/flac.c"
    "${dosbox}/src/libs/decoders/mp3.cpp"
    "${dosbox}/src/libs/decoders/mp3_seek_table.cpp"
    "${dosbox}/src/libs/decoders/SDL_sound.c"
    "${dosbox}/src/libs/decoders/vorbis.c"
    "${dosbox}/src/libs/decoders/wav.c"
    "${dosbox}/src/libs/loguru/loguru.cpp"
    "${dosbox}/src/libs/nuked/opl3.c"
    "${dosbox}/src/libs/riffcpp/membuffer.cpp"
    "${dosbox}/src/libs/riffcpp/riffcpp.cpp"
    "${dosbox}/src/libs/tal-chorus/Lfo.cpp"
    whereami.c
    ${residfp_sources})

add_library(vdm_core STATIC ${core_sources} ${bundled_sources})
target_include_directories(vdm_core PUBLIC
    "${dosbox}/src" "${dosbox}/src/libs" "${dosbox}/src/libs/whereami" "${dosbox}/src/libs/YM7128B_emu"
    "${dosbox}/src/libs/riffcpp"
    "${CMAKE_CURRENT_BINARY_DIR}/include")
target_include_directories(vdm_core SYSTEM PUBLIC "${sdl2}/include" "${dosbox}/src/libs/simde")
target_link_libraries(vdm_core PUBLIC vdm_iir vdm_speexdsp vdm_fluidsynth vdm_mt32emu)

# DOSBox's headers count on libstdc++ including more than they ask for, which libc++ does not.
set(implied_headers vector string array algorithm iterator)
list(TRANSFORM implied_headers PREPEND "-include ")
list(JOIN implied_headers " " implied_headers)
target_compile_options(vdm_core PUBLIC "$<$<COMPILE_LANGUAGE:CXX>:SHELL:${implied_headers}>")

# dr_flac takes 64-bit code for 32-bit without _WIN64 or __LP64__, which DOS64's LLP64 target has neither of.
set_source_files_properties("${dosbox}/src/libs/decoders/flac.c" PROPERTIES COMPILE_DEFINITIONS "DRFLAC_64BIT=")

set_source_files_properties("${dosbox}/src/libs/decoders/SDL_sound.c" PROPERTIES COMPILE_DEFINITIONS SOUND_NO_OPUS)

# stb_vorbis calls alloca(), which DOS64 has as the compiler's own: there is no alloca.h (D111).
set_source_files_properties("${dosbox}/src/libs/decoders/vorbis.c"
                            PROPERTIES COMPILE_DEFINITIONS "alloca=__builtin_alloca")

# VDM.EXE: DOSBox's main, with DOS64's frontend in place of the SDL GUI (D087), the SDL functions the core calls,
# and stubs for the modules left out.
add_executable(vdm cdrom.cpp critical.cpp dpmi.cpp drive.cpp frontend.cpp fs_utils_dos64.cpp guestmem.cpp input.cpp
               joystick.cpp launch.cpp lfn.cpp look.cpp memory.cpp msr.cpp nls.cpp packet.cpp printer.cpp redirect.cpp
               sdl.cpp settings.cpp setver.cpp stubs.cpp text.cpp video.cpp videomem.cpp vidmap.cpp vidrun.cpp
               "${CMAKE_CURRENT_SOURCE_DIR}/../../lib/dpmi/src/descriptor.c")
target_include_directories(vdm PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/../../lib/dpmi/include")
target_link_libraries(vdm PRIVATE vdm_core)
set_target_properties(vdm PROPERTIES OUTPUT_NAME VDM SUFFIX ".EXE")