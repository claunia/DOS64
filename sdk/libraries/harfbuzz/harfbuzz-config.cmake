# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#
# This file is part of DOS64.
# Copyright (c) 2027 Natalia Portillo.
#
# Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
# <https://llvm.org/LICENSE.txt> for the license and its exceptions.
#
# The SDK's HarfBuzz, for find_package(harfbuzz CONFIG): the targets of upstream's package, and of its rasterizer and
# vector libraries, with the libraries the static ones need.

include(CMakeFindDependencyMacro)
find_dependency(freetype CONFIG)
find_dependency(PNG)
find_dependency(ZLIB)

if(NOT TARGET harfbuzz::harfbuzz)
    get_filename_component(_harfbuzz_prefix "${CMAKE_CURRENT_LIST_DIR}/../../.." ABSOLUTE)

    function(_harfbuzz_library target name)
        add_library(harfbuzz::${target} STATIC IMPORTED)
        set_target_properties(harfbuzz::${target} PROPERTIES
            IMPORTED_LOCATION "${_harfbuzz_prefix}/lib/lib${name}.a"
            INTERFACE_INCLUDE_DIRECTORIES "${_harfbuzz_prefix}/include/harfbuzz"
            INTERFACE_LINK_LIBRARIES "${ARGN}")
    endfunction()

    _harfbuzz_library(harfbuzz harfbuzz freetype m)
    _harfbuzz_library(subset harfbuzz-subset harfbuzz::harfbuzz)
    _harfbuzz_library(raster harfbuzz-raster harfbuzz::harfbuzz PNG::PNG)
    _harfbuzz_library(vector harfbuzz-vector harfbuzz::harfbuzz ZLIB::ZLIB)
    unset(_harfbuzz_prefix)
endif()