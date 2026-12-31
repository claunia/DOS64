// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
 * <https://llvm.org/LICENSE.txt> for the license and its exceptions.
 */
/**
 * @file gpos.c
 * @brief GPOS kerning for Sapphire's TrueType text (D269): the x advance adjustments of the 'kern'
 *  features' pair positioning, format 1 (explicit pairs) and format 2 (class pairs).
 *
 * FreeType reads only the legacy 'kern' table, which current fonts do not carry, so this parses
 * the GPOS table itself. Every read is bounds-checked against the table's size: a malformed table
 * yields no kerning, never a crash. Script and language filtering is not modelled — kern pairs are
 * glyph-specific, so every 'kern' feature's lookups are honoured. Only the x advance of the first
 * glyph's value record is applied; placements and the second glyph's record are not. The parser is
 * fuzzed on the host (tests/fuzz/fuzz_ttf.c).
 */

#include "sap_gpos.h"

#include <stdlib.h>
#include <string.h>

/** A kerning pair from PairPos format 1, of the lookup @p lookup's subtable @p sub, counted over all lookups. */
typedef struct
{
    uint16_t first, second;
    int16_t  advance;
    uint16_t lookup;
    uint32_t sub;
} gpos_pair;

/** A class definition range: glyphs @p first..@p last are in class @p value. */
typedef struct
{
    uint16_t first, last, value;
} gpos_range;

/** Class-based kerning from PairPos format 2, for the first glyphs of its coverage. */
typedef struct
{
    gpos_range *ranges1, *ranges2;
    size_t      count1, count2;
    uint16_t    nclass1, nclass2;
    int16_t    *advances;  ///< nclass1 * nclass2 x advances, row by row over the first glyph's class
    uint16_t   *coverage;  ///< The first glyphs it applies to, sorted.
    size_t      coverage_count;
    uint16_t    lookup;
    uint32_t    sub;
} gpos_class_kern;

struct sap_gpos
{
    gpos_pair       *pairs;
    size_t           pair_count, pair_cap;
    gpos_class_kern *classes;
    size_t           class_count, class_cap;
    uint16_t         lookup;  ///< While parsing: the lookup and the subtable the pairs and classes come from.
    uint32_t         sub;
};

/* ----- Bounds-checked big-endian readers; every offset is absolute within the GPOS table. */

static bool rd16(const unsigned char *data, size_t len, size_t at, uint16_t *v)
{
    if(at > len || len - at < 2) return false;
    *v = (uint16_t)((uint16_t)(data[at] << 8) | data[at + 1]);
    return true;
}

static unsigned popcount16(uint16_t v)
{
    unsigned n = 0;
    while(v)
    {
        n += v & 1;
        v >>= 1;
    }
    return n;
}

/* ----- Building the parsed kerning. */

static bool add_pair(sap_gpos *g, uint16_t first, uint16_t second, int16_t advance)
{
    if(g->pair_count == g->pair_cap)
    {
        size_t cap = g->pair_cap ? g->pair_cap * 2 : 256;
        if(cap > 131072) return false;
        gpos_pair *p = realloc(g->pairs, cap * sizeof(*p));
        if(!p) return false;
        g->pairs   = p;
        g->pair_cap = cap;
    }
    g->pairs[g->pair_count++] = (gpos_pair){first, second, advance, g->lookup, g->sub};
    return true;
}

static bool add_class_kern(sap_gpos *g, gpos_class_kern *ck)
{
    if(g->class_count == g->class_cap)
    {
        size_t cap = g->class_cap ? g->class_cap * 2 : 4;
        gpos_class_kern *c = realloc(g->classes, cap * sizeof(*c));
        if(!c) return false;
        g->classes    = c;
        g->class_cap = cap;
    }
    g->classes[g->class_count++] = *ck;
    return true;
}

/** Parses a class definition at @p at into a sorted range array. */
static bool parse_classdef(const unsigned char *data, size_t len, size_t at, gpos_range **out,
                           size_t *count)
{
    uint16_t format;

    if(!rd16(data, len, at, &format)) return false;

    if(format == 1)
    {
        uint16_t start, glyph_count;

        if(!rd16(data, len, at + 2, &start) || !rd16(data, len, at + 4, &glyph_count)) return false;
        if((uint32_t)start + glyph_count > 65536) return false;

        gpos_range *ranges = malloc((glyph_count ? glyph_count : 1) * sizeof(*ranges));
        if(!ranges) return false;

        for(uint16_t i = 0; i < glyph_count; i++)
        {
            uint16_t v;
            if(!rd16(data, len, at + 6 + (size_t)i * 2, &v))
            {
                free(ranges);
                return false;
            }
            ranges[i] = (gpos_range){(uint16_t)(start + i), (uint16_t)(start + i), v};
        }
        *out   = ranges;
        *count = glyph_count;
        return true;
    }

    if(format == 2)
    {
        uint16_t range_count;

        if(!rd16(data, len, at + 2, &range_count)) return false;

        gpos_range *ranges = malloc((range_count ? range_count : 1) * sizeof(*ranges));
        if(!ranges) return false;

        for(uint16_t i = 0; i < range_count; i++)
        {
            uint16_t first, last, value;
            size_t   rec = at + 4 + (size_t)i * 6;

            if(!rd16(data, len, rec, &first) || !rd16(data, len, rec + 2, &last) ||
               !rd16(data, len, rec + 4, &value) || first > last ||
               (i > 0 && first <= ranges[i - 1].last))
            {
                free(ranges);
                return false;
            }
            ranges[i] = (gpos_range){first, last, value};
        }
        *out   = ranges;
        *count = range_count;
        return true;
    }

    return false;
}

/** Parses a coverage table at @p at into the glyph list, in coverage order. */
static bool parse_coverage(const unsigned char *data, size_t len, size_t at, uint16_t **out,
                           size_t *count)
{
    uint16_t format;

    if(!rd16(data, len, at, &format)) return false;

    if(format == 1)
    {
        uint16_t n;

        if(!rd16(data, len, at + 2, &n)) return false;

        uint16_t *glyphs = malloc((n ? n : 1) * sizeof(*glyphs));
        if(!glyphs) return false;

        for(uint16_t i = 0; i < n; i++)
            if(!rd16(data, len, at + 4 + (size_t)i * 2, &glyphs[i]))
            {
                free(glyphs);
                return false;
            }
        *out   = glyphs;
        *count = n;
        return true;
    }

    if(format == 2)
    {
        uint16_t  range_count;
        uint16_t *glyphs = NULL;
        size_t    n = 0, cap = 0;

        if(!rd16(data, len, at + 2, &range_count)) return false;

        for(uint16_t i = 0; i < range_count; i++)
        {
            uint16_t first, last, start_cov;
            size_t   rec = at + 4 + (size_t)i * 6;

            if(!rd16(data, len, rec, &first) || !rd16(data, len, rec + 2, &last) ||
               !rd16(data, len, rec + 4, &start_cov) || first > last)
                goto fail;
            (void)start_cov;

            uint32_t cnt = (uint32_t)last - first + 1;
            if(n + cnt > 65536) goto fail;

            if(n + cnt > cap)
            {
                cap = (n + cnt) * 2;
                uint16_t *ng = realloc(glyphs, cap * sizeof(*ng));
                if(!ng) goto fail;
                glyphs = ng;
            }
            for(uint32_t c = first; c <= last; c++) glyphs[n++] = (uint16_t)c;
        }
        *out   = glyphs;
        *count = n;
        return true;

    fail:
        free(glyphs);
        return false;
    }

    return false;
}

static int glyph_cmp(const void *a, const void *b) { return (int)*(const uint16_t *)a - (int)*(const uint16_t *)b; }

/** Parses a PairPos format 1 subtable at @p st, appending its pairs. */
static bool parse_pairpos1(const unsigned char *data, size_t size, size_t st, sap_gpos *g)
{
    uint16_t cov_off, vf1, vf2, pair_set_count;

    if(!rd16(data, size, st + 2, &cov_off) || !rd16(data, size, st + 4, &vf1) ||
       !rd16(data, size, st + 6, &vf2) || !rd16(data, size, st + 8, &pair_set_count))
        return false;

    unsigned vr1   = 2 * popcount16(vf1);
    unsigned vr2   = 2 * popcount16(vf2);
    unsigned xadv1 = 2 * popcount16(vf1 & 3);  /* xAdvance follows xPlacement and yPlacement */

    uint16_t *glyphs = NULL;
    size_t    glyph_count = 0;

    if(!parse_coverage(data, size, st + cov_off, &glyphs, &glyph_count)) return false;
    if(glyph_count != pair_set_count)
    {
        free(glyphs);
        return false;
    }

    for(uint16_t k = 0; k < pair_set_count; k++)
    {
        uint16_t ps_rel;
        if(!rd16(data, size, st + 10 + (size_t)k * 2, &ps_rel))
        {
            free(glyphs);
            return false;
        }

        size_t   ps = st + ps_rel;
        uint16_t count;
        if(!rd16(data, size, ps, &count))
        {
            free(glyphs);
            return false;
        }

        size_t rec = ps + 2;
        for(uint16_t r = 0; r < count; r++, rec += 2 + vr1 + vr2)
        {
            uint16_t second, xadv = 0;

            if(!rd16(data, size, rec, &second))
            {
                free(glyphs);
                return false;
            }
            if((vf1 & 4) && !rd16(data, size, rec + 2 + xadv1, &xadv))
            {
                free(glyphs);
                return false;
            }
            /* A pair that moves nothing is kept too: it is the pair's match, which ends its lookup. */
            if(!add_pair(g, glyphs[k], second, (int16_t)xadv))
            {
                free(glyphs);
                return false;
            }
        }
    }

    free(glyphs);
    return true;
}

/** Parses a PairPos format 2 subtable at @p st, appending its class kerning. */
static bool parse_pairpos2(const unsigned char *data, size_t size, size_t st, sap_gpos *g)
{
    uint16_t cov_off, vf1, vf2, cd1_off, cd2_off, nclass1, nclass2;

    if(!rd16(data, size, st + 2, &cov_off) || !rd16(data, size, st + 4, &vf1) || !rd16(data, size, st + 6, &vf2) ||
       !rd16(data, size, st + 8, &cd1_off) || !rd16(data, size, st + 10, &cd2_off) ||
       !rd16(data, size, st + 12, &nclass1) || !rd16(data, size, st + 14, &nclass2))
        return false;

    if(nclass1 == 0 || nclass2 == 0 || (uint32_t)nclass1 * nclass2 > 65536) return false;

    unsigned vr1   = 2 * popcount16(vf1);
    unsigned vr2   = 2 * popcount16(vf2);
    unsigned xadv1 = 2 * popcount16(vf1 & 3);

    gpos_range *ranges1 = NULL, *ranges2 = NULL;
    size_t      count1 = 0, count2 = 0;

    if(!parse_classdef(data, size, st + cd1_off, &ranges1, &count1) ||
       !parse_classdef(data, size, st + cd2_off, &ranges2, &count2))
    {
        free(ranges1);
        free(ranges2);
        return false;
    }

    for(size_t i = 0; i < count1; i++)
        if(ranges1[i].value >= nclass1)
        {
            free(ranges1);
            free(ranges2);
            return false;
        }
    for(size_t i = 0; i < count2; i++)
        if(ranges2[i].value >= nclass2)
        {
            free(ranges1);
            free(ranges2);
            return false;
        }

    int16_t *advances = calloc((size_t)nclass1 * nclass2, sizeof(*advances));
    if(!advances)
    {
        free(ranges1);
        free(ranges2);
        return false;
    }

    size_t rec = st + 16;
    for(uint16_t i = 0; i < nclass1; i++)
        for(uint16_t j = 0; j < nclass2; j++, rec += vr1 + vr2)
            if(vf1 & 4)
            {
                uint16_t xadv;
                if(!rd16(data, size, rec + xadv1, &xadv))
                {
                    free(ranges1);
                    free(ranges2);
                    free(advances);
                    return false;
                }
                advances[(size_t)i * nclass2 + j] = (int16_t)xadv;
            }

    uint16_t *coverage       = NULL;
    size_t    coverage_count = 0;

    if(!parse_coverage(data, size, st + cov_off, &coverage, &coverage_count))
    {
        free(ranges1);
        free(ranges2);
        free(advances);
        return false;
    }

    qsort(coverage, coverage_count, sizeof(*coverage), glyph_cmp);

    gpos_class_kern ck = {ranges1,  ranges2,  count1,         count2,    nclass1, nclass2,
                          advances, coverage, coverage_count, g->lookup, g->sub};
    if(!add_class_kern(g, &ck))
    {
        free(ranges1);
        free(ranges2);
        free(advances);
        free(coverage);
        return false;
    }
    return true;
}

static int pair_cmp(const void *a, const void *b)
{
    const gpos_pair *x = a, *y = b;

    if(x->first != y->first) return (int)x->first - (int)y->first;
    return (int)x->second - (int)y->second;
}

sap_gpos *sap_gpos_parse(const unsigned char *data, size_t size)
{
    if(!data || size < 10) return NULL;

    uint16_t major, script_off, feature_off, lookup_off;

    if(!rd16(data, size, 0, &major) || major != 1) return NULL;
    if(!rd16(data, size, 4, &script_off) || !rd16(data, size, 6, &feature_off) ||
       !rd16(data, size, 8, &lookup_off))
        return NULL;
    (void)script_off;  /* script and language filtering is not modelled */

    uint16_t lookup_count;
    if(!rd16(data, size, lookup_off, &lookup_count)) return NULL;

    sap_gpos *g = calloc(1, sizeof(*g));
    bool     *marks = calloc(lookup_count ? lookup_count : 1, 1);
    if(!g || !marks)
    {
        free(g);
        free(marks);
        return NULL;
    }

    /* The feature list: every 'kern' feature marks its lookups. */
    uint16_t feature_count;
    if(!rd16(data, size, feature_off, &feature_count)) goto fail;

    for(uint16_t i = 0; i < feature_count; i++)
    {
        size_t rec = feature_off + 2 + (size_t)i * 6;

        if(rec > size || size - rec < 6) goto fail;
        if(memcmp(data + rec, "kern", 4) != 0) continue;

        uint16_t feat_rel;
        if(!rd16(data, size, rec + 4, &feat_rel)) goto fail;

        size_t   feat = feature_off + feat_rel;
        uint16_t nlookups;
        if(!rd16(data, size, feat + 2, &nlookups)) goto fail;

        for(uint16_t j = 0; j < nlookups; j++)
        {
            uint16_t idx;
            if(!rd16(data, size, feat + 4 + (size_t)j * 2, &idx)) goto fail;
            if(idx < lookup_count) marks[idx] = true;
        }
    }

    /* Each marked lookup: its pair positioning subtables. */
    for(uint16_t i = 0; i < lookup_count; i++)
    {
        if(!marks[i]) continue;

        uint16_t rel;
        if(!rd16(data, size, lookup_off + 2 + (size_t)i * 2, &rel)) goto fail;

        size_t   lookup = lookup_off + rel;
        uint16_t type, flag, sub_count;
        if(!rd16(data, size, lookup, &type) || !rd16(data, size, lookup + 2, &flag) ||
           !rd16(data, size, lookup + 4, &sub_count))
            goto fail;
        (void)flag;

        if(type != 2) continue;  /* only pair positioning kerns */

        for(uint16_t j = 0; j < sub_count; j++)
        {
            uint16_t sub_rel;
            if(!rd16(data, size, lookup + 6 + (size_t)j * 2, &sub_rel)) goto fail;

            size_t   st = lookup + sub_rel;
            uint16_t format;
            if(!rd16(data, size, st, &format)) goto fail;

            g->lookup = i;
            g->sub++;

            if(format == 1)
            {
                if(!parse_pairpos1(data, size, st, g)) goto fail;
            }
            else if(format == 2)
            {
                if(!parse_pairpos2(data, size, st, g)) goto fail;
            }
            /* Other formats do not kern. */
        }
    }

    free(marks);

    if(g->pair_count > 1) qsort(g->pairs, g->pair_count, sizeof(*g->pairs), pair_cmp);

    if(g->pair_count == 0 && g->class_count == 0)
    {
        sap_gpos_free(g);
        return NULL;
    }
    return g;

fail:
    free(marks);
    sap_gpos_free(g);
    return NULL;
}

void sap_gpos_free(sap_gpos *g)
{
    if(!g) return;

    for(size_t i = 0; i < g->class_count; i++)
    {
        free(g->classes[i].ranges1);
        free(g->classes[i].ranges2);
        free(g->classes[i].advances);
        free(g->classes[i].coverage);
    }
    free(g->classes);
    free(g->pairs);
    free(g);
}

/** The class of @p glyph in a sorted range array; 0 when it is in none. */
static uint16_t class_of(const gpos_range *ranges, size_t count, uint16_t glyph)
{
    size_t lo = 0, hi = count;

    while(lo < hi)
    {
        size_t mid = lo + (hi - lo) / 2;

        if(glyph < ranges[mid].first)
            hi = mid;
        else if(glyph > ranges[mid].last)
            lo = mid + 1;
        else
            return ranges[mid].value;
    }
    return 0;
}

/** Whether @p glyph is in the sorted @p glyphs. */
static bool glyph_in(const uint16_t *glyphs, size_t count, uint16_t glyph)
{
    size_t lo = 0, hi = count;

    while(lo < hi)
    {
        size_t mid = lo + (hi - lo) / 2;

        if(glyphs[mid] == glyph) return true;
        if(glyphs[mid] < glyph)
            lo = mid + 1;
        else
            hi = mid;
    }
    return false;
}

/** A subtable that matches the pair: its lookup, its place among the subtables and its adjustment. */
typedef struct
{
    uint16_t lookup;
    uint32_t sub;
    int      advance;
} gpos_match;

int sap_gpos_kern(const sap_gpos *g, uint16_t first, uint16_t second)
{
    if(!g) return 0;

    /* Every subtable that matches the pair: a format 1 subtable with the pair itself, a format 2 one covering the
     * first glyph. Of each lookup only the first of them applies, as a lookup stops at the first subtable that
     * matches; the lookups' adjustments add up. */
    gpos_match matches[64];
    size_t     match_count = 0;

    /* The pairs, sorted by (first, second): the first match and the run of equal keys after it. */
    size_t lo = 0, hi = g->pair_count;
    while(lo < hi)
    {
        size_t         mid = lo + (hi - lo) / 2;
        const gpos_pair *p = &g->pairs[mid];

        if(p->first < first || (p->first == first && p->second < second))
            lo = mid + 1;
        else
            hi = mid;
    }
    for(size_t i = lo; i < g->pair_count && g->pairs[i].first == first && g->pairs[i].second == second &&
                       match_count < sizeof(matches) / sizeof(matches[0]);
        i++)
        matches[match_count++] = (gpos_match){g->pairs[i].lookup, g->pairs[i].sub, g->pairs[i].advance};

    for(size_t i = 0; i < g->class_count && match_count < sizeof(matches) / sizeof(matches[0]); i++)
    {
        const gpos_class_kern *ck = &g->classes[i];

        if(!glyph_in(ck->coverage, ck->coverage_count, first)) continue;

        uint16_t c1      = class_of(ck->ranges1, ck->count1, first);
        uint16_t c2      = class_of(ck->ranges2, ck->count2, second);
        int      advance = c1 < ck->nclass1 && c2 < ck->nclass2 ? ck->advances[(size_t)c1 * ck->nclass2 + c2] : 0;

        matches[match_count++] = (gpos_match){ck->lookup, ck->sub, advance};
    }

    int total = 0;

    for(size_t i = 0; i < match_count; i++)
    {
        bool first_of_lookup = true;

        for(size_t j = 0; j < match_count && first_of_lookup; j++)
            if(matches[j].lookup == matches[i].lookup && matches[j].sub < matches[i].sub) first_of_lookup = false;

        if(first_of_lookup) total += matches[i].advance;
    }

    return total;
}