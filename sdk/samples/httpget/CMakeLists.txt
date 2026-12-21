# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#
# This file is part of DOS64.
# Copyright (c) 2026 Natalia Portillo.
#
# Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
# <https://llvm.org/LICENSE.txt> for the license and its exceptions.
#
# Builds HTTPGET.EXE, which fetches a page over HTTP or HTTPS, with the DOS64 SDK: configure with the SDK's toolchain
# file.

cmake_minimum_required(VERSION 3.25)
project(httpget LANGUAGES C)

add_executable(httpget httpget.c)
target_compile_options(httpget PRIVATE -Wall -Wextra)
set_target_properties(httpget PROPERTIES OUTPUT_NAME HTTPGET SUFFIX ".EXE")

# The SDK's TLS client, on mbedTLS.
target_link_libraries(httpget PRIVATE dos64tls mbedtls mbedx509 mbedcrypto)