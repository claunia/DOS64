// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
 * <https://llvm.org/LICENSE.txt> for the license and its exceptions.
 */
/**
 * @file driver_tls_config.h
 * @brief mbedTLS's configuration for loadable drivers that need TLS and certificates: libmbedtls_driver.
 *
 * Everything driver_config.h has, and RSA with its key generation, elliptic curves for ECDHE, ASN.1, PEM, X.509
 * certificates read and written, a CTR_DRBG the driver seeds from the kernel's generator, and a TLS 1.2 client, as
 * IPHETH.SYS needs to pair with an iPhone and open a session with it (D288). No PSA, no time, no sockets and no file
 * system: the driver gives TLS its records through callbacks, and the certificates their dates. A driver compiles with
 * -DMBEDTLS_CONFIG_FILE="<mbedtls/driver_tls_config.h>" and links libmbedtls_driver alone, as its structures differ
 * from libmbedcrypto_driver's.
 */

#ifndef DOS64_MBEDTLS_DRIVER_TLS_CONFIG_H
#define DOS64_MBEDTLS_DRIVER_TLS_CONFIG_H

// The primitives.
#define MBEDTLS_AES_C
#define MBEDTLS_CCM_C
#define MBEDTLS_CHACHA20_C
#define MBEDTLS_CHACHAPOLY_C
#define MBEDTLS_POLY1305_C
#define MBEDTLS_CIPHER_C
#define MBEDTLS_CIPHER_MODE_CBC
#define MBEDTLS_CIPHER_MODE_CTR
#define MBEDTLS_CIPHER_PADDING_PKCS7
#define MBEDTLS_GCM_C
#define MBEDTLS_MD_C
#define MBEDTLS_MD5_C
#define MBEDTLS_SHA1_C
#define MBEDTLS_SHA224_C
#define MBEDTLS_SHA256_C
#define MBEDTLS_SHA384_C
#define MBEDTLS_SHA512_C
#define MBEDTLS_CTR_DRBG_C

// Public keys: RSA, made here, and elliptic curves for ECDHE.
#define MBEDTLS_BIGNUM_C
#define MBEDTLS_NO_UDBL_DIVISION  // No 128-bit division: drivers link no compiler runtime.
#define MBEDTLS_GENPRIME
#define MBEDTLS_RSA_C
#define MBEDTLS_PKCS1_V15
#define MBEDTLS_PKCS1_V21
#define MBEDTLS_ECP_C
#define MBEDTLS_ECDH_C
#define MBEDTLS_ECDSA_C
#define MBEDTLS_ASN1_PARSE_C
#define MBEDTLS_ASN1_WRITE_C
#define MBEDTLS_ECP_DP_SECP256R1_ENABLED
#define MBEDTLS_ECP_DP_SECP384R1_ENABLED
#define MBEDTLS_ECP_DP_SECP521R1_ENABLED
#define MBEDTLS_ECP_DP_CURVE25519_ENABLED
#define MBEDTLS_ECP_NIST_OPTIM

// Keys and certificates, read and written.
#define MBEDTLS_OID_C
#define MBEDTLS_BASE64_C
#define MBEDTLS_PEM_PARSE_C
#define MBEDTLS_PEM_WRITE_C
#define MBEDTLS_PK_C
#define MBEDTLS_PK_PARSE_C
#define MBEDTLS_PK_WRITE_C
#define MBEDTLS_X509_USE_C
#define MBEDTLS_X509_CRT_PARSE_C
#define MBEDTLS_X509_CREATE_C
#define MBEDTLS_X509_CRT_WRITE_C

// A TLS 1.2 client.
#define MBEDTLS_SSL_TLS_C
#define MBEDTLS_SSL_CLI_C
#define MBEDTLS_SSL_PROTO_TLS1_2
#define MBEDTLS_SSL_ENCRYPT_THEN_MAC
#define MBEDTLS_SSL_EXTENDED_MASTER_SECRET
#define MBEDTLS_SSL_RENEGOTIATION
#define MBEDTLS_KEY_EXCHANGE_RSA_ENABLED
#define MBEDTLS_KEY_EXCHANGE_ECDHE_RSA_ENABLED
#define MBEDTLS_KEY_EXCHANGE_ECDHE_ECDSA_ENABLED
#define MBEDTLS_SSL_MAX_CONTENT_LEN 16384

// Memory from the kernel, and text through the kernel's dos64k_vformat() (format.c, driver ABI 14).
#define MBEDTLS_PLATFORM_C
#define MBEDTLS_PLATFORM_MEMORY
#define MBEDTLS_PLATFORM_NO_STD_FUNCTIONS
#define MBEDTLS_PLATFORM_STD_CALLOC     dos64_mbedtls_calloc
#define MBEDTLS_PLATFORM_STD_FREE       dos64_mbedtls_free
#define MBEDTLS_PLATFORM_SNPRINTF_MACRO dos64_mbedtls_snprintf

#include <stddef.h>

void *dos64_mbedtls_calloc(size_t count, size_t size);
void  dos64_mbedtls_free(void *block);
int   dos64_mbedtls_snprintf(char *buffer, size_t size, const char *format, ...);

#endif  // DOS64_MBEDTLS_DRIVER_TLS_CONFIG_H