# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#
# This file is part of DOS64.
# Copyright (c) 2026 Natalia Portillo.
#
# Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
# <https://llvm.org/LICENSE.txt> for the license and its exceptions.
#
# cJSON 1.7.19's libraries, from third_party/cjson with DOS64's patch: cjson, and cjson_utils with JSON Pointer, Patch
# and Merge Patch. Its own build asks for a CMake that CMake 4 no longer is, and writes where it installs into its CMake
# package, so that this one makes the libraries, and the package files that find_package() and pkg-config read, under
# the names that its own gives them.

cmake_minimum_required(VERSION 3.25)
project(cJSON VERSION 1.7.19 LANGUAGES C)

get_filename_component(DOS64_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/../../.." ABSOLUTE)

set(SOURCE "${DOS64_ROOT}/third_party/cjson")
set(DIRECTORIES cJSON.c cJSON.h cJSON_Utils.c cJSON_Utils.h library_config)
set(PATCHES "${CMAKE_CURRENT_SOURCE_DIR}/patches")
set(DESTINATION "${CMAKE_CURRENT_BINARY_DIR}/source")
include("${DOS64_ROOT}/cmake/PrepareImportedSource.cmake")
file(GLOB cjson_patches CONFIGURE_DEPENDS "${PATCHES}/*.patch")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${cjson_patches})

add_library(cjson STATIC "${DESTINATION}/cJSON.c")
# Numbers are read and written with the locale's decimal point put back to JSON's, as cJSON's own build has it.
target_compile_definitions(cjson PRIVATE ENABLE_LOCALES)
target_link_libraries(cjson PUBLIC m)

add_library(cjson_utils STATIC "${DESTINATION}/cJSON_Utils.c")
target_link_libraries(cjson_utils PUBLIC cjson)

set_target_properties(cjson cjson_utils PROPERTIES C_STANDARD 17)

foreach(library cjson cjson_utils)
    target_compile_options(${library} PRIVATE -Wall)
    target_include_directories(${library} PUBLIC "$<BUILD_INTERFACE:${DESTINATION}>"
                               "$<INSTALL_INTERFACE:include;include/cjson>")
endforeach()

install(TARGETS cjson cjson_utils EXPORT cjson-targets ARCHIVE DESTINATION lib)
install(FILES "${DESTINATION}/cJSON.h" "${DESTINATION}/cJSON_Utils.h" DESTINATION include/cjson)

include(CMakePackageConfigHelpers)
write_basic_package_version_file(cJSONConfigVersion.cmake COMPATIBILITY SameMajorVersion)
file(WRITE "${CMAKE_CURRENT_BINARY_DIR}/cJSONConfig.cmake" [=[
include("${CMAKE_CURRENT_LIST_DIR}/cjson-targets.cmake")
get_filename_component(CJSON_INCLUDE_DIRS "${CMAKE_CURRENT_LIST_DIR}/../../../include" ABSOLUTE)
set(CJSON_INCLUDE_DIR "${CJSON_INCLUDE_DIRS}")
set(CJSON_UTILS_FOUND ON)
set(CJSON_LIBRARY cjson)
set(CJSON_UTILS_LIBRARY cjson_utils)
set(CJSON_LIBRARIES cjson_utils cjson)
]=])
install(EXPORT cjson-targets DESTINATION lib/cmake/cJSON)
install(FILES "${CMAKE_CURRENT_BINARY_DIR}/cJSONConfig.cmake" "${CMAKE_CURRENT_BINARY_DIR}/cJSONConfigVersion.cmake"
        DESTINATION lib/cmake/cJSON)

set(CMAKE_INSTALL_FULL_INCLUDEDIR "${CMAKE_INSTALL_PREFIX}/include")
set(CMAKE_INSTALL_FULL_LIBDIR "${CMAKE_INSTALL_PREFIX}/lib")

foreach(library cjson cjson_utils)
    configure_file("${DESTINATION}/library_config/lib${library}.pc.in" lib${library}.pc @ONLY)
    install(FILES "${CMAKE_CURRENT_BINARY_DIR}/lib${library}.pc" DESTINATION lib/pkgconfig)
endforeach()