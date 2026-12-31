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
# Builds DOS64's two images into <build>/images, each of which starts DOS64 live and installs it with SETUP (D300):
#   dos64-usb.img  for a USB stick: an exFAT disk with a small EFI System partition for the loader
#   dos64-dvd.iso  for a DVD: ISO9660 with an El Torito EFI boot image
# Both hold every package installed, with its records, the packages in \PACKAGES as SETUP's repository, and a CONFIG.SYS
# whose menu starts the live system or SETUP. They are made by the host tool mkimage (see Dos64HostTools.cmake) from a
# tree that `mkpkg install` fills from the build's packages (Dos64Packages), which are made from the files staged in
# <build>/stage first. Add files to the packages with dos64_stage_file().

include_guard(GLOBAL)

include(Dos64HostTools)

set(DOS64_STAGE_DIR "${CMAKE_BINARY_DIR}/stage")
set(DOS64_SYMBOLS_DIR "${CMAKE_BINARY_DIR}/symbols")
set(DOS64_IMAGES_DIR "${CMAKE_BINARY_DIR}/images")

set_property(GLOBAL PROPERTY DOS64_STAGED_FILES "")
set_property(GLOBAL PROPERTY DOS64_STAGE_TARGETS "")

# Copies the output of <target>, or a source file, into the staging directory as <destination>, a path relative to
# the root of the images.
#
#   dos64_stage_file(TARGET <target> | FILE <path>  DESTINATION <path>  [DEPENDS <targets>...])
#
# DEPENDS names targets that make a FILE, such as external projects.
#
# Programs, DLLs and drivers are staged without their debugging information (D379): `mkpkg split` gives the staged
# file to llvm-objcopy, which strips it, and puts its NAME.DBG in the symbol tree, <build>/symbols, which is
# \DOS64\SYMBOLS of the debug packages and of no other. Any file that is not a PE32+ image with DWARF is copied.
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
    get_filename_component(name "${ARG_DESTINATION}" NAME)
    get_filename_component(extension "${ARG_DESTINATION}" LAST_EXT)
    string(TOUPPER "${extension}" extension)

    if(extension MATCHES "^\\.(EXE|DLL|SYS|COM|OVL|EFI|IFS|MFS|APP|ACC)$")
        get_filename_component(directory "${staged}" DIRECTORY)
        add_custom_command(OUTPUT "${staged}"
            COMMAND "${CMAKE_COMMAND}" -E make_directory "${directory}"
            COMMAND "${DOS64_MKPKG}" split --objcopy "${CMAKE_OBJCOPY}" --input "${source}" --output "${staged}"
                    --symbols "${DOS64_SYMBOLS_DIR}" --name "${name}"
            DEPENDS ${depends} "${DOS64_MKPKG}"
            COMMENT "Staging ${ARG_DESTINATION}"
            VERBATIM)
    else()
        add_custom_command(OUTPUT "${staged}"
            COMMAND "${CMAKE_COMMAND}" -E copy "${source}" "${staged}"
            DEPENDS ${depends}
            COMMENT "Staging ${ARG_DESTINATION}"
            VERBATIM)
    endif()

    # Outputs of custom commands are only visible in their own directory, so each staged file gets a target.
    string(MAKE_C_IDENTIFIER "stage_${ARG_DESTINATION}" stage_target)
    add_custom_target(${stage_target} DEPENDS "${staged}")

    set_property(GLOBAL APPEND PROPERTY DOS64_STAGED_FILES "${staged}")
    set_property(GLOBAL APPEND PROPERTY DOS64_STAGE_TARGETS ${stage_target})
endfunction()

# Adds a tree of files that <target> stages itself, touching <stamp> whenever it changes something, as the SDK's \DEV
# is staged.
#
#   dos64_stage_tree(TARGET <target> STAMP <file>)
function(dos64_stage_tree)
    cmake_parse_arguments(PARSE_ARGV 0 ARG "" "TARGET;STAMP" "")

    set_property(GLOBAL APPEND PROPERTY DOS64_STAGED_FILES "${ARG_STAMP}")
    set_property(GLOBAL APPEND PROPERTY DOS64_STAGE_TARGETS ${ARG_TARGET})
endfunction()

# Adds the images target, which makes the two images from the packages of <stamp>'s build. Called by
# dos64_add_packages_target(). The images are as large as their files need, with room left for the user's.
function(dos64_add_images_target stamp)
    set(usb "${DOS64_IMAGES_DIR}/dos64-usb.img")
    set(dvd "${DOS64_IMAGES_DIR}/dos64-dvd.iso")
    set(live_root "${CMAKE_BINARY_DIR}/stage-live")
    set(repository "${CMAKE_BINARY_DIR}/stage-repository")
    set(media "${PROJECT_SOURCE_DIR}/apps/setup/media")

    add_custom_command(OUTPUT "${usb}" "${dvd}"
        COMMAND "${CMAKE_COMMAND}" -E make_directory "${DOS64_IMAGES_DIR}"
        COMMAND "${CMAKE_COMMAND}" -E rm -rf "${live_root}" "${repository}"
        # Every package installed, with its records, as PKG installs them on a drive.
        COMMAND "${DOS64_MKPKG}" install --repository "${DOS64_PACKAGES_DIR}" --root "${live_root}"
        COMMAND "${CMAKE_COMMAND}" "-DFROM=${DOS64_PACKAGES_DIR}" "-DTO=${repository}"
                -P "${PROJECT_SOURCE_DIR}/cmake/CopyRepository.cmake"
        COMMAND "${DOS64_MKIMAGE}" disk --output "${usb}" --root "${live_root}" --fs exfat --label DOS64
                --add "PACKAGES=${repository}" --add "CONFIG.SYS=${media}/USB-CONFIG.SYS"
                --add "AUTOEXEC.BAT=${media}/AUTOEXEC.BAT"
        COMMAND "${DOS64_MKIMAGE}" iso --output "${dvd}" --root "${live_root}" --label DOS64
                --add "PACKAGES=${repository}" --add "CONFIG.SYS=${media}/DVD-CONFIG.SYS"
                --add "AUTOEXEC.BAT=${media}/AUTOEXEC.BAT"
        DEPENDS dos64_host_tools "${stamp}" "${media}/USB-CONFIG.SYS" "${media}/DVD-CONFIG.SYS"
                "${media}/AUTOEXEC.BAT"
        COMMENT "Building the USB and DVD images"
        VERBATIM)

    add_custom_target(images ALL DEPENDS "${usb}" "${dvd}")
endfunction()