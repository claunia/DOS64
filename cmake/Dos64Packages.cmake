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
#
# Each package's debug package, NAME-DBG, of the debug files its images were split from (Dos64Images, D379), goes to
# <build>/packages-debug, a repository of its own with its own INDEX.INI, signed as the other: the debug repository,
# published beside the packages' and never in it.
#
# A definition without [Paths] is of files that only the build knows, as the SDK's optional libraries' (D533): the
# build lists them in NAME.LST, in the directory it gives dos64_package_lists().

include_guard(GLOBAL)

include(Dos64HostTools)
include(Dos64Images)

set(DOS64_PACKAGES_DIR "${CMAKE_BINARY_DIR}/packages")
# The debug packages' repository (D379), beside the packages' and never in it, nor on the images.
set(DOS64_DEBUG_PACKAGES_DIR "${CMAKE_BINARY_DIR}/packages-debug")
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
# packages target is added.
function(dos64_stage_package_keys)
    file(GLOB keys CONFIGURE_DEPENDS "${PROJECT_SOURCE_DIR}/packages/KEYS/*.PEM")

    foreach(key IN LISTS keys)
        get_filename_component(name "${key}" NAME)
        dos64_stage_file(FILE "${key}" DESTINATION DOS64/PKGKEYS/${name})
    endforeach()
endfunction()

# Gives the packages target the directory of the lists NAME.LST, which the build makes, of the files of the packages
# whose definitions have no [Paths]. DEBUG has in NAME, from the drive's root, more files for NAME-DBG than the debug
# files of NAME's images. FILES change when any of it does, and TARGETS make it all. Without it those packages are not
# made.
#
#   dos64_package_lists(DIRECTORY <directory> DEBUG <directory> FILES <file>... TARGETS <target>...)
function(dos64_package_lists)
    cmake_parse_arguments(PARSE_ARGV 0 ARG "" "DIRECTORY;DEBUG" "FILES;TARGETS")
    set_property(GLOBAL PROPERTY DOS64_PACKAGE_DEBUG_FILES "${ARG_DEBUG}")
    set_property(GLOBAL PROPERTY DOS64_PACKAGE_LISTS "${ARG_DIRECTORY}")
    set_property(GLOBAL APPEND PROPERTY DOS64_STAGED_FILES ${ARG_FILES})
    set_property(GLOBAL APPEND PROPERTY DOS64_STAGE_TARGETS ${ARG_TARGETS})
endfunction()

# Adds the packages target. Call once, after every module has staged its files.
function(dos64_add_packages_target)
    get_property(staged GLOBAL PROPERTY DOS64_STAGED_FILES)
    get_property(stage_targets GLOBAL PROPERTY DOS64_STAGE_TARGETS)
    file(GLOB definitions CONFIGURE_DEPENDS "${PROJECT_SOURCE_DIR}/packages/*.INI")

    set(sources "${DOS64_PACKAGES_DIR}/SOURCES.TXT")
    get_property(lists_directory GLOBAL PROPERTY DOS64_PACKAGE_LISTS)
    set(lists "")

    if(lists_directory)
        get_property(debug_files GLOBAL PROPERTY DOS64_PACKAGE_DEBUG_FILES)
        set(lists --lists "${lists_directory}" --debug-files "${debug_files}")
    endif()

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
        COMMAND "${CMAKE_COMMAND}" -E make_directory "${DOS64_DEBUG_PACKAGES_DIR}" "${DOS64_SYMBOLS_DIR}"
        # NAME-DBG beside each NAME, of its images' debug files in the symbol tree, in a repository of their own.
        COMMAND "${DOS64_MKPKG}" build --root "${DOS64_STAGE_DIR}" --definitions "${PROJECT_SOURCE_DIR}/packages"
                --source-root "${PROJECT_SOURCE_DIR}" --version "${PROJECT_VERSION}" --output "${DOS64_PACKAGES_DIR}"
                --sources "${sources}" --url "${DOS64_SOURCE_URL}" --level "${DOS64_PACKAGE_LEVEL}"
                --symbols "${DOS64_SYMBOLS_DIR}" --debug-output "${DOS64_DEBUG_PACKAGES_DIR}"
                ${lists}
        COMMAND "${DOS64_MKPKG}" index --directory "${DOS64_PACKAGES_DIR}" --title "DOS64 ${PROJECT_VERSION}" ${sign}
        COMMAND "${DOS64_MKPKG}" index --directory "${DOS64_DEBUG_PACKAGES_DIR}"
                --title "DOS64 ${PROJECT_VERSION} debugging information" ${sign}
        # What SETUP offers of them, signed as the index is.
        COMMAND "${CMAKE_COMMAND}" -E copy "${choices}" "${DOS64_PACKAGES_DIR}/SETUP.INI"
        ${sign_choices}
        COMMAND "${CMAKE_COMMAND}" -E touch "${stamp}"
        # The files, not the targets that always run, which would make the packages again on every build: mkpkg and
        # the commits are only written when they change.
        DEPENDS "${DOS64_MKPKG}" "${sources}" ${stage_targets} ${staged} ${definitions} "${choices}" ${key_file}
        COMMENT "Making DOS64's packages, their debug packages and their indexes"
        VERBATIM)

    add_custom_target(packages ALL DEPENDS "${stamp}")
    dos64_add_images_target("${stamp}")
endfunction()