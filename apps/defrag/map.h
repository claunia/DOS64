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
 * @file map.h
 * @brief What DEFRAG's screen shows of a volume: its map of blocks of clusters, the method it recommends, and how
 * unfragmented each file is.
 */

#ifndef DOS64_DEFRAG_MAP_H
#define DOS64_DEFRAG_MAP_H

#include "optimize.h"

#ifdef __cplusplus
extern "C"
{
#endif

    /** What a block of the map shows: the strongest of its clusters' kinds, in this order. */
    typedef enum
    {
        BLOCK_FREE,
        BLOCK_USED,
        BLOCK_UNMOVABLE,
        BLOCK_BAD,
    } block_kind;

    typedef enum
    {
        RECOMMEND_NONE,        ///< No file in pieces, and the data packed from the start.
        RECOMMEND_UNFRAGMENT,  ///< Files in pieces, but the data packed: unfragment files only.
        RECOMMEND_FULL,        ///< Gaps among the data: full optimization.
    } recommendation;

    /** The clusters each of @p cells blocks stands for, so that they cover the volume: at least 1. */
    uint32_t map_per_block(const volume *v, uint32_t cells);

    /**
     * Per object, 1 when the options let it move; NULL without memory. map_block() takes it, so that the map is
     * drawn without asking the options of each cluster.
     */
    uint8_t *map_movable(const volume *v, const optimize_options *options);

    /** Block @p block's kind, of @p per_block clusters each, from cluster 2. */
    block_kind map_block(const volume *v, const uint8_t *movable, uint32_t block, uint32_t per_block);

    /** The block cluster @p cluster is in; UINT32_MAX for one outside the data. */
    uint32_t map_block_of(const volume *v, uint32_t cluster, uint32_t per_block);

    /** What DEFRAG recommends for the volume, and the share of its data in files not in pieces, in @p unfragmented. */
    recommendation map_recommend(const volume *v, const uint8_t *movable, unsigned *unfragmented);

    /** How much of an object is in one piece with the cluster before it: 100 for a file in one piece. */
    unsigned map_unfragmented(const object *o);

#ifdef __cplusplus
}
#endif

#endif  // DOS64_DEFRAG_MAP_H