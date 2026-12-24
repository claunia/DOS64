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
#
# Unit tests for UDF.IFS's reader (drivers/fs/udf), built for the host: libudfread's files from third_party, with
# DOS64's patches applied to a copy of them as the driver's build applies them, and the reader, which read the images
# make-udf-images.sh made with mkudffs, kept compressed in images/.

set(udf "${PROJECT_SOURCE_DIR}/drivers/fs/udf")

set(SOURCE "${PROJECT_SOURCE_DIR}/third_party/libudfread")
set(DIRECTORIES src)
set(PATCHES "${udf}/patches")
set(DESTINATION "${CMAKE_CURRENT_BINARY_DIR}/libudfread")
include("${PROJECT_SOURCE_DIR}/cmake/PrepareImportedSource.cmake")
file(GLOB udf_patches CONFIGURE_DEPENDS "${PATCHES}/*.patch")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${udf_patches} "${SOURCE}/UPSTREAM.md")

find_program(DOS64_PYTHON NAMES python3 REQUIRED)
file(GLOB udf_images CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/images/*.img.xz")
set(udf_outputs "")

foreach(compressed IN LISTS udf_images)
    get_filename_component(name "${compressed}" NAME_WLE)
    set(output "${CMAKE_CURRENT_BINARY_DIR}/images/${name}")
    add_custom_command(OUTPUT "${output}"
        COMMAND "${CMAKE_COMMAND}" -E make_directory "${CMAKE_CURRENT_BINARY_DIR}/images"
        COMMAND "${DOS64_PYTHON}" -I -c
                "import lzma, sys; open(sys.argv[2], 'wb').write(lzma.open(sys.argv[1]).read())"
                "${compressed}" "${output}"
        DEPENDS "${compressed}"
        COMMENT "Decompressing the UDF test image ${name}"
        VERBATIM)
    list(APPEND udf_outputs "${output}")
endforeach()
add_custom_target(udf_test_images DEPENDS ${udf_outputs})

dos64_add_unit_test(udf_tests
    SOURCES udf_tests.cpp udfenv_host.c "${udf}/udf.c" "${DESTINATION}/src/ecma167.c"
            "${DESTINATION}/src/udf_volume.c" "${DESTINATION}/src/udf_fs.c")
target_include_directories(udf_tests PRIVATE "${udf}" "${DESTINATION}/src")
target_compile_definitions(udf_tests PRIVATE DOS64_UDF_IMAGES="${CMAKE_CURRENT_BINARY_DIR}/images")
add_dependencies(udf_tests udf_test_images)