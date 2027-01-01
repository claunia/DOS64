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
# Builds libheif's own tests with the DOS64 SDK, as the runtime tests stage them: one program, HEIFSUIT.EXE, and a
# second, HEIFSUI2.EXE, for the files that cannot be in the first, as each is a program of its own upstream. Their data
# is in C:\HEIF.
#
# Left out are those of the JPEG 2000 encoders, which upstream does not build without them either, and region.cc, which
# needs an AV1 encoder and, without one, fails the same in a build for the host.

cmake_minimum_required(VERSION 3.25)
project(heifsuite LANGUAGES CXX)

get_filename_component(DOS64_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/../../.." ABSOLUTE)
set(SOURCE "${DOS64_ROOT}/third_party/libheif")

find_package(libheif CONFIG REQUIRED)

# The tests of upstream's list; those of its programs' helper library are not among them.
file(STRINGS "${SOURCE}/tests/CMakeLists.txt" lines REGEX "^ *add_libheif_test\\(")
set(tests "")
set(second "")

foreach(line IN LISTS lines)
    string(REGEX REPLACE "^ *add_libheif_test\\(([A-Za-z0-9_]+)\\).*" "\\1" name "${line}")
    if(name MATCHES "^(encode_htj2k|encode_jpeg2000|region)$")
        continue()
    endif()

    # The first two have test cases of the names of others', which Catch2 refuses. The third registers a decoder of its
    # own, which decodes nothing, and which would take the place of libde265 in the tests after it.
    if(name MATCHES "^(mini_decode|uncompressed_decode_generic_compression|sequence_no_decoder_output)$")
        list(APPEND second "${SOURCE}/tests/${name}.cc")
    else()
        list(APPEND tests "${SOURCE}/tests/${name}.cc")
    endif()

    # Some define helpers of the same names, as each is a program of its own upstream.
    set_property(SOURCE "${SOURCE}/tests/${name}.cc" APPEND PROPERTY COMPILE_DEFINITIONS
                 "check_image_content=check_image_content_${name}"
                 "check_image_handle_size=check_image_handle_size_${name}")
endforeach()

file(CONFIGURE OUTPUT test-config.cc CONTENT "#include <string>
std::string tests_data_directory = \"C:/HEIF\";
std::string libheifio_tests_data_directory = \"C:/HEIF\";
")

# What both programs have.
add_library(common OBJECT "${SOURCE}/tests/test_utils.cc" "${SOURCE}/tests/catch_amalgamated.cpp"
            "${CMAKE_CURRENT_BINARY_DIR}/test-config.cc")
add_executable(heifsuite ${tests})
add_executable(heifsui2 ${second})

foreach(target IN ITEMS common heifsuite heifsui2)
    # The tests include the library's internal headers.
    target_include_directories(${target} PRIVATE "${SOURCE}/tests" "${SOURCE}/libheif" "${SOURCE}/libheif/api"
                               "${libheif_DIR}/../../../include/libheif")
    # The C library has no sigaltstack(); conversion_operator_contract.cc counts on <bit> coming with another header.
    target_compile_definitions(${target} PRIVATE CATCH_CONFIG_NO_POSIX_SIGNALS HAVE_LIBSHARPYUV=1)
    target_compile_options(${target} PRIVATE -include bit)
    target_link_libraries(${target} PRIVATE heif)
    set_target_properties(${target} PROPERTIES CXX_STANDARD 20)
endforeach()

target_link_libraries(heifsuite PRIVATE common)
target_link_libraries(heifsui2 PRIVATE common)
set_target_properties(heifsuite PROPERTIES OUTPUT_NAME HEIFSUIT SUFFIX ".EXE")
set_target_properties(heifsui2 PROPERTIES OUTPUT_NAME HEIFSUI2 SUFFIX ".EXE")