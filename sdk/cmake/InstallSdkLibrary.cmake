# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#
# This file is part of DOS64.
# Copyright (c) 2026 Natalia Portillo.
#
# Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
# <https://llvm.org/LICENSE.txt> for the license and its exceptions.
#
# Script mode (cmake -P): puts an optional library of the SDK (D533), installed in a directory of its own, in the
# sysroot, and lists the files it has in \DEV, which its package holds.
#
#   -DNAME=<name>        the library's package, as LIBBZ2
#   -DROOT=<dir>         where the library's own build installed it, and nothing else
#   -DSYSROOT=<dir>      the SDK's sysroot
#   -DLISTS=<dir>        where the lists are: NAME.LST gets a path of \DEV a line, as mkpkg reads them
#   -DDEBUG=<dir>        where its debug package's files go: DEV/LIB/DEBUG in it gets its archives as they were built
#   -DOBJCOPY=<file>     llvm-objcopy, which takes the debugging information from the archives of the sysroot
#   -DSTAMP=<file>       touched when anything of the library changed, for what links it to depend on
#   -DLICENSES=<files>   its license texts, for sysroot/share/licenses; its package takes them from its definition
#   -DDOCS=<files>       its documentation, files and directories, which go in \DEV\DOCS\NAME (D561)
#
# Only what changed is copied, and what the library no longer has is removed. The library's programs, which it installs
# in bin, go in \DEV\BIN in upper case, as the rest of it, and without their debugging information. It fails when the
# library installs something outside include, lib and the programs of bin, or a file that the SDK or another library
# has, whatever its case, as DOS64's file systems ignore it.

cmake_minimum_required(VERSION 3.20)

foreach(variable NAME ROOT SYSROOT LISTS DEBUG OBJCOPY STAMP LICENSES)
    if(NOT ${variable})
        message(FATAL_ERROR "InstallSdkLibrary.cmake needs -D${variable}=")
    endif()
endforeach()

include("${CMAKE_CURRENT_LIST_DIR}/SdkLibraryLists.cmake")

file(MAKE_DIRECTORY "${LISTS}")
file(LOCK "${LISTS}" DIRECTORY)

set(list_file "${LISTS}/${NAME}.LST")
sdk_library_files("${list_file}" had)

execute_process(COMMAND "${CMAKE_COMMAND}" "-DDIRECTORY=${ROOT}/lib/pkgconfig" "-DPREFIX=${ROOT}"
                        -P "${CMAKE_CURRENT_LIST_DIR}/RelocatePkgConfig.cmake"
                COMMAND_ERROR_IS_FATAL ANY)

string(REPLACE "|" ";" docs "${DOCS}")

foreach(doc IN LISTS docs)
    if(NOT EXISTS "${doc}")
        message(FATAL_ERROR "${NAME}'s documentation ${doc} is not there")
    endif()

    file(COPY "${doc}" DESTINATION "${ROOT}/share/docs/${NAME}")
endforeach()

file(GLOB programs RELATIVE "${ROOT}/bin" "${ROOT}/bin/*")

foreach(program IN LISTS programs)
    if(NOT program MATCHES "\\.[Ee][Xx][Ee]$")
        message(FATAL_ERROR "${NAME} installs bin/${program}: a library of the SDK has only programs in bin")
    endif()

    string(TOUPPER "${program}" upper)

    if(NOT program STREQUAL upper)
        file(RENAME "${ROOT}/bin/${program}" "${ROOT}/bin/${upper}")
    endif()

    execute_process(COMMAND "${OBJCOPY}" --strip-debug "${ROOT}/bin/${upper}" COMMAND_ERROR_IS_FATAL ANY)
endforeach()

file(GLOB_RECURSE has LIST_DIRECTORIES false RELATIVE "${ROOT}" "${ROOT}/*")
list(SORT has)

if(NOT has)
    message(FATAL_ERROR "${NAME} installed nothing in ${ROOT}")
endif()

# What the sysroot has that is not this library's.
file(GLOB_RECURSE others LIST_DIRECTORIES false RELATIVE "${SYSROOT}"
     "${SYSROOT}/include/*" "${SYSROOT}/lib/*" "${SYSROOT}/bin/*"
     "${SYSROOT}/share/docs/*")

if(had)
    list(REMOVE_ITEM others ${had})
endif()

list(TRANSFORM others TOLOWER)

foreach(file IN LISTS has)
    if(NOT file MATCHES "^(include|lib|bin|share/docs)/")
        message(FATAL_ERROR "${NAME} installs ${file}: a library of the SDK has only include, lib, bin and docs")
    endif()

    string(TOLOWER "${file}" lower)

    if(lower IN_LIST others)
        message(FATAL_ERROR "${NAME} installs ${file}, which the SDK or another of its libraries has")
    endif()

    if(file MATCHES "^lib/.*\\.(cmake|pc)$")
        file(READ "${ROOT}/${file}" text)
        string(FIND "${text}" "${ROOT}" where)

        if(NOT where EQUAL -1)
            message(FATAL_ERROR "${NAME}'s ${file} names ${ROOT}, which is not where the SDK is used")
        endif()
    endif()
endforeach()

set(changed FALSE)

# The archives with their debugging information are the debug package's; the sysroot's and \DEV's have the same code
# without it.
set(debug_directory "${DEBUG}/DEV/LIB/DEBUG")
set(debug_has "")

foreach(file IN LISTS has)
    if(NOT file MATCHES "^lib/(.*\\.a)$")
        continue()
    endif()

    set(archive "${CMAKE_MATCH_1}")
    set(debug_archive "${debug_directory}/${archive}")
    list(APPEND debug_has "${archive}")
    get_filename_component(directory "${debug_archive}" DIRECTORY)
    file(MAKE_DIRECTORY "${directory}")
    file(COPY_FILE "${ROOT}/${file}" "${debug_archive}" RESULT failed ONLY_IF_DIFFERENT)

    if(failed)
        message(FATAL_ERROR "${debug_archive}: ${failed}")
    endif()

    execute_process(COMMAND "${OBJCOPY}" --strip-debug "${ROOT}/${file}" COMMAND_ERROR_IS_FATAL ANY)

    if("${debug_archive}" IS_NEWER_THAN "${STAMP}")
        set(changed TRUE)
    endif()
endforeach()

file(GLOB_RECURSE debug_had LIST_DIRECTORIES false RELATIVE "${debug_directory}" "${debug_directory}/*.a")

foreach(archive IN LISTS debug_had)
    if(NOT archive IN_LIST debug_has)
        file(REMOVE "${debug_directory}/${archive}")
        set(changed TRUE)
    endif()
endforeach()

foreach(file IN LISTS had)
    if(NOT file IN_LIST has)
        file(REMOVE "${SYSROOT}/${file}")
        set(changed TRUE)
    endif()
endforeach()

# The list is written before the files are copied, so that a copy cut short is known as the library's next time.
sdk_library_write_list("${list_file}" "${has}")

foreach(file IN LISTS has)
    set(from "${ROOT}/${file}")
    set(to "${SYSROOT}/${file}")
    set(from_hash "")
    set(to_hash "")

    if(EXISTS "${to}")
        file(SHA256 "${from}" from_hash)
        file(SHA256 "${to}" to_hash)
    endif()

    if(NOT EXISTS "${to}" OR NOT from_hash STREQUAL to_hash)
        get_filename_component(directory "${to}" DIRECTORY)
        file(MAKE_DIRECTORY "${directory}")
        file(COPY_FILE "${from}" "${to}")
        file(TOUCH_NOCREATE "${to}")
        set(changed TRUE)
    endif()
endforeach()

string(TOLOWER "${NAME}" directory)

file(MAKE_DIRECTORY "${SYSROOT}/share/licenses/${directory}")

# One of the same name as another is that of a library bundled in this one, and takes its directory's name first.
set(named "")

foreach(license IN LISTS LICENSES)
    get_filename_component(file "${license}" NAME)

    if(file IN_LIST named)
        get_filename_component(bundled "${license}" DIRECTORY)
        get_filename_component(bundled "${bundled}" NAME)
        set(file "${bundled}-${file}")
    endif()

    list(APPEND named "${file}")
    file(COPY_FILE "${license}" "${SYSROOT}/share/licenses/${directory}/${file}" ONLY_IF_DIFFERENT)
endforeach()

if(changed OR NOT EXISTS "${STAMP}")
    file(TOUCH "${STAMP}")
endif()