# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#
# This file is part of DOS64.
# Copyright (c) 2027 Natalia Portillo.
#
# Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
# <https://llvm.org/LICENSE.txt> for the license and its exceptions.
#
# libpng 1.6.59's library, from third_party/libpng, unmodified, with its prebuilt configuration and its SSE2 filters,
# on the SDK's zlib, its programs, pngfix and png-fix-itxt, and the package files that CMake's find_package(PNG) and
# pkg-config read. Upstream's own build is not used: its install writes absolute paths, and manual pages beside the
# library.

cmake_minimum_required(VERSION 3.25)
project(PNG VERSION 1.6.59 LANGUAGES C)

get_filename_component(DOS64_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/../../.." ABSOLUTE)

set(SOURCE "${DOS64_ROOT}/third_party/libpng")

find_package(ZLIB REQUIRED)

# The configuration of a default build, as upstream's build without awk takes it.
configure_file("${SOURCE}/scripts/pnglibconf.h.prebuilt" include/pnglibconf.h COPYONLY)

set(sources png pngerror pngget pngmem pngpread pngread pngrio pngrtran pngrutil pngset pngtrans pngwio pngwrite
    pngwtran pngwutil intel/intel_init intel/filter_sse2_intrinsics)
list(TRANSFORM sources PREPEND "${SOURCE}/")
list(TRANSFORM sources APPEND ".c")

add_library(png_static STATIC ${sources})
target_include_directories(png_static PRIVATE "${SOURCE}" "${CMAKE_CURRENT_BINARY_DIR}/include"
                           INTERFACE "$<INSTALL_INTERFACE:include>")
# As upstream's build for x86-64 does.
target_compile_definitions(png_static PRIVATE PNG_INTEL_SSE_OPT=1)
target_compile_options(png_static PRIVATE -Wall)
target_link_libraries(png_static PUBLIC ZLIB::ZLIB m)
set_target_properties(png_static PROPERTIES OUTPUT_NAME png16 C_STANDARD 17)

# The programs that upstream's build installs, with DOS64's patches, from a copy of their sources.
set(DIRECTORIES contrib)
set(PATCHES "${CMAKE_CURRENT_SOURCE_DIR}/patches")
set(DESTINATION "${CMAKE_CURRENT_BINARY_DIR}/source")
include("${DOS64_ROOT}/cmake/PrepareImportedSource.cmake")
file(GLOB png_patches CONFIGURE_DEPENDS "${PATCHES}/*.patch")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${png_patches})

foreach(program pngfix png-fix-itxt)
    add_executable(${program} "${DESTINATION}/contrib/tools/${program}.c")
    target_include_directories(${program} PRIVATE "${SOURCE}" "${CMAKE_CURRENT_BINARY_DIR}/include")
    # pngfix includes <png.h> instead of the release's by its relative path.
    target_compile_definitions(${program} PRIVATE PNG_FREESTANDING_TESTS)
    target_link_libraries(${program} PRIVATE png_static)
    set_target_properties(${program} PROPERTIES C_STANDARD 17)
    install(TARGETS ${program} RUNTIME DESTINATION bin)
endforeach()

# libpng.a is the same library, under the name without its ABI's version.
install(TARGETS png_static EXPORT PNGTargets ARCHIVE DESTINATION lib)
install(FILES "$<TARGET_FILE:png_static>" DESTINATION lib RENAME libpng.a)
install(FILES "${SOURCE}/png.h" "${SOURCE}/pngconf.h" "${CMAKE_CURRENT_BINARY_DIR}/include/pnglibconf.h"
        DESTINATION include)

include(CMakePackageConfigHelpers)
write_basic_package_version_file(PNGConfigVersion.cmake COMPATIBILITY SameMinorVersion)
install(EXPORT PNGTargets NAMESPACE PNG:: FILE PNGTargets.cmake DESTINATION lib/cmake/PNG)
install(FILES "${SOURCE}/scripts/cmake/PNGConfig.cmake" "${CMAKE_CURRENT_BINARY_DIR}/PNGConfigVersion.cmake"
        DESTINATION lib/cmake/PNG)

foreach(name libpng libpng16)
    file(WRITE "${CMAKE_CURRENT_BINARY_DIR}/${name}.pc"
         "prefix=${CMAKE_INSTALL_PREFIX}\nincludedir=\${prefix}/include\nlibdir=\${prefix}/lib\n\n"
         "Name: libpng\nDescription: Loads and saves PNG files\nVersion: ${PROJECT_VERSION}\n"
         "Requires.private: zlib\nLibs: -L\${libdir} -lpng16\nLibs.private: -lz -lm\nCflags: -I\${includedir}\n")
    install(FILES "${CMAKE_CURRENT_BINARY_DIR}/${name}.pc" DESTINATION lib/pkgconfig)
endforeach()