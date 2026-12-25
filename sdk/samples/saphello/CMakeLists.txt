# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#
# This file is part of DOS64.
# Copyright (c) 2026 Natalia Portillo.
#
# Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
# <https://llvm.org/LICENSE.txt> for the license and its exceptions.
#
# Builds HELLO.APP, a minimal Sapphire program (D343). A .APP is its own format, neither an executable nor a DLL:
# SAPPHIRE.EXE loads it with DOS64_SYS_LOAD_MODULE and calls dos64_sap_start from sapcrt1.cpp, passing the
# sap_host_api function table. The PE subsystem is 5341h ("SA"), which COMMAND.COM does not run.

cmake_minimum_required(VERSION 3.25)
project(saphello LANGUAGES C CXX)

set(sdk "${CMAKE_CURRENT_SOURCE_DIR}/../../..")

add_executable(saphello saphello.c
              "${sdk}/sdk/sapphire/sapphire.c" "${sdk}/sdk/sapphire/sapcrt1.cpp")
target_include_directories(saphello PRIVATE "${sdk}/sdk/sapphire" "${sdk}/sdk/sapphire/include"
                                           "${sdk}/sdk/libdos64/include"
                                           "${sdk}/kernel/include")
target_compile_options(saphello PRIVATE -Wall -Wextra)
# The sapphire subsystem (5341h) marks this as a .APP only SAPPHIRE.EXE loads (D343).
target_link_options(saphello PRIVATE -nostartfiles -Wl,--subsystem,0x5341 -Wl,--entry,dos64_sap_start)
set_target_properties(saphello PROPERTIES OUTPUT_NAME HELLO SUFFIX ".APP" C_STANDARD 17 CXX_STANDARD 17)
