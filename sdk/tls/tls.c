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
 * socket with dos64_send() and dos64_receive(). TLS 1.2 and 1.3 are offered, as mbedTLS's defaults have them.
 *
 * The certificate is checked with mbedTLS's optional mode, so that the handshake ends even when it fails the check;
 * before any data goes, such a certificate is then taken only when its SHA-256 is the one the user accepted for the
 * server's host and port, for the program's run (a list in memory) or always (\DOS64\CERTS\ACCEPTED.TXT, whose
 * format store.c reads and writes). Otherwise the connection fails, and dos64_tls_refused() describes the refused
 * certificate, for the program to ask the user. The root certificates are DOS64's file plus every other .PEM file
 * in \DOS64\CERTS: copying a company CA's certificate there imports it.
 */

#include <dos64.h>
#include <dos64/tls.h>
#include <mbedtls/ctr_drbg.h>
#include <mbedtls/entropy.h>
#include <mbedtls/error.h>
#include <mbedtls/net_sockets.h>
#include <mbedtls/sha256.h>
#include <mbedtls/ssl.h>
#include <mbedtls/x509_crt.h>
#include <psa/crypto.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "store.h"

#define CA_MAX    (4 * 1024 * 1024)  ///< The largest root certificate file read: Mozilla's is about 220 KiB.
#define STORE_MAX (256 * 1024)       ///< The largest ACCEPTED.TXT read.
#define ONCE_MAX  16                 ///< Certificates accepted for the program's run, at most.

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
    uint32_t                 refused;    ///< The certificate check's flags, when it failed.
    char                     host[256];  ///< The server, and its port, for dos64_tls_check().
    uint16_t                 port;
};

static char ca_path[260];

/** The last refused certificate's flags, for dos64_tls_error(): set before the session that knew them is freed. */
static uint32_t last_refused;

/** The last refused certificate, for dos64_tls_refused(), when has_refused. */
static dos64_tls_certificate refused;
static int                   has_refused;

/** The certificates accepted for the program's run, the oldest replaced first when the list is full. */
static struct
{
    char     host[256];
    uint16_t port;
    uint8_t  fingerprint[32];
} once[ONCE_MAX];

static unsigned once_count, once_next;

static int same_text(const char *a, const char *b)
{
    for(;; a++, b++)
    {
        int x = *a >= 'a' && *a <= 'z' ? *a - 32 : *a, y = *b >= 'a' && *b <= 'z' ? *b - 32 : *b;

        if(x != y) return 0;

        if(!x) return 1;
    }
}

/** The path of @p name in the boot drive's \DOS64\CERTS, where the shell's COMSPEC is. */
static void certs_path(char *path, size_t size, const char *name)
{
    const char *comspec = getenv("COMSPEC");
    char        drive   = comspec && comspec[0] && comspec[1] == ':' ? comspec[0] : 'C';

    snprintf(path, size, "%c:\\DOS64\\CERTS\\%s", drive, name);
}

const char *dos64_tls_ca_file(void)
{
    const char *named = getenv("SSL_CERT_FILE");

    if(named && *named) return named;

    certs_path(ca_path, sizeof(ca_path), "CACERT.PEM");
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

/** The text of PEM file @p path, its length with its terminating zero in @p length: NULL when it cannot be read. */
static unsigned char *read_pem(const char *path, size_t *length)
{
    FILE *file = fopen(path, "rb");

    if(!file) return NULL;

    unsigned char *text = malloc(CA_MAX + 1);

    *length = text ? fread(text, 1, CA_MAX, file) : 0;
    fclose(file);

    // PEM is parsed with its terminating zero counted.
    if(text) text[(*length)++] = 0;

    return text;
}

/** Adds the root certificates of PEM file @p path: 0, or a negative mbedTLS error. */
static int add_roots(mbedtls_x509_crt *roots, const char *path)
{
    size_t         length;
    unsigned char *text = read_pem(path, &length);

    if(!text) return MBEDTLS_ERR_X509_FILE_IO_ERROR;

    int r = mbedtls_x509_crt_parse(roots, text, length);

    free(text);
    return r < 0 ? r : 0;
}

/** Calls @p each with every .PEM file in \DOS64\CERTS but @p bundle. */
static void imported(const char *bundle, void (*each)(const char *path, void *context), void *context)
{
    char            pattern[300], path[300];
    dos64_find_data found;

    certs_path(pattern, sizeof(pattern), "*.PEM");

    int64_t search = dos64_find_first(pattern, 0, &found);

    for(int64_t more = search; more >= 0; more = dos64_find_next(search, &found))
    {
        certs_path(path, sizeof(path), found.name);

        if(!same_text(path, bundle)) each(path, context);
    }

    if(search >= 0) dos64_find_close(search);
}

static void add_imported(const char *path, void *context) { add_roots(context, path); }

/** dos64_tls_roots()'s receiver, and the files it was given. */
typedef struct
{
    void (*add)(void *context, const unsigned char *pem, size_t length);
    void *context;
    int   given;
} receiver;

static void give_file(const char *path, void *context)
{
    receiver      *r = context;
    size_t         length;
    unsigned char *text = read_pem(path, &length);

    if(!text) return;

    r->add(r->context, text, length);
    r->given++;
    free(text);
}

int dos64_tls_roots(void (*add)(void *context, const unsigned char *pem, size_t length), void *context)
{
    receiver    r      = {add, context, 0};
    const char *bundle = dos64_tls_ca_file();

    give_file(bundle, &r);
    imported(bundle, give_file, &r);
    return r.given;
}

/**
 * Reads the root certificates: @p ca_file's alone when it is given, else DOS64's and the imported ones, every other
 * .PEM file in \DOS64\CERTS. 0, or a negative mbedTLS error when there are none.
 */
static int load_roots(mbedtls_x509_crt *roots, const char *ca_file)
{
    if(ca_file)
    {
        int r = add_roots(roots, ca_file);

        return r ? r : roots->raw.len ? 0 : MBEDTLS_ERR_X509_INVALID_FORMAT;
    }

    const char *bundle = dos64_tls_ca_file();
    int         r      = add_roots(roots, bundle);

    imported(bundle, add_imported, roots);

    // A few certificates mbedTLS does not take still leave the others: only none at all is a failure.
    return roots->raw.len ? 0 : r ? r : MBEDTLS_ERR_X509_INVALID_FORMAT;
}

/** Reads ACCEPTED.TXT into a new buffer, its length in @p length: NULL when there is none. */
static char *read_store(size_t *length)
{
    char path[300];

    certs_path(path, sizeof(path), "ACCEPTED.TXT");

    FILE *file = fopen(path, "rb");

    if(!file) return NULL;

    char *text = malloc(STORE_MAX);

    *length = text ? fread(text, 1, STORE_MAX, file) : 0;
    fclose(file);
    return text;
}

/**
 * Whether the user accepted the certificate of SHA-256 @p fingerprint for @p host and @p port; *@p changed tells
 * whether another one was.
 */
static int accepted(const char *host, uint16_t port, const uint8_t fingerprint[32], int *changed)
{
    uint8_t saved[32];
    int     found = 0;

    // An acceptance for the program's run comes before the saved one: it may be newer.
    for(unsigned i = 0; i < once_count && !found; i++)
        if(once[i].port == port && same_text(once[i].host, host))
        {
            memcpy(saved, once[i].fingerprint, sizeof(saved));
            found = 1;
        }

    if(!found)
    {
        size_t length = 0;
        char  *text   = read_store(&length);

        found = text && tls_store_find(text, length, host, port, saved);
        free(text);
    }

    *changed = found && memcmp(saved, fingerprint, sizeof(saved)) != 0;
    return found && !*changed;
}

int dos64_tls_accepted(const char *host, uint16_t port, const uint8_t fingerprint[32])
{
    int changed;

    return accepted(host, port, fingerprint, &changed);
}

static void date_of(char *text, size_t size, const mbedtls_x509_time *time)
{
    snprintf(text, size, "%04d-%02d-%02d %02d:%02d:%02d", time->year, time->mon, time->day, time->hour, time->min,
             time->sec);
}

/** Keeps the description of @p peer, refused for @p flags, for dos64_tls_refused(). */
static void describe(const mbedtls_x509_crt *peer, const char *host, uint16_t port, const uint8_t fingerprint[32],
                     uint32_t flags, int changed)
{
    memset(&refused, 0, sizeof(refused));
    snprintf(refused.host, sizeof(refused.host), "%s", host);
    refused.port = port;
    mbedtls_x509_dn_gets(refused.subject, sizeof(refused.subject), &peer->subject);
    mbedtls_x509_dn_gets(refused.issuer, sizeof(refused.issuer), &peer->issuer);
    date_of(refused.valid_from, sizeof(refused.valid_from), &peer->valid_from);
    date_of(refused.valid_to, sizeof(refused.valid_to), &peer->valid_to);
    memcpy(refused.fingerprint, fingerprint, sizeof(refused.fingerprint));
    refused.changed = changed;

    // verify_info gives one reason a line: they are joined with semicolons.
    mbedtls_x509_crt_verify_info(refused.why, sizeof(refused.why), "", flags);

    size_t length = strlen(refused.why);

    while(length && refused.why[length - 1] == '\n') refused.why[--length] = '\0';

    for(char *at = refused.why; (at = strchr(at, '\n')) && length + 1 < sizeof(refused.why); length++)
    {
        memmove(at + 2, at + 1, strlen(at + 1) + 1);
        at[0] = ';';
        at[1] = ' ';
    }

    has_refused = 1;
}

/** After the handshake: 0 when the certificate passed its check or was accepted, else the refusal's error. */
static int check_peer(dos64_tls *tls, const char *host, uint16_t port)
{
    uint32_t flags = mbedtls_ssl_get_verify_result(&tls->ssl);

    if(!flags) return 0;

    const mbedtls_x509_crt *peer = mbedtls_ssl_get_peer_cert(&tls->ssl);
    uint8_t                 fingerprint[32];
    int                     changed = 0;

    last_refused = flags;

    if(!peer) return MBEDTLS_ERR_X509_CERT_VERIFY_FAILED;

    if(mbedtls_sha256(peer->raw.p, peer->raw.len, fingerprint, 0)) return MBEDTLS_ERR_X509_CERT_VERIFY_FAILED;

    if(accepted(host, port, fingerprint, &changed)) return 0;

    describe(peer, host, port, fingerprint, flags, changed);
    return MBEDTLS_ERR_X509_CERT_VERIFY_FAILED;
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

/** Keeps @p tls's session for dos64_tls_connect_resuming(): after the handshake, and for each TLS 1.3 ticket. */
static void keep_session(dos64_tls *tls)
{
    mbedtls_ssl_session fresh;

    mbedtls_ssl_session_init(&fresh);

    if(mbedtls_ssl_get_session(&tls->ssl, &fresh) == 0)
    {
        mbedtls_ssl_session_free(&tls->session);
        tls->session     = fresh;
        tls->has_session = 1;
    }
    else
        mbedtls_ssl_session_free(&fresh);
}

dos64_tls *dos64_tls_connect_resuming(int64_t socket, const char *host, uint16_t port, const char *ca_file,
                                      unsigned flags, dos64_tls *earlier, int *error)
{
    static const char personal[] = "DOS64 TLS";
    dos64_tls        *tls        = calloc(1, sizeof(*tls));
    int               r;

    if(!tls)
    {
        *error = MBEDTLS_ERR_SSL_ALLOC_FAILED;
        return NULL;
    }

    tls->socket  = socket;
    has_refused  = 0;
    last_refused = 0;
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
        r = load_roots(&tls->roots, ca_file);

    if(!r)
    {
        mbedtls_ssl_conf_rng(&tls->config, mbedtls_ctr_drbg_random, &tls->random);
        // Optional: a certificate that fails its check is refused by check_peer(), unless the user accepted it.
        mbedtls_ssl_conf_authmode(&tls->config,
                                  flags & DOS64_TLS_NO_VERIFY ? MBEDTLS_SSL_VERIFY_NONE : MBEDTLS_SSL_VERIFY_OPTIONAL);
        mbedtls_ssl_conf_ca_chain(&tls->config, &tls->roots, NULL);

#if defined(MBEDTLS_SSL_PROTO_TLS1_3) && defined(MBEDTLS_SSL_SESSION_TICKETS)
        // TLS 1.3 sessions are resumed with the tickets servers send after the handshake, which mbedTLS ignores
        // unless asked: keep_session() takes each.
        mbedtls_ssl_conf_tls13_enable_signal_new_session_tickets(&tls->config,
                                                                 MBEDTLS_SSL_TLS1_3_SIGNAL_NEW_SESSION_TICKETS_ENABLED);
#endif

        if(!(r = mbedtls_ssl_setup(&tls->ssl, &tls->config)) && !(r = mbedtls_ssl_set_hostname(&tls->ssl, host)) &&
           earlier && earlier->has_session)
            r = mbedtls_ssl_set_session(&tls->ssl, &earlier->session);
    }

    if(!r)
    {
        mbedtls_ssl_set_bio(&tls->ssl, &tls->socket, send_socket, receive_socket, NULL);

        while((r = mbedtls_ssl_handshake(&tls->ssl)) == MBEDTLS_ERR_SSL_WANT_READ || r == MBEDTLS_ERR_SSL_WANT_WRITE ||
              r == MBEDTLS_ERR_SSL_RECEIVED_NEW_SESSION_TICKET)
            if(r == MBEDTLS_ERR_SSL_RECEIVED_NEW_SESSION_TICKET) keep_session(tls);

        // Nothing is sent before the certificate is taken, unless the program checks it itself, later.
        if(!r && !(flags & (DOS64_TLS_NO_VERIFY | DOS64_TLS_CHECK_LATER)) && (r = check_peer(tls, host, port)))
            mbedtls_ssl_close_notify(&tls->ssl);
    }

    if(r)
    {
        if(r == MBEDTLS_ERR_X509_CERT_VERIFY_FAILED && !last_refused)
            last_refused = mbedtls_ssl_get_verify_result(&tls->ssl);

        *error = r;
        free_tls(tls);
        return NULL;
    }

    if(!tls->has_session) keep_session(tls);
    snprintf(tls->host, sizeof(tls->host), "%s", host);
    tls->port = port;
    *error    = 0;
    return tls;
}

dos64_tls *dos64_tls_connect(int64_t socket, const char *host, uint16_t port, const char *ca_file, unsigned flags,
                             int *error)
{ return dos64_tls_connect_resuming(socket, host, port, ca_file, flags, NULL, error); }

int64_t dos64_tls_send(dos64_tls *tls, const void *data, size_t length)
{
    const unsigned char *at   = data;
    size_t               sent = 0;

    while(sent < length)
    {
        int r = mbedtls_ssl_write(&tls->ssl, at + sent, length - sent);

        if(r == MBEDTLS_ERR_SSL_RECEIVED_NEW_SESSION_TICKET) keep_session(tls);

        if(r == MBEDTLS_ERR_SSL_WANT_READ || r == MBEDTLS_ERR_SSL_WANT_WRITE ||
           r == MBEDTLS_ERR_SSL_RECEIVED_NEW_SESSION_TICKET)
            continue;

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

        // TLS 1.3's tickets come between records, and are kept for resuming; the server's close_notify ends the data.
        if(r == MBEDTLS_ERR_SSL_RECEIVED_NEW_SESSION_TICKET) keep_session(tls);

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
    if(error == MBEDTLS_ERR_X509_CERT_VERIFY_FAILED && has_refused && refused.changed)
    {
        snprintf(text, size, "the server's certificate is not the one accepted for %s port %u: it may be an impostor",
                 refused.host, refused.port);
        return;
    }

    if(error == MBEDTLS_ERR_X509_CERT_VERIFY_FAILED && last_refused)
    {
        int n = snprintf(text, size, "the server's certificate was refused:");

        if(n >= 0 && (size_t)n < size) mbedtls_x509_crt_verify_info(text + n, size - (size_t)n, " ", last_refused);

        // verify_info ends each reason with a new line: the last one goes, and the others join the reasons.
        size_t length = strlen(text);

        while(length && (text[length - 1] == '\n' || text[length - 1] == ' ')) text[--length] = '\0';

        for(char *at = text; (at = strchr(at, '\n'));) *at = ';';

        return;
    }

    if(error == MBEDTLS_ERR_X509_FILE_IO_ERROR)
    {
        snprintf(text, size, "the root certificates' file cannot be read");
        return;
    }

    mbedtls_strerror(error, text, size);
}

int dos64_tls_refused(dos64_tls_certificate *certificate)
{
    if(has_refused) *certificate = refused;

    return has_refused;
}

void dos64_tls_fingerprint(const uint8_t fingerprint[32], char *text, size_t size)
{ tls_store_hex(fingerprint, text, size); }

int64_t dos64_tls_accept(const dos64_tls_certificate *certificate, int how)
{
    unsigned slot = 0;

    while(slot < once_count && !(once[slot].port == certificate->port && same_text(once[slot].host, certificate->host)))
        slot++;

    if(slot == once_count)
    {
        if(once_count < ONCE_MAX)
            slot = once_count++;
        else
        {
            slot      = once_next;
            once_next = (once_next + 1) % ONCE_MAX;
        }
    }

    snprintf(once[slot].host, sizeof(once[slot].host), "%s", certificate->host);
    once[slot].port = certificate->port;
    memcpy(once[slot].fingerprint, certificate->fingerprint, sizeof(once[slot].fingerprint));

    if(how != DOS64_TLS_ACCEPT_ALWAYS) return 0;

    static const char header[] =
        "; Certificates accepted by the user although no root certificate vouches for them:\r\n"
        "; host:port and the certificate's SHA-256 fingerprint.\r\n";
    size_t length = 0;
    char  *text   = read_store(&length);
    size_t size   = length + sizeof(header) + 512;
    char  *out    = malloc(size);

    if(!text)
    {
        // A new store starts with what it is.
        length = sizeof(header) - 1;
        text   = malloc(length);

        if(text) memcpy(text, header, length);
    }

    size_t written = text && out ? tls_store_set(text, length, certificate->host, certificate->port,
                                                 certificate->fingerprint, out, size)
                                 : 0;
    char   path[300];
    FILE  *file = NULL;

    free(text);
    certs_path(path, sizeof(path), "ACCEPTED.TXT");

    int64_t r = !written                                   ? -DOS64_E_NO_MEMORY
                : !(file = fopen(path, "wb"))              ? -DOS64_E_CANNOT_MAKE
                : fwrite(out, 1, written, file) != written ? -DOS64_E_WRITE_FAULT
                                                           : 0;

    if(file && fclose(file) && !r) r = -DOS64_E_WRITE_FAULT;

    free(out);
    return r;
}

int dos64_tls_check(dos64_tls *tls)
{
    has_refused  = 0;
    last_refused = 0;
    return check_peer(tls, tls->host, tls->port);
}

size_t dos64_tls_pending(const dos64_tls *tls)
{
    size_t decrypted = mbedtls_ssl_get_bytes_avail(&tls->ssl);

    // Records read from the socket along with others but not decrypted yet wait as well, and the socket tells
    // nothing of them: one byte stands for them, as their size is not known until they are decrypted.
    return decrypted ? decrypted : (size_t)mbedtls_ssl_check_pending(&tls->ssl);
}