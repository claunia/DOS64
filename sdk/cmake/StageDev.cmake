# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#
# This file is part of DOS64.
# Copyright (c) 2026 Natalia Portillo.
#
# Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
# <https://llvm.org/LICENSE.txt> for the license and its exceptions.
#
# Script mode (cmake -P): makes \DEV, the self-hosted SDK (D116), in the images' staging directory.
#
#   -DFILES=<dir>       sdk/dev: DEVVARS.BAT and the batch files
#   -DLLVM=<dir>        LLVM's tools for DOS64, as sdk-llvm installs them
#   -DSYSROOT=<dir>     the SDK's sysroot: its headers and libraries
#   -DMAKE_EXE=<file>   GNU make for DOS64, MAKE.EXE
#   -DNASM=<dir>        where NASM.EXE and NDISASM.EXE for DOS64 are built
#   -DNINJA_EXE=<file>  ninja for DOS64, NINJA.EXE
#   -DSRSC_EXE=<file>   SRSC for DOS64, SRSC.EXE, Sapphire's resource compiler (D344)
#   -DCMAKE_EXE=<file>  CMake for DOS64, CMAKE.EXE
#   -DCTEST_EXE=<file>  CTest for DOS64, CTEST.EXE
#   -DCPACK_EXE=<file>  CPack for DOS64, CPACK.EXE
#   -DCMAKE_SOURCE=<dir> CMake's prepared sources, whose modules and templates go to \DEV\SHARE\CMAKE
#   -DPLATFORM=<dir>    the SDK's CMake platform modules, DOS64*.cmake, which DOS64's CMake takes among its modules
#   -DDESTINATION=<dir> the staged \DEV
#   -DSTAMP=<file>      touched when anything in DESTINATION changed, for the images to depend on
#
# Each program is there once, under the name it is run by: DOS has no links, so clang++ and lld-link are batch files.
# Files are only copied when they changed, and files no longer wanted are removed, except in \DEV\SAMPLES, which
# StageSamples.cmake stages (D303).

cmake_minimum_required(VERSION 3.20)

foreach(variable FILES LLVM SYSROOT MAKE_EXE NASM NINJA_EXE SRSC_EXE CMAKE_EXE CTEST_EXE CPACK_EXE CMAKE_SOURCE
                 PLATFORM DESTINATION STAMP)
    if(NOT ${variable})
        message(FATAL_ERROR "StageDev.cmake needs -D${variable}=")
    endif()
endforeach()

# What \DEV holds: destinations, relative to DESTINATION, each with its source in source/<destination>.
set(wanted "")

macro(want destination source)
    list(APPEND wanted "${destination}")
    set("source/${destination}" "${source}")
endmacro()

macro(want_tree directory destination)
    file(GLOB_RECURSE tree_files RELATIVE "${directory}" "${directory}/*")

    foreach(tree_file IN LISTS tree_files)
        want("${destination}${tree_file}" "${directory}/${tree_file}")
    endforeach()
endmacro()

want_tree("${FILES}" "")
file(REAL_PATH "${LLVM}/bin/clang.exe" clang)
want(BIN/CLANG.EXE "${clang}")
want(BIN/LD.LLD.EXE "${LLVM}/bin/lld.exe")
want(BIN/MAKE.EXE "${MAKE_EXE}")
want(BIN/NASM.EXE "${NASM}/NASM.EXE")
want(BIN/NDISASM.EXE "${NASM}/NDISASM.EXE")
want(BIN/NINJA.EXE "${NINJA_EXE}")
want(BIN/SRSC.EXE "${SRSC_EXE}")
want(BIN/CMAKE.EXE "${CMAKE_EXE}")
want(BIN/CTEST.EXE "${CTEST_EXE}")
want(BIN/CPACK.EXE "${CPACK_EXE}")
want_tree("${CMAKE_SOURCE}/Modules" SHARE/CMAKE/Modules/)
want_tree("${CMAKE_SOURCE}/Templates" SHARE/CMAKE/Templates/)
want_tree("${PLATFORM}" SHARE/CMAKE/Modules/Platform/)

foreach(tool ar nm objcopy objdump readobj rc)
    string(TOUPPER "${tool}" upper)
    want(BIN/LLVM-${upper}.EXE "${LLVM}/bin/llvm-${tool}.exe")
endforeach()

want_tree("${LLVM}/lib/clang" LIB/clang/)
want_tree("${SYSROOT}/include" INCLUDE/)
want_tree("${SYSROOT}/lib" LIB/)
# The programs of the optional libraries, which their packages have.
want_tree("${SYSROOT}/bin" BIN/)
want_tree("${SYSROOT}/share/docs" DOCS/)

# Copy what is new or changed.
set(changed FALSE)
foreach(destination IN LISTS wanted)
    set(source "${source/${destination}}")
    set(target "${DESTINATION}/${destination}")
    set("kept/${destination}" TRUE)

    # A copy is newer than its source; a source that changed since is newer than the copy. A source made again the
    # same, as LLVM's install step does on every build, is not a change: the copy is only touched, and the stamp, which
    # makes the images and packages again, is not.
    if(NOT EXISTS "${target}")
        get_filename_component(directory "${target}" DIRECTORY)
        file(MAKE_DIRECTORY "${directory}")
        file(COPY_FILE "${source}" "${target}")
        file(TOUCH_NOCREATE "${target}")
        set(changed TRUE)
    elseif("${source}" IS_NEWER_THAN "${target}")
        file(SHA256 "${source}" source_hash)
        file(SHA256 "${target}" target_hash)

        if(NOT source_hash STREQUAL target_hash)
            file(COPY_FILE "${source}" "${target}")
            set(changed TRUE)
        endif()

        file(TOUCH_NOCREATE "${target}")
    endif()
endforeach()

# Remove what is no longer wanted.
if(EXISTS "${DESTINATION}")
    file(GLOB_RECURSE present RELATIVE "${DESTINATION}" "${DESTINATION}/*")

    foreach(file IN LISTS present)
        if(NOT DEFINED "kept/${file}" AND NOT file MATCHES "^SAMPLES/")
            file(REMOVE "${DESTINATION}/${file}")
            set(changed TRUE)
        endif()
    endforeach()
endif()

if(changed OR NOT EXISTS "${STAMP}")
    file(TOUCH "${STAMP}")
endif()