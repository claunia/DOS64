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
#   dos64-exfat.img   MBR hard disk with a small EFI System partition for the loader and an exFAT partition
#
# The images are made by the host tool mkimage (see Dos64HostTools.cmake). Files are staged in <build>/stage first.
# Add files to the images with dos64_stage_file().

include_guard(GLOBAL)

include(Dos64HostTools)

set(DOS64_STAGE_DIR "${CMAKE_BINARY_DIR}/stage")
set(DOS64_IMAGES_DIR "${CMAKE_BINARY_DIR}/images")

set_property(GLOBAL PROPERTY DOS64_STAGED_FILES "")
set_property(GLOBAL PROPERTY DOS64_STAGE_TARGETS "")

# Copies the output of <target>, or a source file, into the staging directory as <destination>, a path relative to
# the root of the images.
#
#   dos64_stage_file(TARGET <target> | FILE <path>  DESTINATION <path>  [DEPENDS <targets>...])
#
# DEPENDS names targets that make a FILE, such as external projects.
function(dos64_stage_file)
    cmake_parse_arguments(PARSE_ARGV 0 ARG "" "TARGET;FILE;DESTINATION" "DEPENDS")

    if(ARG_TARGET)
        set(source "$<TARGET_FILE:${ARG_TARGET}>")
        set(depends ${ARG_TARGET})
    else()
        set(source "${ARG_FILE}")
        set(depends "${ARG_FILE}" ${ARG_DEPENDS})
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

# Adds a tree of files that <target> stages itself, touching <stamp> whenever it changes something, as the SDK's \DEV
# is staged. Give the hard disk images <size> MiB at least, to hold the tree.
#
#   dos64_stage_tree(TARGET <target> STAMP <file> [DISK_SIZE <MiB>])
function(dos64_stage_tree)
    cmake_parse_arguments(PARSE_ARGV 0 ARG "" "TARGET;STAMP;DISK_SIZE" "")

    set_property(GLOBAL APPEND PROPERTY DOS64_STAGED_FILES "${ARG_STAMP}")
    set_property(GLOBAL APPEND PROPERTY DOS64_STAGE_TARGETS ${ARG_TARGET})

    if(ARG_DISK_SIZE)
        dos64_require_disk_size(${ARG_DISK_SIZE})
    endif()
endfunction()

# Gives the hard disk images <size> MiB at least, for files a module stages, such as the VDM's sound font.
#
#   dos64_require_disk_size(<MiB>)
function(dos64_require_disk_size size)
    get_property(current GLOBAL PROPERTY DOS64_DISK_SIZE)

    if(NOT current OR current LESS size)
        set_property(GLOBAL PROPERTY DOS64_DISK_SIZE ${size})
    endif()
endfunction()

# Adds the images target. Call once, after every module has staged its files.
function(dos64_add_images_target)
    get_property(staged GLOBAL PROPERTY DOS64_STAGED_FILES)
    get_property(stage_targets GLOBAL PROPERTY DOS64_STAGE_TARGETS)
    get_property(disk_size GLOBAL PROPERTY DOS64_DISK_SIZE)

    if(NOT disk_size)
        set(disk_size 64)
    endif()

    set(disk "${DOS64_IMAGES_DIR}/dos64.img")
    set(floppy "${DOS64_IMAGES_DIR}/dos64-floppy.img")
    set(iso "${DOS64_IMAGES_DIR}/dos64.iso")
    set(exfat "${DOS64_IMAGES_DIR}/dos64-exfat.img")
    set(floppy_stage "${CMAKE_BINARY_DIR}/stage-floppy")

    add_custom_command(OUTPUT "${disk}" "${floppy}" "${iso}" "${exfat}"
        COMMAND "${CMAKE_COMMAND}" -E make_directory "${DOS64_IMAGES_DIR}"
        COMMAND "${DOS64_MKIMAGE}" disk --output "${disk}" --root "${DOS64_STAGE_DIR}" --size ${disk_size} --fs fat16
        # A floppy holds only what starts the system: the loader and the kernel, without their debugging information,
        # which the other images keep (D063).
        COMMAND "${CMAKE_COMMAND}" -E rm -rf "${floppy_stage}"
        COMMAND "${CMAKE_COMMAND}" -E make_directory "${floppy_stage}/EFI/BOOT"
        COMMAND "${DOS64_LLVM_OBJCOPY}" --strip-debug "${DOS64_STAGE_DIR}/EFI/BOOT/BOOTX64.EFI"
                "${floppy_stage}/EFI/BOOT/BOOTX64.EFI"
        COMMAND "${DOS64_LLVM_OBJCOPY}" --strip-debug "${DOS64_STAGE_DIR}/DOS64.SYS" "${floppy_stage}/DOS64.SYS"
        COMMAND "${DOS64_MKIMAGE}" floppy --output "${floppy}" --root "${floppy_stage}"
        COMMAND "${DOS64_MKIMAGE}" iso --output "${iso}" --root "${DOS64_STAGE_DIR}" --label DOS64
        COMMAND "${DOS64_MKIMAGE}" disk --output "${exfat}" --root "${DOS64_STAGE_DIR}" --size ${disk_size} --fs exfat
        DEPENDS dos64_host_tools ${stage_targets} ${staged}
        COMMENT "Building disk, floppy and CD images"
        VERBATIM)

    add_custom_target(images ALL DEPENDS "${disk}" "${floppy}" "${iso}" "${exfat}")
endfunction()