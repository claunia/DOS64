# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#
# This file is part of DOS64.
# Copyright (c) 2026-2027 Natalia Portillo.
#
# Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
# <https://llvm.org/LICENSE.txt> for the license and its exceptions.
#
# libarchive 3.8.12, from third_party/libarchive, with DOS64's patches and DOS64's sources beside this file, which CMake's
# copy of libarchive is built with too (apps/cmake/patches), built by its own CMake, with its programs: bsdtar, bsdcpio,
# bsdcat and bsdunzip.

cmake_minimum_required(VERSION 3.25)
project(dos64_libarchive LANGUAGES C)

get_filename_component(DOS64_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/../../.." ABSOLUTE)

set(SOURCE "${DOS64_ROOT}/third_party/libarchive")
set(DIRECTORIES CMakeLists.txt build cat cpio libarchive libarchive_fe tar test_utils unzip)
set(PATCHES "${CMAKE_CURRENT_SOURCE_DIR}/patches")
set(DESTINATION "${CMAKE_CURRENT_BINARY_DIR}/source")
include("${DOS64_ROOT}/cmake/PrepareImportedSource.cmake")
file(GLOB la_patches CONFIGURE_DEPENDS "${PATCHES}/*.patch")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${la_patches})

set(CMAKE_POLICY_DEFAULT_CMP0077 NEW)
set(BUILD_SHARED_LIBS OFF)
set(LIBARCHIVE_DOS64 "${CMAKE_CURRENT_SOURCE_DIR}")

# LZO is under the GPL, which would become that of every program that links libarchive. Expat reads
# the XML of xar archives. mbedTLS gives the encryption of ZIP and the checksums of mtree, 7z and xar.
set(ENABLE_ZLIB ON)
set(ENABLE_BZip2 ON)
set(ENABLE_LZMA ON)
set(ENABLE_LZ4 ON)
set(ENABLE_ZSTD ON)
set(ENABLE_MBEDTLS ON)
set(ENABLE_EXPAT ON)

foreach(option LZO LIBB2 LIBXML2 BSDXML WIN32_XMLLITE PCREPOSIX PCRE2POSIX LIBGCC CNG OPENSSL NETTLE ICONV
               XATTR ACL TEST WERROR)
    set(ENABLE_${option} OFF)
endforeach()

# ON by name: a build directory's cache may hold them OFF.
foreach(option TAR CPIO CAT UNZIP)
    set(ENABLE_${option} ON CACHE BOOL "" FORCE)
    set(ENABLE_${option} ON)
endforeach()

# The programs take DOS64's parts of libarchive_fe, which include its header.
include_directories("${LIBARCHIVE_DOS64}")

# Its tar program's -s, which is left out.
set(POSIX_REGEX_LIB NONE CACHE STRING "" FORCE)
add_subdirectory("${DESTINATION}" libarchive)

# libarchive has no CMake package of its own, and the module CMake finds it with does not link what it needs, as it
# must when it is static.
include(CMakePackageConfigHelpers)
write_basic_package_version_file(LibArchiveConfigVersion.cmake VERSION 3.8.12 COMPATIBILITY SameMajorVersion)
install(FILES LibArchiveConfig.cmake "${CMAKE_CURRENT_BINARY_DIR}/LibArchiveConfigVersion.cmake"
        DESTINATION lib/cmake/LibArchive)