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
 * @file image.h
 * @brief A filesystem image in memory, as an fs_device, for tests.
 */

#ifndef DOS64_TESTS_UNIT_FS_IMAGE_H
#define DOS64_TESTS_UNIT_FS_IMAGE_H

#include <cstdlib>
#include <cstring>
#include <fstream>
#include <string>
#include <vector>

#include <unistd.h>

#include <fs/fs.h>

/** An image file held in memory, read and written through an fs_device. */
struct Image
{
    std::vector<uint8_t> bytes;
    uint32_t             sector_size = 512;
    int                  reads       = 0;
    int                  writes      = 0;

    bool load(const std::string &path)
    {
        std::ifstream file(path, std::ios::binary | std::ios::ate);

        if(!file) return false;

        bytes.resize((size_t)file.tellg());
        file.seekg(0);
        file.read((char *)bytes.data(), (std::streamsize)bytes.size());

        return file && !bytes.empty();
    }

    void save(const std::string &path) const
    {
        std::ofstream file(path, std::ios::binary);

        file.write((const char *)bytes.data(), (std::streamsize)bytes.size());
    }

    static bool read(void *context, uint64_t sector, uint32_t count, void *buffer)
    {
        auto    *self   = static_cast<Image *>(context);
        uint64_t offset = sector * self->sector_size, length = (uint64_t)count * self->sector_size;

        if(offset + length > self->bytes.size()) return false;

        std::memcpy(buffer, &self->bytes[offset], length);
        self->reads++;

        return true;
    }

    static bool write(void *context, uint64_t sector, uint32_t count, const void *buffer)
    {
        auto    *self   = static_cast<Image *>(context);
        uint64_t offset = sector * self->sector_size, length = (uint64_t)count * self->sector_size;

        if(offset + length > self->bytes.size()) return false;

        std::memcpy(&self->bytes[offset], buffer, length);
        self->writes++;

        return true;
    }

    static void now(fs_time *time) { *time = fs_time{2026, 12, 15, 12, 34, 56, 0}; }

    fs_device device(bool read_only = false)
    {
        fs_device d{};

        d.sector_size = sector_size;
        d.sectors     = bytes.size() / sector_size;
        d.read_only   = read_only;
        d.read        = read;
        d.write       = write;
        d.context     = this;
        d.allocate    = std::malloc;
        d.free        = std::free;
        d.codepage    = nls_codepage_find(437);
        d.now         = now;

        return d;
    }
};

/** Where make-images.sh put the images, or empty when they could not be made. */
inline std::string image_path(const char *name)
{
    std::string path = std::string(DOS64_FS_IMAGES) + "/" + name;

    return std::ifstream(path) ? path : "";
}

/**
 * Saves the image and runs a filesystem checker, such as fsck.fat, on it without changing it. True when it finds
 * nothing wrong, or when the checker is missing.
 */
inline bool fsck_clean(const Image &image, const char *checker)
{
    if(std::system((std::string("command -v ") + checker + " > /dev/null 2>&1").c_str()) != 0) return true;

    char path[] = "/tmp/dos64-fs-XXXXXX";
    int  fd     = mkstemp(path);

    if(fd < 0) return false;

    close(fd);
    image.save(path);

    std::string command = std::string(checker) + " -n " + path + " > /dev/null 2>&1";
    int         result  = std::system(command.c_str());

    unlink(path);

    return result == 0;
}

inline bool fsck_fat_clean(const Image &image) { return fsck_clean(image, "fsck.fat"); }

inline bool fsck_exfat_clean(const Image &image) { return fsck_clean(image, "fsck.exfat"); }

#endif  // DOS64_TESTS_UNIT_FS_IMAGE_H