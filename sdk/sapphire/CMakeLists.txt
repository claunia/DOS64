# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#
# This file is part of DOS64.
# Copyright (c) 2026 Natalia Portillo.
#
# Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
# <https://llvm.org/LICENSE.txt> for the license and its exceptions.
#
# Builds the Sapphire bindings, the small library programs link to reach the host, SAPPHIRE.EXE, through the
# sap_host_api function table the host passes to each .APP's entry point (D343, D402, D403). The components are in
# lib/sapphire, inside the host; programs carry only these bindings. One thread, one address space, no pipes.
# The license is Apache-2.0 WITH LLVM-exception, as for the rest of the SDK's runtime (D027, D269).

cmake_minimum_required(VERSION 3.25)
project(sapphire_bindings LANGUAGES C CXX)

# sapcrt1.cpp, the .APP/.ACC entry point, is a member of the library (D459): the linker takes it for the entry
# symbol dos64_sap_start that dos64_sapphire_app() names, so a program written in C needs neither the file nor a
# C++ compiler, which CMake on DOS64 has none to find, and nothing depends on where the SDK is installed.
add_library(sapphire STATIC sapphire.c resource.c sapcrt1.cpp)
target_include_directories(sapphire PUBLIC include PRIVATE .)
target_compile_options(sapphire PRIVATE -Wall -Wextra)
set_target_properties(sapphire PROPERTIES C_STANDARD 17 CXX_STANDARD 17)

install(TARGETS sapphire ARCHIVE DESTINATION lib)
install(DIRECTORY include/ DESTINATION include)