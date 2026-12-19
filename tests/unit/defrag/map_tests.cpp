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
 * @file map_tests.cpp
 * @brief Unit tests for what DEFRAG's screen shows: the map's blocks, the recommendation and files' fragmentation.
 */

#include <gtest/gtest.h>

#include "fixture.h"
#include "map.h"

namespace
{

TEST(DefragMap, BlocksCoverTheVolume)
{
    Fragmented f(32u << 20, VOLUME_EXFAT, 4096);
    volume     v;

    ASSERT_TRUE(volume_open(&f.device, &v));

    for(uint32_t cells : {1u, 7u, 1200u, 100000u})
    {
        uint32_t per = map_per_block(&v, cells);

        EXPECT_GE((uint64_t)per * cells, v.clusters) << cells;
        EXPECT_LT((uint64_t)(per - 1) * cells, v.clusters) << cells;
        EXPECT_EQ(map_block_of(&v, v.clusters + 1, per), (v.clusters - 1) / per);
    }

    EXPECT_EQ(map_block_of(&v, 1, 1), UINT32_MAX);
    EXPECT_EQ(map_block_of(&v, v.clusters + 2, 1), UINT32_MAX);

    optimize_options options{};
    uint8_t         *movable = map_movable(&v, &options);
    const object    *bitmap  = find(v, "(allocation bitmap)");
    const object    *a       = find(v, "\\A.DAT");

    ASSERT_NE(movable, nullptr);
    EXPECT_EQ(map_block(&v, movable, bitmap->clusters[0] - 2, 1), BLOCK_UNMOVABLE);
    EXPECT_EQ(map_block(&v, movable, a->clusters[0] - 2, 1), BLOCK_USED);
    EXPECT_EQ(map_block(&v, movable, v.clusters - 1, 1), BLOCK_FREE);

    // A block with data and free clusters shows the data, and one with something unmovable shows that.
    uint32_t per = map_per_block(&v, 4);

    EXPECT_EQ(map_block(&v, movable, 0, per), BLOCK_UNMOVABLE);
    EXPECT_EQ(map_block(&v, movable, 3, per), BLOCK_FREE);

    v.owner[v.clusters] = CLUSTER_BAD;
    EXPECT_EQ(map_block(&v, movable, 3, per), BLOCK_BAD);
    v.owner[v.clusters] = CLUSTER_FREE;

    free(movable);
    volume_close(&v);
}

TEST(DefragMap, Recommends)
{
    Fragmented f(32u << 20, 16, 2048);
    volume     v;

    ASSERT_TRUE(volume_open(&f.device, &v));

    optimize_options options{};
    uint8_t         *movable = map_movable(&v, &options);
    unsigned         unfragmented;

    // Files in pieces, the data packed from the start.
    EXPECT_EQ(map_recommend(&v, movable, &unfragmented), RECOMMEND_UNFRAGMENT);
    EXPECT_LT(unfragmented, 50u);

    // A gap among the data.
    const object *a = find(v, "\\A.DAT");

    for(uint32_t k = 0; k < a->count; k++) v.owner[a->clusters[k]] = CLUSTER_FREE;

    EXPECT_EQ(map_recommend(&v, movable, &unfragmented), RECOMMEND_FULL);
    free(movable);
    volume_close(&v);

    // Optimized, nothing is left to do.
    optimize_result result;

    ASSERT_TRUE(volume_open(&f.device, &v));
    options.method = METHOD_FULL;
    ASSERT_TRUE(optimize(&v, &options, &result));
    movable = map_movable(&v, &options);
    EXPECT_EQ(map_recommend(&v, movable, &unfragmented), RECOMMEND_NONE);
    EXPECT_EQ(unfragmented, 100u);
    free(movable);
    volume_close(&v);
}

TEST(DefragMap, Unfragmented)
{
    uint32_t clusters[10] = {2, 3, 4, 5, 6, 7, 8, 9, 10, 11};
    object   o{};

    o.clusters  = clusters;
    o.count     = 10;
    o.fragments = 1;
    EXPECT_EQ(map_unfragmented(&o), 100u);
    o.fragments = 10;
    EXPECT_EQ(map_unfragmented(&o), 10u);
    o.fragments = 2;
    EXPECT_EQ(map_unfragmented(&o), 90u);
    o.count = 0;
    EXPECT_EQ(map_unfragmented(&o), 100u);
}

}  // namespace