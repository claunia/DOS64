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
 * @file btrfs_tests.cpp
 * @brief Unit tests for DOS64's btrfs reader (drivers/fs/btrfs), reading volumes mkfs.btrfs and Linux wrote.
 *
 * make-images.sh builds the images; images/content.sh describes the files they hold.
 */

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <memory>
#include <set>
#include <string>
#include <vector>

#include <gtest/gtest.h>

#include "reader.h"

namespace
{
long allocations;  // Blocks btrfs_allocate() gave that btrfs_free() has not taken back.
bool fail_after_enabled;
long fail_after;  // When enabled, allocations fail once this many more have been made.
}  // namespace

extern "C" void *btrfs_allocate(size_t size)
{
    if(fail_after_enabled && fail_after-- <= 0) return nullptr;
    void *block = std::malloc(size ? size : 1);
    if(block) allocations++;
    return block;
}

extern "C" void btrfs_free(void *pointer)
{
    if(pointer) allocations--;
    std::free(pointer);
}

namespace
{
/** An image file read through a btrfs_device, in sectors of any size. */
struct Device
{
    FILE    *file   = nullptr;
    uint64_t size   = 0;
    int      reads  = 0;
    bool     broken = false;

    ~Device()
    {
        if(file) std::fclose(file);
    }

    bool open(const std::string &path)
    {
        file = std::fopen(path.c_str(), "rb");
        if(!file) return false;
        std::fseek(file, 0, SEEK_END);
        size = (uint64_t)std::ftell(file);
        return size > 0;
    }

    btrfs_device device(uint32_t sector_size) { return {&Device::read_sized, this, size / sector_size, sector_size}; }

    uint32_t sector_size = 512;

    static int read_sized(void *context, uint64_t sector, uint32_t count, void *buffer)
    {
        auto *self = static_cast<Device *>(context);
        self->reads++;
        if(self->broken) return 1;

        uint64_t offset = sector * self->sector_size, length = (uint64_t)count * self->sector_size;
        if(offset + length > self->size) return 1;
        if(std::fseek(self->file, (long)offset, SEEK_SET) != 0) return 1;
        return std::fread(buffer, 1, length, self->file) == length ? 0 : 1;
    }
};

std::string image_path(const std::string &name) { return std::string(DOS64_BTRFS_IMAGES) + "/" + name; }

/** A volume mounted from image files, unmounted at the end of the test. */
struct Volume
{
    std::vector<std::unique_ptr<Device>> devices;
    btrfs_volume                        *volume = nullptr;
    btrfs_status                         status = BTRFS_INVALID;

    ~Volume() { btrfs_unmount(volume); }

    // Opens @p names; an empty name is a device that fails every read.
    bool open(const std::vector<std::string> &names, uint32_t sector_size = 512)
    {
        for(const auto &name : names)
        {
            auto device         = std::make_unique<Device>();
            device->sector_size = sector_size;

            if(name.empty())
            {
                device->broken = true;
                device->size   = 128 << 20;
            }
            else if(!device->open(image_path(name)))
                return false;

            devices.push_back(std::move(device));
        }

        return true;
    }

    btrfs_status mount(uint64_t subvolume = 0)
    {
        std::vector<btrfs_device> list;
        for(auto &device : devices) list.push_back(device->device(device->sector_size));

        btrfs_options options = {subvolume};
        status                = btrfs_mount(list.data(), (unsigned)list.size(), &options, &volume);
        return status;
    }
};

#define OPEN_OR_SKIP(volume, ...) \
    if(!(volume).open(__VA_ARGS__)) GTEST_SKIP() << "test images were not built"

std::string read_all(btrfs_volume *volume, const btrfs_node &file, size_t chunk = 1 << 20)
{
    std::string       data;
    std::vector<char> buffer(chunk);
    uint64_t          offset = 0;

    for(;;)
    {
        size_t done = 0;
        EXPECT_EQ(btrfs_read(volume, &file, offset, buffer.data(), chunk, &done), BTRFS_OK);
        if(done == 0) break;
        data.append(buffer.data(), done);
        offset += done;
    }

    return data;
}

std::string lookup_and_read(btrfs_volume *volume, const char *path, size_t chunk = 1 << 20)
{
    btrfs_node node;
    EXPECT_EQ(btrfs_lookup(volume, path, &node), BTRFS_OK) << path;
    if(node.type != BTRFS_TYPE_FILE) return "<not a file>";
    return read_all(volume, node, chunk);
}

std::string lorem()
{
    std::string text;
    char        line[80];

    for(int i = 0; i < 10000; i++)
    {
        std::snprintf(line, sizeof(line), "Line %06d: the quick brown fox jumps over the lazy dog.\n", i);
        text += line;
    }

    return text;
}

std::string big()
{
    std::string data(6 << 20, 0);

    for(uint32_t k = 0; k < (6u << 18); k++)
    {
        uint32_t word = (uint32_t)((k * 2654435761ull) & 0xFFFFFFFF);
        std::memcpy(&data[k * 4], &word, 4);
    }

    return data;
}

std::string long_name()
{
    return std::string("Long name Long name Long name Long name Long name Long name Long name "
                       "Long name Long name Long name Long name Long name Long name Long name "
                       "Long name Long name Long name Long name Long name Long name Long name "
                       "Long name Long name Long name Long name Long name ")
               .substr(0, 251) +
           ".txt";
}

std::map<std::string, btrfs_entry> list_all(btrfs_volume *volume, const btrfs_node &directory,
                                            std::vector<std::string> *order = nullptr)
{
    std::map<std::string, btrfs_entry> entries;
    uint64_t                           cursor = 0;
    btrfs_entry                        entry;
    btrfs_status                       status;

    while((status = btrfs_list(volume, &directory, &cursor, &entry)) == BTRFS_OK)
    {
        EXPECT_EQ(entry.length, std::strlen(entry.name));
        entries[entry.name] = entry;
        if(order) order->push_back(entry.name);
    }

    EXPECT_EQ(status, BTRFS_END);
    return entries;
}
}  // namespace

TEST(BtrfsReader, RefusesWhatIsNotBtrfs)
{
    std::vector<uint8_t> zeros(1 << 20);
    btrfs_device         device = {[](void *context, uint64_t sector, uint32_t count, void *buffer) -> int
                                   {
                               std::memcpy(buffer, (uint8_t *)context + sector * 512, count * 512);
                               return 0;
                                   },
                                   zeros.data(), zeros.size() / 512, 512};
    btrfs_volume        *volume = nullptr;

    EXPECT_EQ(btrfs_mount(&device, 1, nullptr, &volume), BTRFS_NOT_BTRFS);
    EXPECT_EQ(volume, nullptr);
    EXPECT_EQ(btrfs_mount(&device, 0, nullptr, &volume), BTRFS_INVALID);

    device.sector_size = 520;
    EXPECT_EQ(btrfs_mount(&device, 1, nullptr, &volume), BTRFS_UNSUPPORTED);
    EXPECT_EQ(allocations, 0);
}

TEST(BtrfsReader, GivesTheVolumesInformation)
{
    Volume v;
    OPEN_OR_SKIP(v, {"plain.img"});
    ASSERT_EQ(v.mount(), BTRFS_OK);

    btrfs_info info;
    btrfs_get_info(v.volume, &info);
    EXPECT_STREQ(info.label, "DOS64BTRFS");
    EXPECT_EQ(info.sector_size, 4096u);
    EXPECT_EQ(info.node_size, 4096u);
    EXPECT_EQ(info.devices, 1u);
    EXPECT_EQ(info.total_bytes, 256ull << 20);
    EXPECT_GT(info.used_bytes, 6ull << 20);
    EXPECT_LT(info.used_bytes, info.total_bytes);
    EXPECT_EQ(info.default_subvolume, 5u);
    EXPECT_EQ(info.subvolume, 5u);
    EXPECT_GT(info.generation, 0u);

    uint8_t none[16] = {};
    EXPECT_NE(std::memcmp(info.uuid, none, sizeof(none)), 0);
}

/** Each image of content.sh's files, read in sectors of each size. */
class BtrfsContent : public testing::TestWithParam<std::tuple<const char *, uint32_t>>
{
protected:
    Volume v;

    void SetUp() override
    {
        if(!v.open({std::get<0>(GetParam())}, std::get<1>(GetParam()))) GTEST_SKIP() << "test images were not built";
        ASSERT_EQ(v.mount(), BTRFS_OK);
    }
};

TEST_P(BtrfsContent, ReadsSmallFiles)
{
    EXPECT_EQ(lookup_and_read(v.volume, "hello.txt"), "Hello from btrfs!\n");
    EXPECT_EQ(lookup_and_read(v.volume, "/readonly.txt"), "Read only.\n");
    EXPECT_EQ(lookup_and_read(v.volume, ".hidden"), "Hidden.\n");
    EXPECT_EQ(lookup_and_read(v.volume, "empty.txt"), "");
    EXPECT_EQ(lookup_and_read(v.volume, "deep/a/b/c/d/e/deep.txt"), "Deep inside.\n");
    EXPECT_EQ(lookup_and_read(v.volume, "deep//a/./b/c/../c/d/e/deep.txt"), "Deep inside.\n");
    EXPECT_EQ(lookup_and_read(v.volume, "many/f0000.txt"), "File 0000.\n");
    EXPECT_EQ(lookup_and_read(v.volume, "many/f0999.txt"), "File 0999.\n");
}

TEST_P(BtrfsContent, ReadsLongAndUnicodeNames)
{
    EXPECT_EQ(long_name().size(), 255u);
    EXPECT_EQ(lookup_and_read(v.volume, long_name().c_str()), "Long name.\n");
    EXPECT_EQ(lookup_and_read(v.volume, "\xC3\x91"
                                        "and\xC3\xBA"
                                        " caf\xC3\xA9.txt"),
              "UTF-8 name.\n");
}

TEST_P(BtrfsContent, ReadsLargeFilesWholeAndInPieces)
{
    static const std::string expected_lorem = lorem(), expected_big = big();

    EXPECT_EQ(lookup_and_read(v.volume, "text/lorem.txt"), expected_lorem);
    EXPECT_EQ(lookup_and_read(v.volume, "text/lorem.txt", 4093), expected_lorem);
    EXPECT_EQ(lookup_and_read(v.volume, "big.bin"), expected_big);
    EXPECT_EQ(lookup_and_read(v.volume, "big.bin", 65537), expected_big);

    // Pieces at odd offsets, across extents.
    btrfs_node node;
    ASSERT_EQ(btrfs_lookup(v.volume, "text/lorem.txt", &node), BTRFS_OK);
    EXPECT_EQ(node.size, expected_lorem.size());

    for(uint64_t offset : std::vector<uint64_t>{0, 1, 4095, 131071, 131072, 300001, expected_lorem.size() - 7})
    {
        char   buffer[5000];
        size_t done = 0;
        ASSERT_EQ(btrfs_read(v.volume, &node, offset, buffer, sizeof(buffer), &done), BTRFS_OK);
        size_t want = std::min<size_t>(sizeof(buffer), expected_lorem.size() - offset);
        ASSERT_EQ(done, want);
        EXPECT_EQ(std::string(buffer, done), expected_lorem.substr(offset, want)) << offset;
    }

    char   byte;
    size_t done = 1;
    EXPECT_EQ(btrfs_read(v.volume, &node, node.size, &byte, 1, &done), BTRFS_OK);
    EXPECT_EQ(done, 0u);
}

TEST_P(BtrfsContent, ReadsHolesAsZeros)
{
    std::string expected(1 << 20, 0);
    for(int i = 0; i < 4096; i++) expected[512 * 1024 + i] = (char)((i * 7) % 251);
    EXPECT_EQ(lookup_and_read(v.volume, "sparse.bin"), expected);

    btrfs_node node;
    ASSERT_EQ(btrfs_lookup(v.volume, "huge.bin", &node), BTRFS_OK);
    EXPECT_EQ(node.size, 5ull << 30);
    EXPECT_LT(node.bytes, 1ull << 20);

    char   buffer[64];
    size_t done = 0;
    ASSERT_EQ(btrfs_read(v.volume, &node, (9ull << 29) - 8, buffer, sizeof(buffer), &done), BTRFS_OK);
    ASSERT_EQ(done, sizeof(buffer));
    EXPECT_EQ(std::string(buffer, 8), std::string(8, 0));
    EXPECT_EQ(std::string(buffer + 8, 12), "Past 4 GiB.\n");
    EXPECT_EQ(std::string(buffer + 20, 44), std::string(44, 0));

    ASSERT_EQ(btrfs_read(v.volume, &node, 12345, buffer, sizeof(buffer), &done), BTRFS_OK);
    EXPECT_EQ(std::string(buffer, sizeof(buffer)), std::string(sizeof(buffer), 0));
    ASSERT_EQ(btrfs_read(v.volume, &node, node.size - 10, buffer, sizeof(buffer), &done), BTRFS_OK);
    EXPECT_EQ(done, 10u);
}

TEST_P(BtrfsContent, FollowsSymbolicLinks)
{
    static const std::string expected = lorem();
    EXPECT_EQ(lookup_and_read(v.volume, "link"), expected);
    EXPECT_EQ(lookup_and_read(v.volume, "abslink"), "Hello from btrfs!\n");
    EXPECT_EQ(lookup_and_read(v.volume, "dirlink/b/c/d/e/deep.txt"), "Deep inside.\n");
}

TEST_P(BtrfsContent, LooksPathsUpFromADirectory)
{
    btrfs_node root, a, node;
    ASSERT_EQ(btrfs_lookup(v.volume, "", &root), BTRFS_OK);
    ASSERT_EQ(btrfs_lookup(v.volume, "deep/a", &a), BTRFS_OK);

    // A relative path from the directory, an absolute one from the root, and "" the directory itself.
    ASSERT_EQ(btrfs_lookup_from(v.volume, &a, "b/c/d/e/deep.txt", &node), BTRFS_OK);
    EXPECT_EQ(read_all(v.volume, node), "Deep inside.\n");
    ASSERT_EQ(btrfs_lookup_from(v.volume, &a, "/hello.txt", &node), BTRFS_OK);
    EXPECT_EQ(read_all(v.volume, node), "Hello from btrfs!\n");
    ASSERT_EQ(btrfs_lookup_from(v.volume, &a, "", &node), BTRFS_OK);
    EXPECT_EQ(node.inode, a.inode);
    ASSERT_EQ(btrfs_lookup_from(v.volume, &a, "../a/b", &node), BTRFS_OK);
    EXPECT_EQ(node.type, BTRFS_TYPE_DIRECTORY);

    // A symbolic link listed in the root is followed from there, as its driver resolves it.
    ASSERT_EQ(btrfs_lookup_from(v.volume, &root, "link", &node), BTRFS_OK);
    EXPECT_EQ(node.type, BTRFS_TYPE_FILE);
    EXPECT_EQ(node.size, lorem().size());
    ASSERT_EQ(btrfs_lookup_from(v.volume, &root, "dirlink", &node), BTRFS_OK);
    EXPECT_EQ(node.inode, a.inode);

    EXPECT_EQ(btrfs_lookup_from(v.volume, &a, "nothing", &node), BTRFS_NOT_FOUND);
    btrfs_node file;
    ASSERT_EQ(btrfs_lookup(v.volume, "hello.txt", &file), BTRFS_OK);
    EXPECT_EQ(btrfs_lookup_from(v.volume, &file, "x", &node), BTRFS_NOT_DIRECTORY);

    // The lookups from the root are not changed by those from a directory.
    EXPECT_EQ(lookup_and_read(v.volume, "hello.txt"), "Hello from btrfs!\n");
}

TEST_P(BtrfsContent, ListsTheRoot)
{
    btrfs_node root;
    ASSERT_EQ(btrfs_lookup(v.volume, "", &root), BTRFS_OK);
    EXPECT_EQ(root.type, BTRFS_TYPE_DIRECTORY);
    EXPECT_EQ(root.attributes, BTRFS_ATTR_DIRECTORY);

    btrfs_node slash;
    ASSERT_EQ(btrfs_lookup(v.volume, "/", &slash), BTRFS_OK);
    EXPECT_EQ(slash.inode, root.inode);

    auto                  entries = list_all(v.volume, root);
    std::set<std::string> names;
    for(const auto &entry : entries) names.insert(entry.first);

    std::set<std::string> expected = {"hello.txt",
                                      "readonly.txt",
                                      ".hidden",
                                      "empty.txt",
                                      "\xC3\x91"
                                      "and\xC3\xBA"
                                      " caf\xC3\xA9.txt",
                                      long_name(),
                                      "text",
                                      "big.bin",
                                      "sparse.bin",
                                      "huge.bin",
                                      "deep",
                                      "many",
                                      "link",
                                      "abslink",
                                      "dirlink"};
    EXPECT_EQ(names, expected);

    const btrfs_node &hello = entries["hello.txt"].node;
    EXPECT_EQ(hello.type, BTRFS_TYPE_FILE);
    EXPECT_EQ(hello.size, 18u);
    EXPECT_EQ(hello.attributes, 0);
    EXPECT_EQ(hello.modified.seconds, 981173106);
    EXPECT_EQ(hello.modified.nanoseconds, 0u);
    EXPECT_EQ(hello.links, 1u);

    EXPECT_EQ(entries["readonly.txt"].node.attributes, BTRFS_ATTR_READ_ONLY);
    EXPECT_EQ(entries["readonly.txt"].node.mode & 0777, 0444u);
    EXPECT_EQ(entries[".hidden"].node.attributes, BTRFS_ATTR_HIDDEN);
    EXPECT_EQ(entries["text"].node.type, BTRFS_TYPE_DIRECTORY);
    EXPECT_EQ(entries["text"].node.attributes, BTRFS_ATTR_DIRECTORY);
    EXPECT_EQ(entries["link"].node.type, BTRFS_TYPE_SYMLINK);
    EXPECT_EQ(entries["link"].node.size, std::strlen("text/lorem.txt"));
    EXPECT_EQ(entries[long_name()].length, 255u);

    // An entry's node is the one a lookup gives.
    btrfs_node big;
    ASSERT_EQ(btrfs_lookup(v.volume, "big.bin", &big), BTRFS_OK);
    EXPECT_EQ(big.inode, entries["big.bin"].node.inode);
    EXPECT_EQ(big.tree, entries["big.bin"].node.tree);
    EXPECT_EQ(big.size, 6u << 20);
}

TEST_P(BtrfsContent, ListsADirectoryOfManyFiles)
{
    btrfs_node many;
    ASSERT_EQ(btrfs_lookup(v.volume, "many", &many), BTRFS_OK);

    std::vector<std::string> order;
    auto                     entries = list_all(v.volume, many, &order);
    ASSERT_EQ(entries.size(), 1000u);
    ASSERT_EQ(order.size(), 1000u);

    for(int i = 0; i < 1000; i++)
    {
        char name[16];
        std::snprintf(name, sizeof(name), "f%04d.txt", i);
        ASSERT_EQ(entries.count(name), 1u) << name;
        EXPECT_EQ(entries[name].node.size, 11u);
    }

    // A listing resumes from its cursor.
    uint64_t    cursor = 0;
    btrfs_entry entry;
    for(int i = 0; i < 500; i++) ASSERT_EQ(btrfs_list(v.volume, &many, &cursor, &entry), BTRFS_OK);
    uint64_t saved = cursor;
    ASSERT_EQ(btrfs_list(v.volume, &many, &cursor, &entry), BTRFS_OK);
    EXPECT_EQ(order[500], entry.name);
    ASSERT_EQ(btrfs_list(v.volume, &many, &saved, &entry), BTRFS_OK);
    EXPECT_EQ(order[500], entry.name);
}

TEST_P(BtrfsContent, SaysWhatIsWrong)
{
    btrfs_node node, file;
    EXPECT_EQ(btrfs_lookup(v.volume, "missing.txt", &node), BTRFS_NOT_FOUND);
    EXPECT_EQ(btrfs_lookup(v.volume, "HELLO.TXT", &node), BTRFS_NOT_FOUND);
    EXPECT_EQ(btrfs_lookup(v.volume, "missing/hello.txt", &node), BTRFS_NOT_FOUND);
    EXPECT_NE(btrfs_lookup(v.volume, "hello.txt/more", &node), BTRFS_OK);

    ASSERT_EQ(btrfs_lookup(v.volume, "hello.txt", &file), BTRFS_OK);
    uint64_t    cursor = 0;
    btrfs_entry entry;
    EXPECT_EQ(btrfs_list(v.volume, &file, &cursor, &entry), BTRFS_NOT_DIRECTORY);

    ASSERT_EQ(btrfs_lookup(v.volume, "text", &node), BTRFS_OK);
    char   buffer[16];
    size_t done = 1;
    EXPECT_EQ(btrfs_read(v.volume, &node, 0, buffer, sizeof(buffer), &done), BTRFS_NOT_FILE);
    EXPECT_EQ(done, 0u);
}

INSTANTIATE_TEST_SUITE_P(Images, BtrfsContent,
                         testing::Combine(testing::Values("plain.img", "zlib.img", "lzo.img", "zstd.img"),
                                          testing::Values(512u, 4096u)),
                         [](const testing::TestParamInfo<BtrfsContent::ParamType> &info)
                         {
                             std::string name = std::get<0>(info.param);
                             return name.substr(0, name.find('.')) + "_" + std::to_string(std::get<1>(info.param));
                         });

TEST(BtrfsReader, ShowsTheDefaultSubvolume)
{
    Volume v;
    OPEN_OR_SKIP(v, {"subvol.img"});
    ASSERT_EQ(v.mount(), BTRFS_OK);

    btrfs_info info;
    btrfs_get_info(v.volume, &info);
    EXPECT_NE(info.default_subvolume, 5u);
    EXPECT_EQ(info.subvolume, info.default_subvolume);

    btrfs_node root;
    ASSERT_EQ(btrfs_lookup(v.volume, "", &root), BTRFS_OK);
    auto entries = list_all(v.volume, root);
    EXPECT_EQ(entries.size(), 2u);
    ASSERT_EQ(entries.count("inside.txt"), 1u);
    ASSERT_EQ(entries.count("nested"), 1u);
    EXPECT_EQ(entries["nested"].node.type, BTRFS_TYPE_DIRECTORY);
    EXPECT_NE(entries["nested"].node.tree, root.tree);
    EXPECT_GT(entries["nested"].subvolume, 255u);
    EXPECT_EQ(entries["inside.txt"].subvolume, 0u);

    EXPECT_EQ(lookup_and_read(v.volume, "inside.txt"), "Inside.\n");
    EXPECT_EQ(lookup_and_read(v.volume, "nested/n.txt"), "Nested.\n");
    EXPECT_EQ(btrfs_lookup(v.volume, "top.txt", &root), BTRFS_NOT_FOUND);

    btrfs_node nested;
    ASSERT_EQ(btrfs_lookup(v.volume, "nested", &nested), BTRFS_OK);
    EXPECT_EQ(nested.tree, entries["nested"].node.tree);
    EXPECT_EQ(nested.inode, entries["nested"].node.inode);
    EXPECT_EQ(list_all(v.volume, nested).count("n.txt"), 1u);
}

TEST(BtrfsReader, ReachesOtherSubvolumesByTheirID)
{
    Volume top;
    OPEN_OR_SKIP(top, {"subvol.img"});
    ASSERT_EQ(top.mount(5), BTRFS_OK);

    btrfs_node root;
    ASSERT_EQ(btrfs_lookup(top.volume, "", &root), BTRFS_OK);
    auto                  entries = list_all(top.volume, root);
    std::set<std::string> names;
    for(const auto &entry : entries) names.insert(entry.first);
    EXPECT_EQ(names, (std::set<std::string>{"top.txt", "plain", "@", "@home"}));

    EXPECT_EQ(lookup_and_read(top.volume, "top.txt"), "Top.\n");
    EXPECT_EQ(lookup_and_read(top.volume, "plain/p.txt"), "Plain.\n");
    EXPECT_EQ(lookup_and_read(top.volume, "@home/home.txt"), "Home.\n");
    EXPECT_EQ(lookup_and_read(top.volume, "@/inside.txt"), "Inside.\n");
    EXPECT_EQ(lookup_and_read(top.volume, "@/nested/n.txt"), "Nested.\n");

    btrfs_info info;
    btrfs_get_info(top.volume, &info);
    EXPECT_EQ(info.subvolume, 5u);

    // Each subvolume's entry gives its ID: the default one's is the volume's default.
    EXPECT_EQ(entries["@"].subvolume, info.default_subvolume);
    EXPECT_GT(entries["@home"].subvolume, 255u);
    EXPECT_EQ(entries["plain"].subvolume, 0u);

    Volume chosen;
    ASSERT_TRUE(chosen.open({"subvol.img"}));
    ASSERT_EQ(chosen.mount(info.default_subvolume), BTRFS_OK);
    EXPECT_EQ(lookup_and_read(chosen.volume, "inside.txt"), "Inside.\n");

    Volume home;
    ASSERT_TRUE(home.open({"subvol.img"}));
    ASSERT_EQ(home.mount(entries["@home"].subvolume), BTRFS_OK);
    EXPECT_EQ(lookup_and_read(home.volume, "home.txt"), "Home.\n");

    Volume missing;
    ASSERT_TRUE(missing.open({"subvol.img"}));
    EXPECT_EQ(missing.mount(9999), BTRFS_NOT_FOUND);
    EXPECT_EQ(missing.volume, nullptr);
}

/** The volumes over several devices, whole and with devices missing. */
struct RaidCase
{
    const char *name;
    int         devices;
    int         missing;  // How many devices, from the last, fail.
    bool        readable;
};

class BtrfsRaid : public testing::TestWithParam<RaidCase>
{
};

TEST_P(BtrfsRaid, ReadsStripesFromEveryDevice)
{
    const RaidCase          &c = GetParam();
    Volume                   v;
    std::vector<std::string> names;

    // The devices are given in any order, the last ones first; the missing ones are left out, or fail every read.
    for(int n = c.devices - c.missing; n >= 1; n--)
        names.push_back(std::string(c.name) + "-" + std::to_string(n) + ".img");
    if(c.missing > 1) names.push_back("");
    if(!v.open(names)) GTEST_SKIP() << "test images were not built";

    btrfs_status status = v.mount();

    std::string expected;
    for(int s = 0; s < 2048; s++)
    {
        char sector[8];
        std::snprintf(sector, sizeof(sector), "S%06x", s);
        for(int i = 0; i < 64; i++) expected += std::string(sector) + "\n";
    }

    if(!c.readable)
    {
        if(status != BTRFS_OK) return;

        btrfs_node node;
        status = btrfs_lookup(v.volume, "stripes.bin", &node);
        if(status != BTRFS_OK) return;

        std::vector<char> buffer(node.size);
        size_t            done = 0;
        EXPECT_NE(btrfs_read(v.volume, &node, 0, buffer.data(), buffer.size(), &done), BTRFS_OK);
        return;
    }

    ASSERT_EQ(status, BTRFS_OK);

    btrfs_info info;
    btrfs_get_info(v.volume, &info);
    EXPECT_EQ(info.devices, (uint64_t)c.devices);
    EXPECT_STREQ(info.label, c.name);

    EXPECT_EQ(lookup_and_read(v.volume, "hello.txt"), "Hello from btrfs RAID!\n");
    EXPECT_EQ(lookup_and_read(v.volume, "stripes.bin"), expected);
    EXPECT_EQ(lookup_and_read(v.volume, "stripes.bin", 7000), expected);
}

INSTANTIATE_TEST_SUITE_P(Profiles, BtrfsRaid,
                         testing::Values(RaidCase{"raid0", 2, 0, true}, RaidCase{"raid1", 2, 0, true},
                                         RaidCase{"raid10", 4, 0, true}, RaidCase{"raid5", 3, 0, true},
                                         RaidCase{"raid6", 4, 0, true}, RaidCase{"raid0", 2, 1, false},
                                         RaidCase{"raid1", 2, 1, true}, RaidCase{"raid10", 4, 1, true},
                                         RaidCase{"raid5", 3, 1, true}, RaidCase{"raid6", 4, 1, true},
                                         RaidCase{"raid6", 4, 2, true}),
                         [](const testing::TestParamInfo<RaidCase> &info)
                         { return std::string(info.param.name) + "_missing" + std::to_string(info.param.missing); });

TEST(BtrfsReader, FindsADeviceThatComesLater)
{
    // RAID 1's first device fails at first, as a drive not mounted yet: the volume is read from the second, which it is
    // mounted from, after the first was tried.
    Volume v;
    OPEN_OR_SKIP(v, {"raid1-2.img", "raid1-1.img"});
    v.devices[1]->broken = true;
    ASSERT_EQ(v.mount(), BTRFS_OK);

    btrfs_node node;
    ASSERT_EQ(btrfs_lookup(v.volume, "stripes.bin", &node), BTRFS_OK);
    std::vector<char> buffer(node.size);
    size_t            done = 0;
    ASSERT_EQ(btrfs_read(v.volume, &node, 0, buffer.data(), buffer.size(), &done), BTRFS_OK);

    EXPECT_GT(v.devices[1]->reads, 0);
    // Then the first comes and the second fails: the data is read from the first, which is looked for again.
    v.devices[1]->broken = false;
    v.devices[0]->broken = true;
    std::fill(buffer.begin(), buffer.end(), 0);
    ASSERT_EQ(btrfs_read(v.volume, &node, 0, buffer.data(), buffer.size(), &done), BTRFS_OK);
    EXPECT_EQ(done, buffer.size());
    EXPECT_EQ(std::string(buffer.data(), 8), "S000000\n");
    EXPECT_EQ(std::string(buffer.data() + buffer.size() - 8, 8), "S0007ff\n");
}

TEST(BtrfsReader, GivesBackAllItsMemory)
{
    {
        Volume v;
        OPEN_OR_SKIP(v, {"zstd.img"});
        ASSERT_EQ(v.mount(), BTRFS_OK);

        EXPECT_EQ(lookup_and_read(v.volume, "text/lorem.txt", 10000), lorem());
        EXPECT_EQ(lookup_and_read(v.volume, "sparse.bin").size(), 1u << 20);
        btrfs_node many, node;
        ASSERT_EQ(btrfs_lookup(v.volume, "many", &many), BTRFS_OK);
        EXPECT_EQ(list_all(v.volume, many).size(), 1000u);
        EXPECT_EQ(btrfs_lookup(v.volume, "missing/file", &node), BTRFS_NOT_FOUND);
    }

    EXPECT_EQ(allocations, 0);
}

TEST(BtrfsReader, FailsCleanlyWithoutMemory)
{
    Device device;
    if(!device.open(image_path("lzo.img"))) GTEST_SKIP() << "test images were not built";

    btrfs_device io = device.device(512);

    // Every allocation in turn fails, at the mount or in the reads after it.
    for(long n = 0; n < 400; n++)
    {
        btrfs_volume *volume = nullptr;
        fail_after_enabled   = true;
        fail_after           = n;

        btrfs_status status = btrfs_mount(&io, 1, nullptr, &volume);
        if(status == BTRFS_OK)
        {
            btrfs_node node;
            if(btrfs_lookup(volume, "text/lorem.txt", &node) == BTRFS_OK)
            {
                std::vector<char> buffer(node.size);
                size_t            done;
                btrfs_read(volume, &node, 0, buffer.data(), buffer.size(), &done);
            }
            btrfs_unmount(volume);
        }
        else
        {
            EXPECT_EQ(status, BTRFS_NO_MEMORY);
            EXPECT_EQ(volume, nullptr);
        }

        fail_after_enabled = false;
        EXPECT_EQ(allocations, 0) << n;
    }
}