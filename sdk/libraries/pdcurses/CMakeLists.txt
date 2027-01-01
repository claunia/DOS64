# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#
# This file is part of DOS64.
# Copyright (c) 2027 Natalia Portillo.
#
# Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
# <https://llvm.org/LICENSE.txt> for the license and its exceptions.
#
# PDCurses 3.9's library, from third_party/pdcurses, with DOS64's patches, the panel library and DOS64's platform, in
# dos64, and the package files that find_package() and pkg-config read. It is built wide, with UTF-8 as the programs' text,
# and the installed curses.h says so. The platform maps the characters to the screen's code page with lib/nls.

cmake_minimum_required(VERSION 3.25)
project(PDCurses VERSION 3.9 LANGUAGES C)

get_filename_component(DOS64_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/../../.." ABSOLUTE)

set(SOURCE "${CMAKE_CURRENT_BINARY_DIR}/source")
set(PATCHES "${CMAKE_CURRENT_SOURCE_DIR}/patches")
set(NLS "${DOS64_ROOT}/lib/nls")

file(GLOB curses_patches CONFIGURE_DEPENDS "${PATCHES}/*.patch")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${curses_patches})
set(DESTINATION "${SOURCE}")
set(DIRECTORIES pdcurses common curses.h curspriv.h panel.h)
set(SOURCE "${DOS64_ROOT}/third_party/pdcurses")
include("${DOS64_ROOT}/cmake/PrepareImportedSource.cmake")
set(SOURCE "${DESTINATION}")

file(GLOB core CONFIGURE_DEPENDS "${SOURCE}/pdcurses/*.c")
file(GLOB platform CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/dos64/*.c")

set(nls codepages console dbcs nls normalize normalize_data)
list(TRANSFORM nls PREPEND "${NLS}/src/")
list(TRANSFORM nls APPEND ".c")

add_library(pdcurses STATIC ${core} ${platform} ${nls})
target_include_directories(pdcurses PRIVATE "${SOURCE}" "${NLS}/include" "${CMAKE_CURRENT_SOURCE_DIR}/dos64")
target_include_directories(pdcurses INTERFACE "$<INSTALL_INTERFACE:include>")
target_compile_definitions(pdcurses PRIVATE PDC_WIDE PDC_FORCE_UTF8)
set_target_properties(pdcurses PROPERTIES C_STANDARD 17)

# Programs need no -D of their own: curses.h says how the library was built.
file(READ "${SOURCE}/curses.h" header)
file(CONFIGURE OUTPUT include/curses.h.prefix CONTENT [=[/* As DOS64's PDCurses library is built: wide, with UTF-8. */
#ifndef PDC_WIDE
#define PDC_WIDE
#endif
#ifndef PDC_FORCE_UTF8
#define PDC_FORCE_UTF8
#endif

]=])
file(READ "${CMAKE_CURRENT_BINARY_DIR}/include/curses.h.prefix" prefix)
file(WRITE "${CMAKE_CURRENT_BINARY_DIR}/include/curses.h" "${prefix}${header}")

# libcurses.a is the same library, under the name that ported programs and CMake's FindCurses look for.
install(TARGETS pdcurses EXPORT pdcurses-targets ARCHIVE DESTINATION lib)
install(FILES "$<TARGET_FILE:pdcurses>" DESTINATION lib RENAME libcurses.a)
install(FILES "${CMAKE_CURRENT_BINARY_DIR}/include/curses.h" "${SOURCE}/panel.h" DESTINATION include)

include(CMakePackageConfigHelpers)
write_basic_package_version_file(PDCursesConfigVersion.cmake COMPATIBILITY SameMajorVersion)
file(WRITE "${CMAKE_CURRENT_BINARY_DIR}/PDCursesConfig.cmake" [=[
include("${CMAKE_CURRENT_LIST_DIR}/PDCurses-targets.cmake")
get_filename_component(PDCurses_INCLUDE_DIRS "${CMAKE_CURRENT_LIST_DIR}/../../../include" ABSOLUTE)
set(PDCurses_LIBRARIES PDCurses::pdcurses)
]=])
install(EXPORT pdcurses-targets NAMESPACE PDCurses:: FILE PDCurses-targets.cmake DESTINATION lib/cmake/PDCurses)
install(FILES "${CMAKE_CURRENT_BINARY_DIR}/PDCursesConfig.cmake"
              "${CMAKE_CURRENT_BINARY_DIR}/PDCursesConfigVersion.cmake" DESTINATION lib/cmake/PDCurses)

file(WRITE "${CMAKE_CURRENT_BINARY_DIR}/pdcurses.pc"
     "prefix=${CMAKE_INSTALL_PREFIX}\nincludedir=\${prefix}/include\nlibdir=\${prefix}/lib\n\n"
     "Name: PDCurses\nDescription: curses for text-mode user interfaces\nVersion: ${PROJECT_VERSION}\n"
     "Libs: -L\${libdir} -lpdcurses\nCflags: -I\${includedir}\n")
install(FILES "${CMAKE_CURRENT_BINARY_DIR}/pdcurses.pc" DESTINATION lib/pkgconfig)