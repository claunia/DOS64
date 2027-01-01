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
# Builds opusfile's library, libopusfile, which upstream builds with autotools alone, with a CMake package and a
# pkg-config file. Its other library, libopusurl, which reads over HTTP and HTTPS, is not built.

cmake_minimum_required(VERSION 3.25)
project(dos64_opusfile VERSION 0.12 LANGUAGES C)

include(GNUInstallDirs)

find_package(Ogg CONFIG REQUIRED)
find_package(Opus CONFIG REQUIRED)

add_library(opusfile STATIC "${OPUSFILE_SOURCE}/src/info.c" "${OPUSFILE_SOURCE}/src/internal.c"
            "${OPUSFILE_SOURCE}/src/opusfile.c" "${OPUSFILE_SOURCE}/src/stream.c")
target_compile_definitions(opusfile PRIVATE OP_HAVE_LRINTF)
target_compile_options(opusfile PRIVATE -w)
# opusfile.h includes opus_multistream.h, which is in include/opus.
target_include_directories(opusfile PUBLIC "$<BUILD_INTERFACE:${OPUSFILE_SOURCE}/include>"
                           "$<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}/opus>")
target_link_libraries(opusfile PUBLIC Ogg::ogg Opus::opus m)
set_target_properties(opusfile PROPERTIES C_STANDARD 99)

install(TARGETS opusfile EXPORT OpusFileTargets ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR})
install(FILES "${OPUSFILE_SOURCE}/include/opusfile.h" DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}/opus)
install(EXPORT OpusFileTargets NAMESPACE OpusFile:: DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/OpusFile)
install(FILES "${CMAKE_CURRENT_SOURCE_DIR}/OpusFileConfig.cmake"
        DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/OpusFile)

set(prefix "${CMAKE_INSTALL_PREFIX}")
set(exec_prefix "\${prefix}")
set(libdir "\${prefix}/${CMAKE_INSTALL_LIBDIR}")
set(includedir "\${prefix}/${CMAKE_INSTALL_INCLUDEDIR}")
set(PACKAGE_VERSION "${PROJECT_VERSION}")
set(lrintf_lib -lm)
configure_file("${OPUSFILE_SOURCE}/opusfile.pc.in" opusfile.pc @ONLY)
install(FILES "${CMAKE_CURRENT_BINARY_DIR}/opusfile.pc" DESTINATION ${CMAKE_INSTALL_LIBDIR}/pkgconfig)