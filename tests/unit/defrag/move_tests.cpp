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
 * @file move_tests.cpp
 * @brief Unit tests for DEFRAG's moves: on FAT12, FAT16, FAT32 and exFAT volumes, every move leaves the volume clean
 * for fsck, every file's data as it was, and the model as the volume reads again.
 */

#include <map>
#include <string>
#include <vector>

#include <gtest/gtest.h>

#include "fixture.h"
#include "move.h"

namespace
{

struct Layout
{
    const char *name;
    int         type;
    uint64_t    bytes;
    uint32_t    cluster_size;
};

const Layout layouts[] = {
    {"Fat12",           12,  4u << 20, 2048},
    {"Fat16",           16, 32u << 20, 2048},
    {"Fat32",           32, 64u << 20,  512},
    {"Exfat", VOLUME_EXFAT, 32u << 20, 4096},
};

/** The first run of @p count free clusters from @p from on, or 0. */
uint32_t free_run(const volume &v, uint32_t count, uint32_t from = 2)
{
    for(uint32_t c = from, run = 0; c < v.clusters + 2; c++)
    {
        run = v.owner[c] == CLUSTER_FREE ? run + 1 : 0;

        if(run == count) return c - count + 1;
    }

    return 0;
}

/** The model in memory and the one read again from the volume hold the same objects at the same clusters. */
void expect_same_model(volume &memory, const fs_device &device)
{
    volume disk;

    ASSERT_TRUE(volume_open(&device, &disk));
    EXPECT_EQ(disk.object_count, memory.object_count);

    for(uint32_t i = 0; i < memory.object_count; i++)
    {
        const object &m = memory.objects[i];
        const object *d = find(disk, m.path);

        ASSERT_NE(d, nullptr) << m.path;
        ASSERT_EQ(d->count, m.count) << m.path;
        EXPECT_EQ(d->no_chain, m.no_chain) << m.path;

        for(uint32_t k = 0; k < m.count; k++) EXPECT_EQ(d->clusters[k], m.clusters[k]) << m.path << " cluster " << k;
    }

    for(uint32_t c = 2; c < memory.clusters + 2; c++)
        EXPECT_EQ(disk.owner[c] == CLUSTER_FREE, memory.owner[c] == CLUSTER_FREE) << "cluster " << c;

    volume_close(&disk);
}

/** The paths whose data differs between two snapshots, or that only one has. */
std::string differences(const std::map<std::string, std::string> &now, const std::map<std::string, std::string> &was)
{
    std::string out;

    for(const auto &[path, data] : was)
        if(!now.count(path))
            out += path + " is gone; ";
        else if(now.at(path) != data)
            out += path + " differs; ";

    for(const auto &[path, data] : now)
        if(!was.count(path)) out += path + " is new; ";

    return out;
}

void expect_clean(const Layout &layout, Fragmented &f, const std::map<std::string, std::string> &before)
{
    bool exfat = layout.type == VOLUME_EXFAT;

    EXPECT_TRUE(exfat ? fsck_exfat_clean(f.image) : fsck_fat_clean(f.image));
    EXPECT_EQ(differences(snapshot(f.device, exfat), before), "");
}

class DefragMove : public ::testing::TestWithParam<Layout>
{
};

TEST_P(DefragMove, UnfragmentsEveryObject)
{
    const Layout &layout = GetParam();
    Fragmented    f(layout.bytes, layout.type, layout.cluster_size, true);
    auto          before = snapshot(f.device, layout.type == VOLUME_EXFAT);
    volume        v;

    ASSERT_TRUE(volume_open(&f.device, &v));
    ASSERT_EQ(v.type, layout.type);

    unsigned moved = 0;

    for(uint32_t i = 0; i < v.object_count; i++)
    {
        object &o = v.objects[i];

        if(!move_possible(&v, i) || o.fragments < 2) continue;

        uint32_t to = free_run(v, o.count);

        ASSERT_NE(to, 0u) << o.path;
        ASSERT_EQ(move_clusters(&v, i, 0, o.count, to, true), MOVE_OK) << o.path;
        EXPECT_EQ(o.fragments, 1u) << o.path;
        EXPECT_EQ(o.clusters[0], to) << o.path;
        moved++;
    }

    EXPECT_GE(moved, 3u) << "A.DAT, B.DAT and C.DAT at least";
    expect_same_model(v, f.device);

    volume_stats s;

    volume_stats_of(&v, &s);
    EXPECT_EQ(s.fragmented, 0u);
    EXPECT_EQ(s.free, f.free_clusters);
    volume_close(&v);
    expect_clean(layout, f, before);
}

TEST_P(DefragMove, MovesParts)
{
    const Layout &layout = GetParam();
    Fragmented    f(layout.bytes, layout.type, layout.cluster_size, true);
    bool          exfat  = layout.type == VOLUME_EXFAT;
    auto          before = snapshot(f.device, exfat);
    volume        v;

    ASSERT_TRUE(volume_open(&f.device, &v));

    uint32_t a = index_of(v, "\\A.DAT"), sub = index_of(v, "\\Sub directory");
    uint32_t deeper = index_of(v, "\\Sub directory\\Deeper"), inner = index_of(v, "\\Sub directory\\inner file.txt");

    ASSERT_NE(a, UINT32_MAX);
    ASSERT_NE(sub, UINT32_MAX);
    ASSERT_NE(deeper, UINT32_MAX);
    ASSERT_NE(inner, UINT32_MAX);
    ASSERT_GE(v.objects[a].count, 6u);
    ASSERT_GE(v.objects[sub].count, 2u) << "the directory spans clusters";

    // A run from the middle, the first cluster alone, and the last.
    uint32_t count = v.objects[a].count;

    ASSERT_EQ(move_clusters(&v, a, 2, 3, free_run(v, 3), true), MOVE_OK);
    ASSERT_EQ(move_clusters(&v, a, 0, 1, free_run(v, 1, v.clusters / 2), true), MOVE_OK);
    ASSERT_EQ(move_clusters(&v, a, count - 1, 1, free_run(v, 1), false), MOVE_OK);
    expect_same_model(v, f.device);

    // A directory with a subdirectory, whose ".." names it; then the subdirectory; then a directory's last cluster.
    ASSERT_EQ(move_clusters(&v, sub, 0, v.objects[sub].count, free_run(v, v.objects[sub].count), true), MOVE_OK);
    ASSERT_EQ(move_clusters(&v, deeper, 0, 1, free_run(v, 1, v.clusters / 3), true), MOVE_OK);
    ASSERT_EQ(move_clusters(&v, sub, v.objects[sub].count - 1, 1, free_run(v, 1, v.clusters / 4), true), MOVE_OK);
    ASSERT_EQ(move_clusters(&v, inner, 0, 1, free_run(v, 1), true), MOVE_OK);
    expect_same_model(v, f.device);

    // The root, where its first cluster is in the boot sector.
    uint32_t root = 0;

    ASSERT_EQ(v.objects[root].kind, OBJECT_ROOT);

    if(layout.type == 32 || exfat)
    {
        uint32_t first = free_run(v, v.objects[root].count, v.clusters / 2);

        ASSERT_EQ(move_clusters(&v, root, 0, v.objects[root].count, first, true), MOVE_OK);
        EXPECT_EQ(v.root_cluster, first);
    }
    else
        EXPECT_FALSE(move_possible(&v, root));

    expect_same_model(v, f.device);
    volume_close(&v);
    expect_clean(layout, f, before);
}

/** An image whose writes to some sectors come out wrong, as on a failing disk. */
struct Faulty
{
    Image   *image;
    uint64_t first, last;

    static bool write(void *context, uint64_t sector, uint32_t count, const void *buffer)
    {
        auto *self = static_cast<Faulty *>(context);

        if(!Image::write(self->image, sector, count, buffer)) return false;

        for(uint64_t s = sector; s < sector + count; s++)
            if(s >= self->first && s <= self->last) self->image->bytes[s * self->image->sector_size] ^= 0xFF;

        return true;
    }

    static bool read(void *context, uint64_t sector, uint32_t count, void *buffer)
    { return Image::read(static_cast<Faulty *>(context)->image, sector, count, buffer); }
};

TEST_P(DefragMove, FailedCopyChangesNothing)
{
    const Layout &layout = GetParam();
    Fragmented    f(layout.bytes, layout.type, layout.cluster_size);
    auto          before = snapshot(f.device, layout.type == VOLUME_EXFAT);
    volume        v;

    ASSERT_TRUE(volume_open(&f.device, &v));

    uint32_t  a = index_of(v, "\\A.DAT"), count = v.objects[a].count, to = free_run(v, count);
    uint32_t  first = v.objects[a].clusters[0];
    uint64_t  bad   = v.data_start + (uint64_t)(to + count / 2 - 2) * v.cluster_sectors;
    Faulty    faulty{&f.image, bad, bad};
    fs_device device = f.device;

    device.context = &faulty;
    device.read    = Faulty::read;
    device.write   = Faulty::write;
    v.device       = &device;

    EXPECT_EQ(move_clusters(&v, a, 0, count, to, true), MOVE_VERIFY);
    EXPECT_EQ(v.objects[a].clusters[0], first);
    EXPECT_EQ(v.owner[to], (uint32_t)CLUSTER_FREE);

    v.device = &f.device;
    expect_same_model(v, f.device);
    volume_close(&v);
    expect_clean(layout, f, before);
}

/** An image that loses power after some writes: the ones after it never reach the disk. */
struct Cut
{
    Image *image;
    int    left;

    static bool write(void *context, uint64_t sector, uint32_t count, const void *buffer)
    {
        auto *self = static_cast<Cut *>(context);

        if(self->left <= 0) return false;

        self->left--;
        return Image::write(self->image, sector, count, buffer);
    }

    static bool read(void *context, uint64_t sector, uint32_t count, void *buffer)
    { return Image::read(static_cast<Cut *>(context)->image, sector, count, buffer); }
};

/** Moves @p path's clusters from @p from, @p count of them, with the power cut after each number of writes in turn. */
void expect_cut_safe(const Layout &layout, const char *path, uint32_t from, uint32_t count)
{
    Fragmented f(layout.bytes, layout.type, layout.cluster_size, true);
    bool       exfat    = layout.type == VOLUME_EXFAT;
    auto       before   = snapshot(f.device, exfat);
    auto       pristine = f.image.bytes;

    for(int writes = 0;; writes++)
    {
        f.image.bytes = pristine;

        volume v;

        ASSERT_TRUE(volume_open(&f.device, &v));

        uint32_t  index = index_of(v, path);
        uint32_t  n     = count ? count : v.objects[index].count;
        Cut       cut{&f.image, writes};
        fs_device device = f.device;

        device.context = &cut;
        device.read    = Cut::read;
        device.write   = Cut::write;
        v.device       = &device;

        move_status status = move_clusters(&v, index, from, n, free_run(v, n, v.clusters / 2), true);

        volume_close(&v);
        EXPECT_EQ(differences(snapshot(f.device, exfat), before), "") << path << " cut after " << writes << " writes";

        if(status == MOVE_OK)
        {
            EXPECT_GT(writes, 2) << path;
            break;
        }

        ASSERT_LT(writes, 1000) << path;
    }
}

TEST_P(DefragMove, PowerCutLosesNoData)
{
    const Layout &layout = GetParam();

    expect_cut_safe(layout, "\\A.DAT", 0, 0);
    expect_cut_safe(layout, "\\A.DAT", 2, 3);
    expect_cut_safe(layout, "\\Sub directory", 0, 0);

    if(layout.type == 32 || layout.type == VOLUME_EXFAT) expect_cut_safe(layout, "\\", 0, 0);
}

TEST_P(DefragMove, RefusesWhatCannotMove)
{
    const Layout &layout = GetParam();
    Fragmented    f(layout.bytes, layout.type, layout.cluster_size);
    volume        v;

    ASSERT_TRUE(volume_open(&f.device, &v));

    uint32_t a = index_of(v, "\\A.DAT"), b = index_of(v, "\\B.DAT");

    EXPECT_EQ(move_clusters(&v, a, 0, 1, v.objects[b].clusters[0], true), MOVE_NOT_FREE);
    EXPECT_EQ(move_clusters(&v, a, 0, v.objects[a].count + 1, free_run(v, 64), true), MOVE_INVALID);
    EXPECT_EQ(move_clusters(&v, a, 0, 1, v.clusters + 2, true), MOVE_INVALID);

    if(layout.type == VOLUME_EXFAT)
    {
        uint32_t bitmap = index_of(v, "(allocation bitmap)");

        EXPECT_FALSE(move_possible(&v, bitmap));
        EXPECT_EQ(move_clusters(&v, bitmap, 0, 1, free_run(v, 1), true), MOVE_INVALID);
    }

    volume_close(&v);
}

INSTANTIATE_TEST_SUITE_P(Layouts, DefragMove, ::testing::ValuesIn(layouts),
                         [](const ::testing::TestParamInfo<Layout> &info) { return std::string(info.param.name); });

}  // namespace