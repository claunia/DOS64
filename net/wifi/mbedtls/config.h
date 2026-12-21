// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful, but
 * WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the GNU
 * General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program. If not, see <https://www.gnu.org/licenses/>.
 */
/**
 * @file config.h
 * @brief mbedTLS's configuration in the kernel, for the 802.11 layer's WPA2-Personal and WPA3-Personal (D289, D291,
 * D295).
 *
 * Only the primitives they need: SHA-1, SHA-256 and their HMACs through the md layer, PBKDF2 (pkcs5), AES, CCM, CMAC
 * and AES's key wrap (nist_kw) through the cipher layer; for SAE, the bignum and elliptic curve modules with NIST's
 * P-256, group 19, alone, and its fast reduction. As the drivers' configuration, sdk/mbedtls/driver/driver_config.h,
 * has it: no PSA, no AES-NI or other vector code, as the kernel is built with -mgeneral-regs-only, and memory from the
 * kernel's heap through mbedTLS's platform layer (platform.c).
 */

#ifndef DOS64_KERNEL_MBEDTLS_CONFIG_H
#define DOS64_KERNEL_MBEDTLS_CONFIG_H

#define MBEDTLS_AES_C
#define MBEDTLS_BIGNUM_C
#define MBEDTLS_CCM_C
#define MBEDTLS_CIPHER_C
#define MBEDTLS_CMAC_C
#define MBEDTLS_ECP_C
#define MBEDTLS_ECP_DP_SECP256R1_ENABLED
#define MBEDTLS_ECP_NIST_OPTIM
#define MBEDTLS_MD_C
#define MBEDTLS_NIST_KW_C
#define MBEDTLS_PKCS5_C
#define MBEDTLS_SHA1_C
#define MBEDTLS_SHA256_C

// The bignums' multiplications in assembly, with general registers only; and no 128-bit division, which would call
// the compiler's run time, which the kernel does not have.
#define MBEDTLS_HAVE_ASM
#define MBEDTLS_NO_UDBL_DIVISION

// Smaller tables: AES's are computed into RAM once rather than kept in the image.
#define MBEDTLS_AES_FEWER_TABLES

// Memory from the kernel; no stdio, no time.
#define MBEDTLS_PLATFORM_C
#define MBEDTLS_PLATFORM_MEMORY
#define MBEDTLS_PLATFORM_NO_STD_FUNCTIONS
#define MBEDTLS_PLATFORM_STD_CALLOC dos64_wifi_mbedtls_calloc
#define MBEDTLS_PLATFORM_STD_FREE   dos64_wifi_mbedtls_free

#include <stddef.h>

void *dos64_wifi_mbedtls_calloc(size_t count, size_t size);
void  dos64_wifi_mbedtls_free(void *block);

#endif