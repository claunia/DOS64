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
 * @file disk.h
 * @brief SETUP's test disks: a whole disk held in memory, the devices of its partitions, and a source of files on a
 * volume lib/fs reads.
 */

#ifndef DOS64_TESTS_UNIT_SETUP_DISK_H
#define DOS64_TESTS_UNIT_SETUP_DISK_H

#include <gtest/gtest.h>

#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

#include <fs/fs.h>

#include "image.h"
#include "install.h"
#include "layout.h"

/** Random bytes that are the same in every run. */
inline void test_random(void *context, uint8_t *bytes, size_t count)
{
    auto *state = static_cast<uint32_t *>(context);

    for(size_t i = 0; i < count; i++)
    {
        *state   = *state * 1103515245u + 12345u;
        bytes[i] = (uint8_t)(*state >> 16);
        if(!bytes[i]) bytes[i] = 1;
    }
}

/** A whole disk in memory. */
struct Disk
{
    Image image;

    Disk(uint64_t mib, uint32_t sector_size = 512)
    {
        image.sector_size = sector_size;
        image.bytes.assign(mib << 20, 0);
    }

    uint64_t sectors() const { return image.bytes.size() / image.sector_size; }

    layout_disk *read()
    {
        static layout_disk disk;

        EXPECT_EQ(layout_read(Image::read, &image, image.sector_size, sectors(), &disk), LAYOUT_OK);
        return &disk;
    }

    void write(const layout_plan &plan)
    { EXPECT_EQ(layout_write(Image::read, Image::write, &image, &plan), LAYOUT_OK); }

    /** A copy of a partition's bytes, as an image of its own. */
    Image extract(uint64_t first, uint64_t sectors) const
    {
        Image part;

        part.sector_size = image.sector_size;
        part.bytes.assign(image.bytes.begin() + (long)(first * image.sector_size),
                          image.bytes.begin() + (long)((first + sectors) * image.sector_size));
        return part;
    }
};

/** A partition of a Disk, as an fs_device. */
struct Window
{
    Image   *image;
    uint64_t first;

    static bool read(void *context, uint64_t sector, uint32_t count, void *buffer)
    {
        auto *w = static_cast<Window *>(context);

        return Image::read(w->image, w->first + sector, count, buffer);
    }

    static bool write(void *context, uint64_t sector, uint32_t count, const void *buffer)
    {
        auto *w = static_cast<Window *>(context);

        return Image::write(w->image, w->first + sector, count, buffer);
    }

    fs_device device(uint64_t sectors)
    {
        fs_device d = image->device();

        d.sectors = sectors;
        d.read    = read;
        d.write   = write;
        d.context = this;
        return d;
    }
};

/** An install_source over a volume lib/fs reads. */
struct VolumeSource
{
    fs_volume     *volume;
    install_source source{};

    struct Open
    {
        fs_file *file;
        uint64_t offset;
    };

    explicit VolumeSource(fs_volume *v) : volume(v)
    {
        source.context = this;
        source.list    = list;
        source.stat    = stat;
        source.open    = open;
        source.read    = read;
        source.read_at = read_at;
        source.close   = close;
    }

    static void to_item(const fs_entry &e, install_item *item)
    {
        std::memset(item, 0, sizeof(*item));
        std::snprintf(item->name, sizeof(item->name), "%s", e.name);
        item->directory  = e.attributes & FS_ATTR_DIRECTORY;
        item->size       = e.size;
        item->attributes = e.attributes;
        item->created    = e.created;
        item->modified   = e.modified;
        item->accessed   = e.accessed;
    }

    static bool walk(VolumeSource *s, const char *path, fs_entry *entry)
    {
        if(!path[0]) return s->volume->driver->root(s->volume, entry) == FS_OK;

        return fs_walk(s->volume, (std::string("\\") + path).c_str(), entry) == FS_OK;
    }

    static bool list(void *context, const char *path, install_found found, void *argument)
    {
        auto    *s = static_cast<VolumeSource *>(context);
        fs_entry directory, entry;
        fs_dir  *dir;

        if(!walk(s, path, &directory) || s->volume->driver->dir_open(s->volume, &directory, &dir) != FS_OK)
            return false;

        bool going = true;

        while(going && s->volume->driver->dir_read(dir, &entry) == FS_OK)
        {
            if(!std::strcmp(entry.name, ".") || !std::strcmp(entry.name, "..") || (entry.attributes & FS_ATTR_VOLUME))
                continue;

            install_item item;

            to_item(entry, &item);
            going = found(argument, &item);
        }

        s->volume->driver->dir_close(dir);
        return true;
    }

    static bool stat(void *context, const char *path, install_item *item)
    {
        fs_entry entry;

        if(!walk(static_cast<VolumeSource *>(context), path, &entry)) return false;

        to_item(entry, item);
        return true;
    }

    static void *open(void *context, const char *path)
    {
        auto    *s = static_cast<VolumeSource *>(context);
        fs_entry entry;
        fs_file *file;

        if(!walk(s, path, &entry) || s->volume->driver->file_open(s->volume, &entry, &file) != FS_OK) return nullptr;

        return new Open{file, 0};
    }

    static bool read(void *file, void *buffer, size_t size, size_t *done)
    {
        auto *o  = static_cast<Open *>(file);
        // The driver of the open file reads it.
        bool  ok = fs_fat_driver.file_read(o->file, o->offset, buffer, size, done) == FS_OK;

        o->offset += *done;
        return ok;
    }

    static bool read_at(void *file, uint64_t offset, void *buffer, size_t size)
    {
        auto  *o = static_cast<Open *>(file);
        size_t done;

        return fs_fat_driver.file_read(o->file, offset, buffer, size, &done) == FS_OK && done == size;
    }

    static void close(void *file)
    {
        auto *o = static_cast<Open *>(file);

        fs_fat_driver.file_close(o->file);
        delete o;
    }
};

#endif  // DOS64_TESTS_UNIT_SETUP_DISK_H