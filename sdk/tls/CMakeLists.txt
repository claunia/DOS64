# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#
# This file is part of DOS64.
# Copyright (c) 2026 Natalia Portillo.
#
# Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
# <https://llvm.org/LICENSE.txt> for the license and its exceptions.
#
# libdos64tls: <dos64/tls.h>, a TLS client over DOS64's sockets on the SDK's mbedTLS, for programs.

cmake_minimum_required(VERSION 3.25)
project(libdos64tls LANGUAGES C)

add_library(dos64tls STATIC tls.c store.c)
target_include_directories(dos64tls PRIVATE include)
target_compile_options(dos64tls PRIVATE -Wall -Wextra)
set_target_properties(dos64tls PROPERTIES C_STANDARD 17)

install(TARGETS dos64tls ARCHIVE DESTINATION lib)
install(DIRECTORY include/ DESTINATION include)