# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#
# This file is part of DOS64.
# Copyright (c) 2026 Natalia Portillo.
#
# Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
# <https://llvm.org/LICENSE.txt> for the license and its exceptions.
#
# The C++ compiler on DOS64 itself, which CMake asks for here before it looks for one: clang in C++ mode (D549).
#
# DOS has no links, so \DEV\BIN has clang once, as CLANG.EXE, and clang++ is a batch file, which CMake cannot use as a
# compiler. CMake takes CLANG.EXE, the one beside the C compiler if there is one, and the option that CLANG++.BAT gives
# it as the compiler's first argument, in every command, as it does with the arguments of a compiler named in CXX.
#
# A compiler named in CXX, in CMAKE_CXX_COMPILER or by the SDK's toolchain file is left as it is.

if(NOT CMAKE_CXX_COMPILER AND "$ENV{CXX}" STREQUAL "")
    set(dos64_hints "")

    if(CMAKE_C_COMPILER)
        get_filename_component(dos64_hints "${CMAKE_C_COMPILER}" DIRECTORY)
    endif()

    find_program(CMAKE_CXX_COMPILER NAMES clang HINTS ${dos64_hints} DOC "CXX compiler")
    unset(dos64_hints)

    if(CMAKE_CXX_COMPILER)
        set(CMAKE_CXX_COMPILER_ARG1 "--driver-mode=g++" CACHE STRING "Arguments to CXX compiler" FORCE)
        mark_as_advanced(CMAKE_CXX_COMPILER_ARG1)
    endif()
endif()