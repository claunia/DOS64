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
 * @file ext4read_tests.cpp
 * @brief Unit tests for the ext2, ext3 and ext4 reader over lwext4, reading images made by mke2fs and debugfs.
 */

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <set>
#include <string>
#include <vector>

#include <gtest/gtest.h>

#include "ext4read.h"

// The memory lwext4 and the reader take, counted so that a volume is seen to give all of it back.
static long allocations;

extern "C"
{
    void *ext4_user_malloc(size_t size)
    {
        void *p = std::malloc(size ? size : 1);

        if(p) allocations++;

        return p;
    }

    void *ext4_user_calloc(size_t count, size_t size)
    {
        void *p = std::calloc(count ? count : 1, size ? size : 1);

        if(p) allocations++;

        return p;
    }

    void *ext4_user_realloc(void *pointer, size_t size)
    {
        if(!pointer) return ext4_user_malloc(size);

        return std::realloc(pointer, size);
    }

    void ext4_user_free(void *pointer)
    {
        if(pointer) allocations--;

        std::free(pointer);
    }
}

namespace
{

std::string image_path(const char *name)
{
    std::string path = std::string(DOS64_EXT4_IMAGES) + "/" + name;
    FILE       *f    = std::fopen(path.c_str(), "rb");

    if(!f) return "";

    std::fclose(f);
    return path;
}

/** An image in memory, read through ext4r_read_sectors. */
struct Image
{
    std::vector<uint8_t> bytes;
    uint32_t             sector_size = 512;
    unsigned long        reads       = 0;

    bool load(const std::string &path)
    {
        FILE *f = std::fopen(path.c_str(), "rb");

        if(!f) return false;

        std::fseek(f, 0, SEEK_END);
        bytes.resize((size_t)std::ftell(f));
        std::fseek(f, 0, SEEK_SET);

        bool ok = std::fread(bytes.data(), 1, bytes.size(), f) == bytes.size();

        std::fclose(f);
        return ok;
    }

    uint64_t sectors() const { return bytes.size() / sector_size; }

    static int read(void *context, uint64_t sector, uint32_t count, void *buffer)
    {
        auto    *image = static_cast<Image *>(context);
        uint64_t at = sector * image->sector_size, length = (uint64_t)count * image->sector_size;

        if(at + length > image->bytes.size()) return 1;

        std::memcpy(buffer, image->bytes.data() + at, length);
        image->reads++;
        return 0;
    }
};

/** A mounted image. */
class Volume
{
public:
    Image         image;
    ext4r_volume *volume = nullptr;

    int mount(const char *name, uint32_t sector_size = 512)
    {
        std::string path = image_path(name);

        if(path.empty()) return 1;

        if(!image.load(path)) return 2;

        image.sector_size = sector_size;
        return ext4r_mount(Image::read, &image, sector_size, image.sectors(), &volume);
    }

    void unmount()
    {
        ext4r_unmount(volume);
        volume = nullptr;
    }

    ~Volume() { unmount(); }

    ext4r_stat stat(const char *path, unsigned flags = 0)
    {
        ext4r_stat s{};

        EXPECT_EQ(ext4r_lookup(volume, path, flags, &s), EXT4R_OK) << path;
        return s;
    }

    std::string read(const char *path, uint64_t offset = 0, size_t bytes = SIZE_MAX)
    {
        ext4r_stat s{};

        if(ext4r_lookup(volume, path, EXT4R_FOLLOW, &s) != EXT4R_OK) return "<not found>";

        if(bytes == SIZE_MAX) bytes = (size_t)s.size;

        std::string data(bytes, '\0');
        size_t      done = 0;

        EXPECT_EQ(ext4r_read(volume, s.inode, offset, data.data(), bytes, &done), EXT4R_OK) << path;
        data.resize(done);
        return data;
    }

    std::map<std::string, ext4r_stat> list(const char *path)
    {
        std::map<std::string, ext4r_stat> entries;
        ext4r_stat                        directory = stat(path, EXT4R_FOLLOW);
        uint64_t                          position  = 0;
        ext4r_entry                       entry;
        int                               r;

        while((r = ext4r_next(volume, directory.inode, &position, &entry)) > 0)
        {
            EXPECT_EQ(std::strlen(entry.name), entry.length);
            EXPECT_TRUE(entries.emplace(entry.name, entry.stat).second) << "twice: " << entry.name;
        }

        EXPECT_EQ(r, 0) << path;
        return entries;
    }
};

const std::string kHello = "Hello, ext4!\n";

/** Byte i of big.bin. */
uint8_t big_byte(uint64_t i) { return (uint8_t)((i * 7) % 251); }

// ----- The volumes every image holds -----

class Ext4Read : public ::testing::TestWithParam<const char *>
{
protected:
    Volume v;

    void SetUp() override
    {
        allocations = 0;

        int r = v.mount(GetParam());

        if(r == 1) GTEST_SKIP() << "test images were not built (mke2fs, debugfs and python3 are needed)";

        ASSERT_EQ(r, EXT4R_OK);
    }

    void TearDown() override
    {
        v.unmount();
        EXPECT_EQ(allocations, 0) << "memory not given back";
    }
};

TEST_P(Ext4Read, Info)
{
    ext4r_info info;

    ASSERT_EQ(ext4r_get_info(v.volume, &info), EXT4R_OK);

    std::string name = GetParam();

    EXPECT_EQ(info.block_size, name == "ext4.img" ? 4096u : 1024u);
    EXPECT_GT(info.blocks, info.free_blocks);
    EXPECT_GT(info.inodes, info.free_inodes);
    EXPECT_FALSE(info.replayed);

    std::map<std::string, std::string> labels = {
        {   "ext2.img",   "EXT2VOL"},
        {   "ext3.img",   "EXT3VOL"},
        {   "ext4.img",   "EXT4VOL"},
        {"ext4-1k.img", "EXT4SMALL"}
    };

    EXPECT_EQ(std::string(info.label), labels[name]);

    if(name.rfind("ext4", 0) == 0)
    {
        // Today's mke2fs: metadata_csum_seed, 64bit, flex_bg and extents; huge_file, extra_isize and metadata_csum;
        // orphan_file.
        EXPECT_EQ(info.incompat & 0x22C0u, 0x22C0u);
        EXPECT_EQ(info.ro_compat & 0x448u, 0x448u);
        EXPECT_TRUE(info.compat & 0x1000u);
    }
}

TEST_P(Ext4Read, RootListing)
{
    auto root = v.list("/");

    EXPECT_EQ(root.at(".").inode, (uint32_t)EXT4R_ROOT);
    EXPECT_EQ(root.at("..").inode, (uint32_t)EXT4R_ROOT);
    EXPECT_EQ(root.at("hello.txt").type, EXT4R_FILE);
    EXPECT_EQ(root.at("hello.txt").size, kHello.size());
    EXPECT_EQ(root.at("subdir").type, EXT4R_DIRECTORY);
    EXPECT_EQ(root.at("empty").type, EXT4R_DIRECTORY);
    EXPECT_EQ(root.at("link").type, EXT4R_SYMLINK);
    EXPECT_EQ(root.at("link").size, 9u);
    EXPECT_EQ(root.at("zero.txt").size, 0u);
    EXPECT_EQ(root.at("lost+found").type, EXT4R_DIRECTORY);
    EXPECT_EQ(root.at("A file with a rather long name that DOS never had.txt").type, EXT4R_FILE);
    EXPECT_EQ(root.count("Gr\xc3\xbc\xc3\x9f"
                         "e.txt"),
              1u);
    EXPECT_EQ(root.at("hello.txt").mode & 0777, 0644);

    auto empty = v.list("empty");

    EXPECT_EQ(empty.size(), 2u);
}

TEST_P(Ext4Read, ReadsFiles)
{
    EXPECT_EQ(v.read("hello.txt"), kHello);
    EXPECT_EQ(v.read("/subdir/nested/deep.txt"), "deep\n");
    EXPECT_EQ(v.read("subdir\\nested\\deep.txt"), "deep\n");
    EXPECT_EQ(v.read("A file with a rather long name that DOS never had.txt"), "A name longer than DOS ever allowed\n");
    EXPECT_EQ(v.read("Gr\xc3\xbc\xc3\x9f"
                     "e.txt"),
              "UTF-8\n");
    EXPECT_EQ(v.read("zero.txt"), "");

    // Past the end and across it.
    EXPECT_EQ(v.read("hello.txt", 7, 100), "ext4!\n");
    EXPECT_EQ(v.read("hello.txt", 100, 10), "");
}

TEST_P(Ext4Read, Times)
{
    ext4r_stat hello = v.stat("hello.txt");

    EXPECT_EQ(hello.modified.seconds, 981173106);  // 2001-02-03 04:05:06 UTC

    // Before 1970: the 32 bits of seconds are negative.
    EXPECT_EQ(v.stat("zero.txt").modified.seconds, -14182940);  // 1969-07-20 20:17:40 UTC

    ext4r_stat deep = v.stat("subdir/nested/deep.txt");

    if(deep.has_created)
    {
        // After 2038: negative 32 bits and an extra epoch of 1, and nanoseconds.
        EXPECT_EQ(deep.modified.seconds, 2222669350);  // 2040-06-07 08:09:10 UTC
        EXPECT_EQ(deep.modified.nanoseconds, 123456789u);
        EXPECT_EQ(deep.created.seconds, 1700000000);  // E2FSPROGS_FAKE_TIME
    }
}

TEST_P(Ext4Read, IndexedDirectory)
{
    ext4r_stat many = v.stat("many");

    EXPECT_TRUE(many.flags & 0x1000) << "not hash-indexed";

    auto entries = v.list("many");

    EXPECT_EQ(entries.size(), 2002u);

    for(int i = 0; i < 2000; i += 97)
    {
        char name[32];

        std::snprintf(name, sizeof(name), "many/file%04d.txt", i);

        std::string expected = "this is file " + std::to_string(i) + "\n";

        EXPECT_EQ(v.read(name), expected);
        EXPECT_EQ(entries.at(name + 5).size, expected.size());
    }

    ext4r_stat s;

    EXPECT_EQ(ext4r_lookup(v.volume, "many/file2000.txt", 0, &s), EXT4R_E_NOT_FOUND);
}

TEST_P(Ext4Read, LargeFile)
{
    ext4r_stat big = v.stat("big.bin");

    ASSERT_EQ(big.size, 5u << 20);

    std::string all = v.read("big.bin");

    ASSERT_EQ(all.size(), big.size);

    size_t wrong = 0;

    for(size_t i = 0; i < all.size(); i++)
        if((uint8_t)all[i] != big_byte(i)) wrong++;

    EXPECT_EQ(wrong, 0u);

    // Pieces that start and end within blocks.
    for(uint64_t offset : {1ull, 1023ull, 4095ull, 1000000ull, (5ull << 20) - 3})
    {
        std::string piece = v.read("big.bin", offset, 10000);

        ASSERT_EQ(piece.size(), std::min<uint64_t>(10000, big.size - offset));

        for(size_t i = 0; i < piece.size(); i++) ASSERT_EQ((uint8_t)piece[i], big_byte(offset + i)) << offset + i;
    }
}

TEST_P(Ext4Read, SparseFile)
{
    std::string data = v.read("sparse.bin");

    ASSERT_EQ(data.size(), (3u << 20) + 4096);
    EXPECT_EQ(data.substr(0, 4096), std::string(4096, 'S'));
    EXPECT_EQ(data.substr(4096, (3u << 20) - 4096), std::string((3u << 20) - 4096, '\0'));
    EXPECT_EQ(data.substr(3u << 20), std::string(4096, 'E'));
}

TEST_P(Ext4Read, SymbolicLinks)
{
    char target[256];

    ext4r_stat link = v.stat("link");

    EXPECT_EQ(link.type, EXT4R_SYMLINK);
    EXPECT_EQ(ext4r_readlink(v.volume, link.inode, target, sizeof(target)), 9);
    EXPECT_STREQ(target, "hello.txt");
    EXPECT_EQ(v.stat("link", EXT4R_FOLLOW).inode, v.stat("hello.txt").inode);
    EXPECT_EQ(v.read("link"), kHello);

    // An absolute target, followed on the way to a name in it.
    EXPECT_EQ(v.read("abslink/deep.txt"), "deep\n");
    EXPECT_EQ(v.stat("abslink", EXT4R_FOLLOW).type, EXT4R_DIRECTORY);

    // A target of more than 60 bytes, kept in a block.
    ext4r_stat slow = v.stat("slowlink");

    EXPECT_EQ(slow.size, 84u);
    EXPECT_EQ(ext4r_readlink(v.volume, slow.inode, target, sizeof(target)), 84);
    EXPECT_STREQ(target, "subdir/nested/../nested/../../subdir/./nested/../nested/../../subdir/nested/deep.txt");
    EXPECT_EQ(v.read("slowlink"), "deep\n");

    ext4r_stat s;

    EXPECT_EQ(ext4r_lookup(v.volume, "loop1", EXT4R_FOLLOW, &s), EXT4R_E_LOOP);
    EXPECT_EQ(ext4r_lookup(v.volume, "loop1", 0, &s), EXT4R_OK);
    EXPECT_EQ(ext4r_readlink(v.volume, v.stat("hello.txt").inode, target, sizeof(target)), EXT4R_E_INVALID);
    EXPECT_EQ(ext4r_readlink(v.volume, slow.inode, target, 10), EXT4R_E_INVALID);
}

TEST_P(Ext4Read, Errors)
{
    ext4r_stat s;
    size_t     done;
    char       buffer[16];

    EXPECT_EQ(ext4r_lookup(v.volume, "nothere", 0, &s), EXT4R_E_NOT_FOUND);
    EXPECT_EQ(ext4r_lookup(v.volume, "hello.txt/", 0, &s), EXT4R_E_NOT_DIR);
    EXPECT_EQ(ext4r_lookup(v.volume, "hello.txt/x", 0, &s), EXT4R_E_NOT_DIR);
    EXPECT_EQ(ext4r_lookup(v.volume, "HELLO.TXT", 0, &s), EXT4R_E_NOT_FOUND);
    EXPECT_EQ(ext4r_lookup(v.volume, "subdir/nested/../../hello.txt", 0, &s), EXT4R_OK);
    EXPECT_EQ(ext4r_lookup(v.volume, "", 0, &s), EXT4R_OK);
    EXPECT_EQ(s.inode, (uint32_t)EXT4R_ROOT);
    EXPECT_EQ(ext4r_read(v.volume, EXT4R_ROOT, 0, buffer, sizeof(buffer), &done), EXT4R_E_IS_DIR);
    EXPECT_EQ(ext4r_read(v.volume, 0, 0, buffer, sizeof(buffer), &done), EXT4R_E_INVALID);
    EXPECT_EQ(ext4r_stat_inode(v.volume, 0xFFFFFFFF, &s), EXT4R_E_INVALID);

    uint64_t    position = 0;
    ext4r_entry entry;

    EXPECT_EQ(ext4r_next(v.volume, v.stat("hello.txt").inode, &position, &entry), EXT4R_E_NOT_DIR);
}

INSTANTIATE_TEST_SUITE_P(Images, Ext4Read, ::testing::Values("ext2.img", "ext3.img", "ext4.img", "ext4-1k.img"));

// ----- What one image holds -----

class Ext4Image : public ::testing::Test
{
protected:
    void SetUp() override { allocations = 0; }

    void TearDown() override { EXPECT_EQ(allocations, 0) << "memory not given back"; }

    /** Mounts @p name, skipping the test when the images were not built. */
    bool mount(Volume &v, const char *name, uint32_t sector_size = 512)
    {
        int r = v.mount(name, sector_size);

        if(r == 1) return false;

        EXPECT_EQ(r, EXT4R_OK) << name;
        return r == EXT4R_OK;
    }
};

#define MOUNT(v, ...)                                                                    \
    do                                                                                   \
    {                                                                                    \
        if(image_path("ext4.img").empty()) GTEST_SKIP() << "test images were not built"; \
        ASSERT_TRUE(mount(v, __VA_ARGS__));                                              \
    } while(0)

TEST_F(Ext4Image, HugeSparseFile)
{
    Volume v;

    MOUNT(v, "ext4.img");

    ext4r_stat huge = v.stat("huge.bin");

    ASSERT_EQ(huge.size, 5ull << 30);
    EXPECT_EQ(v.read("huge.bin", huge.size - 4096, 8192), std::string(4096, 'Z'));
    EXPECT_EQ(v.read("huge.bin", (4ull << 30) + 1, 3), std::string(3, '\0'));
    EXPECT_EQ(v.read("huge.bin", huge.size - 4097, 2), std::string("\0Z", 2));
}

TEST_F(Ext4Image, InlineData)
{
    Volume v;

    MOUNT(v, "inline.img");

    ext4r_info info;

    ASSERT_EQ(ext4r_get_info(v.volume, &info), EXT4R_OK);
    EXPECT_TRUE(info.incompat & 0x8000u);

    // In i_block alone.
    EXPECT_TRUE(v.stat("short.txt").flags & 0x10000000);
    EXPECT_EQ(v.read("short.txt"), "inline!\n");

    // 60 bytes in i_block, the other 40 in "system.data".
    std::string alphabet;

    for(int i = 0; i < 100; i++) alphabet += (char)('A' + i % 26);

    EXPECT_TRUE(v.stat("longer.txt").flags & 0x10000000);
    EXPECT_EQ(v.read("longer.txt"), alphabet);
    EXPECT_EQ(v.read("longer.txt", 55, 10), alphabet.substr(55, 10));
    EXPECT_EQ(v.read("longer.txt", 90, 50), alphabet.substr(90));

    // Too long to be inline.
    std::string letters;

    for(int i = 0; i < 3000; i++) letters += (char)('a' + i % 26);

    EXPECT_FALSE(v.stat("blocks.txt").flags & 0x10000000);
    EXPECT_EQ(v.read("blocks.txt"), letters);

    // A directory inline in i_block and "system.data".
    EXPECT_TRUE(v.stat("tiny").flags & 0x10000000);

    auto tiny = v.list("tiny");

    EXPECT_EQ(tiny.size(), 8u);
    EXPECT_EQ(tiny.at(".").inode, v.stat("tiny").inode);
    EXPECT_EQ(tiny.at("..").inode, (uint32_t)EXT4R_ROOT);
    EXPECT_EQ(v.read("tiny/a"), "one\n");

    for(const char *name : {"x1", "x2", "x3", "x4", "x5"})
        EXPECT_EQ(tiny.at(name).inode, v.stat("short.txt").inode) << name;

    EXPECT_EQ(v.read("tiny/x5"), "inline!\n");
    EXPECT_EQ(v.read("tiny/../tiny/./x3"), "inline!\n");

    // Its entries moved to a block.
    auto small = v.list("small");

    EXPECT_EQ(small.size(), 8u);
    EXPECT_EQ(v.read("small/n6"), "6\n");

    EXPECT_EQ(v.read("inlink"), "inline!\n");
}

/** The dirty images: what the journal says is read, though it was never written back. */
class Ext4Dirty : public ::testing::TestWithParam<const char *>
{
protected:
    void SetUp() override { allocations = 0; }

    void TearDown() override { EXPECT_EQ(allocations, 0) << "memory not given back"; }
};

TEST_P(Ext4Dirty, ReplaysTheJournalInMemory)
{
    if(image_path(GetParam()).empty()) GTEST_SKIP() << "test images were not built";

    // Twice: nothing of the first replay stays.
    for(int pass = 0; pass < 2; pass++)
    {
        Volume v;

        ASSERT_EQ(v.mount(GetParam()), EXT4R_OK);

        std::vector<uint8_t> before = v.image.bytes;
        ext4r_info           info;

        ASSERT_EQ(ext4r_get_info(v.volume, &info), EXT4R_OK);
        EXPECT_TRUE(info.replayed);
        EXPECT_FALSE(info.incompat & 0x0004) << "still asks for recovery";

        // Transaction 1: the block and the inode.
        EXPECT_EQ(v.stat("journal.txt").size, 14u);
        EXPECT_EQ(v.read("journal.txt"), "after! after! ");

        // Transaction 2, revoked by 3.
        EXPECT_EQ(v.read("revoked.txt"), "keep");

        // Transaction 4, never committed.
        EXPECT_EQ(v.read("torn.txt"), "intact");

        EXPECT_TRUE(v.image.bytes == before);
    }
}

INSTANTIATE_TEST_SUITE_P(Images, Ext4Dirty, ::testing::Values("dirty.img", "dirty-csum.img", "dirty-1k.img"));

TEST_F(Ext4Image, SectorSizes)
{
    for(uint32_t size : {2048u, 4096u})
    {
        Volume v;

        MOUNT(v, "ext4.img", size);

        std::string data = v.read("big.bin", 12345, 100000);

        ASSERT_EQ(data.size(), 100000u);

        for(size_t i = 0; i < data.size(); i++) ASSERT_EQ((uint8_t)data[i], big_byte(12345 + i));

        EXPECT_EQ(v.read("hello.txt"), kHello);
    }

    // 1 KiB blocks do not cover whole 4 KiB sectors.
    Volume v;

    EXPECT_EQ(v.mount("ext4-1k.img", 4096), EXT4R_E_UNSUPPORTED);
}

TEST_F(Ext4Image, NotExt)
{
    Image         image;
    ext4r_volume *volume;

    image.bytes.assign(1 << 20, 0);
    EXPECT_EQ(ext4r_mount(Image::read, &image, 512, image.sectors(), &volume), EXT4R_E_NOT_EXT);
    EXPECT_EQ(volume, nullptr);
    EXPECT_EQ(ext4r_mount(Image::read, &image, 500, image.sectors(), &volume), EXT4R_E_INVALID);
    EXPECT_EQ(ext4r_mount(nullptr, &image, 512, image.sectors(), &volume), EXT4R_E_INVALID);
}

/** CRC-32C, as the superblock's checksum is. */
uint32_t crc32c(uint32_t crc, const uint8_t *data, size_t size)
{
    for(size_t i = 0; i < size; i++)
    {
        crc ^= data[i];

        for(int bit = 0; bit < 8; bit++) crc = (crc >> 1) ^ (0x82F63B78 & -(crc & 1));
    }

    return crc;
}

/** Sets @p bits in the 32-bit field at @p offset of the superblock, with its checksum made again. */
void set_superblock_bits(std::vector<uint8_t> &bytes, size_t offset, uint32_t bits)
{
    uint8_t *sb = bytes.data() + 1024;
    uint32_t value;

    std::memcpy(&value, sb + offset, 4);
    value |= bits;
    std::memcpy(sb + offset, &value, 4);

    uint32_t sum = crc32c(0xFFFFFFFF, sb, 0x3FC);

    std::memcpy(sb + 0x3FC, &sum, 4);
}

TEST_F(Ext4Image, Features)
{
    if(image_path("ext4.img").empty()) GTEST_SKIP() << "test images were not built";

    // Read-only compatible and compatible features never keep it from being read; unknown incompatible ones do.
    struct
    {
        size_t   offset;
        uint32_t bits;
        int      expected;
    } cases[] = {
        {0x5C, 0x80000000,            EXT4R_OK}, // s_feature_compat
        {0x64, 0x80000000,            EXT4R_OK}, // s_feature_ro_compat
        {0x64, 0x00010000,            EXT4R_OK}, // orphan_present
        {0x60, 0x00100000, EXT4R_E_UNSUPPORTED}, // s_feature_incompat, unknown
        {0x60, 0x00001000, EXT4R_E_UNSUPPORTED}, // dirdata
        {0x60, 0x00000001, EXT4R_E_UNSUPPORTED}, // compression
        {0x60, 0x00020000,            EXT4R_OK}, // casefold
    };

    for(const auto &c : cases)
    {
        Image image;

        ASSERT_TRUE(image.load(image_path("ext4.img")));
        set_superblock_bits(image.bytes, c.offset, c.bits);

        ext4r_volume *volume;

        EXPECT_EQ(ext4r_mount(Image::read, &image, 512, image.sectors(), &volume), c.expected)
            << std::hex << c.offset << " " << c.bits;

        if(volume)
        {
            ext4r_stat s;

            EXPECT_EQ(ext4r_lookup(volume, "hello.txt", 0, &s), EXT4R_OK);
            ext4r_unmount(volume);
        }
    }
}

}  // namespace