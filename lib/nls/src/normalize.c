// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
 * <https://llvm.org/LICENSE.txt> for the license and its exceptions.
 */
/**
 * @file normalize.c
 * @brief Canonical decomposition, as HFS Plus decomposes names, and NFC's composition, from normalize_data.c's tables
 * and Unicode's algorithm for Hangul syllables.
 */

#include <nls/codepage.h>
#include <nls/normalize.h>

#include "normalize_data.h"

// Unicode's Hangul syllables: a leading consonant, a vowel and an optional trailing consonant.
#define HANGUL_S_BASE  0xAC00
#define HANGUL_L_BASE  0x1100
#define HANGUL_V_BASE  0x1161
#define HANGUL_T_BASE  0x11A7
#define HANGUL_L_COUNT 19
#define HANGUL_V_COUNT 21
#define HANGUL_T_COUNT 28
#define HANGUL_N_COUNT (HANGUL_V_COUNT * HANGUL_T_COUNT)
#define HANGUL_S_COUNT (HANGUL_L_COUNT * HANGUL_N_COUNT)

/// The most characters one starter and its marks hold while they are ordered and composed.
#define CLUSTER_MAX 32

static const nls_decomposition *find_decomposition(uint32_t character)
{
    unsigned low = 0, high = nls_decomposition_count;

    if(character > 0xFFFF) return NULL;

    while(low < high)
    {
        unsigned mid = (low + high) / 2;

        if(nls_decompositions[mid].character == character) return &nls_decompositions[mid];
        if(nls_decompositions[mid].character < character)
            low = mid + 1;
        else
            high = mid;
    }

    return NULL;
}

uint8_t nls_combining_class(uint32_t character)
{
    unsigned low = 0, high = nls_combining_class_count;

    if(character > 0xFFFF) return 0;

    while(low < high)
    {
        unsigned mid = (low + high) / 2;

        if(nls_combining_classes[mid].character == character) return nls_combining_classes[mid].ccc;
        if(nls_combining_classes[mid].character < character)
            low = mid + 1;
        else
            high = mid;
    }

    return 0;
}

size_t nls_decompose(uint32_t character, uint32_t out[NLS_DECOMPOSE_MAX])
{
    if(character >= HANGUL_S_BASE && character < HANGUL_S_BASE + HANGUL_S_COUNT)
    {
        uint32_t index = character - HANGUL_S_BASE;

        out[0] = HANGUL_L_BASE + index / HANGUL_N_COUNT;
        out[1] = HANGUL_V_BASE + index % HANGUL_N_COUNT / HANGUL_T_COUNT;
        if(index % HANGUL_T_COUNT == 0) return 2;
        out[2] = HANGUL_T_BASE + index % HANGUL_T_COUNT;
        return 3;
    }

    const nls_decomposition *entry = find_decomposition(character);

    if(!entry || !(entry->flags & NLS_DECOMPOSES))
    {
        out[0] = character;
        return 1;
    }

    // The first character may decompose again; the second never does in a canonical mapping.
    size_t count = nls_decompose(entry->first, out);

    if(entry->second && count < NLS_DECOMPOSE_MAX) out[count++] = entry->second;
    return count;
}

uint32_t nls_compose(uint32_t first, uint32_t second)
{
    // A leading consonant and a vowel, and an LV syllable and a trailing consonant.
    if(first >= HANGUL_L_BASE && first < HANGUL_L_BASE + HANGUL_L_COUNT && second >= HANGUL_V_BASE &&
       second < HANGUL_V_BASE + HANGUL_V_COUNT)
        return HANGUL_S_BASE + ((first - HANGUL_L_BASE) * HANGUL_V_COUNT + second - HANGUL_V_BASE) * HANGUL_T_COUNT;
    if(first >= HANGUL_S_BASE && first < HANGUL_S_BASE + HANGUL_S_COUNT &&
       (first - HANGUL_S_BASE) % HANGUL_T_COUNT == 0 && second > HANGUL_T_BASE &&
       second < HANGUL_T_BASE + HANGUL_T_COUNT)
        return first + second - HANGUL_T_BASE;

    // The table is sorted by the composed character, not by its parts: it is searched through.
    for(unsigned i = 0; i < nls_decomposition_count; i++)
        if(nls_decompositions[i].first == first && nls_decompositions[i].second == second &&
           (nls_decompositions[i].flags & NLS_COMPOSES))
            return nls_decompositions[i].character;

    return 0;
}

/** Sorts the marks after a starter by their combining classes, keeping the order of marks of one class. */
static void order_marks(uint32_t *characters, size_t count)
{
    for(size_t i = 1; i < count; i++)
    {
        uint32_t character = characters[i];
        uint8_t  ccc       = nls_combining_class(character);
        size_t   j         = i;

        if(ccc == 0) continue;
        while(j > 0 && nls_combining_class(characters[j - 1]) > ccc)
        {
            characters[j] = characters[j - 1];
            j--;
        }
        characters[j] = character;
    }
}

/** Appends @p count characters to @p out as UTF-8: false when they do not fit with a terminator. */
static bool put_characters(const uint32_t *characters, size_t count, char *out, size_t size, size_t *used)
{
    for(size_t i = 0; i < count; i++)
    {
        char   bytes[4];
        size_t length = nls_utf8_encode(characters[i], bytes);

        if(length == 0 || *used + length >= size) return false;
        for(size_t k = 0; k < length; k++) out[(*used)++] = bytes[k];
    }

    return true;
}

/**
 * Composes a starter and the marks after it, already ordered, in place, as NFC does: a mark composes with the starter
 * unless a mark kept before it has the same class or a higher one. @return The characters left.
 */
static size_t compose_cluster(uint32_t *characters, size_t count)
{
    if(count < 2 || nls_combining_class(characters[0]) != 0) return count;

    size_t  kept       = 1;
    uint8_t last_class = 0;

    for(size_t i = 1; i < count; i++)
    {
        uint8_t  ccc      = nls_combining_class(characters[i]);
        uint32_t composed = last_class < ccc ? nls_compose(characters[0], characters[i]) : 0;

        if(composed)
        {
            characters[0] = composed;
            continue;
        }
        last_class         = ccc;
        characters[kept++] = characters[i];
    }

    return kept;
}

/**
 * Decomposes UTF-8 into clusters, a starter and the marks after it, orders each cluster's marks and, when @p compose,
 * composes them, and a starter with the next when nothing is left between them (Hangul's syllables), then writes them.
 */
static size_t normalize(const char *text, size_t length, char *out, size_t size, bool compose)
{
    uint32_t cluster[CLUSTER_MAX];
    size_t   count = 0, used = 0, position = 0;

    if(size == 0) return (size_t)-1;

    while(position < length)
    {
        uint32_t character, parts[NLS_DECOMPOSE_MAX];
        size_t   bytes = nls_utf8_decode(text + position, length - position, &character);

        if(bytes == 0) return (size_t)-1;
        position += bytes;

        size_t part_count = nls_decompose(character, parts);

        for(size_t i = 0; i < part_count; i++)
        {
            if(nls_combining_class(parts[i]) == 0 && count > 0)
            {
                order_marks(cluster, count);
                if(compose)
                {
                    count = compose_cluster(cluster, count);

                    uint32_t composed = count == 1 ? nls_compose(cluster[0], parts[i]) : 0;

                    if(composed)
                    {
                        cluster[0] = composed;
                        continue;
                    }
                }
                if(!put_characters(cluster, count, out, size, &used)) return (size_t)-1;
                count = 0;
            }
            if(count == CLUSTER_MAX) return (size_t)-1;
            cluster[count++] = parts[i];
        }
    }

    order_marks(cluster, count);
    if(compose) count = compose_cluster(cluster, count);
    if(!put_characters(cluster, count, out, size, &used)) return (size_t)-1;
    out[used] = 0;
    return used;
}

size_t nls_utf8_decompose(const char *text, size_t length, char *out, size_t size)
{ return normalize(text, length, out, size, false); }

size_t nls_utf8_compose(const char *text, size_t length, char *out, size_t size)
{ return normalize(text, length, out, size, true); }