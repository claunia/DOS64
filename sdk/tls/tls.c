// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
 * <https://llvm.org/LICENSE.txt> for the license and its exceptions.
 */
/**
 * @file tls.c
 * @brief <dos64/tls.h>: mbedTLS over a DOS64 socket, with root certificates from a PEM file.
 *
 * The session holds mbedTLS's state: its random generator, seeded from the processor through libdos64's entropy
 * source, its configuration, the root certificates, and the TLS context, whose input and output go through the
 * socket with dos64_send() and dos64_receive(). TLS 1.2 and 1.3 are offered, as mbedTLS's defaults have them. A
 * refused certificate is told apart from other failures: dos64_tls_error() says why it was refused.
 */

#include <dos64/dos64.h>
#include <dos64/tls.h>
#include <mbedtls/ctr_drbg.h>
#include <mbedtls/entropy.h>
#include <mbedtls/error.h>
#include <mbedtls/net_sockets.h>
#include <mbedtls/ssl.h>
#include <mbedtls/x509_crt.h>
#include <psa/crypto.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CA_MAX (4 * 1024 * 1024)  ///< The largest root certificate file read: Mozilla's is about 220 KiB.

struct dos64_tls
{
    int64_t                  socket;
    mbedtls_entropy_context  entropy;
    mbedtls_ctr_drbg_context random;
    mbedtls_ssl_config       config;
    mbedtls_x509_crt         roots;
    mbedtls_ssl_context      ssl;
    mbedtls_ssl_session      session;  ///< For dos64_tls_connect_resuming(), once the handshake is done.
    int                      has_session;
    uint32_t                 refused;  ///< The certificate check's flags, when it failed.
};

static char ca_path[260];

/** The last refused certificate's flags, for dos64_tls_error(): set before the session that knew them is freed. */
static uint32_t last_refused;

const char *dos64_tls_ca_file(void)
{
    const char *named = getenv("SSL_CERT_FILE");

    if(named && *named) return named;

    // The shell's COMSPEC is on the boot drive.
    const char *comspec = getenv("COMSPEC");
    char        drive   = comspec && comspec[0] && comspec[1] == ':' ? comspec[0] : 'C';

    snprintf(ca_path, sizeof(ca_path), "%c:\\DOS64\\CERTS\\CACERT.PEM", drive);
    return ca_path;
}

static int send_socket(void *context, const unsigned char *data, size_t length)
{
    int64_t sent = dos64_send(*(int64_t *)context, data, length);

    return sent < 0 ? MBEDTLS_ERR_NET_SEND_FAILED : (int)sent;
}

static int receive_socket(void *context, unsigned char *data, size_t length)
{
    int64_t got = dos64_receive(*(int64_t *)context, data, length);

    if(got == -DOS64_E_TIMED_OUT) return MBEDTLS_ERR_SSL_TIMEOUT;

    return got < 0 ? MBEDTLS_ERR_NET_RECV_FAILED : (int)got;
}

/** Reads the root certificates of PEM file @p path: 0, or a negative mbedTLS error. */
static int load_roots(mbedtls_x509_crt *roots, const char *path)
{
    FILE *file = fopen(path, "rb");

    if(!file) return MBEDTLS_ERR_X509_FILE_IO_ERROR;

    unsigned char *text   = malloc(CA_MAX + 1);
    size_t         length = text ? fread(text, 1, CA_MAX, file) : 0;

    fclose(file);

    if(!text) return MBEDTLS_ERR_X509_ALLOC_FAILED;

    // PEM is parsed with its terminating zero counted.
    text[length] = 0;

    int r = mbedtls_x509_crt_parse(roots, text, length + 1);

    free(text);

    // A few certificates mbedTLS does not take still leave the others: only none at all is a failure.
    return r < 0 ? r : roots->raw.len ? 0 : MBEDTLS_ERR_X509_INVALID_FORMAT;
}

static void free_tls(dos64_tls *tls)
{
    mbedtls_ssl_free(&tls->ssl);
    mbedtls_ssl_session_free(&tls->session);
    mbedtls_ssl_config_free(&tls->config);
    mbedtls_x509_crt_free(&tls->roots);
    mbedtls_ctr_drbg_free(&tls->random);
    mbedtls_entropy_free(&tls->entropy);
    free(tls);
}

dos64_tls *dos64_tls_connect_resuming(int64_t socket, const char *host, const char *ca_file, unsigned flags,
                                      const dos64_tls *earlier, int *error)
{
    static const char personal[] = "DOS64 TLS";
    dos64_tls        *tls        = calloc(1, sizeof(*tls));
    int               r;

    if(!tls)
    {
        *error = MBEDTLS_ERR_SSL_ALLOC_FAILED;
        return NULL;
    }

    tls->socket = socket;
    mbedtls_entropy_init(&tls->entropy);
    mbedtls_ctr_drbg_init(&tls->random);
    mbedtls_ssl_config_init(&tls->config);
    mbedtls_x509_crt_init(&tls->roots);
    mbedtls_ssl_init(&tls->ssl);
    mbedtls_ssl_session_init(&tls->session);

    // TLS 1.3 keeps its keys in PSA, which must be started first.
    if((r = (int)psa_crypto_init()) != PSA_SUCCESS)
        r = MBEDTLS_ERR_SSL_HW_ACCEL_FAILED;
    else if(!(r = mbedtls_ctr_drbg_seed(&tls->random, mbedtls_entropy_func, &tls->entropy,
                                        (const unsigned char *)personal, sizeof(personal) - 1)) &&
            !(r = mbedtls_ssl_config_defaults(&tls->config, MBEDTLS_SSL_IS_CLIENT, MBEDTLS_SSL_TRANSPORT_STREAM,
                                              MBEDTLS_SSL_PRESET_DEFAULT)) &&
            !(flags & DOS64_TLS_NO_VERIFY))
        r = load_roots(&tls->roots, ca_file ? ca_file : dos64_tls_ca_file());

    if(!r)
    {
        mbedtls_ssl_conf_rng(&tls->config, mbedtls_ctr_drbg_random, &tls->random);
        mbedtls_ssl_conf_authmode(&tls->config,
                                  flags & DOS64_TLS_NO_VERIFY ? MBEDTLS_SSL_VERIFY_NONE : MBEDTLS_SSL_VERIFY_REQUIRED);
        mbedtls_ssl_conf_ca_chain(&tls->config, &tls->roots, NULL);

        if(!(r = mbedtls_ssl_setup(&tls->ssl, &tls->config)) && !(r = mbedtls_ssl_set_hostname(&tls->ssl, host)) &&
           earlier && earlier->has_session)
            r = mbedtls_ssl_set_session(&tls->ssl, &earlier->session);
    }

    if(!r)
    {
        mbedtls_ssl_set_bio(&tls->ssl, &tls->socket, send_socket, receive_socket, NULL);

        while((r = mbedtls_ssl_handshake(&tls->ssl)) == MBEDTLS_ERR_SSL_WANT_READ || r == MBEDTLS_ERR_SSL_WANT_WRITE);
    }

    if(r)
    {
        last_refused = r == MBEDTLS_ERR_X509_CERT_VERIFY_FAILED ? mbedtls_ssl_get_verify_result(&tls->ssl) : 0;
        *error       = r;
        free_tls(tls);
        return NULL;
    }

    tls->has_session = mbedtls_ssl_get_session(&tls->ssl, &tls->session) == 0;
    *error           = 0;
    return tls;
}

dos64_tls *dos64_tls_connect(int64_t socket, const char *host, const char *ca_file, unsigned flags, int *error)
{ return dos64_tls_connect_resuming(socket, host, ca_file, flags, NULL, error); }

int64_t dos64_tls_send(dos64_tls *tls, const void *data, size_t length)
{
    const unsigned char *at   = data;
    size_t               sent = 0;

    while(sent < length)
    {
        int r = mbedtls_ssl_write(&tls->ssl, at + sent, length - sent);

        if(r == MBEDTLS_ERR_SSL_WANT_READ || r == MBEDTLS_ERR_SSL_WANT_WRITE) continue;

        if(r < 0) return r;

        sent += (size_t)r;
    }

    return (int64_t)length;
}

int64_t dos64_tls_receive(dos64_tls *tls, void *data, size_t length)
{
    for(;;)
    {
        int r = mbedtls_ssl_read(&tls->ssl, data, length);

        // TLS 1.3's tickets come between records, and the server's close_notify ends the data.
        if(r == MBEDTLS_ERR_SSL_WANT_READ || r == MBEDTLS_ERR_SSL_WANT_WRITE ||
           r == MBEDTLS_ERR_SSL_RECEIVED_NEW_SESSION_TICKET)
            continue;

        if(r == MBEDTLS_ERR_SSL_PEER_CLOSE_NOTIFY) return 0;

        return r;
    }
}

void dos64_tls_close(dos64_tls *tls)
{
    if(!tls) return;

    mbedtls_ssl_close_notify(&tls->ssl);
    free_tls(tls);
}

const char *dos64_tls_version(const dos64_tls *tls) { return mbedtls_ssl_get_version(&tls->ssl); }

const char *dos64_tls_cipher(const dos64_tls *tls) { return mbedtls_ssl_get_ciphersuite(&tls->ssl); }

void dos64_tls_error(int error, char *text, size_t size)
{
    if(error == MBEDTLS_ERR_X509_CERT_VERIFY_FAILED && last_refused)
    {
        int n = snprintf(text, size, "the server's certificate was refused:");

        if(n >= 0 && (size_t)n < size) mbedtls_x509_crt_verify_info(text + n, size - (size_t)n, " ", last_refused);

        // verify_info ends each reason with a new line: the last one goes.
        size_t length = strlen(text);

        while(length && (text[length - 1] == '\n' || text[length - 1] == ' ')) text[--length] = '\0';

        return;
    }

    if(error == MBEDTLS_ERR_X509_FILE_IO_ERROR)
    {
        snprintf(text, size, "the root certificates' file cannot be read");
        return;
    }

    mbedtls_strerror(error, text, size);
}