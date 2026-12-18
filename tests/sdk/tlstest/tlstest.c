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
 * @file tlstest.c
 * @brief TLSTEST.EXE: checks the SDK's mbedTLS and <dos64/tls.h> on DOS64.
 *
 *     TLSTEST SELF                                      mbedTLS's self-tests, the entropy source's among them
 *     TLSTEST host[:port] [/HOST:name] [/CA:file] [/NOVERIFY] [/ACCEPT:ONCE|ALWAYS|NO]
 *                                                       a TLS connection (port 443 by default) and an HTTP request
 *
 * The connection checks the server's certificate against the root certificates of /CA:'s file, else DOS64's and the
 * imported ones, for /HOST:'s name, else the host's; /NOVERIFY checks nothing. A refused certificate is shown, and
 * the user asked whether to accept it once, always or not, unless /ACCEPT: answers; when accepted, it connects again.
 * It shows the version and cipher agreed and the first line of the server's answer. Each ends with "TLSTEST: passed" or
 * "TLSTEST: FAILED", and exit code 0 or 1.
 */

#include <ctype.h>
#include <dos64/dos64.h>
#include <dos64/tls.h>
#include <mbedtls/aes.h>
#include <mbedtls/base64.h>
#include <mbedtls/ccm.h>
#include <mbedtls/chachapoly.h>
#include <mbedtls/ctr_drbg.h>
#include <mbedtls/ecp.h>
#include <mbedtls/entropy.h>
#include <mbedtls/gcm.h>
#include <mbedtls/md5.h>
#include <mbedtls/rsa.h>
#include <mbedtls/sha1.h>
#include <mbedtls/sha256.h>
#include <mbedtls/sha512.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/** Whether @p text starts with @p prefix, case aside; the whole of it when @p whole. */
static int is(const char *text, const char *prefix, int whole)
{
    for(; *prefix; text++, prefix++)
        if(toupper((unsigned char)*text) != toupper((unsigned char)*prefix)) return 0;

    return !whole || !*text;
}

static int self_tests(void)
{
    static const struct
    {
        const char *name;
        int (*test)(int verbose);
    } tests[] = {
        {                       "MD5",        mbedtls_md5_self_test},
        {                     "SHA-1",       mbedtls_sha1_self_test},
        {                   "SHA-256",     mbedtls_sha256_self_test},
        {                   "SHA-512",     mbedtls_sha512_self_test},
        {                       "AES",        mbedtls_aes_self_test},
        {                       "GCM",        mbedtls_gcm_self_test},
        {                       "CCM",        mbedtls_ccm_self_test},
        {         "ChaCha20-Poly1305", mbedtls_chachapoly_self_test},
        {                    "Base64",     mbedtls_base64_self_test},
        {                  "CTR_DRBG",   mbedtls_ctr_drbg_self_test},
        {                       "RSA",        mbedtls_rsa_self_test},
        {                       "ECP",        mbedtls_ecp_self_test},
        {"Entropy (RDSEED or RDRAND)",    mbedtls_entropy_self_test},
    };

    int failed = 0;

    for(size_t i = 0; i < sizeof(tests) / sizeof(tests[0]); i++)
    {
        int r = tests[i].test(0);

        printf("%-28s %s\n", tests[i].name, r ? "FAILED" : "passed");
        failed |= r != 0;
    }

    return failed;
}

static int fail(const char *what, int error)
{
    char text[200];

    dos64_tls_error(error, text, sizeof(text));
    printf("TLSTEST: %s: %s (-0x%04X)\n", what, text, (unsigned)-error);
    return 1;
}

/** Shows refused certificate @p certificate and asks whether to accept it: a DOS64_TLS_ACCEPT_*, or -1 for no. */
static int ask(const dos64_tls_certificate *certificate, const char *answer)
{
    char fingerprint[96], line[16];

    dos64_tls_fingerprint(certificate->fingerprint, fingerprint, sizeof(fingerprint));
    printf("The certificate of %s port %u was refused: %s\n", certificate->host, certificate->port, certificate->why);

    if(certificate->changed) printf("It is NOT the certificate accepted for this server before.\n");

    printf("  Subject:     %s\n  Issuer:      %s\n  Valid:       %s to %s UTC\n  Fingerprint: %s\n",
           certificate->subject, certificate->issuer, certificate->valid_from, certificate->valid_to, fingerprint);

    if(!answer)
    {
        printf("Accept it once, always, or not (O/A/N)? ");
        fflush(stdout);
        answer = fgets(line, sizeof(line), stdin) ? line : "N";
    }
    else
        printf("Accepted: %s\n", answer);

    return toupper((unsigned char)*answer) == 'O'   ? DOS64_TLS_ACCEPT_ONCE
           : toupper((unsigned char)*answer) == 'A' ? DOS64_TLS_ACCEPT_ALWAYS
                                                    : -1;
}

static int connect_to(const char *target, const char *name, const char *ca, unsigned flags, const char *accept)
{
    char     host[256];
    unsigned port  = 443;
    char    *colon = NULL;

    snprintf(host, sizeof(host), "%s", target);

    if((colon = strchr(host, ':')))
    {
        *colon = '\0';
        port   = (unsigned)strtoul(colon + 1, NULL, 10);
    }

    uint32_t address;

    if(dos64_net_resolve(host, &address, 1) < 1)
    {
        printf("TLSTEST: %s cannot be found\n", host);
        return 1;
    }

    int64_t    s;
    dos64_tls *tls = NULL;

    // A second try follows a refused certificate the user accepted.
    for(int tries = 0; !tls; tries++)
    {
        s = dos64_socket(DOS64_SOCKET_STREAM);

        if(s < 0 || dos64_set_socket_option(s, DOS64_SOCKET_TIMEOUT, 10000) < 0 ||
           dos64_connect(s, address, (uint16_t)port) < 0)
        {
            printf("TLSTEST: cannot connect to %s port %u\n", host, port);
            return 1;
        }

        int error;

        if((tls = dos64_tls_connect(s, name ? name : host, (uint16_t)port, ca, flags, &error))) break;

        dos64_close_socket(s);

        dos64_tls_certificate certificate;
        int                   how;

        if(tries || !dos64_tls_refused(&certificate) || (how = ask(&certificate, accept)) < 0)
            return fail("the handshake failed", error);

        int64_t r = dos64_tls_accept(&certificate, how);

        if(r < 0)
        {
            printf("TLSTEST: the acceptance cannot be saved (error %lld)\n", (long long)-r);
            return 1;
        }
    }

    printf("%s, %s\n", dos64_tls_version(tls), dos64_tls_cipher(tls));

    char request[512];
    int  length = snprintf(request, sizeof(request), "GET / HTTP/1.0\r\nHost: %s\r\nConnection: close\r\n\r\n",
                           name ? name : host);
    char reply[512];

    int64_t r = dos64_tls_send(tls, request, (size_t)length);

    if(r < 0)
    {
        dos64_tls_close(tls);
        dos64_close_socket(s);
        return fail("cannot send", (int)r);
    }

    r = dos64_tls_receive(tls, reply, sizeof(reply) - 1);
    dos64_tls_close(tls);
    dos64_close_socket(s);

    if(r <= 0) return r < 0 ? fail("cannot receive", (int)r) : (printf("TLSTEST: no answer\n"), 1);

    reply[r]                      = '\0';
    reply[strcspn(reply, "\r\n")] = '\0';
    printf("%s\n", reply);
    return strncmp(reply, "HTTP/", 5) != 0;
}

int main(int argc, char **argv)
{
    const char *target = NULL, *name = NULL, *ca = NULL, *answer = NULL;
    unsigned    flags = 0;

    for(int i = 1; i < argc; i++)
        if(is(argv[i], "/HOST:", 0))
            name = argv[i] + 6;
        else if(is(argv[i], "/CA:", 0))
            ca = argv[i] + 4;
        else if(is(argv[i], "/ACCEPT:", 0))
            answer = argv[i] + 8;
        else if(is(argv[i], "/NOVERIFY", 1))
            flags |= DOS64_TLS_NO_VERIFY;
        else
            target = argv[i];

    if(!target)
    {
        printf("TLSTEST SELF\nTLSTEST host[:port] [/HOST:name] [/CA:file] [/NOVERIFY] [/ACCEPT:ONCE|ALWAYS|NO]\n");
        return 1;
    }

    int failed = is(target, "SELF", 1) ? self_tests() : connect_to(target, name, ca, flags, answer);

    printf("TLSTEST: %s\n", failed ? "FAILED" : "passed");
    return failed;
}