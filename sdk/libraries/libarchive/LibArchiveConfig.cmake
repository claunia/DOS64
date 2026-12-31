# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#
# This file is part of DOS64.
# Copyright (c) 2026 Natalia Portillo.
#
# Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
# <https://llvm.org/LICENSE.txt> for the license and its exceptions.
#
# libarchive's package for find_package(LibArchive CONFIG): LibArchive::LibArchive, with the libraries it needs.

include(CMakeFindDependencyMacro)
find_dependency(ZLIB)
find_dependency(BZip2)
find_dependency(LibLZMA)
find_dependency(lz4 CONFIG)
find_dependency(zstd CONFIG)
find_dependency(MbedTLS CONFIG)
find_dependency(expat CONFIG)

get_filename_component(LibArchive_ROOT_DIR "${CMAKE_CURRENT_LIST_DIR}/../../.." ABSOLUTE)

if(NOT TARGET LibArchive::LibArchive)
    add_library(LibArchive::LibArchive STATIC IMPORTED)
    set_target_properties(LibArchive::LibArchive PROPERTIES
        IMPORTED_LOCATION "${LibArchive_ROOT_DIR}/lib/libarchive.a"
        INTERFACE_INCLUDE_DIRECTORIES "${LibArchive_ROOT_DIR}/include"
        INTERFACE_LINK_LIBRARIES
            "ZLIB::ZLIB;BZip2::BZip2;LibLZMA::LibLZMA;lz4::lz4;zstd::libzstd_static;MbedTLS::mbedcrypto;expat::expat")
endif()

set(LibArchive_INCLUDE_DIRS "${LibArchive_ROOT_DIR}/include")
set(LibArchive_LIBRARIES LibArchive::LibArchive)
unset(LibArchive_ROOT_DIR)