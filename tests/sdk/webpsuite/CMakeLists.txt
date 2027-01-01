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
# Builds libwebp's dwebp, which its tests of decoding run, with the DOS64 SDK, from a copy of the release with DOS64's
# patch, as the runtime tests stage it.

cmake_minimum_required(VERSION 3.25)
project(webpsuite LANGUAGES C)

get_filename_component(DOS64_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/../../.." ABSOLUTE)

find_package(WebP CONFIG REQUIRED)

set(SOURCE "${DOS64_ROOT}/third_party/libwebp")
set(DIRECTORIES examples imageio src)
set(PATCHES "${CMAKE_CURRENT_SOURCE_DIR}/patches")
set(DESTINATION "${CMAKE_CURRENT_BINARY_DIR}/source")
file(GLOB webp_patches CONFIGURE_DEPENDS "${PATCHES}/*.patch")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${webp_patches})
include("${DOS64_ROOT}/cmake/PrepareImportedSource.cmake")

set(sources examples/dwebp examples/example_util imageio/image_enc imageio/imageio_util imageio/webpdec
    imageio/metadata)
list(TRANSFORM sources PREPEND "${DESTINATION}/")
list(TRANSFORM sources APPEND ".c")

add_executable(dwebp ${sources})
target_include_directories(dwebp PRIVATE "${DESTINATION}")
target_link_libraries(dwebp PRIVATE WebP::webpdemux WebP::webp)
set_target_properties(dwebp PROPERTIES OUTPUT_NAME DWEBP SUFFIX ".EXE" C_STANDARD 17)