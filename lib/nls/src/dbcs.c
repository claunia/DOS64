// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
 * <https://llvm.org/LICENSE.txt> for the license and its exceptions.
 */
/**
 * @file dbcs.c
 * @brief Double-byte code pages: lead bytes, DOS64's DBCS.SYS, and decoding and encoding text in any code page.
 *
 * Freestanding: the kernel and programs both use it, so it needs nothing from a C library.
 */

#include <nls/codepage.h>

#define HEADER_SIZE 16
#define ENTRY_SIZE  24

static uint16_t read16(const uint8_t *p) { return (uint16_t)(p[0] | p[1] << 8); }

static uint32_t read32(const uint8_t *p)
{ return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24; }

bool nls_codepage_is_dbcs(const nls_codepage *codepage) { return codepage && codepage->lead_bytes; }

bool nls_is_lead_byte(const nls_codepage *codepage, uint8_t byte)
{
    if(!nls_codepage_is_dbcs(codepage)) return false;

    for(const uint8_t *range = codepage->lead_bytes; range[0]; range += 2)
        if(byte >= range[0] && byte <= range[1]) return true;

    return false;
}

size_t nls_codepage_dbcs_table(const nls_codepage *codepage, uint8_t *out, size_t size)
{
    size_t length = 2;  // The 0, 0 at the end

    if(nls_codepage_is_dbcs(codepage))
        for(const uint8_t *range = codepage->lead_bytes; range[0]; range += 2) length += 2;

    if(length + 2 > size || length + 2 > NLS_DBCS_TABLE_SIZE) return 0;

    out[0] = (uint8_t)length;
    out[1] = 0;

    size_t at = 2;

    if(nls_codepage_is_dbcs(codepage))
        for(const uint8_t *range = codepage->lead_bytes; range[0]; range += 2)
        {
            out[at++] = range[0];
            out[at++] = range[1];
        }

    out[at++] = 0;
    out[at++] = 0;

    return at;
}

bool nls_dbcs_find(const void *file, size_t size, uint16_t codepage, nls_dbcs *out)
{
    static const char magic[] = NLS_DBCS_MAGIC;
    const uint8_t    *data    = file;

    if(!data || size < HEADER_SIZE || ((uintptr_t)data & 1)) return false;

    for(int i = 0; i < 8; i++)
        if(data[i] != (uint8_t)magic[i]) return false;

    unsigned count = read16(data + 10);

    if(read16(data + 8) != NLS_DBCS_VERSION || read32(data + 12) > size ||
       HEADER_SIZE + (size_t)count * ENTRY_SIZE > size)
        return false;

    for(unsigned i = 0; i < count; i++)
    {
        const uint8_t *entry = data + HEADER_SIZE + i * ENTRY_SIZE;

        if(read16(entry) != codepage) continue;

        uint8_t  lead_first = entry[2], lead_last = entry[3], trail_first = entry[4], trail_last = entry[5];
        uint32_t to = read32(entry + 8), from = read32(entry + 12), from_count = read32(entry + 16);

        if(lead_first > lead_last || trail_first > trail_last || (to & 1) || (from & 1)) return false;

        uint64_t to_size = (uint64_t)(lead_last - lead_first + 1) * (trail_last - trail_first + 1) * 2;

        if(to > size || to_size > size - to || from > size || (uint64_t)from_count * 4 > size - from) return false;

        out->codepage     = codepage;
        out->lead_first   = lead_first;
        out->lead_last    = lead_last;
        out->trail_first  = trail_first;
        out->trail_last   = trail_last;
        out->to_unicode   = (const uint16_t *)(data + to);
        out->from_unicode = (const uint16_t *)(data + from);
        out->from_count   = from_count;

        return true;
    }

    return false;
}

#define REGISTERED_MAX 8

static const nls_dbcs *registered[REGISTERED_MAX];

void nls_dbcs_register(uint16_t codepage, const nls_dbcs *dbcs)
{
    for(unsigned i = 0; i < REGISTERED_MAX; i++)
        if(registered[i] && registered[i]->codepage == codepage) registered[i] = NULL;

    if(!dbcs || dbcs->codepage != codepage) return;

    for(unsigned i = 0; i < REGISTERED_MAX; i++)
        if(!registered[i])
        {
            registered[i] = dbcs;
            return;
        }
}

const nls_dbcs *nls_dbcs_registered(uint16_t codepage)
{
    for(unsigned i = 0; i < REGISTERED_MAX; i++)
        if(registered[i] && registered[i]->codepage == codepage) return registered[i];

#ifdef NLS_DBCS_SYSTEM
    return nls_dbcs_system(codepage);
#else
    return NULL;
#endif
}

uint32_t nls_dbcs_to_unicode(const nls_dbcs *dbcs, uint8_t lead, uint8_t trail)
{
    if(!dbcs || lead < dbcs->lead_first || lead > dbcs->lead_last || trail < dbcs->trail_first ||
       trail > dbcs->trail_last)
        return NLS_REPLACEMENT_CHARACTER;

    unsigned trails = (unsigned)(dbcs->trail_last - dbcs->trail_first + 1);

    return dbcs->to_unicode[(unsigned)(lead - dbcs->lead_first) * trails + (unsigned)(trail - dbcs->trail_first)];
}

bool nls_dbcs_from_unicode(const nls_dbcs *dbcs, uint32_t character, uint16_t *code)
{
    if(!dbcs || character > 0xFFFF || character == NLS_REPLACEMENT_CHARACTER) return false;

    uint32_t low = 0, high = dbcs->from_count;

    while(low < high)
    {
        uint32_t middle = low + (high - low) / 2;
        uint16_t found  = dbcs->from_unicode[middle * 2];

        if(found == character)
        {
            *code = dbcs->from_unicode[middle * 2 + 1];
            return true;
        }

        if(found < character)
            low = middle + 1;
        else
            high = middle;
    }

    return false;
}

size_t nls_codepage_decode(const nls_codepage *codepage, const nls_dbcs *dbcs, const char *text, size_t length,
                           uint32_t *character)
{
    const uint8_t *s = (const uint8_t *)text;

    if(!length) return 0;

    if(!nls_is_lead_byte(codepage, s[0]))
    {
        *character = nls_byte_to_unicode(codepage, s[0]);
        return 1;
    }

    if(length < 2 || !s[1])
    {
        *character = NLS_REPLACEMENT_CHARACTER;
        return 1;
    }

    if(!dbcs) dbcs = nls_dbcs_registered(codepage->number);

    *character =
        dbcs && dbcs->codepage == codepage->number ? nls_dbcs_to_unicode(dbcs, s[0], s[1]) : NLS_REPLACEMENT_CHARACTER;

    return 2;
}

size_t nls_codepage_encode(const nls_codepage *codepage, const nls_dbcs *dbcs, uint32_t character, char *out)
{
    uint8_t  byte;
    uint16_t code;

    if(nls_unicode_to_byte(codepage, character, &byte))
    {
        out[0] = (char)byte;
        return 1;
    }

    if(nls_codepage_is_dbcs(codepage) && !dbcs) dbcs = nls_dbcs_registered(codepage->number);

    if(!nls_codepage_is_dbcs(codepage) || !dbcs || dbcs->codepage != codepage->number ||
       !nls_dbcs_from_unicode(dbcs, character, &code))
        return 0;

    out[0] = (char)(code >> 8);
    out[1] = (char)(code & 0xFF);

    return 2;
}

size_t nls_codepage_encode_utf8(const nls_codepage *codepage, const nls_dbcs *dbcs, const char *text, size_t length,
                                char *out, size_t *count)
{
    uint32_t characters[NLS_SEQUENCE_MAX];
    size_t   ends[NLS_SEQUENCE_MAX];
    size_t   n = 0, at = 0;

    // The character, and the combining marks after it that a byte may stand for with it.
    while(n < NLS_SEQUENCE_MAX && at < length)
    {
        size_t used = nls_utf8_decode(text + at, length - at, &characters[n]);

        if(!used || (n && !nls_is_combining(characters[n]))) break;

        at += used;
        ends[n++] = at;
    }

    if(!n) return 0;

    uint8_t byte;
    size_t  taken = nls_characters_to_byte(codepage, characters, n, &byte);

    if(taken)
    {
        out[0] = (char)byte;
        *count = 1;
        return ends[taken - 1];
    }

    *count = nls_codepage_encode(codepage, dbcs, characters[0], out);

    return *count ? ends[0] : 0;
}

bool nls_codepage_spells_utf8(const nls_codepage *codepage, const nls_dbcs *dbcs, const char *text, size_t length)
{
    if(!codepage) return false;

    for(size_t at = 0; at < length;)
    {
        char   bytes[2];
        size_t count = 0, used = nls_codepage_encode_utf8(codepage, dbcs, text + at, length - at, bytes, &count);

        if(!used) return false;

        at += used;
    }

    return true;
}

size_t nls_codepage_to_utf8(const nls_codepage *codepage, const char *text, size_t count, char *out, size_t size)
{
    size_t n = 0;

    if(!size) return 0;

    for(size_t at = 0; at < count && text[at];)
    {
        uint32_t characters[NLS_SEQUENCE_MAX];
        char     bytes[4 * NLS_SEQUENCE_MAX];
        size_t   used   = nls_codepage_decode(codepage, NULL, text + at, count - at, &characters[0]);
        size_t   many   = used == 1 ? nls_byte_to_characters(codepage, (uint8_t)text[at], characters) : 1;
        size_t   length = 0;

        for(size_t i = 0; i < many; i++) length += nls_utf8_encode(characters[i], bytes + length);

        if(!used || n + length >= size) break;

        for(size_t i = 0; i < length; i++) out[n++] = bytes[i];

        at += used;
    }

    out[n] = '\0';

    return n;
}