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
# (MIT) for the mixer's filters and speexdsp's resampler (BSD-3-Clause), the only part of speexdsp DOSBox uses.
#
# Included by a project built with the SDK's toolchain file, after setting DOS64_ROOT to the repository's root. It
# defines the targets vdm_iir and vdm_speexdsp.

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