# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#
# This file is part of DOS64.
# Copyright (c) 2026 Natalia Portillo.
#
# Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
# <https://llvm.org/LICENSE.txt> for the license and its exceptions.
#
# Builds TUISAMPL.EXE, the to-do list of the guide's sample chapter.

# tag::build[]
cmake_minimum_required(VERSION 3.25)
project(tuisample LANGUAGES C)

# The lib directory of DOS64's sources: lib/tui and lib/nls.
set(DOS64_LIB "${CMAKE_CURRENT_SOURCE_DIR}/../../../lib"
    CACHE PATH "The lib directory of DOS64's sources")
set(lib "${DOS64_LIB}")

add_executable(tuisample
    tuisample.c
    "${lib}/nls/src/codepages.c"
    "${lib}/nls/src/console.c"
    "${lib}/nls/src/dbcs.c"
    "${lib}/nls/src/nls.c"
    "${lib}/tui/backend/dos64.c"
    "${lib}/tui/src/dialog.c"
    "${lib}/tui/src/menu.c"
    "${lib}/tui/src/screen.c"
    "${lib}/tui/src/views.c")
target_include_directories(tuisample PRIVATE
    "${lib}/nls/include" "${lib}/tui/include")
target_compile_options(tuisample PRIVATE
    -Wall -Wextra -Wno-missing-field-initializers)
set_target_properties(tuisample PROPERTIES
    OUTPUT_NAME TUISAMPL SUFFIX ".EXE" C_STANDARD 17)
# end::build[]