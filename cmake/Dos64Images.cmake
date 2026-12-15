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
# Builds the bootable images of a target build into <build>/images:
#   dos64.img         MBR hard disk with one EFI System partition (FAT16)
#   dos64-floppy.img  1.44 MB FAT12 floppy
#   dos64.iso         ISO9660 CD with an El Torito EFI boot image
#
# The host tool mkimage is built from this same source tree as a separate host-mode project in <build>/host-tools.
# Files are staged in <build>/stage first. Add files to the images with dos64_stage_file().

include_guard(GLOBAL)

include(ExternalProject)

set(DOS64_HOST_TOOLS_DIR "${CMAKE_BINARY_DIR}/host-tools")
set(DOS64_MKIMAGE "${DOS64_HOST_TOOLS_DIR}/tools/mkimage/mkimage")
set(DOS64_STAGE_DIR "${CMAKE_BINARY_DIR}/stage")
set(DOS64_IMAGES_DIR "${CMAKE_BINARY_DIR}/images")

ExternalProject_Add(dos64_host_tools
    SOURCE_DIR "${PROJECT_SOURCE_DIR}"
    BINARY_DIR "${DOS64_HOST_TOOLS_DIR}"
    CMAKE_ARGS -G Ninja -DDOS64_HOST=ON -DDOS64_BUILD_TESTS=OFF -DCMAKE_BUILD_TYPE=Release
    BUILD_COMMAND "${CMAKE_COMMAND}" --build "${DOS64_HOST_TOOLS_DIR}" --target mkimage
    INSTALL_COMMAND ""
    BUILD_ALWAYS ON
    BUILD_BYPRODUCTS "${DOS64_MKIMAGE}")

set_property(GLOBAL PROPERTY DOS64_STAGED_FILES "")
set_property(GLOBAL PROPERTY DOS64_STAGE_TARGETS "")

# Copies the output of <target>, or a source file, into the staging directory as <destination>, a path relative to
# the root of the images.
#
#   dos64_stage_file(TARGET <target> | FILE <path>  DESTINATION <path>)
function(dos64_stage_file)
    cmake_parse_arguments(PARSE_ARGV 0 ARG "" "TARGET;FILE;DESTINATION" "")

    if(ARG_TARGET)
        set(source "$<TARGET_FILE:${ARG_TARGET}>")
        set(depends ${ARG_TARGET})
    else()
        set(source "${ARG_FILE}")
        set(depends "${ARG_FILE}")
    endif()

    set(staged "${DOS64_STAGE_DIR}/${ARG_DESTINATION}")

    add_custom_command(OUTPUT "${staged}"
        COMMAND "${CMAKE_COMMAND}" -E copy "${source}" "${staged}"
        DEPENDS ${depends}
        COMMENT "Staging ${ARG_DESTINATION}"
        VERBATIM)

    # Outputs of custom commands are only visible in their own directory, so each staged file gets a target.
    string(MAKE_C_IDENTIFIER "stage_${ARG_DESTINATION}" stage_target)
    add_custom_target(${stage_target} DEPENDS "${staged}")

    set_property(GLOBAL APPEND PROPERTY DOS64_STAGED_FILES "${staged}")
    set_property(GLOBAL APPEND PROPERTY DOS64_STAGE_TARGETS ${stage_target})
endfunction()

# Adds the images target. Call once, after every module has staged its files.
function(dos64_add_images_target)
    get_property(staged GLOBAL PROPERTY DOS64_STAGED_FILES)
    get_property(stage_targets GLOBAL PROPERTY DOS64_STAGE_TARGETS)

    set(disk "${DOS64_IMAGES_DIR}/dos64.img")
    set(floppy "${DOS64_IMAGES_DIR}/dos64-floppy.img")
    set(iso "${DOS64_IMAGES_DIR}/dos64.iso")

    add_custom_command(OUTPUT "${disk}" "${floppy}" "${iso}"
        COMMAND "${CMAKE_COMMAND}" -E make_directory "${DOS64_IMAGES_DIR}"
        COMMAND "${DOS64_MKIMAGE}" disk --output "${disk}" --root "${DOS64_STAGE_DIR}" --size 64 --fat 16
        COMMAND "${DOS64_MKIMAGE}" floppy --output "${floppy}" --root "${DOS64_STAGE_DIR}"
        COMMAND "${DOS64_MKIMAGE}" iso --output "${iso}" --root "${DOS64_STAGE_DIR}" --label DOS64
        DEPENDS dos64_host_tools ${stage_targets} ${staged}
        COMMENT "Building disk, floppy and CD images"
        VERBATIM)

    add_custom_target(images ALL DEPENDS "${disk}" "${floppy}" "${iso}")
endfunction()