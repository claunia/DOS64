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
 * names another, plus every other .PEM file there: the root certificates the user imported, such as a company's own
 * CA's) and the host name it is given, which it also sends (SNI). A certificate that fails the check is still taken
 * when the user accepted it for that host and port: dos64_tls_refused() describes a refused one, and
 * dos64_tls_accept() accepts it, for the program's run or always, in \DOS64\CERTS\ACCEPTED.TXT. Data then goes
 * through dos64_tls_send() and dos64_tls_receive(). The socket stays the program's: dos64_tls_close() ends TLS on it,
 * and the program closes it. Link libdos64tls with libmbedtls, libmbedx509 and libmbedcrypto.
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
#define DOS64_TLS_NO_VERIFY   0x0001  ///< The server's certificate is not checked: anyone can pretend to be the server.
/** The certificate is checked by dos64_tls_check(), when the program asks, not by the handshake. */
#define DOS64_TLS_CHECK_LATER 0x0002

    /**
     * Runs TLS's handshake on connected stream socket @p socket with server @p host (its name, for SNI and for the
     * certificate's check), on port @p port (which the user's acceptances are for). @p ca_file names the root
     * certificates' PEM file, NULL for DOS64's and the imported ones. Returns the session, or NULL with a negative
     * mbedTLS error in @p error, which dos64_tls_error() describes: MBEDTLS_ERR_X509_CERT_VERIFY_FAILED when the
     * certificate was refused, which dos64_tls_refused() then describes.
     */
    dos64_tls *dos64_tls_connect(int64_t socket, const char *host, uint16_t port, const char *ca_file, unsigned flags,
                                 int *error);

    /**
     * Like dos64_tls_connect(), resuming the session of @p earlier, as FTPS servers want for data connections: its
     * newest, since TLS 1.3 servers send theirs after the handshake, as tickets that may each be used once. Without
     * an earlier session to resume, a full handshake.
     */
    dos64_tls *dos64_tls_connect_resuming(int64_t socket, const char *host, uint16_t port, const char *ca_file,
                                          unsigned flags, dos64_tls *earlier, int *error);

    /**
     * Checks the certificate of a session made with DOS64_TLS_CHECK_LATER, as dos64_tls_connect() does: 0 when it
     * passed its check or was accepted, MBEDTLS_ERR_X509_CERT_VERIFY_FAILED when not, which dos64_tls_refused() then
     * describes. The session stays the program's, to close or to use anyway.
     */
    int dos64_tls_check(dos64_tls *tls);

    /** Sends all of @p length bytes: @p length, or a negative mbedTLS error. */
    int64_t dos64_tls_send(dos64_tls *tls, const void *data, size_t length);

    /** Receives up to @p length bytes, waiting for some: the bytes received, 0 at the end, or a negative error. */
    int64_t dos64_tls_receive(dos64_tls *tls, void *data, size_t length);

    /**
     * The bytes received and decrypted that wait to be read, or 1 when only records received but not decrypted yet
     * wait, as when one read of the socket brought several: the socket has none of them to tell of, so a program that
     * waits for it to be readable first asks here.
     */
    size_t dos64_tls_pending(const dos64_tls *tls);

    /** Ends TLS on the socket, telling the server, and frees the session; the socket stays open, the program's. */
    void dos64_tls_close(dos64_tls *tls);

    /** The protocol and the cipher suite agreed, such as "TLSv1.3" and "TLS1-3-AES-256-GCM-SHA384". */
    const char *dos64_tls_version(const dos64_tls *tls);
    const char *dos64_tls_cipher(const dos64_tls *tls);

    /** Describes @p error, a negative mbedTLS error, in @p text: why the certificate was refused, when it was. */
    void dos64_tls_error(int error, char *text, size_t size);

    /** A certificate the check refused, as dos64_tls_refused() describes it, for the user to accept it or not. */
    typedef struct
    {
        char     host[256];  ///< The server it was refused for, and its port.
        uint16_t port;
        char     subject[256];    ///< Whom it names, such as "CN=nas.example, O=Example".
        char     issuer[256];     ///< Who signed it: its subject itself when it is self-signed.
        char     valid_from[20];  ///< "YYYY-MM-DD hh:mm:ss", UTC.
        char     valid_to[20];
        uint8_t  fingerprint[32];  ///< Its SHA-256, which an acceptance names.
        char     why[256];         ///< Why it was refused, such as "the certificate is not correctly signed".
        int      changed;          ///< Another certificate was accepted for this host and port: it may be an attack.
    } dos64_tls_certificate;

    /// dos64_tls_accept()'s lengths.
#define DOS64_TLS_ACCEPT_ONCE   0  ///< For this program's run.
#define DOS64_TLS_ACCEPT_ALWAYS 1  ///< Saved in \DOS64\CERTS\ACCEPTED.TXT, for every program.

    /** Describes the certificate the last dos64_tls_connect() refused: 1, or 0 when it refused none. */
    int dos64_tls_refused(dos64_tls_certificate *certificate);

    /**
     * Accepts @p certificate, as dos64_tls_refused() described it, for its host and port, in place of any other
     * accepted for them, DOS64_TLS_ACCEPT_ONCE or _ALWAYS: 0, or a negative DOS64 error when it cannot be saved. The
     * program then connects again.
     */
    int64_t dos64_tls_accept(const dos64_tls_certificate *certificate, int how);

    /** Writes @p fingerprint as browsers show it, "AB:CD:...": 96 bytes with the terminating zero. */
    void dos64_tls_fingerprint(const uint8_t fingerprint[32], char *text, size_t size);

    /** The default root certificates' file: %SSL_CERT_FILE%, else \DOS64\CERTS\CACERT.PEM on the boot drive. */
    const char *dos64_tls_ca_file(void);

    /**
     * Gives @p add the root certificates DOS64 trusts, for a TLS client of its own: dos64_tls_ca_file() and every
     * other .PEM file in \DOS64\CERTS, one call a file, its PEM text with the terminating zero counted in @p length.
     * Returns the files given, or a negative DOS64 error when there is no memory to read them.
     */
    int dos64_tls_roots(void (*add)(void *context, const unsigned char *pem, size_t length), void *context);

    /**
     * Whether the user accepted the certificate of SHA-256 @p fingerprint for server @p host and port @p port, once or
     * always, as dos64_tls_accept() keeps it: for a TLS client of its own, when the check fails. 1 or 0.
     */
    int dos64_tls_accepted(const char *host, uint16_t port, const uint8_t fingerprint[32]);

#ifdef __cplusplus
}
#endif

#endif