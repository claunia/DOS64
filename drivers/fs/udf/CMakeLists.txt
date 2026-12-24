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
# UDF.IFS, UDF volumes read-only as an installable file system (D392, D396): udfifs.c on the reader, udf.c, and
# libudfread's volume and file structure layers from third_party, a copy of them with DOS64's patches applied, all
# built freestanding, without SIMD, as drivers are. They need only memcpy, memset and memcmp, which the kernel exports
# to drivers, and the udf_env_* functions, which udfifs.c gives from the kernel's heap.

cmake_minimum_required(VERSION 3.25)
project(udf LANGUAGES C)

get_filename_component(DOS64_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/../../.." ABSOLUTE)

set(SOURCE "${DOS64_ROOT}/third_party/libudfread")
set(DIRECTORIES src)
set(PATCHES "${CMAKE_CURRENT_SOURCE_DIR}/patches")
set(DESTINATION "${CMAKE_CURRENT_BINARY_DIR}/libudfread")
include("${DOS64_ROOT}/cmake/PrepareImportedSource.cmake")
file(GLOB udf_patches CONFIGURE_DEPENDS "${PATCHES}/*.patch")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${udf_patches} "${SOURCE}/UPSTREAM.md")

set(libudfread "${DESTINATION}/src/ecma167.c" "${DESTINATION}/src/udf_volume.c" "${DESTINATION}/src/udf_fs.c")

add_library(udf MODULE udfifs.c udf.c ${libudfread})
target_include_directories(udf PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}" "${DESTINATION}/src")
target_compile_options(udf PRIVATE -Wall -Wextra -ffreestanding -mgeneral-regs-only -mno-stack-arg-probe)
set_source_files_properties(${libudfread} PROPERTIES COMPILE_OPTIONS "-Wno-unused-parameter")
set_target_properties(udf PROPERTIES OUTPUT_NAME UDF C_STANDARD 17)
dos64_fsd(udf)