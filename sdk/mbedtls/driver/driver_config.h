// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
 * <https://llvm.org/LICENSE.txt> for the license and its exceptions.
 */
/**
 * @file driver_config.h
 * @brief mbedTLS's configuration for loadable drivers: libmbedcrypto_driver's primitives, without SIMD.
 *
 * Drivers run in the kernel, built with -mgeneral-regs-only and without a C library: this configuration has only the
 * primitives a driver such as SMB.SYS needs (hashes, AES and its modes, CMAC, through the md and cipher layers, and
 * the big numbers of AFP.IFS's Diffie-Hellman logons), no PSA, no AES-NI or other vector code, and memory from the
 * kernel through mbedTLS's platform layer. A driver compiles with -DMBEDTLS_CONFIG_FILE="<mbedtls/driver_config.h>"
 * and links libmbedcrypto_driver.
 */

#ifndef DOS64_MBEDTLS_DRIVER_CONFIG_H
#define DOS64_MBEDTLS_DRIVER_CONFIG_H

#define MBEDTLS_AES_C
#define MBEDTLS_CCM_C
#define MBEDTLS_CIPHER_C
#define MBEDTLS_CIPHER_MODE_CBC
#define MBEDTLS_CIPHER_MODE_CTR
#define MBEDTLS_CMAC_C
#define MBEDTLS_GCM_C
#define MBEDTLS_MD_C
#define MBEDTLS_MD5_C
#define MBEDTLS_SHA1_C
#define MBEDTLS_SHA224_C
#define MBEDTLS_SHA256_C
#define MBEDTLS_SHA384_C
#define MBEDTLS_SHA512_C

// Big numbers, for AFP.IFS's Diffie-Hellman logons (D398).
#define MBEDTLS_BIGNUM_C
#define MBEDTLS_NO_UDBL_DIVISION  // No 128-bit division: drivers link no compiler runtime.

// Memory from the kernel; no stdio, no time.
#define MBEDTLS_PLATFORM_C
#define MBEDTLS_PLATFORM_MEMORY
#define MBEDTLS_PLATFORM_NO_STD_FUNCTIONS
#define MBEDTLS_PLATFORM_STD_CALLOC dos64_mbedtls_calloc
#define MBEDTLS_PLATFORM_STD_FREE   dos64_mbedtls_free

#include <stddef.h>

void *dos64_mbedtls_calloc(size_t count, size_t size);
void  dos64_mbedtls_free(void *block);

#endif