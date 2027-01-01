# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#
# This file is part of DOS64.
# Copyright (c) 2027 Natalia Portillo.
#
# Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
# <https://llvm.org/LICENSE.txt> for the license and its exceptions.
#
# FreeType 2.15.0's library, from third_party/freetype, with every font driver, on the SDK's zlib, libpng and Brotli,
# and the package files that CMake's find_package(freetype CONFIG) and pkg-config read. Upstream's own build is not
# used: its CMake package would hold the paths of the machine that built it. The configuration's headers are a patched
# copy, as third_party/freetype has Sapphire's (lib/sapphire); the sources are the release's.

cmake_minimum_required(VERSION 3.25)
project(freetype VERSION 2.15.0 LANGUAGES C)

get_filename_component(DOS64_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/../../.." ABSOLUTE)

set(SOURCE "${DOS64_ROOT}/third_party/freetype")
set(DIRECTORIES include)
set(PATCHES "${CMAKE_CURRENT_SOURCE_DIR}/patches")
set(DESTINATION "${CMAKE_CURRENT_BINARY_DIR}/source")
include("${DOS64_ROOT}/cmake/PrepareImportedSource.cmake")
file(GLOB ft_patches CONFIGURE_DEPENDS "${PATCHES}/*.patch")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${ft_patches})

find_package(ZLIB REQUIRED)
find_package(PNG CONFIG REQUIRED)
find_package(brotli CONFIG REQUIRED)

# The sources of upstream's build, with the ISO C versions of the system and debugging parts.
set(sources autofit/autofit base/ftbase base/ftbbox base/ftbdf base/ftbitmap base/ftcid base/ftfstype base/ftgasp
    base/ftglyph base/ftgxval base/ftinit base/ftmm base/ftotval base/ftpatent base/ftpfr base/ftstroke base/ftsynth
    base/fttype1 base/ftwinfnt base/ftsystem base/ftdebug bdf/bdf bzip2/ftbzip2 cache/ftcache cff/cff cid/type1cid
    gzip/ftgzip hvf/hvf lzw/ftlzw pcf/pcf pfr/pfr psaux/psaux pshinter/pshinter psnames/psnames raster/raster sdf/sdf
    sfnt/sfnt smooth/smooth svg/svg truetype/truetype type1/type1 type42/type42 winfonts/winfnt)
list(TRANSFORM sources PREPEND "${SOURCE}/src/")
list(TRANSFORM sources APPEND ".c")

add_library(freetype STATIC ${sources})
target_include_directories(freetype PRIVATE "${DESTINATION}/include"
                           INTERFACE "$<INSTALL_INTERFACE:include/freetype2>")
target_compile_definitions(freetype PRIVATE FT2_BUILD_LIBRARY)
target_link_libraries(freetype PRIVATE PNG::PNG brotli::brotlidec ZLIB::ZLIB)
set_target_properties(freetype PROPERTIES C_STANDARD 17)

install(TARGETS freetype ARCHIVE DESTINATION lib)
install(FILES "${DESTINATION}/include/ft2build.h" DESTINATION include/freetype2)
install(DIRECTORY "${DESTINATION}/include/freetype" DESTINATION include/freetype2 PATTERN internal EXCLUDE)

include(CMakePackageConfigHelpers)
write_basic_package_version_file(freetype-config-version.cmake COMPATIBILITY SameMajorVersion)
install(FILES freetype-config.cmake "${CMAKE_CURRENT_BINARY_DIR}/freetype-config-version.cmake"
        DESTINATION lib/cmake/freetype)

# pkg-config's version is that of the library's ABI, as upstream gives it.
file(WRITE "${CMAKE_CURRENT_BINARY_DIR}/freetype2.pc"
     "prefix=${CMAKE_INSTALL_PREFIX}\nincludedir=\${prefix}/include\nlibdir=\${prefix}/lib\n\n"
     "Name: FreeType 2\nDescription: A free, high-quality, and portable font engine\nVersion: 26.7.20\n"
     "Requires.private: zlib libpng libbrotlidec\nLibs: -L\${libdir} -lfreetype\n"
     "Cflags: -I\${includedir}/freetype2\n")
install(FILES "${CMAKE_CURRENT_BINARY_DIR}/freetype2.pc" DESTINATION lib/pkgconfig)