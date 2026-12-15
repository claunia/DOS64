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
 * @file cross_tests.cpp
 * @brief Unit tests where other systems read what DOS64 writes: mtools for FAT, 7-Zip for ISO9660, Linux for exFAT.
 *
 * The opposite direction, DOS64 reading what other tools write, is in the tests of each driver. The exFAT test mounts a
 *  * loop device through udisks, which needs a desktop session, so it runs only when DOS64_TEST_UDISKS=1 is set.
 */

#include <cstdlib>
#include <fstream>
#include <map>
#include <string>

#include <gtest/gtest.h>

#include <fs/format.h>
#include <fs/master.h>

#include "image.h"

namespace
{

/** The files written in every direction, by path with '/'. */
std::map<std::string, std::string> files()
{
    std::map<std::string, std::string> f;
    std::string                        big(200000, '\0');

    for(size_t i = 0; i < big.size(); i++) big[i] = (char)((i * 7) % 251);

    f["README.TXT"]                     = "Hello from DOS64\r\n";
    f["Long File Name.txt"]             = "A file with a long name.\r\n";
    f["naïve café.txt"]                 = "Unicode name\r\n";
    f["BIG.BIN"]                        = big;
    f["DIR1/Nested Directory/deep.txt"] = "Deep inside.\r\n";

    for(int i = 0; i < 40; i++) f["many/file number " + std::to_string(i) + ".txt"] = std::to_string(i);

    return f;
}

bool have(const char *tool)
{ return std::system((std::string("command -v ") + tool + " > /dev/null 2>&1").c_str()) == 0; }

std::string temporary_directory()
{
    char path[] = "/tmp/dos64-cross-XXXXXX";

    return mkdtemp(path) ? path : "";
}

void remove_tree(const std::string &path)
{ std::system(("chmod -R u+w '" + path + "' && rm -rf '" + path + "'").c_str()); }

std::string slurp(const std::string &path)
{
    std::ifstream in(path, std::ios::binary);

    if(!in) return "<missing>";

    return std::string((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
}

/** Writes the files into a mounted volume through its driver. */
void write_files(fs_volume *volume)
{
    std::map<std::string, fs_entry> dirs;
    const fs_driver                *d = volume->driver;

    ASSERT_EQ(d->root(volume, &dirs[""]), FS_OK);

    for(auto &[path, data] : files())
    {
        std::string parent;
        size_t      start = 0, slash;

        while((slash = path.find('/', start)) != std::string::npos)
        {
            std::string dir = path.substr(0, slash);

            if(!dirs.count(dir))
                ASSERT_EQ(d->create(volume, &dirs[parent], path.substr(start, slash - start).c_str(), FS_ATTR_DIRECTORY,
                                    &dirs[dir]),
                          FS_OK);

            parent = dir;
            start  = slash + 1;
        }

        fs_entry entry;
        fs_file *file;
        size_t   done;

        ASSERT_EQ(d->create(volume, &dirs[parent], path.substr(start).c_str(), 0, &entry), FS_OK) << path;
        ASSERT_EQ(d->file_open(volume, &entry, &file), FS_OK);
        ASSERT_EQ(d->file_write(file, 0, data.data(), data.size(), &done), FS_OK);
        d->file_close(file);
    }

    ASSERT_EQ(d->flush(volume), FS_OK);
}

/** Compares a host directory with the files. */
void expect_files(const std::string &root)
{
    for(auto &[path, data] : files()) EXPECT_EQ(slurp(root + "/" + path), data) << path;
}

}  // namespace

class FatToMtools : public ::testing::TestWithParam<uint32_t>
{
};

TEST_P(FatToMtools, MtoolsReadsWhatDos64Writes)
{
    if(!have("mcopy")) GTEST_SKIP() << "mtools is missing";

    Image                 image;
    fs_fat_format_options options{};
    fs_volume            *volume;

    options.type  = GetParam();
    options.label = "CROSS";
    image.bytes.assign(GetParam() == 12 ? 1474560 : GetParam() == 16 ? 16u << 20 : 40u << 20, 0);

    fs_device device = image.device();

    ASSERT_EQ(fs_fat_format(&device, &options), FS_OK);
    ASSERT_EQ(fs_fat_driver.mount(&device, &volume), FS_OK);
    write_files(volume);
    fs_unmount(volume);

    std::string dir = temporary_directory(), path = dir + "/fat.img";

    image.save(path);
    ASSERT_EQ(
        std::system(("MTOOLS_SKIP_CHECK=1 mcopy -s -n -i '" + path + "' ::/* '" + dir + "/' 2> /dev/null").c_str()), 0);
    expect_files(dir);
    remove_tree(dir);
}

INSTANTIATE_TEST_SUITE_P(Types, FatToMtools, ::testing::Values(12u, 16u, 32u));

static bool read_string(void *context, uint64_t offset, void *buffer, size_t length)
{
    auto *data = static_cast<const std::string *>(context);

    std::memcpy(buffer, data->data() + offset, length);

    return true;
}

static bool write_image(void *context, uint64_t, uint32_t count, const void *data)
{
    auto *bytes = static_cast<std::vector<uint8_t> *>(context);

    bytes->insert(bytes->end(), (const uint8_t *)data, (const uint8_t *)data + (size_t)count * 2048);

    return true;
}

TEST(IsoTo7zip, SevenZipReadsWhatDos64Writes)
{
    if(!have("7z")) GTEST_SKIP() << "7-Zip is missing";

    auto                                 contents = files();
    fs_iso_tree                         *tree     = fs_iso_tree_new(std::malloc, std::free);
    std::map<std::string, fs_iso_node *> dirs;

    dirs[""] = fs_iso_root(tree);

    for(auto &[path, data] : contents)
    {
        std::string parent;
        size_t      start = 0, slash;

        while((slash = path.find('/', start)) != std::string::npos)
        {
            std::string dir = path.substr(0, slash);

            if(!dirs.count(dir))
                dirs[dir] = fs_iso_add_directory(tree, dirs[parent], path.substr(start, slash - start).c_str());

            parent = dir;
            start  = slash + 1;
        }

        fs_iso_add_file(tree, dirs[parent], path.substr(start).c_str(), data.size(), read_string, &data, false);
    }

    Image          image;
    fs_iso_options options{};

    options.volume_id  = "CROSS";
    options.joliet     = true;
    options.rock_ridge = true;
    options.time       = fs_time{2026, 12, 15, 12, 0, 0, 0};
    options.write      = write_image;
    options.context    = &image.bytes;

    ASSERT_EQ(fs_iso_write(tree, &options), FS_OK);
    fs_iso_tree_free(tree);

    std::string dir = temporary_directory(), path = dir + "/cd.iso";

    image.save(path);
    ASSERT_EQ(std::system(("7z x -y -o'" + dir + "/x' '" + path + "' > /dev/null").c_str()), 0);
    expect_files(dir + "/x");
    remove_tree(dir);
}

TEST(ExfatToLinux, LinuxReadsWhatDos64Writes)
{
    const char *enabled = std::getenv("DOS64_TEST_UDISKS");

    if(!enabled || std::string(enabled) != "1" || !have("udisksctl"))
        GTEST_SKIP() << "set DOS64_TEST_UDISKS=1 to mount through udisks";

    Image      image;
    fs_volume *volume;

    image.bytes.assign(32u << 20, 0);

    fs_device               device  = image.device();
    fs_exfat_format_options options = {0, 0, "CROSS", 0};

    ASSERT_EQ(fs_exfat_format(&device, &options), FS_OK);
    ASSERT_EQ(fs_exfat_driver.mount(&device, &volume), FS_OK);
    write_files(volume);
    fs_unmount(volume);

    std::string dir = temporary_directory(), path = dir + "/exfat.img", out = dir + "/out";

    image.save(path);

    // Mounted read only, copied out, unmounted.
    std::string script = "set -e; loop=$(udisksctl loop-setup --no-user-interaction -r -f '" + path +
                         "' | sed -n 's/.* as \\(\\/dev\\/loop[0-9]*\\)\\.$/\\1/p'); "
                         "where=$(udisksctl mount --no-user-interaction -b $loop | sed -n 's/^Mounted .* at //p'); "
                         "cp -r \"$where\" '" +
                         out +
                         "'; udisksctl unmount --no-user-interaction -b $loop > /dev/null; "
                         "udisksctl loop-delete --no-user-interaction -b $loop";

    std::ofstream(dir + "/mount.sh") << script;
    ASSERT_EQ(std::system(("bash '" + dir + "/mount.sh'").c_str()), 0);
    expect_files(out);
    remove_tree(dir);
}