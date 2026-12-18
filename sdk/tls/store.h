// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
 * <https://llvm.org/LICENSE.txt> for the license and its exceptions.
 */
/**
 * @file store.h
 * @brief The accepted certificates' store: the text of \DOS64\CERTS\ACCEPTED.TXT, read and changed in memory.
 *
 * Each line accepts one certificate for one server: "host:port", spaces, and the certificate's SHA-256 fingerprint
 * in 64 hexadecimal digits, with or without colons between the bytes. Empty lines, and lines starting with ';' or
 * '#', are comments. Host names compare without case. These functions make no system call, so that the SMB driver
 * and the host's unit tests can use them too.
 */

#ifndef DOS64_TLS_STORE_H
#define DOS64_TLS_STORE_H

#include <stddef.h>
#include <stdint.h>

#define TLS_STORE_FINGERPRINT 32  ///< A SHA-256 fingerprint's bytes.

/**
 * Looks for the certificate accepted for @p host and @p port in store @p text of @p length bytes: 1, with its
 * fingerprint in @p fingerprint, or 0 when none is.
 */
int tls_store_find(const char *text, size_t length, const char *host, unsigned port,
                   uint8_t fingerprint[TLS_STORE_FINGERPRINT]);

/**
 * Writes to @p out the store @p text with @p fingerprint accepted for @p host and @p port, in place of the
 * certificate accepted for them before, if any: the new length, or 0 when @p size is too small.
 */
size_t tls_store_set(const char *text, size_t length, const char *host, unsigned port,
                     const uint8_t fingerprint[TLS_STORE_FINGERPRINT], char *out, size_t size);

/** Writes @p fingerprint as 32 hexadecimal bytes separated by colons, as browsers show it: 96 bytes with the zero. */
void tls_store_hex(const uint8_t fingerprint[TLS_STORE_FINGERPRINT], char *text, size_t size);

#endif