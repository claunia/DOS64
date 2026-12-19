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
 * @file map.c
 * @brief What DEFRAG's screen shows of a volume: its map, the method it recommends, and how unfragmented files are.
 */

#include "map.h"

#include <stdlib.h>

uint32_t map_per_block(const volume *v, uint32_t cells)
{
    if(!cells) return v->clusters ? v->clusters : 1;

    uint32_t per = (uint32_t)(((uint64_t)v->clusters + cells - 1) / cells);

    return per ? per : 1;
}

uint8_t *map_movable(const volume *v, const optimize_options *options)
{
    uint8_t *movable = malloc(v->object_count ? v->object_count : 1);

    if(!movable) return NULL;

    for(uint32_t i = 0; i < v->object_count; i++) movable[i] = optimize_movable(v, options, i);

    return movable;
}

block_kind map_block(const volume *v, const uint8_t *movable, uint32_t block, uint32_t per_block)
{
    uint64_t   first = 2 + (uint64_t)block * per_block, end = first + per_block;
    block_kind kind = BLOCK_FREE;

    if(end > (uint64_t)v->clusters + 2) end = (uint64_t)v->clusters + 2;

    for(uint64_t c = first; c < end; c++)
    {
        uint32_t owner = v->owner[c];

        if(owner == CLUSTER_BAD) return BLOCK_BAD;

        if(owner == CLUSTER_FREE) continue;

        if(!movable[owner - 1])
            kind = BLOCK_UNMOVABLE;
        else if(kind == BLOCK_FREE)
            kind = BLOCK_USED;
    }

    return kind;
}

uint32_t map_block_of(const volume *v, uint32_t cluster, uint32_t per_block)
{
    if(cluster < 2 || cluster >= v->clusters + 2) return UINT32_MAX;

    return (cluster - 2) / per_block;
}

recommendation map_recommend(const volume *v, const uint8_t *movable, unsigned *unfragmented)
{
    uint64_t used = 0, whole = 0;
    bool     pieces = false;

    for(uint32_t i = 0; i < v->object_count; i++)
    {
        const object *o = &v->objects[i];

        used += o->count;

        if(o->fragments <= 1)
            whole += o->count;
        else if(movable[i])
            pieces = true;
    }

    *unfragmented = used ? (unsigned)(whole * 100 / used) : 100;

    // A gap: a free cluster before the last data that can move.
    uint32_t last = 0;

    for(uint32_t c = v->clusters + 1; c >= 2 && !last; c--)
        if(v->owner[c] != CLUSTER_FREE && v->owner[c] != CLUSTER_BAD && movable[v->owner[c] - 1]) last = c;

    for(uint32_t c = 2; c < last; c++)
        if(v->owner[c] == CLUSTER_FREE) return RECOMMEND_FULL;

    return pieces ? RECOMMEND_UNFRAGMENT : RECOMMEND_NONE;
}

unsigned map_unfragmented(const object *o)
{
    if(o->count <= 1) return 100;

    return (unsigned)((uint64_t)(o->count - o->fragments + 1) * 100 / o->count);
}