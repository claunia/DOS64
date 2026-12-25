// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
 * <https://llvm.org/LICENSE.txt> for the license and its exceptions.
 */
/**
 * @file httpget.c
 * @brief A web page fetched over HTTP, or over HTTPS with the SDK's TLS client, which checks the server's certificate
 * against the certificates DOS64 keeps and describes one it refuses: the answer's headers shown, and its body saved
 * to a file or shown.
 *
 * HTTPGET url [file], as HTTPGET https://example.com/ PAGE.HTM. It is linked with libdos64tls and mbedTLS.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <dos64.h>
#include <dos64/tls.h>

/** A connection: its socket, and its TLS session when it is HTTPS. */
typedef struct
{
    int64_t    socket;
    dos64_tls *tls;
} connection;

static int64_t send_all(connection *c, const char *data, size_t length)
{ return c->tls ? dos64_tls_send(c->tls, data, length) : dos64_send(c->socket, data, length); }

static int64_t receive(connection *c, char *buffer, size_t size)
{ return c->tls ? dos64_tls_receive(c->tls, buffer, size) : dos64_receive(c->socket, buffer, size); }

int main(int argc, char **argv)
{
    if(argc < 2)
    {
        printf("HTTPGET url [file]\n");
        return 1;
    }

    // The URL's parts: http:// or https://, the host, an optional port, and the path.
    const char *url   = argv[1];
    int         https = !strncmp(url, "https://", 8);
    char        host[256], path[1024] = "/";
    uint16_t    port = https ? 443 : 80;

    if(!https && strncmp(url, "http://", 7))
    {
        printf("The URL starts with http:// or https://\n");
        return 1;
    }

    const char *start  = url + (https ? 8 : 7);
    size_t      length = strcspn(start, ":/");

    snprintf(host, sizeof(host), "%.*s", (int)length, start);
    start += length;

    if(*start == ':') port = (uint16_t)strtoul(start + 1, (char **)&start, 10);

    if(*start == '/') snprintf(path, sizeof(path), "%s", start);

    uint32_t address;

    if(dos64_net_resolve(host, &address, 1) <= 0)
    {
        printf("Cannot find %s\n", host);
        return 1;
    }

    connection c = {dos64_socket(DOS64_SOCKET_STREAM), NULL};

    dos64_set_socket_option(c.socket, DOS64_SOCKET_TIMEOUT, 15000);

    if(dos64_connect(c.socket, address, port) < 0)
    {
        printf("Cannot connect to %s port %u\n", host, port);
        return 1;
    }

    // TLS on the connected socket: the handshake checks the certificate against the host's name.
    if(https)
    {
        int error;

        c.tls = dos64_tls_connect(c.socket, host, port, NULL, 0, &error);

        if(!c.tls)
        {
            char why[256];

            dos64_tls_error(error, why, sizeof(why));
            printf("TLS failed: %s\n", why);

            // A certificate the check refused is described, as a browser shows it before the user decides; this
            // sample accepts none.
            dos64_tls_certificate refused;

            if(dos64_tls_refused(&refused))
            {
                char fingerprint[96];

                dos64_tls_fingerprint(refused.fingerprint, fingerprint, sizeof(fingerprint));
                printf("The certificate of %s port %u was refused: %s\n", refused.host, refused.port, refused.why);
                printf("  Subject     %s\n  Issuer      %s\n", refused.subject, refused.issuer);
                printf("  Valid       from %s to %s UTC\n  SHA-256     %s\n", refused.valid_from, refused.valid_to,
                       fingerprint);

                if(refused.changed)
                    printf("  Another certificate was accepted for this server: it may be an attack.\n");
            }

            return 1;
        }

        printf("%s with %s\n", dos64_tls_version(c.tls), dos64_tls_cipher(c.tls));
    }

    char request[1400];
    int  size = snprintf(request, sizeof(request),
                         "GET %s HTTP/1.1\r\nHost: %s\r\nUser-Agent: HTTPGET\r\nConnection: close\r\n\r\n", path, host);

    send_all(&c, request, (size_t)size);

    // The answer, until the server closes the connection: its headers end at an empty line.
    FILE   *out = argc > 2 ? fopen(argv[2], "wb") : NULL;
    char    buffer[4096], headers[8192];
    size_t  header_length = 0;
    int     in_body       = 0;
    int64_t body          = 0, got;

    while((got = receive(&c, buffer, sizeof(buffer))) > 0)
    {
        size_t from = 0;

        if(!in_body)
        {
            size_t take = (size_t)got < sizeof(headers) - 1 - header_length ? (size_t)got : 0;

            memcpy(headers + header_length, buffer, take);
            header_length += take;
            headers[header_length] = 0;

            char *end = strstr(headers, "\r\n\r\n");

            if(!end) continue;

            // What came after the headers in this read is the body's start.
            in_body = 1;
            from    = (size_t)got - (header_length - (size_t)(end + 4 - headers));
            *end    = 0;
            printf("%s\n\n", headers);
        }

        body += got - (int64_t)from;
        fwrite(buffer + from, 1, (size_t)got - from, out ? out : stdout);
    }

    // A server that closed the connection without ending its headers sent no body: what came is shown as it is.
    if(!in_body && header_length) printf("%s\n", headers);

    if(out) fclose(out);

    printf("\n%lld bytes of body%s%s\n", (long long)body, out ? " saved in " : "", out ? argv[2] : "");

    if(c.tls) dos64_tls_close(c.tls);

    dos64_close_socket(c.socket);

    return 0;
}