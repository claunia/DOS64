# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#
# This file is part of DOS64.
# Copyright (c) 2027 Natalia Portillo.
#
# Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
# <https://llvm.org/LICENSE.txt> for the license and its exceptions.
#
# HarfBuzz 15.2.0's libraries, from third_party/harfbuzz, unmodified, with FreeType, the SDK's libpng and zlib: the
# shaper, the subsetter, and the rasterizer and vector outputs. The GPU library, whose output is for shaders, is not
# built, and upstream's programs need GLib. With them go the package files that CMake's find_package(harfbuzz) and
# pkg-config read. Upstream's own build is not used: its CMake package would hold the paths of the machine that built it.

cmake_minimum_required(VERSION 3.25)
project(harfbuzz VERSION 15.2.0 LANGUAGES C CXX)

get_filename_component(DOS64_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/../../.." ABSOLUTE)

set(SOURCE "${DOS64_ROOT}/third_party/harfbuzz/src")

find_package(freetype CONFIG REQUIRED)
find_package(PNG CONFIG REQUIRED)
find_package(ZLIB REQUIRED)

# The shaper's sources are those its amalgam includes, each compiled on its own, so that a program that does not use
# hb-ft does not link FreeType's.
file(STRINGS "${SOURCE}/harfbuzz.cc" includes REGEX "^#include \".*\\.cc\"")
set(harfbuzz_sources "")

foreach(line IN LISTS includes)
    string(REGEX REPLACE "^#include \"(.*)\"" "\\1" source "${line}")
    list(APPEND harfbuzz_sources "${source}")
endforeach()

# The others' are those of upstream's CMakeLists.txt.
set(subset_sources OT/Var/VARC/VARC.cc hb-number.cc hb-ot-cff1-table.cc hb-ot-cff2-table.cc hb-static.cc
    hb-subset-cff-common.cc hb-subset-cff1.cc hb-subset-cff2.cc hb-subset-input.cc hb-subset-instancer-iup.cc
    hb-subset-instancer-solver.cc hb-subset-plan.cc hb-subset-plan-layout.cc hb-subset-plan-var.cc
    hb-subset-serialize.cc hb-subset-table-layout.cc hb-subset-table-var.cc hb-subset-table-cff.cc
    hb-subset-table-color.cc hb-subset-table-other.cc hb-subset.cc graph/gsubgpos-context.cc)
set(raster_sources hb-raster-image.cc hb-raster-draw.cc hb-raster-paint.cc hb-static.cc)
set(vector_sources hb-zlib.cc hb-vector.cc hb-vector-draw.cc hb-vector-path.cc hb-vector-paint.cc
    hb-vector-paint-svg.cc hb-vector-paint-pdf.cc hb-static.cc)

set(CMAKE_CXX_STANDARD 17)

function(hb_library name)
    list(TRANSFORM ARGN PREPEND "${SOURCE}/")
    add_library(${name} STATIC ${ARGN})
    target_include_directories(${name} PRIVATE "${SOURCE}" "${CMAKE_CURRENT_BINARY_DIR}/include")
    target_compile_definitions(${name} PRIVATE HAVE_ATEXIT HAVE_FREETYPE=1 HAVE_FT_GET_VAR_BLEND_COORDINATES
                               HAVE_FT_SET_VAR_BLEND_COORDINATES HAVE_FT_DONE_MM_VAR HAVE_FT_GET_TRANSFORM
                               HAVE_PNG=1 HAVE_ZLIB=1)
    target_compile_options(${name} PRIVATE -fno-exceptions -fno-rtti -fno-threadsafe-statics
                           -include "${CMAKE_CURRENT_SOURCE_DIR}/dos64-config.h")
    target_link_libraries(${name} PRIVATE freetype PNG::PNG ZLIB::ZLIB)
    install(TARGETS ${name} ARCHIVE DESTINATION lib)
endfunction()

hb_library(harfbuzz ${harfbuzz_sources})
hb_library(harfbuzz-subset ${subset_sources})
hb_library(harfbuzz-raster ${raster_sources})
hb_library(harfbuzz-vector ${vector_sources})

set(features "")

foreach(feature FREETYPE RASTER SUBSET VECTOR)
    string(APPEND features "#define HB_HAS_${feature} 1\n")
endforeach()

file(WRITE "${CMAKE_CURRENT_BINARY_DIR}/include/hb-features.h"
     "#ifndef HB_FEATURES_H\n#define HB_FEATURES_H\n\n${features}\n#endif /* HB_FEATURES_H */\n")

set(headers hb.h hb-aat.h hb-aat-layout.h hb-blob.h hb-buffer.h hb-common.h hb-cplusplus.hh hb-deprecated.h hb-draw.h
    hb-face.h hb-font.h hb-ft.h hb-map.h hb-ot.h hb-ot-color.h hb-ot-deprecated.h hb-ot-fetch.h hb-ot-font.h
    hb-ot-layout.h hb-ot-math.h hb-ot-meta.h hb-ot-metrics.h hb-ot-name.h hb-ot-shape.h hb-ot-var.h hb-paint.h
    hb-raster.h hb-script-list.h hb-set.h hb-shape.h hb-shape-plan.h hb-style.h hb-subset.h hb-subset-depend.h
    hb-subset-serialize.h hb-unicode.h hb-vector.h hb-version.h)
list(TRANSFORM headers PREPEND "${SOURCE}/")
install(FILES ${headers} "${CMAKE_CURRENT_BINARY_DIR}/include/hb-features.h" DESTINATION include/harfbuzz)

include(CMakePackageConfigHelpers)
# HarfBuzz keeps its API across major versions, so that a newer one serves a program that asks for an older one.
write_basic_package_version_file(harfbuzz-config-version.cmake COMPATIBILITY AnyNewerVersion)
install(FILES harfbuzz-config.cmake "${CMAKE_CURRENT_BINARY_DIR}/harfbuzz-config-version.cmake"
        DESTINATION lib/cmake/harfbuzz)

function(hb_pkgconfig name description requires libs)
    file(WRITE "${CMAKE_CURRENT_BINARY_DIR}/${name}.pc"
         "prefix=${CMAKE_INSTALL_PREFIX}\nincludedir=\${prefix}/include\nlibdir=\${prefix}/lib\n\n"
         "Name: ${name}\nDescription: ${description}\nVersion: ${PROJECT_VERSION}\nRequires.private: ${requires}\n"
         "Libs: -L\${libdir} -l${name}\nLibs.private: ${libs}\nCflags: -I\${includedir}/harfbuzz\n")
    install(FILES "${CMAKE_CURRENT_BINARY_DIR}/${name}.pc" DESTINATION lib/pkgconfig)
endfunction()

hb_pkgconfig(harfbuzz "HarfBuzz text shaping library" "freetype2" "-lm")
hb_pkgconfig(harfbuzz-subset "HarfBuzz font subsetter" "harfbuzz" "")
hb_pkgconfig(harfbuzz-raster "HarfBuzz font rasterizer" "harfbuzz libpng" "")
hb_pkgconfig(harfbuzz-vector "HarfBuzz vector output" "harfbuzz zlib" "")