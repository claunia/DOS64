# SPDX-License-Identifier: Apache-2.0
#
# This file is part of DOS64.
# Copyright (c) 2026 Natalia Portillo.
#
# Licensed under the Apache License, Version 2.0, as ninja is; see third_party/ninja/COPYING.
#
# Builds NINJA.EXE, the ninja build system, with the DOS64 SDK: the release in third_party/ninja with DOS64's patches
# and its subprocesses and jobserver client on DOS64's API (D119).

cmake_minimum_required(VERSION 3.25)
project(ninja LANGUAGES CXX)

get_filename_component(DOS64_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/../.." ABSOLUTE)

set(SOURCE "${DOS64_ROOT}/third_party/ninja")
set(DIRECTORIES src)
set(PATCHES "${CMAKE_CURRENT_SOURCE_DIR}/patches")
set(DESTINATION "${CMAKE_CURRENT_BINARY_DIR}/ninja")
include("${DOS64_ROOT}/cmake/PrepareImportedSource.cmake")
file(GLOB ninja_patches CONFIGURE_DEPENDS "${PATCHES}/*.patch")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${ninja_patches} "${SOURCE}/UPSTREAM.md")

# ninja's sources, as its CMakeLists.txt lists them, with the lexers it generates, getopt.c as on Windows, and
# DOS64's subprocesses and jobserver client in place of POSIX's.
set(sources build_log build clean clparser dyndep dyndep_parser debug_flags deps_log disk_interface edit_distance
            elide_middle eval_env graph graphviz jobserver json line_printer manifest_parser metrics missing_deps parser
            real_command_runner state status_printer string_piece_util util version depfile_parser lexer ninja)
list(TRANSFORM sources PREPEND "${DESTINATION}/src/")
list(TRANSFORM sources APPEND ".cc")
set_source_files_properties("${DESTINATION}/src/getopt.c" PROPERTIES LANGUAGE CXX)

add_executable(ninja ${sources} "${DESTINATION}/src/getopt.c" subprocess-dos64.cc jobserver-dos64.cc)
target_include_directories(ninja PRIVATE "${DESTINATION}/src")
target_compile_definitions(ninja PRIVATE NDEBUG)
set_target_properties(ninja PROPERTIES OUTPUT_NAME NINJA SUFFIX ".EXE" CXX_STANDARD 20 CXX_STANDARD_REQUIRED ON)