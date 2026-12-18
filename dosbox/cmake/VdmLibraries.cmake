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
# The third-party libraries the VDM links (D085), as static libraries built with the SDK from the submodules: iir1
# (MIT) for the mixer's filters, speexdsp's resampler (BSD-3-Clause), the only part of speexdsp DOSBox uses,
# FluidSynth (LGPL-2.1-or-later) for General MIDI and Munt's mt32emu (LGPL-2.1-or-later) for the Roland MT-32 (D172).
#
# Included by a project built with the SDK's toolchain file, after setting DOS64_ROOT to the repository's root. It
# defines the targets vdm_iir, vdm_speexdsp, vdm_fluidsynth and vdm_mt32emu.

set(iir_source "${DOS64_ROOT}/third_party/iir1")
set(speexdsp_source "${DOS64_ROOT}/third_party/speexdsp")

file(GLOB iir_sources "${iir_source}/iir/*.cpp")
add_library(vdm_iir STATIC ${iir_sources})
target_include_directories(vdm_iir SYSTEM PUBLIC "${iir_source}")
set_target_properties(vdm_iir PROPERTIES CXX_STANDARD 17)

# speexdsp's configure step makes speexdsp_config_types.h; here it is written from the template.
set(speexdsp_generated "${CMAKE_CURRENT_BINARY_DIR}/vdm_speexdsp")
set(INCLUDE_STDINT "#include <stdint.h>")
set(SIZE16 int16_t)
set(USIZE16 uint16_t)
set(SIZE32 int32_t)
set(USIZE32 uint32_t)
configure_file("${speexdsp_source}/include/speex/speexdsp_config_types.h.in"
               "${speexdsp_generated}/speexdsp_config_types.h" @ONLY)

add_library(vdm_speexdsp STATIC "${speexdsp_source}/libspeexdsp/resample.c")
target_include_directories(vdm_speexdsp SYSTEM PUBLIC "${speexdsp_source}/include" "${speexdsp_generated}")
target_compile_definitions(vdm_speexdsp PRIVATE FLOATING_POINT USE_SSE USE_SSE2 EXPORT=)

# FluidSynth's synthesizer, without its audio and MIDI drivers, its shell's network server, LADSPA and libsndfile (SF3
# sound fonts): DOSBox drives the synthesizer itself. Its tables are computed at compile time with gcem (Apache-2.0), a
# submodule of FluidSynth's that is one of DOS64's own here. Its OS layer is C++'s threads and files (osal "cpp11"),
# which the SDK's cooperative threads and libc++ give, not glib's. Its configure step writes config.h, fluidsynth.h and
# version.h from templates; here they are written from them with what DOS64's C library has. Its sources are a copy of
# the submodule's src/ with DOS64's patches (dosbox/patches/fluidsynth) applied.
set(fluidsynth_submodule "${DOS64_ROOT}/third_party/fluidsynth")
set(fluidsynth_source "${CMAKE_CURRENT_BINARY_DIR}/fluidsynth")
set(fluidsynth_generated "${CMAKE_CURRENT_BINARY_DIR}/vdm_fluidsynth")
set(SOURCE "${fluidsynth_submodule}")
set(PATCHES "${DOS64_ROOT}/dosbox/patches/fluidsynth")
set(DESTINATION "${fluidsynth_source}")
include("${DOS64_ROOT}/dosbox/cmake/PrepareDosboxSource.cmake")
file(GLOB fluidsynth_patches CONFIGURE_DEPENDS "${PATCHES}/*.patch")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${fluidsynth_patches})
set(FLUIDSYNTH_VERSION_MAJOR 2)
set(FLUIDSYNTH_VERSION_MINOR 6)
set(FLUIDSYNTH_VERSION_MICRO 4)
set(FLUIDSYNTH_VERSION "${FLUIDSYNTH_VERSION_MAJOR}.${FLUIDSYNTH_VERSION_MINOR}.${FLUIDSYNTH_VERSION_MICRO}")
set(BUILD_SHARED_LIBS 0)
set(osal cpp11)
foreach(header ERRNO INTTYPES LIMITS MATH STDARG STDINT STDIO STDLIB STRING)
    set(HAVE_${header}_H 1)
endforeach()
set(HAVE_SINF 1)
set(HAVE_COSF 1)
set(HAVE_FABSF 1)
set(HAVE_POWF 1)
set(HAVE_SQRTF 1)
set(HAVE_LOGF 1)
set(HAVE_CXX_FILESYSTEM 1)
set(WITH_FLOAT 1)
set(SUPPORTS_VLA 1)
set(PACKAGE "fluidsynth")
set(NO_GUI 1)
configure_file("${fluidsynth_submodule}/src/config.cmake" "${fluidsynth_generated}/config.h")
configure_file("${fluidsynth_submodule}/include/fluidsynth.cmake" "${fluidsynth_generated}/fluidsynth.h")
configure_file("${fluidsynth_submodule}/include/fluidsynth/version.h.in"
               "${fluidsynth_generated}/fluidsynth/version.h")

set(fluidsynth_sources
    gentables/fluid_ct2hz.cpp gentables/fluid_cb2amp.cpp gentables/fluid_concave.cpp gentables/fluid_convex.cpp
    gentables/fluid_pan.cpp gentables/fluid_interp_coeff.cpp gentables/fluid_interp_coeff_linear.cpp
    utils/fluid_conv.c utils/fluid_hash.c utils/fluid_list.c utils/fluid_ringbuffer.c utils/fluid_settings.c
    utils/fluid_sys.c utils/fluid_sys_cpp11.cpp utils/fluid_file.cpp
    sfloader/fluid_defsfont.c sfloader/fluid_sfont.c sfloader/fluid_sffile.c sfloader/fluid_samplecache.c
    rvoice/fluid_adsr_env.c rvoice/fluid_chorus.c rvoice/fluid_iir_filter_impl.cpp rvoice/fluid_iir_filter.c
    rvoice/fluid_lfo.c rvoice/fluid_rvoice.c rvoice/fluid_rvoice_dsp.cpp rvoice/fluid_rvoice_event.c
    rvoice/fluid_rvoice_mixer.cpp rvoice/fluid_rev.cpp rvoice/fluid_rev_fdn.cpp rvoice/fluid_rev_freeverb.cpp
    rvoice/fluid_rev_lexverb.cpp rvoice/fluid_rev_dattorro.cpp
    synth/fluid_chan.c synth/fluid_event.c synth/fluid_gen.c synth/fluid_mod.c synth/fluid_synth.c
    synth/fluid_synth_monopoly.c synth/fluid_synth_write_int.cpp synth/fluid_tuning.c synth/fluid_voice.c
    midi/fluid_midi.c midi/fluid_midi_router.c midi/fluid_seqbind.c midi/fluid_seqbind_notes.cpp midi/fluid_seq.c
    midi/fluid_seq_queue.cpp
    drivers/fluid_adriver.c drivers/fluid_mdriver.c drivers/fluid_audio_convert.cpp
    bindings/fluid_cmd.c bindings/fluid_filerenderer.c bindings/fluid_ladspa.c)
list(TRANSFORM fluidsynth_sources PREPEND "${fluidsynth_source}/src/")

add_library(vdm_fluidsynth STATIC ${fluidsynth_sources})
target_include_directories(vdm_fluidsynth SYSTEM PUBLIC "${fluidsynth_generated}" "${fluidsynth_submodule}/include")
target_include_directories(vdm_fluidsynth PRIVATE
    "${fluidsynth_source}/src" "${fluidsynth_source}/src/drivers" "${fluidsynth_source}/src/synth"
    "${fluidsynth_source}/src/rvoice" "${fluidsynth_source}/src/midi" "${fluidsynth_source}/src/utils"
    "${fluidsynth_source}/src/sfloader" "${fluidsynth_source}/src/bindings" "${fluidsynth_source}/src/gentables"
    "${DOS64_ROOT}/third_party/gcem/include")
target_compile_definitions(vdm_fluidsynth PRIVATE HAVE_CONFIG_H)
set_target_properties(vdm_fluidsynth PROPERTIES CXX_STANDARD 17 C_STANDARD 11)
set_source_files_properties("${fluidsynth_source}/src/rvoice/fluid_iir_filter_impl.cpp"
                            PROPERTIES COMPILE_OPTIONS "-fno-math-errno;-ffast-math")

# mt32emu with its C interface, which DOSBox's MT-32 device uses through cpp_interface.h, and its own resampler.
# Its public headers go in an mt32emu directory beside the config.h its configure step writes.
set(mt32emu_source "${DOS64_ROOT}/third_party/munt/mt32emu")
set(mt32emu_generated "${CMAKE_CURRENT_BINARY_DIR}/vdm_mt32emu/include")
include("${mt32emu_source}/cmake/project_data.cmake")
set(libmt32emu_EXPORTS_TYPE 3)
set(libmt32emu_SHARED_DEFINITION "#undef MT32EMU_SHARED")
set(libmt32emu_RUNTIME_VERSION_CHECK 0)
configure_file("${mt32emu_source}/src/config.h.in" "${mt32emu_generated}/mt32emu/config.h")
foreach(header mt32emu.h globals.h Enumerations.h Types.h File.h FileStream.h MidiStreamParser.h ROMInfo.h
               SampleRateConverter.h Synth.h c_interface/c_interface.h c_interface/c_types.h
               c_interface/cpp_interface.h)
    configure_file("${mt32emu_source}/src/${header}" "${mt32emu_generated}/mt32emu/${header}" COPYONLY)
endforeach()

file(GLOB mt32emu_sources "${mt32emu_source}/src/*.cpp" "${mt32emu_source}/src/sha1/sha1.cpp"
     "${mt32emu_source}/src/c_interface/c_interface.cpp" "${mt32emu_source}/src/srchelper/srctools/src/*.cpp"
     "${mt32emu_source}/src/srchelper/InternalResampler.cpp")
list(REMOVE_ITEM mt32emu_sources "${mt32emu_source}/src/VersionTagging.cpp")

add_library(vdm_mt32emu STATIC ${mt32emu_sources})
target_include_directories(vdm_mt32emu SYSTEM PUBLIC "${mt32emu_generated}")
target_include_directories(vdm_mt32emu PRIVATE "${mt32emu_generated}/mt32emu" "${mt32emu_source}/src")
target_compile_definitions(vdm_mt32emu PRIVATE MT32EMU_WITH_INTERNAL_RESAMPLER)
set_target_properties(vdm_mt32emu PROPERTIES CXX_STANDARD 17)