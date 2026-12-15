# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#
# This file is part of DOS64.
# Copyright (c) 2026 Natalia Portillo.
#
# Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
# <https://llvm.org/LICENSE.txt> for the license and its exceptions.
#
# Script mode (cmake -P): makes the LLVM source tree the SDK's runtimes are built from.
#
# The tree at DESTINATION links every top-level directory of the llvm-project submodule (SOURCE) except libc, which is a
# copy: the pristine one first, then DOS64's patches (PATCHES, a list of unified diffs) and its overlay of new files
# (OVERLAY). Files are only written when their contents change, so that rebuilds stay incremental.

cmake_minimum_required(VERSION 3.25)

foreach(variable SOURCE DESTINATION OVERLAY PATCHES)
    if(NOT DEFINED ${variable})
        message(FATAL_ERROR "PrepareLlvmSource.cmake needs ${variable}")
    endif()
endforeach()

find_program(PATCH_PROGRAM patch REQUIRED)

file(MAKE_DIRECTORY "${DESTINATION}")

# Everything but libc is used as it is.
file(GLOB entries RELATIVE "${SOURCE}" "${SOURCE}/*")

foreach(entry IN LISTS entries)
    if(entry STREQUAL "libc" OR IS_SYMLINK "${DESTINATION}/${entry}")
        continue()
    endif()

    # ExternalProject makes its source directory, empty, before this script runs.
    file(REMOVE_RECURSE "${DESTINATION}/${entry}")
    file(CREATE_LINK "${SOURCE}/${entry}" "${DESTINATION}/${entry}" SYMBOLIC)
endforeach()

# The pristine libc, once for each LLVM commit.
execute_process(COMMAND git -C "${SOURCE}" rev-parse HEAD OUTPUT_VARIABLE commit OUTPUT_STRIP_TRAILING_WHITESPACE)

set(stamp "${DESTINATION}/libc/.dos64-pristine")
set(have "")

if(EXISTS "${stamp}")
    file(READ "${stamp}" have)
endif()

if(NOT have STREQUAL commit)
    file(REMOVE_RECURSE "${DESTINATION}/libc")
    file(COPY "${SOURCE}/libc" DESTINATION "${DESTINATION}")
    file(WRITE "${stamp}" "${commit}")
endif()

# Patched files are made in a staging directory from the pristine ones, then copied over when they differ.
set(staging "${DESTINATION}/.dos64-staging")
file(REMOVE_RECURSE "${staging}")
file(MAKE_DIRECTORY "${staging}")

foreach(patch IN LISTS PATCHES)
    file(STRINGS "${patch}" targets REGEX "^\\+\\+\\+ b/")

    foreach(target IN LISTS targets)
        string(REGEX REPLACE "^\\+\\+\\+ b/([^\t]*).*$" "\\1" target "${target}")

        if(NOT EXISTS "${staging}/${target}" AND EXISTS "${SOURCE}/libc/${target}")
            get_filename_component(directory "${staging}/${target}" DIRECTORY)
            file(COPY "${SOURCE}/libc/${target}" DESTINATION "${directory}")
        endif()

        list(APPEND patched "${target}")
    endforeach()

    execute_process(COMMAND "${PATCH_PROGRAM}" -s -p1 -d "${staging}" -i "${patch}" RESULT_VARIABLE result)

    if(NOT result EQUAL 0)
        message(FATAL_ERROR "${patch} does not apply to LLVM ${commit}")
    endif()
endforeach()

file(GLOB_RECURSE overlay RELATIVE "${OVERLAY}" "${OVERLAY}/*")

# DOS64's files end without a newline, as its style has it; LLVM's warns about that, so they get one here.
foreach(file IN LISTS overlay)
    file(READ "${OVERLAY}/${file}" contents)

    if(NOT contents MATCHES "\n$")
        string(APPEND contents "\n")
    endif()

    file(WRITE "${staging}/${file}" "${contents}")
    list(APPEND patched "${file}")
endforeach()

if(patched)
    list(REMOVE_DUPLICATES patched)
endif()

foreach(file IN LISTS patched)
    get_filename_component(directory "${DESTINATION}/libc/${file}" DIRECTORY)
    file(MAKE_DIRECTORY "${directory}")
    file(COPY_FILE "${staging}/${file}" "${DESTINATION}/libc/${file}" ONLY_IF_DIFFERENT)
endforeach()

# Files patched or added last time but not now go back to what LLVM has, or away.
set(list_file "${DESTINATION}/libc/.dos64-files")
set(before "")

if(EXISTS "${list_file}")
    file(STRINGS "${list_file}" before)
endif()

foreach(file IN LISTS before)
    if(NOT file IN_LIST patched)
        if(EXISTS "${SOURCE}/libc/${file}")
            file(COPY_FILE "${SOURCE}/libc/${file}" "${DESTINATION}/libc/${file}" ONLY_IF_DIFFERENT)
        else()
            file(REMOVE "${DESTINATION}/libc/${file}")
        endif()
    endif()
endforeach()

list(JOIN patched "\n" listed)
file(WRITE "${list_file}" "${listed}")

file(REMOVE_RECURSE "${staging}")