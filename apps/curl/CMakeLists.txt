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
# Builds curl 8.24.0's program, CURL.EXE, with the DOS64 SDK, from third_party/curl with the patch the LIBCURL
# package's libcurl takes and its options, by curl's own CMake, which builds the libcurl the program links. Its manual,
# which -M shows and CURL.TXT holds, is made with Perl.

cmake_minimum_required(VERSION 3.25)
project(dos64_curl LANGUAGES C)

get_filename_component(DOS64_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/../.." ABSOLUTE)

set(SOURCE "${DOS64_ROOT}/third_party/curl")
set(DIRECTORIES CMake include lib src docs scripts CMakeLists.txt COPYING README.md CHANGES.md RELEASE-NOTES
                curl-config.in libcurl.pc.in)
set(PATCHES "${DOS64_ROOT}/sdk/libraries/libcurl/patches")
set(DESTINATION "${CMAKE_CURRENT_BINARY_DIR}/source")
include("${DOS64_ROOT}/cmake/PrepareImportedSource.cmake")
file(GLOB curl_patches CONFIGURE_DEPENDS "${PATCHES}/*.patch")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${curl_patches})

set(CMAKE_POLICY_DEFAULT_CMP0077 NEW)
include("${DOS64_ROOT}/sdk/libraries/libcurl/Options.cmake")
set(BUILD_CURL_EXE ON CACHE BOOL "")
set(ENABLE_CURL_MANUAL ON CACHE BOOL "")
add_subdirectory("${DESTINATION}" curl)

set_target_properties(curl PROPERTIES OUTPUT_NAME CURL SUFFIX ".EXE" RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")

# The manual that -M shows, beside the program, for the package to install.
add_custom_target(manual ALL
    COMMAND "${CMAKE_COMMAND}" -E copy_if_different "${CMAKE_CURRENT_BINARY_DIR}/curl/docs/cmdline-opts/curl.txt"
            "${CMAKE_BINARY_DIR}/CURL.TXT"
    VERBATIM)
add_dependencies(manual curl)