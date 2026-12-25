# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#
# This file is part of DOS64.
# Copyright (c) 2026 Natalia Portillo.
#
# Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
# <https://llvm.org/LICENSE.txt> for the license and its exceptions.
#
# libmbedcrypto_driver: mbedTLS's primitives for loadable drivers, without SIMD and with the kernel's memory, configured
# by driver_config.h (D148). MBEDTLS_SOURCE is mbedTLS's source tree.

cmake_minimum_required(VERSION 3.25)
project(libmbedcrypto_driver LANGUAGES C)

set(library "${MBEDTLS_SOURCE}/library")

add_library(mbedcrypto_driver STATIC
    platform.c
    string.c
    strlen.c
    "${library}/aes.c"
    "${library}/bignum.c"
    "${library}/bignum_core.c"
    "${library}/ccm.c"
    "${library}/cipher.c"
    "${library}/cipher_wrap.c"
    "${library}/cmac.c"
    "${library}/constant_time.c"
    "${library}/gcm.c"
    "${library}/md.c"
    "${library}/md5.c"
    "${library}/platform.c"
    "${library}/platform_util.c"
    "${library}/sha1.c"
    "${library}/sha256.c"
    "${library}/sha512.c")
target_include_directories(mbedcrypto_driver PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}" "${MBEDTLS_SOURCE}/include"
                                                     "${library}")
target_compile_definitions(mbedcrypto_driver PRIVATE "MBEDTLS_CONFIG_FILE=\"driver_config.h\"")
target_compile_options(mbedcrypto_driver PRIVATE -ffreestanding -mgeneral-regs-only -mno-stack-arg-probe)
set_target_properties(mbedcrypto_driver PROPERTIES C_STANDARD 17)

# libmbedtls_driver: all of mbedTLS that driver_tls_config.h asks for, each source compiling to nothing when its
# module is left out, for drivers that need TLS and certificates (D288).
file(GLOB tls_sources "${library}/*.c")
add_library(mbedtls_driver STATIC platform.c string.c format.c strchr.c strncmp.c strncpy.c strstr.c ${tls_sources})
target_include_directories(mbedtls_driver PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}" "${MBEDTLS_SOURCE}/include"
                                                  "${library}")
target_compile_definitions(mbedtls_driver PRIVATE "MBEDTLS_CONFIG_FILE=\"driver_tls_config.h\"")
target_compile_options(mbedtls_driver PRIVATE -ffreestanding -mgeneral-regs-only -mno-stack-arg-probe)
set_target_properties(mbedtls_driver PROPERTIES C_STANDARD 17)

install(TARGETS mbedcrypto_driver mbedtls_driver ARCHIVE DESTINATION lib)
install(FILES driver_config.h driver_tls_config.h DESTINATION include/mbedtls)