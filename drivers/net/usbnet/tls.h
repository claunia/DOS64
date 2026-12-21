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
 * @file tls.h
 * @brief The TLS of a lockdown session: a TLS 1.2 client on mbedTLS, over bytes its user carries.
 *
 * Once lockdown answers StartSession with EnableSessionSSL, the host is a TLS client on the same connection, which
 * shows the pairing record's host certificate and key, and does not check the iPhone's. Nothing here waits: the user
 * gives the connection's bytes to iphone_tls_input(), which takes the handshake as far as they go, and sends what TLS
 * writes through the function it gave. mbedTLS's types stay in tls.c, as its headers and the Linux driver interface's
 * do not go together.
 */

#ifndef DOS64_IPHONE_TLS_H
#define DOS64_IPHONE_TLS_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C"
{
#endif

    typedef struct iphone_tls iphone_tls;

    /** Sends all of the @p length bytes TLS wrote: false when it cannot. */
    typedef bool (*iphone_tls_send)(void *context, const uint8_t *data, uint32_t length);

    /** The random generator mbedTLS takes: 0, or an error. */
    typedef int (*iphone_tls_random)(void *context, unsigned char *out, size_t length);

    /**
     * A client that shows @p certificate and @p key, PEM of @p certificate_length and @p key_length bytes, and starts
     * its handshake, sending its ClientHello: NULL, with an mbedTLS error in @p error, when it cannot.
     */
    iphone_tls *iphone_tls_start(const char *certificate, size_t certificate_length, const char *key, size_t key_length,
                                 iphone_tls_send send, void *send_context, iphone_tls_random random,
                                 void *random_context, int *error);

    /**
     * Takes @p length bytes the connection brought: the handshake goes on, or the data is decrypted, to be read with
     * iphone_tls_read(). 0, or an mbedTLS error, as an alert of the iPhone's or a certificate it refused.
     */
    int iphone_tls_input(iphone_tls *t, const uint8_t *data, uint32_t length);

    /** Whether the handshake is done, so that data may be written. */
    bool iphone_tls_ready(const iphone_tls *t);

    /** Encrypts and sends @p length bytes, once the handshake is done: 0, or an mbedTLS error. */
    int iphone_tls_write(iphone_tls *t, const uint8_t *data, uint32_t length);

    /** Reads data decrypted: the bytes read, 0 when none waits, or an mbedTLS error. */
    int iphone_tls_read(iphone_tls *t, uint8_t *buffer, uint32_t size);

    /** Sends close_notify when it can, and frees @p t. */
    void iphone_tls_stop(iphone_tls *t);

#ifdef __cplusplus
}
#endif

#endif  // DOS64_IPHONE_TLS_H