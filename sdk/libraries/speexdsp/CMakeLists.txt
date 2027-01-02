# SPDX-License-Identifier: GPL-3.0-or-later
#
# This file is part of DOS64.
# Copyright (c) 2027 Natalia Portillo.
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
# Builds SpeexDSP, which upstream builds with autotools alone, in floating point with its SSE code, as upstream's
# configuration does on x86-64, with a CMake package and a pkg-config file. Its test programs are not installed by
# upstream, and are not built.

cmake_minimum_required(VERSION 3.25)
project(dos64_speexdsp VERSION 1.2.1 LANGUAGES C)

include(GNUInstallDirs)

set(sources preprocess jitter mdf fftwrap filterbank resample buffer scal smallft)
list(TRANSFORM sources PREPEND "${SPEEXDSP_SOURCE}/libspeexdsp/")
list(TRANSFORM sources APPEND .c)
add_library(speexdsp STATIC ${sources})
target_compile_definitions(speexdsp PRIVATE HAVE_CONFIG_H)
target_compile_options(speexdsp PRIVATE -w)
# config.h and speexdsp_config_types.h, which configure writes.
target_include_directories(speexdsp PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}" "${CMAKE_CURRENT_SOURCE_DIR}/include/speex")
target_include_directories(speexdsp PUBLIC "$<BUILD_INTERFACE:${SPEEXDSP_SOURCE}/include>"
                           "$<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>"
                           "$<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>")
target_link_libraries(speexdsp PUBLIC m)

set(headers speex_buffer speex_echo speex_jitter speex_preprocess speex_resampler speexdsp_types)
list(TRANSFORM headers PREPEND "${SPEEXDSP_SOURCE}/include/speex/")
list(TRANSFORM headers APPEND .h)
install(TARGETS speexdsp EXPORT SpeexDSPTargets ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR})
install(FILES ${headers} "${CMAKE_CURRENT_SOURCE_DIR}/include/speex/speexdsp_config_types.h"
        DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}/speex)
install(EXPORT SpeexDSPTargets NAMESPACE SpeexDSP:: DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/SpeexDSP)
install(FILES "${CMAKE_CURRENT_SOURCE_DIR}/SpeexDSPConfig.cmake" DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/SpeexDSP)

set(prefix "${CMAKE_INSTALL_PREFIX}")
set(exec_prefix "\${prefix}")
set(libdir "\${prefix}/${CMAKE_INSTALL_LIBDIR}")
set(includedir "\${prefix}/${CMAKE_INSTALL_INCLUDEDIR}")
set(PACKAGE_VERSION "${PROJECT_VERSION}")
set(LIBM -lm)
configure_file("${SPEEXDSP_SOURCE}/speexdsp.pc.in" speexdsp.pc @ONLY)
install(FILES "${CMAKE_CURRENT_BINARY_DIR}/speexdsp.pc" DESTINATION ${CMAKE_INSTALL_LIBDIR}/pkgconfig)