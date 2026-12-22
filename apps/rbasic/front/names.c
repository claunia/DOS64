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
 * @file names.c
 * @brief The program's names, the keywords, the messages and a line's arena (D320).
 *
 * A name is one entry whatever its case and its suffix: QBasic spells `abc`, `ABC` and `Abc$` the same way everywhere,
 * the way it was last typed. The table is an open-addressing hash of the names in capitals.
 */

#include <ctype.h>
#include <stdlib.h>
#include <string.h>

#include "front/internal.h"

struct rbf_names
{
    char    **text;  ///< Each name's spelling, NUL-terminated
    uint32_t  count;
    uint32_t  cap;
    uint32_t *slots;  ///< id + 1, or 0 for a free slot
    uint32_t  nslots;
};

static uint32_t hash_name(const char *text, size_t len)
{
    uint32_t h = 2166136261u;
    for(size_t i = 0; i < len; i++)
    {
        h ^= (uint8_t)toupper((unsigned char)text[i]);
        h *= 16777619u;
    }
    return h;
}

static bool same_name(const char *a, const char *b, size_t len)
{
    for(size_t i = 0; i < len; i++)
        if(toupper((unsigned char)a[i]) != toupper((unsigned char)b[i])) return false;
    return b[len] == '\0';
}

rbf_names *rbf_names_new(void)
{
    rbf_names *names = calloc(1, sizeof(*names));
    if(!names) return NULL;
    names->nslots = 64;
    names->slots  = calloc(names->nslots, sizeof(uint32_t));
    if(!names->slots)
    {
        free(names);
        return NULL;
    }
    return names;
}

void rbf_names_free(rbf_names *names)
{
    if(!names) return;
    for(uint32_t i = 0; i < names->count; i++) free(names->text[i]);
    free(names->text);
    free(names->slots);
    free(names);
}

static uint32_t *find_slot(const rbf_names *names, const char *text, size_t len)
{
    uint32_t mask = names->nslots - 1;
    for(uint32_t i = hash_name(text, len) & mask;; i = (i + 1) & mask)
    {
        uint32_t *slot = &names->slots[i];
        if(*slot == 0 || same_name(text, names->text[*slot - 1], len)) return slot;
    }
}

uint32_t rbf_names_find(const rbf_names *names, const char *text, size_t len)
{
    uint32_t *slot = find_slot(names, text, len);
    return *slot ? *slot - 1 : RBF_NO_NAME;
}

static bool grow(rbf_names *names)
{
    uint32_t  nslots = names->nslots * 2;
    uint32_t *slots  = calloc(nslots, sizeof(uint32_t));
    if(!slots) return false;
    free(names->slots);
    names->slots  = slots;
    names->nslots = nslots;
    for(uint32_t id = 0; id < names->count; id++)
    {
        uint32_t *slot = find_slot(names, names->text[id], strlen(names->text[id]));
        *slot          = id + 1;
    }
    return true;
}

uint32_t rbf_names_intern(rbf_names *names, const char *text, size_t len)
{
    uint32_t *slot = find_slot(names, text, len);
    if(*slot) return *slot - 1;
    if((names->count + 1) * 2 > names->nslots)
    {
        if(!grow(names)) return RBF_NO_NAME;
        slot = find_slot(names, text, len);
    }
    if(names->count == names->cap)
    {
        uint32_t cap  = names->cap ? names->cap * 2 : 32;
        char   **more = realloc(names->text, cap * sizeof(char *));
        if(!more) return RBF_NO_NAME;
        names->text = more;
        names->cap  = cap;
    }
    char *copy = malloc(len + 1);
    if(!copy) return RBF_NO_NAME;
    memcpy(copy, text, len);
    copy[len]                 = '\0';
    names->text[names->count] = copy;
    *slot                     = ++names->count;
    return names->count - 1;
}

void rbf_names_respell(rbf_names *names, uint32_t id, const char *text, size_t len)
{
    if(id >= names->count || strlen(names->text[id]) != len) return;
    memcpy(names->text[id], text, len);
}

const char *rbf_names_text(const rbf_names *names, uint32_t id) { return id < names->count ? names->text[id] : ""; }

uint32_t rbf_names_count(const rbf_names *names) { return names->count; }

/* ---- Keywords --------------------------------------------------------------------------------------------------- */

#define KW_TEXT(id, text, flags)  text,
#define KW_FLAGS(id, text, flags) flags,
static const char *const keyword_text[]  = {"", RBF_KEYWORD_LIST(KW_TEXT)};
static const uint8_t     keyword_flags[] = {0, RBF_KEYWORD_LIST(KW_FLAGS)};
#undef KW_TEXT
#undef KW_FLAGS

const char *rbf_keyword_text(rbf_keyword kw) { return kw < RBF_KW_COUNT ? keyword_text[kw] : ""; }

unsigned rbf_keyword_flags(rbf_keyword kw) { return kw < RBF_KW_COUNT ? keyword_flags[kw] : 0; }

rbf_keyword rbf_keyword_find(const char *word, size_t len)
{
    // The list is in alphabetical order, so a binary search finds the word.
    size_t lo = 1, hi = RBF_KW_COUNT;
    while(lo < hi)
    {
        size_t      mid = (lo + hi) / 2;
        const char *kw  = keyword_text[mid];
        int         cmp = 0;
        size_t      i   = 0;
        for(; i < len && kw[i]; i++)
        {
            int a = toupper((unsigned char)word[i]), b = (unsigned char)kw[i];
            if(a != b)
            {
                cmp = a < b ? -1 : 1;
                break;
            }
        }
        if(cmp == 0) cmp = (i == len) ? (kw[i] ? -1 : 0) : 1;
        if(cmp == 0) return (rbf_keyword)mid;
        if(cmp < 0)
            hi = mid;
        else
            lo = mid + 1;
    }
    return RBF_KW_NONE;
}

/* ---- Messages --------------------------------------------------------------------------------------------------- */

#define MSG_TEXT(id, text) text,
static const char *const message_text[] = {RBF_MESSAGE_LIST(MSG_TEXT)};
#undef MSG_TEXT

const char *rbf_msg_text(rbf_msg msg) { return msg < RBF_MSG_COUNT ? message_text[msg] : ""; }

/* ---- Arena ------------------------------------------------------------------------------------------------------ */

rbf_arena *rbf_arena_new(size_t size)
{
    rbf_arena *arena = malloc(sizeof(*arena) + size);
    if(!arena) return NULL;
    arena->next = NULL;
    arena->used = 0;
    arena->size = size;
    return arena;
}

void rbf_arena_free(rbf_arena *arena)
{
    while(arena)
    {
        rbf_arena *next = arena->next;
        free(arena);
        arena = next;
    }
}

void *rbf_arena_alloc(rbf_arena **arena, size_t size, jmp_buf *oom)
{
    size = (size + sizeof(max_align_t) - 1) & ~(sizeof(max_align_t) - 1);
    if(!*arena || (*arena)->used + size > (*arena)->size)
    {
        rbf_arena *more = rbf_arena_new(size > 4096 ? size : 4096);
        if(!more) longjmp(*oom, 1);
        more->next = *arena;
        *arena     = more;
    }
    void *p = (unsigned char *)(*arena)->data + (*arena)->used;
    (*arena)->used += size;
    memset(p, 0, size);
    return p;
}