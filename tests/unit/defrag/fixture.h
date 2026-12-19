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
 * @file fixture.h
 * @brief DEFRAG's test volumes: FAT and exFAT volumes lib/fs makes, with files written in turns so that they are in
 * pieces, and a snapshot of every file's data to compare after moves.
 */

#ifndef DOS64_TESTS_UNIT_DEFRAG_FIXTURE_H
#define DOS64_TESTS_UNIT_DEFRAG_FIXTURE_H

#include <gtest/gtest.h>

#include <map>
#include <string>

#include <fs/format.h>

#include "image.h"
#include "volume.h"

inline std::string pattern(size_t size, int seed)
{
    std::string data(size, '\0');

    for(size_t i = 0; i < size; i++) data[i] = (char)((i * 13 + seed) % 251);

    return data;
}

/**
 * A volume with A.DAT and B.DAT written in turns of 4 KiB, so that each is in pieces, and "Sub directory" with
 * "inner file.txt". With @p deep, the subdirectory also holds "Deeper" with a file, and 40 files with long names
 * written in turns with C.DAT, so that the directory itself spans clusters that are not one after another.
 */
struct Fragmented
{
    Image      image;
    fs_device  device{};
    fs_volume *fs            = nullptr;
    uint64_t   free_clusters = 0;

    Fragmented(uint64_t bytes, int type, uint32_t cluster_size, bool deep = false)
    {
        image.bytes.assign(bytes, 0);
        device = image.device();

        if(type == VOLUME_EXFAT)
        {
            fs_exfat_format_options options{};

            options.cluster_size = cluster_size;
            EXPECT_EQ(fs_exfat_format(&device, &options), FS_OK);
            EXPECT_EQ(fs_exfat_driver.mount(&device, &fs), FS_OK);
        }
        else
        {
            fs_fat_format_options options{};

            options.type         = (uint32_t)type;
            options.cluster_size = cluster_size;
            EXPECT_EQ(fs_fat_format(&device, &options), FS_OK);
            EXPECT_EQ(fs_fat_driver.mount(&device, &fs), FS_OK);
        }

        fs_entry root, a, b, dir, c;
        fs_file *fa, *fb;

        fs->driver->root(fs, &root);
        fs->driver->create(fs, &root, "A.DAT", 0, &a);
        fs->driver->create(fs, &root, "B.DAT", 0, &b);
        fs->driver->file_open(fs, &a, &fa);
        fs->driver->file_open(fs, &b, &fb);

        std::string chunk_a = pattern(4096, 1), chunk_b = pattern(4096, 2);
        size_t      done;

        for(int i = 0; i < 10; i++)
        {
            fs->driver->file_write(fa, (uint64_t)i * 4096, chunk_a.data(), 4096, &done);
            fs->driver->file_write(fb, (uint64_t)i * 4096, chunk_b.data(), 4096, &done);
        }

        fs->driver->file_close(fa);
        fs->driver->file_close(fb);

        fs->driver->create(fs, &root, "Sub directory", FS_ATTR_DIRECTORY, &dir);
        fs->driver->create(fs, &dir, "inner file.txt", 0, &c);
        write_file(c, "hello");

        if(deep)
        {
            fs_entry deeper, d, filler;
            fs_file *ff;

            fs->driver->create(fs, &dir, "Deeper", FS_ATTR_DIRECTORY, &deeper);
            fs->driver->create(fs, &deeper, "x.txt", 0, &d);
            write_file(d, "deep down");
            fs->driver->create(fs, &root, "C.DAT", 0, &filler);
            fs->driver->file_open(fs, &filler, &ff);

            std::string chunk_c = pattern(4096, 3);

            for(int i = 0; i < 40; i++)
            {
                char     name[64];
                fs_entry e;

                snprintf(name, sizeof(name), "Entry number %02d with a long name.txt", i);
                fs->driver->create(fs, &dir, name, 0, &e);
                write_file(e, pattern(100 + i, i));
                fs->driver->file_write(ff, (uint64_t)i * 4096, chunk_c.data(), 4096, &done);
            }

            fs->driver->file_close(ff);
        }

        fs->driver->flush(fs);

        fs_volume_info info;

        fs->driver->info(fs, &info);
        free_clusters = info.free_clusters;
        fs_unmount(fs);
        fs = nullptr;
    }

    void write_file(const fs_entry &entry, const std::string &data)
    {
        fs_file *f;
        size_t   done;

        fs->driver->file_open(fs, &entry, &f);
        fs->driver->file_write(f, 0, data.data(), data.size(), &done);
        fs->driver->file_close(f);
    }
};

/** Every file's data and every directory, by path, as lib/fs reads them. */
inline void snapshot_of(fs_volume *fs, const fs_entry &directory, const std::string &path,
                        std::map<std::string, std::string> &out)
{
    fs_dir  *dir;
    fs_entry e;

    ASSERT_EQ(fs->driver->dir_open(fs, &directory, &dir), FS_OK) << path;

    while(fs->driver->dir_read(dir, &e) == FS_OK)
    {
        std::string name = e.name;

        if(name == "." || name == "..") continue;

        std::string full = path + "\\" + name;

        if(e.attributes & FS_ATTR_DIRECTORY)
        {
            out[full] = "<directory>";
            snapshot_of(fs, e, full, out);
            continue;
        }

        fs_file    *f;
        std::string data(e.size, '\0');
        size_t      done = 0;

        ASSERT_EQ(fs->driver->file_open(fs, &e, &f), FS_OK) << full;
        EXPECT_EQ(fs->driver->file_read(f, 0, data.data(), data.size(), &done), FS_OK) << full;
        EXPECT_EQ(done, data.size()) << full;
        fs->driver->file_close(f);
        out[full] = data;
    }

    fs->driver->dir_close(dir);
}

inline std::map<std::string, std::string> snapshot(const fs_device &device, bool exfat)
{
    std::map<std::string, std::string> out;
    fs_volume                         *fs = nullptr;
    fs_entry                           root;

    EXPECT_EQ((exfat ? fs_exfat_driver : fs_fat_driver).mount(&device, &fs), FS_OK);

    if(!fs) return out;

    fs->driver->root(fs, &root);
    snapshot_of(fs, root, "", out);
    fs_unmount(fs);
    return out;
}

inline const object *find(volume &v, const char *path)
{
    for(uint32_t i = 0; i < v.object_count; i++)
        if(std::string(v.objects[i].path) == path) return &v.objects[i];

    return nullptr;
}

inline uint32_t index_of(volume &v, const char *path)
{
    const object *o = find(v, path);

    return o ? (uint32_t)(o - v.objects) : UINT32_MAX;
}

/** The model in memory and the one read again from the volume hold the same objects at the same clusters. */
inline void expect_same_model(volume &memory, const fs_device &device)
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

#endif  // DOS64_TESTS_UNIT_DEFRAG_FIXTURE_H