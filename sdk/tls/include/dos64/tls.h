// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
 * <https://llvm.org/LICENSE.txt> for the license and its exceptions.
 */
/**
 * @file tls.h
 * @brief A TLS client over a DOS64 socket, for programs: mbedTLS, set up as DOS64 programs need it.
 *
 * dos64_tls_connect() runs TLS's handshake on a connected stream socket, checking the server's certificate against
 * the root certificates of a PEM file (DOS64's own, \DOS64\CERTS\CACERT.PEM on the boot drive, unless %SSL_CERT_FILE%
 * names another) and the host name it is given, which it also sends (SNI). Data then goes through dos64_tls_send()
 * and dos64_tls_receive(). The socket stays the program's: dos64_tls_close() ends TLS on it, and the program closes it.
 * Link libdos64tls with libmbedtls, libmbedx509 and libmbedcrypto.
 */

#ifndef DOS64_TLS_H
#define DOS64_TLS_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C"
{
#endif

    typedef struct dos64_tls dos64_tls;

    /// dos64_tls_connect()'s flags.
#define DOS64_TLS_NO_VERIFY 0x0001  ///< The server's certificate is not checked: anyone can pretend to be the server.

    /**
     * Runs TLS's handshake on connected stream socket @p socket with server @p host (its name, for SNI and for the
     * certificate's check). @p ca_file names the root certificates' PEM file, NULL for DOS64's. Returns the session,
     * or NULL with a negative mbedTLS error in @p error, which dos64_tls_error() describes.
     */
    dos64_tls *dos64_tls_connect(int64_t socket, const char *host, const char *ca_file, unsigned flags, int *error);

    /**
     * Like dos64_tls_connect(), resuming the session of @p earlier, as FTPS servers want for data connections. Without
     * an earlier session to resume, a full handshake.
     */
    dos64_tls *dos64_tls_connect_resuming(int64_t socket, const char *host, const char *ca_file, unsigned flags,
                                          const dos64_tls *earlier, int *error);

    /** Sends all of @p length bytes: @p length, or a negative mbedTLS error. */
    int64_t dos64_tls_send(dos64_tls *tls, const void *data, size_t length);

    /** Receives up to @p length bytes, waiting for some: the bytes received, 0 at the end, or a negative error. */
    int64_t dos64_tls_receive(dos64_tls *tls, void *data, size_t length);

    /** Ends TLS on the socket, telling the server, and frees the session; the socket stays open, the program's. */
    void dos64_tls_close(dos64_tls *tls);

    /** The protocol and the cipher suite agreed, such as "TLSv1.3" and "TLS1-3-AES-256-GCM-SHA384". */
    const char *dos64_tls_version(const dos64_tls *tls);
    const char *dos64_tls_cipher(const dos64_tls *tls);

    /** Describes @p error, a negative mbedTLS error, in @p text: why the certificate was refused, when it was. */
    void dos64_tls_error(int error, char *text, size_t size);

    /** The default root certificates' file: %SSL_CERT_FILE%, else \DOS64\CERTS\CACERT.PEM on the boot drive. */
    const char *dos64_tls_ca_file(void);

#ifdef __cplusplus
}
#endif

#endif