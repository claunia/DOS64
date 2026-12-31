# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#
# This file is part of DOS64.
# Copyright (c) 2026 Natalia Portillo.
#
# Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
# <https://llvm.org/LICENSE.txt> for the license and its exceptions.
#
# Makes the pkg-config files in DIRECTORY find their library from where they are, in place of PREFIX, the directory of
# the build they were installed in: the SDK is unpacked anywhere, and is \DEV on DOS64.
#
#   cmake -DDIRECTORY=<dir> -DPREFIX=<dir> -P RelocatePkgConfig.cmake

cmake_minimum_required(VERSION 3.20)

file(GLOB files "${DIRECTORY}/*.pc")

foreach(file IN LISTS files)
    file(READ "${file}" text)
    string(REPLACE "prefix=${PREFIX}\n" "prefix=\${pcfiledir}/../..\n" relocated "${text}")
    string(REPLACE "${PREFIX}" "\${prefix}" relocated "${relocated}")

    if(NOT relocated STREQUAL text)
        file(WRITE "${file}" "${relocated}")
    endif()
endforeach()