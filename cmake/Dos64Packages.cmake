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
# DOS64's packages (D213): mkpkg makes NAME.PKG in <build>/packages for each definition in packages/, from the staged
# tree, with each package's license texts and SOURCE.TXT naming DOS64_SOURCE_URL and the commits it is made from, and
# the repository's index, INDEX.INI, signed in INDEX.SIG, and each package in NAME.PKG.SIG, with DOS64_PACKAGE_KEY when
# it is set: by default ~/dos64-packages.pem, when there is one. SETUP.INI, from apps/setup, goes beside them, signed
# in SETUP.INI.SIG: which packages SETUP requires, chooses at first or only offers.

include_guard(GLOBAL)

include(Dos64HostTools)

set(DOS64_PACKAGES_DIR "${CMAKE_BINARY_DIR}/packages")
set(DOS64_SOURCE_URL "https://github.com/claunia/DOS64"
    CACHE STRING "Where DOS64's source is published, which each package's SOURCE.TXT names")
set(DOS64_PACKAGE_LEVEL 9 CACHE STRING "Zstandard's level for the packages, 1 to 22")

# The publisher's key, ~/dos64-packages.pem, signs the packages when it is there; empty signs nothing.
set(default_key "")

if(EXISTS "$ENV{HOME}/dos64-packages.pem")
    set(default_key "$ENV{HOME}/dos64-packages.pem")
endif()

set(DOS64_PACKAGE_KEY "${default_key}"
    CACHE FILEPATH "The private key, ECDSA P-256 in PEM, that signs the packages and their index; empty for none")

# Puts the public keys of packages/KEYS, which PKG trusts to sign repositories, in \DOS64\PKGKEYS. Call before the
# images target is added.
function(dos64_stage_package_keys)
    file(GLOB keys CONFIGURE_DEPENDS "${PROJECT_SOURCE_DIR}/packages/KEYS/*.PEM")

    foreach(key IN LISTS keys)
        get_filename_component(name "${key}" NAME)
        dos64_stage_file(FILE "${key}" DESTINATION DOS64/PKGKEYS/${name})
    endforeach()
endfunction()

# Adds the packages target. Call once, after every module has staged its files.
function(dos64_add_packages_target)
    get_property(staged GLOBAL PROPERTY DOS64_STAGED_FILES)
    get_property(stage_targets GLOBAL PROPERTY DOS64_STAGE_TARGETS)
    file(GLOB definitions CONFIGURE_DEPENDS "${PROJECT_SOURCE_DIR}/packages/*.INI")

    set(sources "${DOS64_PACKAGES_DIR}/SOURCES.TXT")
    set(sign "")
    set(sign_choices "")
    set(key_file "")
    set(choices "${PROJECT_SOURCE_DIR}/apps/setup/SETUP.INI")

    # The index is signed when the build has the key; otherwise it is made unsigned.
    if(DOS64_PACKAGE_KEY)
        set(sign --key "${DOS64_PACKAGE_KEY}")
        set(sign_choices COMMAND "${DOS64_MKPKG}" sign --key "${DOS64_PACKAGE_KEY}" "${DOS64_PACKAGES_DIR}/SETUP.INI")
        set(key_file "${DOS64_PACKAGE_KEY}")
    endif()
    set(stamp "${DOS64_PACKAGES_DIR}/packages.stamp")

    # The commits, looked at on every build, and written only when they change.
    add_custom_target(dos64_source_commits
        COMMAND "${CMAKE_COMMAND}" -E make_directory "${DOS64_PACKAGES_DIR}"
        COMMAND "${CMAKE_COMMAND}" "-DROOT=${PROJECT_SOURCE_DIR}" "-DOUTPUT=${sources}"
                -P "${PROJECT_SOURCE_DIR}/cmake/SourceCommits.cmake"
        BYPRODUCTS "${sources}"
        VERBATIM)

    add_custom_command(OUTPUT "${stamp}"
        COMMAND "${DOS64_MKPKG}" build --root "${DOS64_STAGE_DIR}" --definitions "${PROJECT_SOURCE_DIR}/packages"
                --source-root "${PROJECT_SOURCE_DIR}" --version "${PROJECT_VERSION}" --output "${DOS64_PACKAGES_DIR}"
                --sources "${sources}" --url "${DOS64_SOURCE_URL}" --level "${DOS64_PACKAGE_LEVEL}"
        COMMAND "${DOS64_MKPKG}" index --directory "${DOS64_PACKAGES_DIR}" --title "DOS64 ${PROJECT_VERSION}" ${sign}
        # What SETUP offers of them, signed as the index is.
        COMMAND "${CMAKE_COMMAND}" -E copy "${choices}" "${DOS64_PACKAGES_DIR}/SETUP.INI"
        ${sign_choices}
        COMMAND "${CMAKE_COMMAND}" -E touch "${stamp}"
        # The files, not the targets that always run, which would make the packages again on every build: mkpkg and
        # the commits are only written when they change.
        DEPENDS "${DOS64_MKPKG}" "${sources}" ${stage_targets} ${staged} ${definitions} "${choices}" ${key_file}
        COMMENT "Making DOS64's packages and their index"
        VERBATIM)

    add_custom_target(packages ALL DEPENDS "${stamp}")
    dos64_add_package_images("${stamp}")
endfunction()

# The images that hold the packages of <stamp>'s build:
#   dos64.iso                ISO9660 CD with an El Torito EFI boot image: the staged tree, and the packages in
#                            \PACKAGES as a repository, which SETUP installs from
#   dos64-usb-installer.img  DOS64 alone, installed, with every package in \PACKAGES as a repository, starting SETUP
#   dos64-usb-live.img       every package installed, with its records, to use DOS64 from the stick
function(dos64_add_package_images stamp)
    get_property(disk_size GLOBAL PROPERTY DOS64_DISK_SIZE)

    if(NOT disk_size)
        set(disk_size 64)
    endif()

    set(iso "${DOS64_IMAGES_DIR}/dos64.iso")
    set(installer "${DOS64_IMAGES_DIR}/dos64-usb-installer.img")
    set(live "${DOS64_IMAGES_DIR}/dos64-usb-live.img")
    set(installer_root "${CMAKE_BINARY_DIR}/stage-usb-installer")
    set(live_root "${CMAKE_BINARY_DIR}/stage-usb-live")
    set(autoexec "${CMAKE_BINARY_DIR}/usb-installer-autoexec.bat")

    # The installer starts SETUP when it boots, from AUTOEXEC.BAT.
    file(WRITE "${autoexec}" "@ECHO OFF\r\nSETUP\r\n")

    add_custom_command(OUTPUT "${iso}" "${installer}" "${live}"
        COMMAND "${CMAKE_COMMAND}" -E make_directory "${DOS64_IMAGES_DIR}"
        COMMAND "${CMAKE_COMMAND}" -E rm -rf "${live_root}" "${installer_root}"
        COMMAND "${DOS64_MKPKG}" install --repository "${DOS64_PACKAGES_DIR}" --root "${live_root}"
        COMMAND "${DOS64_MKIMAGE}" disk --output "${live}" --root "${live_root}" --size ${disk_size} --fs fat32
                --label DOS64
        COMMAND "${DOS64_MKPKG}" install --repository "${DOS64_PACKAGES_DIR}" --root "${installer_root}" DOS64
        COMMAND "${CMAKE_COMMAND}" "-DFROM=${DOS64_PACKAGES_DIR}" "-DTO=${installer_root}/PACKAGES"
                -P "${PROJECT_SOURCE_DIR}/cmake/CopyRepository.cmake"
        COMMAND "${CMAKE_COMMAND}" -E copy "${autoexec}" "${installer_root}/AUTOEXEC.BAT"
        COMMAND "${DOS64_MKIMAGE}" disk --output "${installer}" --root "${installer_root}" --size ${disk_size}
                --fs fat32 --label DOS64
        COMMAND "${DOS64_MKIMAGE}" iso --output "${iso}" --root "${DOS64_STAGE_DIR}" --label DOS64
                --add "PACKAGES=${installer_root}/PACKAGES"
        DEPENDS dos64_host_tools "${stamp}" "${autoexec}"
        COMMENT "Building the CD and the USB images, the installer and the live one"
        VERBATIM)

    add_custom_target(package-images ALL DEPENDS "${iso}" "${installer}" "${live}")
endfunction()