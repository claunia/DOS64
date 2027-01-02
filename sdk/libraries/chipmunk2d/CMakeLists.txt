# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#
# This file is part of DOS64.
# Copyright (c) 2027 Natalia Portillo.
#
# Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
# <https://llvm.org/LICENSE.txt> for the license and its exceptions.
#
# Chipmunk2D's library as a package of the SDK: upstream's CMake builds and installs it without a package for
# find_package(), so this project builds the same sources with upstream's options and installs one, Chipmunk.

cmake_minimum_required(VERSION 3.25)
project(Chipmunk VERSION 7.0.3 LANGUAGES C)

# The copy of the release with DOS64's patch that sdk/libraries made.
if(NOT CHIPMUNK_SOURCE)
    message(FATAL_ERROR "CHIPMUNK_SOURCE is not set")
endif()

file(GLOB sources "${CHIPMUNK_SOURCE}/src/*.c")
add_library(chipmunk STATIC ${sources})
target_include_directories(chipmunk PUBLIC "$<BUILD_INTERFACE:${CHIPMUNK_SOURCE}/include>"
                           "$<INSTALL_INTERFACE:include>")
# Without upstream's -ffast-math: it lets the compiler assume there are no infinities, which the library gives its
# static bodies and its settings that are off, and a step then never ends. Nor with Clang's blocks, which need a runtime
# DOS64 has none of.
target_link_libraries(chipmunk PUBLIC m)
set_target_properties(chipmunk PROPERTIES C_STANDARD 99 C_EXTENSIONS ON)

install(TARGETS chipmunk EXPORT ChipmunkTargets ARCHIVE DESTINATION lib)
install(DIRECTORY "${CHIPMUNK_SOURCE}/include/chipmunk" DESTINATION include FILES_MATCHING PATTERN "*.h")

include(CMakePackageConfigHelpers)
write_basic_package_version_file(ChipmunkConfigVersion.cmake COMPATIBILITY SameMajorVersion)
file(WRITE "${CMAKE_CURRENT_BINARY_DIR}/ChipmunkConfig.cmake"
     "include(\"\${CMAKE_CURRENT_LIST_DIR}/ChipmunkTargets.cmake\")\n")
install(EXPORT ChipmunkTargets NAMESPACE Chipmunk:: FILE ChipmunkTargets.cmake DESTINATION lib/cmake/Chipmunk)
install(FILES "${CMAKE_CURRENT_BINARY_DIR}/ChipmunkConfig.cmake"
        "${CMAKE_CURRENT_BINARY_DIR}/ChipmunkConfigVersion.cmake" DESTINATION lib/cmake/Chipmunk)