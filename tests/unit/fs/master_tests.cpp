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
 * @file master_tests.cpp
 * @brief Unit tests for writing ISO9660 images, read back by the DOS64 driver and by xorriso.
 */

#include <cstdlib>
#include <fstream>
#include <map>
#include <string>
#include <vector>

#include <gtest/gtest.h>

#include <fs/eltorito.h>
#include <fs/master.h>

#include "image.h"

namespace
{

std::string pattern(size_t size, int seed)
{
    std::string data(size, '\0');

    for(size_t i = 0; i < size; i++) data[i] = (char)((i * 7 + seed) % 251);

    return data;
}

bool read_string(void *context, uint64_t offset, void *buffer, size_t length)
{
    auto *data = static_cast<const std::string *>(context);

    if(offset + length > data->size()) return false;

    std::memcpy(buffer, data->data() + offset, length);

    return true;
}

bool write_image(void *context, uint64_t block, uint32_t count, const void *data)
{
    auto *bytes = static_cast<std::vector<uint8_t> *>(context);

    if(bytes->size() != block * 2048) return false;

    bytes->insert(bytes->end(), (const uint8_t *)data, (const uint8_t *)data + (size_t)count * 2048);

    return true;
}

/** The files every test image holds, and how to build its tree. */
class Mastered : public ::testing::Test
{
protected:
    std::map<std::string, std::string> files;  ///< Path with '/' to contents.
    std::string                        boot = pattern(1474560, 9);
    Image                              image;
    fs_volume                         *volume = nullptr;

    void SetUp() override
    {
        files["README.TXT"]                         = "Hello from DOS64\r\n";
        files["Long File Name.txt"]                 = "A file with a long name.\r\n";
        files["naïve café.txt"]                     = "Unicode name\r\n";
        files["BIG.BIN"]                            = pattern(300000, 1);
        files["empty"]                              = "";
        files["DIR1/Nested Directory/deep.txt"]     = "Deep inside.\r\n";
        files["a/b/c/d/e/f/g/h/i/bottom.txt"]       = "Nine levels down.\r\n";
        files[std::string(240, 'x') + ".long name"] = "A name of 250 characters.\r\n";

        for(int i = 0; i < 150; i++)
        {
            char name[64];

            snprintf(name, sizeof(name), "many/file number %03d.txt", i);
            files[name] = std::to_string(i);
        }
    }

    void TearDown() override
    {
        if(volume) fs_unmount(volume);
    }

    void master(bool joliet, bool rock_ridge, bool efi = false)
    {
        fs_iso_tree                         *tree = fs_iso_tree_new(std::malloc, std::free);
        std::map<std::string, fs_iso_node *> dirs;

        dirs[""] = fs_iso_root(tree);

        for(auto &[path, data] : files)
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

            ASSERT_NE(
                fs_iso_add_file(tree, dirs[parent], path.substr(start).c_str(), data.size(), read_string, &data, false),
                nullptr);
        }

        fs_iso_options options{};

        options.volume_id  = "DOS64 test";
        options.joliet     = joliet;
        options.rock_ridge = rock_ridge;
        options.time       = fs_time{2026, 12, 15, 12, 34, 56, 0};
        options.write      = write_image;
        options.context    = &image.bytes;

        if(efi)
            options.efi_boot = fs_iso_add_file(tree, dirs[""], "EFIBOOT.IMG", boot.size(), read_string, &boot, true);

        uint64_t blocks = fs_iso_size(tree, &options);

        ASSERT_EQ(fs_iso_write(tree, &options), FS_OK);
        EXPECT_EQ(image.bytes.size(), blocks * 2048);
        fs_iso_tree_free(tree);

        image.sector_size = 2048;

        fs_device device = image.device(true);

        ASSERT_EQ(fs_iso9660_driver.mount(&device, &volume), FS_OK);
    }

    std::string read_file(const std::string &path)
    {
        fs_entry entry;
        fs_file *file;
        size_t   done;

        if(fs_walk(volume, path.c_str(), &entry) != FS_OK) return "<not found>";

        std::string data(entry.size, '\0');

        EXPECT_EQ(volume->driver->file_open(volume, &entry, &file), FS_OK);
        EXPECT_EQ(volume->driver->file_read(file, 0, data.data(), data.size(), &done), FS_OK);
        volume->driver->file_close(file);

        return data;
    }

    /** Every file, through its long name; Joliet names stop at 103 characters. */
    void check_long_names(size_t longest)
    {
        for(auto &[path, data] : files)
        {
            std::string dos = "\\" + path.substr(0, longest);

            for(char &c : dos)
                if(c == '/') c = '\\';

            EXPECT_EQ(read_file(dos), data) << path;
        }
    }

    /** Saves the image and runs xorriso on it; returns its exit status. */
    int xorriso(const std::string &arguments, std::string *output = nullptr)
    {
        if(std::system("command -v xorriso > /dev/null 2>&1") != 0) return -1;

        char path[] = "/tmp/dos64-iso-XXXXXX";
        int  fd     = mkstemp(path);

        close(fd);
        image.save(path);

        std::string out = std::string(path) + ".out";
        std::string command =
            "xorriso -abort_on FAILURE -indev " + std::string(path) + " " + arguments + " > " + out + " 2>&1";
        int status = std::system(command.c_str());

        if(output)
        {
            std::ifstream in(out);

            output->assign(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
        }

        unlink(path);
        unlink(out.c_str());

        return status;
    }
};

}  // namespace

TEST_F(Mastered, PrimaryTreeOnly)
{
    master(false, false);

    fs_volume_info info;

    ASSERT_EQ(volume->driver->info(volume, &info), FS_OK);
    EXPECT_STREQ(info.label, "DOS64 TEST") << "upper case; spaces are kept, as other tools keep them";
    EXPECT_EQ(read_file("\\README.TXT"), "Hello from DOS64\r\n");
    EXPECT_EQ(read_file("\\LONG_FIL.TXT"), "A file with a long name.\r\n");
    EXPECT_EQ(read_file("\\BIG.BIN"), files["BIG.BIN"]);
    EXPECT_EQ(read_file("\\DIR1\\NESTED_D\\DEEP.TXT"), "Deep inside.\r\n");
    EXPECT_EQ(read_file("\\MANY\\FILE_NUM.TXT"), "0") << "the first of the names that meet keeps its name";
    EXPECT_EQ(read_file("\\MANY\\FILE_N10.TXT"), "10") << "the others get numeric tails";
    EXPECT_EQ(read_file("\\EMPTY"), "");
}

TEST_F(Mastered, JolietNames)
{
    master(true, false);
    check_long_names(103);
}

TEST_F(Mastered, RockRidgeNames)
{
    master(true, true);
    check_long_names(std::string::npos);

    // The 250-character name needs a continuation area.
    fs_entry entry;

    ASSERT_EQ(fs_walk(volume, ("\\" + std::string(240, 'x') + ".long name").c_str(), &entry), FS_OK);
    EXPECT_EQ(entry.size, 27u);
}

TEST_F(Mastered, XorrisoReadsTheImage)
{
    master(true, true);

    std::string output;
    int         status = xorriso("-find / -type f", &output);

    if(status < 0) GTEST_SKIP() << "xorriso is missing";

    ASSERT_EQ(status, 0) << output;
    EXPECT_NE(output.find("'/DIR1/Nested Directory/deep.txt'"), std::string::npos) << output;
    EXPECT_NE(output.find("'/naïve café.txt'"), std::string::npos) << output;
    EXPECT_NE(output.find("'/a/b/c/d/e/f/g/h/i/bottom.txt'"), std::string::npos) << output;

    // The data, extracted by xorriso.
    char dir[] = "/tmp/dos64-extract-XXXXXX";

    ASSERT_NE(mkdtemp(dir), nullptr);
    ASSERT_EQ(xorriso(std::string("-osirrox on -extract / ") + dir + "/x"), 0);

    for(auto &[path, data] : files)
    {
        std::ifstream in(std::string(dir) + "/x/" + path, std::ios::binary);
        std::string   got((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());

        EXPECT_EQ(got, data) << path;
    }

    std::system((std::string("chmod -R u+w ") + dir + " && rm -rf " + dir).c_str());
}

TEST_F(Mastered, ElToritoEfiBoot)
{
    master(true, true, true);

    fs_device     device = image.device(true);
    fs_boot_entry entries[2];
    size_t        count;

    ASSERT_EQ(fs_eltorito_read(&device, entries, 2, &count), FS_OK);
    ASSERT_EQ(count, 1u);
    EXPECT_EQ(entries[0].platform, FS_BOOT_PLATFORM_EFI);
    EXPECT_TRUE(entries[0].bootable);
    EXPECT_EQ(entries[0].sectors, 2880u);
    EXPECT_EQ(std::string((const char *)&image.bytes[entries[0].block * 2048ull], boot.size()), boot);

    fs_entry hidden;

    EXPECT_EQ(fs_walk(volume, "\\EFIBOOT.IMG", &hidden), FS_NOT_FOUND) << "the boot image has no directory entry";

    std::string output;

    if(xorriso("-report_el_torito plain", &output) >= 0) EXPECT_NE(output.find("UEFI"), std::string::npos) << output;
}