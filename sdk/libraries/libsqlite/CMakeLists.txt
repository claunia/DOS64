# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#
# This file is part of DOS64.
# Copyright (c) 2026 Natalia Portillo.
#
# Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
# <https://llvm.org/LICENSE.txt> for the license and its exceptions.
#
# SQLite 3.55.0's library, from third_party/sqlite, its amalgamation, unmodified, with DOS64's VFS and mutexes, and the
# package files that find_package() and pkg-config read. Its options are those Linux's distributions turn on, but for
# loadable extensions, which need DLLs loaded while a program runs.

cmake_minimum_required(VERSION 3.25)
project(SQLite3 VERSION 3.55.0 LANGUAGES C)

get_filename_component(DOS64_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/../../.." ABSOLUTE)

set(SOURCE "${DOS64_ROOT}/third_party/sqlite")

# os_dos64.c includes sqlite3.c.
add_library(sqlite3 STATIC os_dos64.c)
target_include_directories(sqlite3 PRIVATE "${SOURCE}" PUBLIC "$<BUILD_INTERFACE:${SOURCE}>"
                           "$<INSTALL_INTERFACE:include>")
target_compile_definitions(sqlite3 PRIVATE SQLITE_OS_OTHER=1 SQLITE_THREADSAFE=1
                           SQLITE_OMIT_LOAD_EXTENSION SQLITE_ENABLE_COLUMN_METADATA SQLITE_ENABLE_FTS4
                           SQLITE_ENABLE_FTS5 SQLITE_ENABLE_MATH_FUNCTIONS SQLITE_ENABLE_RTREE
                           SQLITE_ENABLE_DBSTAT_VTAB HAVE_ISNAN)
target_compile_options(sqlite3 PRIVATE -Wall)
target_link_libraries(sqlite3 PUBLIC m)
set_target_properties(sqlite3 PROPERTIES C_STANDARD 17)

install(TARGETS sqlite3 EXPORT sqlite3-targets ARCHIVE DESTINATION lib)
install(FILES "${SOURCE}/sqlite3.h" "${SOURCE}/sqlite3ext.h" DESTINATION include)

# SQLite has no CMake package of its own: this one's target is the one of CMake's FindSQLite3.
include(CMakePackageConfigHelpers)
write_basic_package_version_file(SQLite3ConfigVersion.cmake COMPATIBILITY SameMajorVersion)
file(WRITE "${CMAKE_CURRENT_BINARY_DIR}/SQLite3Config.cmake" [=[
include("${CMAKE_CURRENT_LIST_DIR}/SQLite3-targets.cmake")
if(NOT TARGET SQLite::SQLite3)
    add_library(SQLite::SQLite3 INTERFACE IMPORTED)
    set_target_properties(SQLite::SQLite3 PROPERTIES INTERFACE_LINK_LIBRARIES SQLite::sqlite3)
endif()
get_filename_component(SQLite3_INCLUDE_DIRS "${CMAKE_CURRENT_LIST_DIR}/../../../include" ABSOLUTE)
set(SQLite3_LIBRARIES SQLite::SQLite3)
]=])
install(EXPORT sqlite3-targets NAMESPACE SQLite:: FILE SQLite3-targets.cmake DESTINATION lib/cmake/SQLite3)
install(FILES "${CMAKE_CURRENT_BINARY_DIR}/SQLite3Config.cmake"
              "${CMAKE_CURRENT_BINARY_DIR}/SQLite3ConfigVersion.cmake" DESTINATION lib/cmake/SQLite3)

file(WRITE "${CMAKE_CURRENT_BINARY_DIR}/sqlite3.pc"
     "prefix=${CMAKE_INSTALL_PREFIX}\nincludedir=\${prefix}/include\nlibdir=\${prefix}/lib\n\n"
     "Name: SQLite\nDescription: SQL database engine\nVersion: ${PROJECT_VERSION}\n"
     "Libs: -L\${libdir} -lsqlite3\nLibs.private: -lm\nCflags: -I\${includedir}\n")
install(FILES "${CMAKE_CURRENT_BINARY_DIR}/sqlite3.pc" DESTINATION lib/pkgconfig)