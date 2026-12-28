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
 * @file items.c
 * @brief What a MAXVIEW window shows: its items, their kinds, ViewMAX's orders and wildcards, and its information line.
 */

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <fs/names.h>

#include "items.h"
#include "mvstrings.h"

void items_clear(item_list *l) { l->count = 0; }

void items_free(item_list *l)
{
    free(l->items);
    *l = (item_list){0};
}

item *items_add(item_list *l, item_kind kind, const char *name)
{
    if(l->count == l->capacity)
    {
        int   bigger = l->capacity ? l->capacity * 2 : 64;
        item *grown  = realloc(l->items, (size_t)bigger * sizeof(item));

        if(!grown) return NULL;

        l->items    = grown;
        l->capacity = bigger;
    }

    item *it = &l->items[l->count++];

    memset(it, 0, sizeof(*it));
    it->kind = kind;
    snprintf(it->name, sizeof(it->name), "%s", name);
    snprintf(it->shown, sizeof(it->shown), "%s", name);
    return it;
}

const char *items_type(const char *name)
{
    const char *dot = strrchr(name, '.');

    return dot && dot != name ? dot + 1 : "";
}

size_t items_cut(const char *name, size_t chars, char *out)
{
    size_t n = strlen(name);

    if(n <= chars)
    {
        memcpy(out, name, n + 1);
        return n;
    }

    if(chars)
    {
        memcpy(out, name, chars - 1);
        out[chars - 1] = '~';
    }

    out[chars] = '\0';
    return chars;
}

static int compare_ci(const char *a, const char *b)
{
    for(;; a++, b++)
    {
        int ca = toupper((unsigned char)*a), cb = toupper((unsigned char)*b);

        if(ca != cb || !ca) return ca - cb;
    }
}

item_kind items_kind_of(const char *name, uint8_t attributes)
{
    static const char *const programs[] = {"EXE", "COM", "BAT", "BTM", "APP", "ACC"};
    const char              *type       = items_type(name);

    if(attributes & 0x10) return ITEM_FOLDER;

    for(size_t i = 0; i < sizeof(programs) / sizeof(programs[0]); i++)
        if(!compare_ci(type, programs[i])) return ITEM_APPLICATION;

    return ITEM_DOCUMENT;
}

bool items_sapphire_program(const char *name)
{
    const char *type = items_type(name);

    return !compare_ci(type, "APP") || !compare_ci(type, "ACC");
}

bool items_sapphire_accessory(const char *name)
{
    return !compare_ci(items_type(name), "ACC");
}

bool items_match(const char *pattern, const char *name)
{
    // DOS64's wildcards, as the kernel's searches match them: by characters, without regard to case in any script.
    return fs_wildcard_match(pattern, name);
}

static item_order sort_order;

static int rank(const item *it)
{ return it->kind == ITEM_NEW_FOLDER ? 0 : it->kind == ITEM_FOLDER ? 1 : it->kind == ITEM_DRIVE ? 1 : 2; }

static int compare(const void *pa, const void *pb)
{
    const item *a = pa, *b = pb;
    int         d = rank(a) - rank(b);

    if(d) return d;

    if(a->kind == ITEM_DRIVE) return (int)a->drive - (int)b->drive;

    // Folders stay in name order whatever the order of the files.
    if(rank(a) == 2) switch(sort_order)
        {
            case ORDER_TYPE:
                d = compare_ci(items_type(a->name), items_type(b->name));
                break;
            case ORDER_SIZE:
                d = a->size > b->size ? -1 : a->size < b->size;
                break;
            case ORDER_DATE:
                d = a->when > b->when ? -1 : a->when < b->when;
                break;
            case ORDER_NAME:
                break;
        }

    return d ? d : compare_ci(a->name, b->name);
}

void items_sort(item_list *l, item_order order)
{
    sort_order = order;

    if(l->count > 1) qsort(l->items, (size_t)l->count, sizeof(item), compare);
}

void items_thousands(uint64_t value, char *out, size_t size)
{
    char digits[32], grouped[48];
    int  n = snprintf(digits, sizeof(digits), "%llu", (unsigned long long)value), g = 0;

    for(int i = 0; i < n; i++)
    {
        if(i && (n - i) % 3 == 0) grouped[g++] = ',';

        grouped[g++] = digits[i];
    }

    grouped[g] = '\0';
    snprintf(out, size, "%s", grouped);
}

void items_info(const item_list *l, item_order order, bool order_too, char *out, size_t size)
{
    static const int order_ids[] = {MV_STR_ORDER_NAME, MV_STR_ORDER_TYPE, MV_STR_ORDER_SIZE,
                                    MV_STR_ORDER_DATE};
    int                      folders = 0, files = 0;
    uint64_t                 bytes = 0;
    char                     total[48];

    for(int i = 0; i < l->count; i++)
    {
        if(l->items[i].kind == ITEM_FOLDER) folders++;

        if(l->items[i].kind == ITEM_APPLICATION || l->items[i].kind == ITEM_DOCUMENT)
        {
            files++;
            bytes += l->items[i].size;
        }
    }

    items_thousands(bytes, total, sizeof(total));

    int n = snprintf(out, size, MV_STR(MV_STR_STATUS_COUNTS_FMT), folders, total, files);

    if(order_too && n > 0 && (size_t)n < size)
        snprintf(out + n, size - (size_t)n, MV_STR(MV_STR_STATUS_SORTED_FMT), MV_STR(order_ids[order]));
    else if(n > 0 && (size_t)n + 1 < size)
        strcat(out, ".");
}