# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#
# This file is part of DOS64.
# Copyright (c) 2027 Natalia Portillo.
#
# Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
# <https://llvm.org/LICENSE.txt> for the license and its exceptions.
#
# The SDK's FreeType, for find_package(freetype CONFIG): the targets of upstream's package, with the libraries the static
# one needs.

include(CMakeFindDependencyMacro)
find_dependency(ZLIB)
find_dependency(PNG)
find_dependency(brotli CONFIG)

if(NOT TARGET freetype)
    get_filename_component(_freetype_prefix "${CMAKE_CURRENT_LIST_DIR}/../../.." ABSOLUTE)
    add_library(freetype STATIC IMPORTED)
    set_target_properties(freetype PROPERTIES
        IMPORTED_LOCATION "${_freetype_prefix}/lib/libfreetype.a"
        INTERFACE_INCLUDE_DIRECTORIES "${_freetype_prefix}/include/freetype2"
        INTERFACE_LINK_LIBRARIES "PNG::PNG;brotli::brotlidec;ZLIB::ZLIB")
    unset(_freetype_prefix)
endif()

if(NOT TARGET Freetype::Freetype)
    add_library(Freetype::Freetype INTERFACE IMPORTED)
    set_target_properties(Freetype::Freetype PROPERTIES INTERFACE_LINK_LIBRARIES freetype)
endif()