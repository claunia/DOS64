// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
 * <https://llvm.org/LICENSE.txt> for the license and its exceptions.
 */
/**
 * @file store.c
 * @brief The accepted certificates' store's format, without system calls.
 */

#include "store.h"

#include <stdio.h>
#include <string.h>

static int lower(int c) { return c >= 'A' && c <= 'Z' ? c - 'A' + 'a' : c; }

static int hex_digit(int c)
{
    if(c >= '0' && c <= '9') return c - '0';

    c = lower(c);
    return c >= 'a' && c <= 'f' ? c - 'a' + 10 : -1;
}

/**
 * Parses line @p line of @p length bytes: 1 when it accepts a certificate, with its "host:port" at @p name, of
 * @p name_length bytes, and its fingerprint in @p fingerprint.
 */
static int parse_line(const char *line, size_t length, const char **name, size_t *name_length,
                      uint8_t fingerprint[TLS_STORE_FINGERPRINT])
{
    size_t at = 0;

    while(at < length && (line[at] == ' ' || line[at] == '\t')) at++;

    if(at == length || line[at] == ';' || line[at] == '#') return 0;

    *name = line + at;

    while(at < length && line[at] != ' ' && line[at] != '\t') at++;

    *name_length = (size_t)(line + at - *name);

    int bytes = 0, high = -1;

    for(; at < length && bytes < TLS_STORE_FINGERPRINT; at++)
    {
        int digit = hex_digit((unsigned char)line[at]);

        if(digit < 0)
        {
            // Spaces before the fingerprint, and colons between its bytes, are skipped.
            if(high >= 0 || (line[at] != ' ' && line[at] != '\t' && line[at] != ':')) return 0;

            continue;
        }

        if(high < 0)
            high = digit;
        else
        {
            fingerprint[bytes++] = (uint8_t)(high << 4 | digit);
            high                 = -1;
        }
    }

    return bytes == TLS_STORE_FINGERPRINT;
}

/** Whether "host:port" @p name of @p length bytes names @p host and @p port. */
static int same_server(const char *name, size_t length, const char *host, unsigned port)
{
    char   wanted[300];
    size_t wanted_length = (size_t)snprintf(wanted, sizeof(wanted), "%s:%u", host, port);

    if(wanted_length != length) return 0;

    for(size_t i = 0; i < length; i++)
        if(lower((unsigned char)name[i]) != lower((unsigned char)wanted[i])) return 0;

    return 1;
}

/** The length of the line starting at @p at, without its end, which @p next skips. */
static size_t line_at(const char *text, size_t length, size_t at, size_t *next)
{
    size_t end = at;

    while(end < length && text[end] != '\n' && text[end] != '\r') end++;

    *next = end;

    if(*next < length && text[*next] == '\r') ++*next;

    if(*next < length && text[*next] == '\n') ++*next;

    return end - at;
}

int tls_store_find(const char *text, size_t length, const char *host, unsigned port,
                   uint8_t fingerprint[TLS_STORE_FINGERPRINT])
{
    for(size_t at = 0, next; at < length; at = next)
    {
        size_t      line_length = line_at(text, length, at, &next);
        const char *name;
        size_t      name_length;
        uint8_t     found[TLS_STORE_FINGERPRINT];

        if(parse_line(text + at, line_length, &name, &name_length, found) && same_server(name, name_length, host, port))
        {
            memcpy(fingerprint, found, sizeof(found));
            return 1;
        }
    }

    return 0;
}

void tls_store_hex(const uint8_t fingerprint[TLS_STORE_FINGERPRINT], char *text, size_t size)
{
    size_t at = 0;

    if(!size) return;

    for(int i = 0; i < TLS_STORE_FINGERPRINT && at + 3 < size; i++)
        at += (size_t)snprintf(text + at, size - at, i ? ":%02X" : "%02X", fingerprint[i]);

    text[at < size ? at : size - 1] = '\0';
}

size_t tls_store_set(const char *text, size_t length, const char *host, unsigned port,
                     const uint8_t fingerprint[TLS_STORE_FINGERPRINT], char *out, size_t size)
{
    size_t written = 0;

    // Every line but the server's earlier acceptance is kept, as it was.
    for(size_t at = 0, next; at < length; at = next)
    {
        size_t      line_length = line_at(text, length, at, &next);
        const char *name;
        size_t      name_length;
        uint8_t     found[TLS_STORE_FINGERPRINT];

        if(parse_line(text + at, line_length, &name, &name_length, found) && same_server(name, name_length, host, port))
            continue;

        if(written + line_length + 2 > size) return 0;

        memcpy(out + written, text + at, line_length);
        written += line_length;
        out[written++] = '\r';
        out[written++] = '\n';
    }

    char hex[3 * TLS_STORE_FINGERPRINT];

    tls_store_hex(fingerprint, hex, sizeof(hex));

    int added = snprintf(out + written, size - written, "%s:%u %s\r\n", host, port, hex);

    if(added < 0 || written + (size_t)added >= size) return 0;

    return written + (size_t)added;
}