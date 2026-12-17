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
# The tree at DESTINATION links every top-level directory of the llvm-project submodule (SOURCE) but the PROJECTS DOS64
# changes, which are copies: the pristine project first, then the unified diffs in <SDK>/<project>/patches and the new
# files of <SDK>/<project>/overlay, which mirrors the project's tree. Files are only written when their contents change,
# so that rebuilds stay incremental.

cmake_minimum_required(VERSION 3.25)

foreach(variable SOURCE DESTINATION SDK PROJECTS)
    if(NOT DEFINED ${variable})
        message(FATAL_ERROR "PrepareLlvmSource.cmake needs ${variable}")
    endif()
endforeach()

find_program(PATCH_PROGRAM patch REQUIRED)

file(MAKE_DIRECTORY "${DESTINATION}")

# Everything DOS64 does not change is used as it is.
file(GLOB entries RELATIVE "${SOURCE}" "${SOURCE}/*")

foreach(entry IN LISTS entries)
    if(entry IN_LIST PROJECTS)
        continue()
    endif()

    # The runtimes build, from which every runtime's sources are reached as runtimes/.., is a copy: through a link,
    # the system would take .. from the pristine tree, and LLVM libc's header generator would read its unpatched
    # header templates there.
    if(entry STREQUAL "runtimes")
        if(IS_SYMLINK "${DESTINATION}/${entry}")
            file(REMOVE "${DESTINATION}/${entry}")
        endif()

        file(COPY "${SOURCE}/${entry}" DESTINATION "${DESTINATION}")
        continue()
    endif()

    if(IS_SYMLINK "${DESTINATION}/${entry}")
        continue()
    endif()

    # ExternalProject makes its source directory, empty, before this script runs.
    file(REMOVE_RECURSE "${DESTINATION}/${entry}")
    file(CREATE_LINK "${SOURCE}/${entry}" "${DESTINATION}/${entry}" SYMBOLIC)
endforeach()

execute_process(COMMAND git -C "${SOURCE}" rev-parse HEAD OUTPUT_VARIABLE commit OUTPUT_STRIP_TRAILING_WHITESPACE)

foreach(project IN LISTS PROJECTS)
    set(pristine "${SOURCE}/${project}")
    set(target "${DESTINATION}/${project}")
    set(overlay "${SDK}/${project}/overlay")
    file(GLOB patches "${SDK}/${project}/patches/*.patch")
    list(SORT patches)

    # A link left from before the project was changed gives way to a copy.
    if(IS_SYMLINK "${target}")
        file(REMOVE "${target}")
    endif()

    # The pristine project, once for each LLVM commit.
    set(stamp "${target}/.dos64-pristine")
    set(have "")

    if(EXISTS "${stamp}")
        file(READ "${stamp}" have)
    endif()

    if(NOT have STREQUAL commit)
        file(REMOVE_RECURSE "${target}")
        file(MAKE_DIRECTORY "${target}")

        # Tests and documentation, which DOS64 neither changes nor builds, are links: LLVM's and clang's are most of
        # their size.
        file(GLOB project_entries RELATIVE "${pristine}" "${pristine}/*")

        foreach(entry IN LISTS project_entries)
            if(entry MATCHES "^(test|unittests|docs|benchmarks)$")
                file(CREATE_LINK "${pristine}/${entry}" "${target}/${entry}" SYMBOLIC)
            else()
                file(COPY "${pristine}/${entry}" DESTINATION "${target}")
            endif()
        endforeach()

        file(WRITE "${stamp}" "${commit}")
    endif()

    # Patched files are made in a staging directory from the pristine ones, then copied over when they differ.
    set(staging "${DESTINATION}/.dos64-staging")
    set(changed "")
    file(REMOVE_RECURSE "${staging}")
    file(MAKE_DIRECTORY "${staging}")

    foreach(patch IN LISTS patches)
        file(STRINGS "${patch}" files REGEX "^\\+\\+\\+ b/")

        foreach(file IN LISTS files)
            string(REGEX REPLACE "^\\+\\+\\+ b/([^\t]*).*$" "\\1" file "${file}")

            if(NOT EXISTS "${staging}/${file}" AND EXISTS "${pristine}/${file}")
                get_filename_component(directory "${staging}/${file}" DIRECTORY)
                file(COPY "${pristine}/${file}" DESTINATION "${directory}")
            endif()

            list(APPEND changed "${file}")
        endforeach()

        execute_process(COMMAND "${PATCH_PROGRAM}" -s -p1 -d "${staging}" -i "${patch}" RESULT_VARIABLE result)

        if(NOT result EQUAL 0)
            message(FATAL_ERROR "${patch} does not apply to LLVM ${commit}")
        endif()
    endforeach()

    # DOS64's files end without a newline, as its style has it; LLVM's warns about that, so they get one here.
    if(EXISTS "${overlay}")
        file(GLOB_RECURSE added RELATIVE "${overlay}" "${overlay}/*")
    else()
        set(added "")
    endif()

    foreach(file IN LISTS added)
        file(READ "${overlay}/${file}" contents)

        if(NOT contents MATCHES "\n$")
            string(APPEND contents "\n")
        endif()

        file(WRITE "${staging}/${file}" "${contents}")
        list(APPEND changed "${file}")
    endforeach()

    if(changed)
        list(REMOVE_DUPLICATES changed)
    endif()

    foreach(file IN LISTS changed)
        get_filename_component(directory "${target}/${file}" DIRECTORY)
        file(MAKE_DIRECTORY "${directory}")
        file(COPY_FILE "${staging}/${file}" "${target}/${file}" ONLY_IF_DIFFERENT)
    endforeach()

    # Files patched or added last time but not now go back to what LLVM has, or away.
    set(list_file "${target}/.dos64-files")
    set(before "")

    if(EXISTS "${list_file}")
        file(STRINGS "${list_file}" before)
    endif()

    foreach(file IN LISTS before)
        if(NOT file IN_LIST changed)
            if(EXISTS "${pristine}/${file}")
                file(COPY_FILE "${pristine}/${file}" "${target}/${file}" ONLY_IF_DIFFERENT)
            else()
                file(REMOVE "${target}/${file}")
            endif()
        endif()
    endforeach()

    list(JOIN changed "\n" listed)
    file(WRITE "${list_file}" "${listed}")
    file(REMOVE_RECURSE "${staging}")
endforeach()