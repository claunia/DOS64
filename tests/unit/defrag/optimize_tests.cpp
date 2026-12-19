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
 * @file optimize_tests.cpp
 * @brief Unit tests for DEFRAG's methods: each lays the volume out as it promises, leaves what must stay where it is,
 * and keeps the volume clean for fsck and every file's data.
 */

#include <map>
#include <set>
#include <string>
#include <vector>

#include <gtest/gtest.h>

#include "fixture.h"
#include "optimize.h"

namespace
{

struct Case
{
    const char     *name;
    int             type;
    uint64_t        bytes;
    uint32_t        cluster_size;
    optimize_method method;
};

const Case cases[] = {
    {            "Fat12Full",           12,  4u << 20, 2048,                   METHOD_FULL},
    {            "Fat16Full",           16, 32u << 20, 2048,                   METHOD_FULL},
    {            "Fat32Full",           32, 64u << 20,  512,                   METHOD_FULL},
    {            "ExfatFull", VOLUME_EXFAT, 32u << 20, 4096,                   METHOD_FULL},
    {"Fat16DirectoriesFirst",           16, 32u << 20, 2048, METHOD_FULL_DIRECTORIES_FIRST},
    {"Fat32DirectoriesFirst",           32, 64u << 20,  512, METHOD_FULL_DIRECTORIES_FIRST},
    {"ExfatDirectoriesFirst", VOLUME_EXFAT, 32u << 20, 4096, METHOD_FULL_DIRECTORIES_FIRST},
    {     "Fat12FileReorder",           12,  4u << 20, 2048,      METHOD_FULL_FILE_REORDER},
    {     "Fat32FileReorder",           32, 64u << 20,  512,      METHOD_FULL_FILE_REORDER},
    {     "ExfatFileReorder", VOLUME_EXFAT, 32u << 20, 4096,      METHOD_FULL_FILE_REORDER},
    { "Fat16UnfragmentFiles",           16, 32u << 20, 2048,       METHOD_UNFRAGMENT_FILES},
    { "ExfatUnfragmentFiles", VOLUME_EXFAT, 32u << 20, 4096,       METHOD_UNFRAGMENT_FILES},
    {  "Fat12UnfragmentFree",           12,  4u << 20, 2048,        METHOD_UNFRAGMENT_FREE},
    {  "Fat32UnfragmentFree",           32, 64u << 20,  512,        METHOD_UNFRAGMENT_FREE},
    {  "ExfatUnfragmentFree", VOLUME_EXFAT, 32u << 20, 4096,        METHOD_UNFRAGMENT_FREE},
    { "Fat16DirectoriesOnly",           16, 32u << 20, 2048,       METHOD_DIRECTORIES_ONLY},
    { "ExfatDirectoriesOnly", VOLUME_EXFAT, 32u << 20, 4096,       METHOD_DIRECTORIES_ONLY},
};

const char *const unmovable[] = {"*.SWP"};
const char *const first[]     = {"*.DAT"};

/**
 * Adds files that must stay: a hidden one, one an unmovable pattern names, and MIRROR.FIL, each written in turns; and
 * deletes B.DAT, which was written in turns with A.DAT, to leave holes in the data.
 */
void add_keepers(Fragmented &f, bool exfat, bool keepers = true)
{
    fs_volume *fs = nullptr;
    fs_entry   root, e[3];
    fs_file   *file[3];
    size_t     done;

    ASSERT_EQ((exfat ? fs_exfat_driver : fs_fat_driver).mount(&f.device, &fs), FS_OK);
    fs->driver->root(fs, &root);

    const char   *names[3]      = {"HIDDEN.BIN", "KEEP.SWP", "MIRROR.FIL"};
    const uint8_t attributes[3] = {FS_ATTR_HIDDEN, 0, FS_ATTR_READ_ONLY};
    int           made          = keepers ? 3 : 0;

    for(int i = 0; i < made; i++)
    {
        ASSERT_EQ(fs->driver->create(fs, &root, names[i], 0, &e[i]), FS_OK);
        ASSERT_EQ(fs->driver->file_open(fs, &e[i], &file[i]), FS_OK);
    }

    std::string chunk = pattern(4096, 9);

    for(int k = 0; k < 4; k++)
        for(int i = 0; i < made; i++) fs->driver->file_write(file[i], (uint64_t)k * 4096, chunk.data(), 4096, &done);

    for(int i = 0; i < made; i++)
    {
        fs->driver->file_close(file[i]);
        fs->driver->set_attributes(fs, &e[i], attributes[i]);
    }

    fs_dir  *dir;
    fs_entry found;

    ASSERT_EQ(fs->driver->dir_open(fs, &root, &dir), FS_OK);

    while(fs->driver->dir_read(dir, &found) == FS_OK)
        if(std::string(found.name) == "B.DAT") EXPECT_EQ(fs->driver->remove(fs, &found), FS_OK);

    fs->driver->dir_close(dir);

    fs->driver->flush(fs);
    fs_unmount(fs);
}

std::string differences(const std::map<std::string, std::string> &now, const std::map<std::string, std::string> &was)
{
    std::string out;

    for(const auto &[path, data] : was)
        if(!now.count(path) || now.at(path) != data) out += path + "; ";

    return out + (now.size() == was.size() ? "" : "count differs");
}

class DefragOptimize : public ::testing::TestWithParam<Case>
{
};

/**
 * Optimizes by @p t's method. Without @p keepers, nothing but exFAT's bitmap and up-case table stays, and the layout
 * must be as the method promises: every file whole, the free space at the end, and the order. With them, they must
 * stay where they are, and every other file still end up whole.
 */
void expect_layout(const Case &t, bool keepers)
{
    bool       exfat = t.type == VOLUME_EXFAT;
    Fragmented f(t.bytes, t.type, t.cluster_size, true);

    add_keepers(f, exfat, keepers);

    auto   before = snapshot(f.device, exfat);
    volume v;

    ASSERT_TRUE(volume_open(&f.device, &v));

    optimize_options options{};

    options.method          = t.method;
    options.verify          = true;
    options.unmovable       = unmovable;
    options.unmovable_count = 1;

    if(t.method == METHOD_FULL || t.method == METHOD_FULL_DIRECTORIES_FIRST)
    {
        options.first       = first;
        options.first_count = 1;
    }

    // What must stay, and where.
    std::map<std::string, std::vector<uint32_t>> kept;
    std::vector<bool>                            fixed(v.clusters + 2);

    for(uint32_t i = 0; i < v.object_count; i++)
        if(!optimize_movable(&v, &options, i))
        {
            const object &o = v.objects[i];

            kept[o.path].assign(o.clusters, o.clusters + o.count);

            for(uint32_t k = 0; k < o.count; k++) fixed[o.clusters[k]] = true;
        }

    for(uint32_t c = 2; c < v.clusters + 2; c++)
        if(v.owner[c] == CLUSTER_BAD) fixed[c] = true;

    EXPECT_EQ(kept.count("\\HIDDEN.BIN"), keepers);
    EXPECT_EQ(kept.count("\\KEEP.SWP"), keepers);
    EXPECT_EQ(kept.count("\\MIRROR.FIL"), keepers);

    // Progress never passes its total.
    bool beyond = false;

    options.context  = &beyond;
    options.progress = [](void *context, const volume *, uint32_t, uint64_t done, uint64_t total)
    {
        *static_cast<bool *>(context) |= done > total;
        return true;
    };

    optimize_result result;

    ASSERT_TRUE(optimize(&v, &options, &result)) << "error " << result.error << ", full " << result.full;
    EXPECT_FALSE(beyond);
    EXPECT_GT(result.clusters_moved, 0u);

    for(const auto &[path, clusters] : kept)
    {
        const object *o = find(v, path.c_str());

        ASSERT_NE(o, nullptr) << path;
        EXPECT_EQ(std::vector<uint32_t>(o->clusters, o->clusters + o->count), clusters) << path << " moved";
    }

    // Whether only clusters that stay lie between two of an object's clusters in a row.
    auto whole = [&](const object &o)
    {
        for(uint32_t k = 1; k < o.count; k++)
        {
            if(o.clusters[k] < o.clusters[k - 1]) return false;

            for(uint32_t c = o.clusters[k - 1] + 1; c < o.clusters[k]; c++)
                if(!fixed[c]) return false;
        }

        return true;
    };

    // The highest cluster of data that moves, and the lowest free one.
    uint32_t last_used = 0, first_free = UINT32_MAX;

    for(uint32_t c = 2; c < v.clusters + 2; c++)
    {
        if(v.owner[c] == CLUSTER_FREE && first_free == UINT32_MAX) first_free = c;

        if(v.owner[c] != CLUSTER_FREE && !fixed[c]) last_used = c;
    }

    bool full =
        t.method == METHOD_FULL || t.method == METHOD_FULL_DIRECTORIES_FIRST || t.method == METHOD_FULL_FILE_REORDER;

    if(!keepers && (full || t.method == METHOD_UNFRAGMENT_FREE))
        EXPECT_LT(last_used, first_free) << "the free space is at the end";

    for(uint32_t i = 0; i < v.object_count; i++)
    {
        const object &o = v.objects[i];

        if(!o.count || !optimize_movable(&v, &options, i)) continue;

        if(full || t.method == METHOD_UNFRAGMENT_FILES) EXPECT_TRUE(whole(o)) << o.path;

        if(t.method == METHOD_DIRECTORIES_ONLY && o.kind != OBJECT_FILE) EXPECT_TRUE(whole(o)) << o.path;
    }

    // The order: directories before files, files placed first before the others, and files by directory.
    std::vector<uint32_t> along;

    for(uint32_t c = 2; c < v.clusters + 2; c++)
        if(v.owner[c] != CLUSTER_FREE && !fixed[c] && (along.empty() || along.back() != v.owner[c] - 1))
            along.push_back(v.owner[c] - 1);

    bool               seen_file = false, seen_other = false;
    std::set<uint32_t> done_parents;
    uint32_t           parent = UINT32_MAX;

    for(uint32_t i : keepers ? std::vector<uint32_t>() : along)
    {
        const object &o         = v.objects[i];
        bool          directory = o.kind != OBJECT_FILE;
        bool          dat = !directory && fs_wildcard_match("*.DAT", o.path + std::string(o.path).rfind('\\') + 1);

        if(t.method == METHOD_FULL_DIRECTORIES_FIRST || t.method == METHOD_FULL_FILE_REORDER ||
           t.method == METHOD_DIRECTORIES_ONLY)
        {
            if(directory) EXPECT_FALSE(seen_file) << o.path << " after a file";
        }

        if(options.first_count && !directory)
        {
            if(dat)
                EXPECT_FALSE(seen_other) << o.path << " after a file not placed first";
            else
                seen_other = true;
        }

        if(t.method == METHOD_FULL_FILE_REORDER && !directory && o.parent != parent)
        {
            EXPECT_FALSE(done_parents.count(o.parent)) << o.path << ": its directory's files are apart";
            done_parents.insert(parent);
            parent = o.parent;
        }

        seen_file = seen_file || !directory;
    }

    expect_same_model(v, f.device);
    volume_close(&v);
    EXPECT_TRUE(exfat ? fsck_exfat_clean(f.image) : fsck_fat_clean(f.image));
    EXPECT_EQ(differences(snapshot(f.device, exfat), before), "");
}

TEST_P(DefragOptimize, LaysOutAsPromised) { expect_layout(GetParam(), false); }

TEST_P(DefragOptimize, KeepsWhatStays) { expect_layout(GetParam(), true); }

TEST_P(DefragOptimize, StopsWhenAsked)
{
    const Case &t     = GetParam();
    bool        exfat = t.type == VOLUME_EXFAT;
    Fragmented  f(t.bytes, t.type, t.cluster_size, true);

    add_keepers(f, exfat);

    auto   before = snapshot(f.device, exfat);
    volume v;

    ASSERT_TRUE(volume_open(&f.device, &v));

    int              calls = 0;
    optimize_options options{};
    optimize_result  result;

    options.method   = t.method;
    options.context  = &calls;
    options.progress = [](void *context, const volume *, uint32_t, uint64_t, uint64_t)
    { return ++*static_cast<int *>(context) < 3; };

    EXPECT_FALSE(optimize(&v, &options, &result));
    EXPECT_TRUE(result.stopped);
    EXPECT_EQ(result.error, MOVE_OK);
    volume_close(&v);
    EXPECT_TRUE(exfat ? fsck_exfat_clean(f.image) : fsck_fat_clean(f.image));
    EXPECT_EQ(differences(snapshot(f.device, exfat), before), "");
}

INSTANTIATE_TEST_SUITE_P(Methods, DefragOptimize, ::testing::ValuesIn(cases),
                         [](const ::testing::TestParamInfo<Case> &info) { return std::string(info.param.name); });

/** A volume left with @p spare free clusters: the full methods have little room to move things out of the way. */
void expect_tight(optimize_method method, uint32_t spare)
{
    Fragmented f(4u << 20, 12, 2048, true);

    add_keepers(f, false);

    fs_volume     *fs = nullptr;
    fs_entry       root, e;
    fs_file       *file;
    fs_volume_info info;
    size_t         done;

    ASSERT_EQ(fs_fat_driver.mount(&f.device, &fs), FS_OK);
    fs->driver->info(fs, &info);
    ASSERT_GT(info.free_clusters, spare);
    fs->driver->root(fs, &root);
    fs->driver->create(fs, &root, "FILLER.DAT", 0, &e);
    fs->driver->file_open(fs, &e, &file);

    std::string filler = pattern((size_t)(info.free_clusters - spare) * 2048, 7);

    fs->driver->file_write(file, 0, filler.data(), filler.size(), &done);
    fs->driver->file_close(file);
    fs->driver->flush(fs);
    fs_unmount(fs);

    auto   before = snapshot(f.device, false);
    volume v;

    ASSERT_TRUE(volume_open(&f.device, &v));

    optimize_options options{};
    optimize_result  result;

    options.method = method;

    bool ok = optimize(&v, &options, &result);

    EXPECT_TRUE(ok) << "error " << result.error << ", full " << result.full;
    EXPECT_EQ(result.error, MOVE_OK);
    expect_same_model(v, f.device);
    volume_close(&v);
    EXPECT_TRUE(fsck_fat_clean(f.image));
    EXPECT_EQ(differences(snapshot(f.device, false), before), "");
}

TEST(DefragOptimize, TightSpace)
{
    for(uint32_t spare : {1u, 2u, 5u, 20u})
    {
        SCOPED_TRACE(spare);
        expect_tight(METHOD_FULL, spare);
        expect_tight(METHOD_FULL_FILE_REORDER, spare);
        expect_tight(METHOD_UNFRAGMENT_FREE, spare);
    }
}

TEST(DefragOptimize, FillsGapsBeforeWhatStays)
{
    // A hidden file in pieces with gaps of 3 clusters between them, a big file after it, and small files after that.
    Fragmented f(32u << 20, 16, 2048);
    fs_volume *fs = nullptr;
    fs_entry   root, hidden, e;
    fs_file   *file;
    size_t     done;

    ASSERT_EQ(fs_fat_driver.mount(&f.device, &fs), FS_OK);
    f.fs = fs;
    fs->driver->root(fs, &root);
    fs->driver->create(fs, &root, "HIDDEN.BIN", 0, &hidden);
    fs->driver->file_open(fs, &hidden, &file);

    std::string           cluster = pattern(2048, 4);
    std::vector<fs_entry> gaps;

    for(int i = 0; i < 10; i++)
    {
        fs->driver->file_write(file, (uint64_t)i * 2048, cluster.data(), 2048, &done);
        fs->driver->flush(fs);

        for(int g = 0; g < 3; g++)
        {
            char name[16];

            snprintf(name, sizeof(name), "G%d%d.TMP", i, g);
            fs->driver->create(fs, &root, name, 0, &e);
            f.write_file(e, cluster);
            gaps.push_back(e);
        }
    }

    fs->driver->file_close(file);
    fs->driver->set_attributes(fs, &hidden, FS_ATTR_HIDDEN);
    fs->driver->create(fs, &root, "BIG.DAT", 0, &e);
    f.write_file(e, pattern(20 * 2048, 6));

    for(int i = 0; i < 30; i++)
    {
        char name[16];

        snprintf(name, sizeof(name), "S%02d.DAT", i);
        fs->driver->create(fs, &root, name, 0, &e);
        f.write_file(e, pattern(2048, i));
    }

    // The gaps are found again by name, as removing entries may move others.
    fs_dir  *dir;
    fs_entry found;

    fs->driver->dir_open(fs, &root, &dir);

    std::vector<fs_entry> doomed;

    while(fs->driver->dir_read(dir, &found) == FS_OK)
        if(std::string(found.name).find(".TMP") != std::string::npos) doomed.push_back(found);

    fs->driver->dir_close(dir);

    for(const fs_entry &d : doomed) EXPECT_EQ(fs->driver->remove(fs, &d), FS_OK);

    fs->driver->flush(fs);
    fs_unmount(fs);
    f.fs = nullptr;

    auto   before = snapshot(f.device, false);
    volume v;

    ASSERT_TRUE(volume_open(&f.device, &v));
    ASSERT_EQ(find(v, "\\HIDDEN.BIN")->fragments, 10u);

    optimize_options options{};
    optimize_result  result;

    options.method = METHOD_FULL;
    ASSERT_TRUE(optimize(&v, &options, &result));
    EXPECT_EQ(find(v, "\\BIG.DAT")->fragments, 1u) << "the small files filled the gaps";

    for(uint32_t i = 0; i < v.object_count; i++)
        if(optimize_movable(&v, &options, i)) EXPECT_LE(v.objects[i].fragments, 1u) << v.objects[i].path;

    volume_close(&v);
    EXPECT_TRUE(fsck_fat_clean(f.image));
    EXPECT_EQ(differences(snapshot(f.device, false), before), "");
}

TEST(DefragOptimize, HiddenFilesMoveWithH)
{
    Fragmented f(32u << 20, 16, 2048, true);

    add_keepers(f, false);

    volume v;

    ASSERT_TRUE(volume_open(&f.device, &v));

    optimize_options options{};
    uint32_t         hidden = index_of(v, "\\HIDDEN.BIN"), mirror = index_of(v, "\\MIRROR.FIL");

    EXPECT_FALSE(optimize_movable(&v, &options, hidden));
    options.move_hidden = true;
    EXPECT_TRUE(optimize_movable(&v, &options, hidden));
    EXPECT_FALSE(optimize_movable(&v, &options, mirror)) << "MIRORSAV.FIL names its clusters";
    volume_close(&v);
}

}  // namespace