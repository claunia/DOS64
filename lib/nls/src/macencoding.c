// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
 * <https://llvm.org/LICENSE.txt> for the license and its exceptions.
 */
/**
 * @file macencoding.c
 * @brief Conversions between the Macintosh encodings of macencodings.c's tables and Unicode.
 */

#include <nls/macencoding.h>

extern const uint16_t nls_mac_nearest[];

const nls_mac_encoding *nls_mac_encoding_find(uint16_t number)
{
    for(unsigned i = 0; i < nls_mac_encoding_count; i++)
        if(nls_mac_encodings[i].number == number) return &nls_mac_encodings[i];

    return NULL;
}

const nls_mac_encoding *nls_mac_encoding_for_codepage(uint16_t codepage)
{
    for(const uint16_t *entry = nls_mac_nearest; entry[0]; entry += 2)
        if(entry[0] == codepage) return nls_mac_encoding_find(entry[1]);

    return nls_mac_encoding_find(0);
}

static bool is_lead(const nls_mac_encoding *encoding, uint8_t byte)
{
    if(!encoding->lead_bytes) return false;

    for(const uint8_t *range = encoding->lead_bytes; range[0]; range += 2)
        if(byte >= range[0] && byte <= range[1]) return true;

    return false;
}

/** Whether a pair is one the encoding's ranges hold. */
static bool in_range(const nls_mac_encoding *encoding, uint16_t code)
{
    uint8_t trail = (uint8_t)code;

    return is_lead(encoding, (uint8_t)(code >> 8)) && trail >= encoding->trail_first && trail <= encoding->trail_last;
}

/** The index of a pair in the overrides, or -1. */
static int find_override(const nls_mac_encoding *encoding, uint16_t code)
{
    int low = 0, high = encoding->override_count;

    while(low < high)
    {
        int middle = (low + high) / 2;

        if(encoding->overrides[middle * 2] == code) return middle;
        if(encoding->overrides[middle * 2] < code)
            low = middle + 1;
        else
            high = middle;
    }

    return -1;
}

static bool is_absent(const nls_mac_encoding *encoding, uint16_t code)
{
    int low = 0, high = encoding->absent_count;

    while(low < high)
    {
        int middle = (low + high) / 2;

        if(code < encoding->absent[middle * 2])
            high = middle;
        else if(code > encoding->absent[middle * 2 + 1])
            low = middle + 1;
        else
            return true;
    }

    return false;
}

static const nls_dbcs *pairs_of(const nls_mac_encoding *encoding, const nls_dbcs *dbcs)
{ return dbcs ? dbcs : nls_dbcs_registered(encoding->codepage); }

size_t nls_mac_decode(const nls_mac_encoding *encoding, const nls_dbcs *dbcs, const char *text, size_t length,
                      uint32_t *character)
{
    if(length == 0) return 0;

    uint8_t byte = (uint8_t)text[0];

    if(!is_lead(encoding, byte))
    {
        *character = encoding->single[byte];
        return 1;
    }

    *character = NLS_REPLACEMENT_CHARACTER;
    if(length < 2) return 1;

    uint16_t code  = (uint16_t)(byte << 8 | (uint8_t)text[1]);
    int      index = find_override(encoding, code);

    if(!in_range(encoding, code)) return 2;
    if(index >= 0)
        *character = encoding->overrides[index * 2 + 1];
    else if(!is_absent(encoding, code) && pairs_of(encoding, dbcs))
        *character = nls_dbcs_to_unicode(pairs_of(encoding, dbcs), byte, (uint8_t)text[1]);
    return 2;
}

size_t nls_mac_encode(const nls_mac_encoding *encoding, const nls_dbcs *dbcs, uint32_t character, char *out)
{
    if(character == NLS_REPLACEMENT_CHARACTER || character > 0xFFFF) return 0;

    for(unsigned byte = 0; byte < 256; byte++)
        if(encoding->single[byte] == character)
        {
            out[0] = (char)byte;
            return 1;
        }

    if(!encoding->codepage) return 0;

    // The pairs the encoding gives otherwise, by character; several pairs of one character: the first.
    int low = 0, high = encoding->override_count;

    while(low < high)
    {
        int      middle = (low + high) / 2;
        uint16_t found  = encoding->overrides[encoding->by_unicode[middle] * 2 + 1];

        if(found < character)
            low = middle + 1;
        else
            high = middle;
    }
    if(low < encoding->override_count && encoding->overrides[encoding->by_unicode[low] * 2 + 1] == character)
    {
        uint16_t code = encoding->overrides[encoding->by_unicode[low] * 2];

        out[0] = (char)(code >> 8);
        out[1] = (char)code;
        return 2;
    }

    // Else the code page's pair, where the encoding has it as it is.
    const nls_dbcs *pairs = pairs_of(encoding, dbcs);
    uint16_t        code;

    if(!pairs || !nls_dbcs_from_unicode(pairs, character, &code) || !in_range(encoding, code) ||
       find_override(encoding, code) >= 0 || is_absent(encoding, code))
        return 0;

    out[0] = (char)(code >> 8);
    out[1] = (char)code;
    return 2;
}

size_t nls_mac_to_utf8(const nls_mac_encoding *encoding, const nls_dbcs *dbcs, const char *text, size_t length,
                       char *out, size_t size)
{
    size_t used = 0;

    for(size_t position = 0; position < length;)
    {
        uint32_t character;
        char     bytes[4];

        position += nls_mac_decode(encoding, dbcs, text + position, length - position, &character);
        if(character == NLS_REPLACEMENT_CHARACTER) return (size_t)-1;

        size_t count = nls_utf8_encode(character, bytes);

        if(count == 0 || used + count >= size) return (size_t)-1;
        for(size_t i = 0; i < count; i++) out[used++] = bytes[i];
    }

    if(used >= size) return (size_t)-1;
    out[used] = 0;
    return used;
}

size_t nls_mac_from_utf8(const nls_mac_encoding *encoding, const nls_dbcs *dbcs, const char *text, size_t length,
                         char *out, size_t size)
{
    size_t used = 0;

    for(size_t position = 0; position < length;)
    {
        uint32_t character;
        char     bytes[2];
        size_t   consumed = nls_utf8_decode(text + position, length - position, &character);

        if(consumed == 0) return (size_t)-1;
        position += consumed;

        size_t count = nls_mac_encode(encoding, dbcs, character, bytes);

        if(count == 0 || used + count >= size) return (size_t)-1;
        for(size_t i = 0; i < count; i++) out[used++] = bytes[i];
    }

    if(used >= size) return (size_t)-1;
    out[used] = 0;
    return used;
}