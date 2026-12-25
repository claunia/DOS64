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
 * @file ntfsifs_tests.cpp
 * @brief Unit tests of NTFS.IFS's entry points, through the kernel's router, on the NTFS reader's test image.
 *
 * The FSD is made of its exports as the kernel makes a loaded one, the image is mounted through the router as the
 * kernel mounts a volume, and the FSH_* helpers and dos64k_* functions the FSD calls are the test's: FSH_DOVOLIO reads
 * the image in memory, and counts what would be written, which must stay nothing.
 */

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <set>
#include <string>
#include <vector>

#include <gtest/gtest.h>

#include "content.h"

extern "C"
{
#include <fs/names.h>
#include <nls/codepage.h>

#include "fs/ifs.h"

    // NTFS.IFS's exports.
    extern char          FS_NAME[];
    extern unsigned long FS_ATTRIBUTE;
}

namespace
{
std::vector<uint8_t>     image;
long                     writes;
long                     live_blocks;  ///< What the FSD and the reader allocated and did not free.
std::vector<std::string> logged;
unsigned short           codepage = 437;
}  // namespace

extern "C"
{
    // The helpers DOS64.SYS exports, as the test gives them.

    int FSH_DOVOLIO(unsigned short operation, unsigned short, unsigned short, void *pData, unsigned long *pcSec,
                    unsigned long long iSec)
    {
        uint64_t offset = iSec * 512, length = (uint64_t)*pcSec * 512;

        if(operation & DVIO_OPWRITE)
        {
            writes++;
            return ERROR_WRITE_PROTECT;
        }

        if(offset + length > image.size())
        {
            *pcSec = 0;
            ifs_note_io_failure();
            return ERROR_SEEK;
        }

        std::memcpy(pData, &image[offset], length);
        return 0;
    }

    int FSH_GETVOLPARM(unsigned short hVPB, struct vpfsi **ppVPBfsi, struct vpfsd **ppVPBfsd)
    {
        ifs_vpb *v = ifs_vpb_get(hVPB);

        if(!v) return ERROR_INVALID_PARAMETER;

        *ppVPBfsi = &v->fsi;
        *ppVPBfsd = &v->fsd_part;
        return 0;
    }

    int FSH_QSYSINFO(unsigned short index, void *pData, unsigned short cbData)
    {
        if(index != QSI_CODEPAGE || cbData < sizeof(codepage)) return ERROR_INVALID_PARAMETER;

        std::memcpy(pData, &codepage, sizeof(codepage));
        return 0;
    }

    int FSH_WILDMATCH(char *pPat, char *pStr) { return fs_wildcard_match(pPat, pStr) ? 0 : ERROR_NO_META_MATCH; }

    void *dos64k_alloc(size_t bytes)
    {
        void *block = bytes ? std::calloc(1, bytes) : nullptr;

        if(block) live_blocks++;

        return block;
    }

    void dos64k_free(void *block)
    {
        if(block) live_blocks--;

        std::free(block);
    }

    void dos64k_log(const char *format, ...)
    {
        char    line[512];
        va_list args;

        va_start(args, format);
        std::vsnprintf(line, sizeof(line), format, args);
        va_end(args);
        logged.emplace_back(line);
    }

    void dos64k_print(const char *format, ...)
    {
        char    line[512];
        va_list args;

        va_start(args, format);
        std::vsnprintf(line, sizeof(line), format, args);
        va_end(args);
        logged.emplace_back(line);
    }

    // The zone is an hour east of UTC.
    int64_t dos64k_local_time(int64_t utc) { return utc + 3600; }
}

namespace
{
/** The exports of NTFS.IFS by name, as the kernel reads them from its image. */
void *lookup(void *, const char *name)
{
    static const std::map<std::string, void *> exports = {
        {         "FS_NAME",          (void *)FS_NAME},
        {    "FS_ATTRIBUTE",    (void *)&FS_ATTRIBUTE},
        {       "FS_ATTACH",        (void *)FS_ATTACH},
        {        "FS_CHDIR",         (void *)FS_CHDIR},
        {  "FS_CHGFILEPTRL",   (void *)FS_CHGFILEPTRL},
        {        "FS_CLOSE",         (void *)FS_CLOSE},
        {       "FS_COMMIT",        (void *)FS_COMMIT},
        {         "FS_COPY",          (void *)FS_COPY},
        {       "FS_DELETE",        (void *)FS_DELETE},
        {         "FS_EXIT",          (void *)FS_EXIT},
        {"FS_FILEATTRIBUTE", (void *)FS_FILEATTRIBUTE},
        {     "FS_FILEINFO",      (void *)FS_FILEINFO},
        {   "FS_FILELOCKSL",    (void *)FS_FILELOCKSL},
        {    "FS_FINDCLOSE",     (void *)FS_FINDCLOSE},
        {    "FS_FINDFIRST",     (void *)FS_FINDFIRST},
        { "FS_FINDFROMNAME",  (void *)FS_FINDFROMNAME},
        {     "FS_FINDNEXT",      (void *)FS_FINDNEXT},
        {     "FS_FLUSHBUF",      (void *)FS_FLUSHBUF},
        {        "FS_FSCTL",         (void *)FS_FSCTL},
        {       "FS_FSINFO",        (void *)FS_FSINFO},
        {         "FS_INIT",          (void *)FS_INIT},
        {        "FS_IOCTL",         (void *)FS_IOCTL},
        {        "FS_MKDIR",         (void *)FS_MKDIR},
        {        "FS_MOUNT",         (void *)FS_MOUNT},
        {         "FS_MOVE",          (void *)FS_MOVE},
        {     "FS_NEWSIZEL",      (void *)FS_NEWSIZEL},
        {   "FS_OPENCREATE",    (void *)FS_OPENCREATE},
        {     "FS_PATHINFO",      (void *)FS_PATHINFO},
        {  "FS_PROCESSNAME",   (void *)FS_PROCESSNAME},
        {         "FS_READ",          (void *)FS_READ},
        {        "FS_RMDIR",         (void *)FS_RMDIR},
        {     "FS_SHUTDOWN",      (void *)FS_SHUTDOWN},
        {"FS_VERIFYUNCNAME", (void *)FS_VERIFYUNCNAME},
        {        "FS_WRITE",         (void *)FS_WRITE},
    };
    auto found = exports.find(name);

    return found == exports.end() ? nullptr : found->second;
}

ifs_fsd ntfs;

std::vector<uint8_t> expected(const char *path)
{
    for(size_t i = 0; i < sizeof(ntfs_test_files) / sizeof(ntfs_test_files[0]); i++)
        if(!std::strcmp(ntfs_test_files[i].path, path))
        {
            std::vector<uint8_t> data(ntfs_test_files[i].size);
            ntfs_test_fill(ntfs_test_files[i].kind, (uint32_t)i, 0, data.data(), data.size());
            return data;
        }

    return {};
}

class NtfsIfs : public ::testing::Test
{
protected:
    unsigned short hvpb = 0;
    long           baseline;

    static void SetUpTestSuite()
    {
        const char *why = nullptr;

        ASSERT_EQ(ifs_fsd_from_exports(&ntfs, lookup, nullptr, &why), 0) << (why ? why : "");
        ASSERT_EQ(ntfs.init((char *)"", nullptr, nullptr, 0), 0);
        ifs_register(&ntfs, "");

        FILE *file = std::fopen(DOS64_NTFS_IMAGE, "rb");

        ASSERT_NE(file, nullptr) << DOS64_NTFS_IMAGE;
        std::fseek(file, 0, SEEK_END);
        image.resize((size_t)std::ftell(file));
        std::fseek(file, 0, SEEK_SET);
        ASSERT_EQ(std::fread(image.data(), 1, image.size(), file), image.size());
        std::fclose(file);

        // The driver keeps its decompressors' buffers from their first use to its end, as Linux's module does: they
        // are made before the tests count what each leaves.
        struct Warm : NtfsIfs
        {
            void TestBody() override {}
        } warm;

        warm.SetUp();

        for(const char *name : {"D:\\compressed\\text.txt", "D:\\wof\\xpress4k.txt", "D:\\wof\\lzx.txt",
                                "D:\\wof\\xpress8k.txt", "D:\\wof\\xpress16k.txt"})
            warm.read(name);

        ifs_release(warm.hvpb);
    }

    void SetUp() override
    {
        writes   = 0;
        baseline = live_blocks;
        logged.clear();
        ASSERT_EQ(ifs_mount(nullptr, 512, image.size() / 512, 0, 3, image.data(), &hvpb), FS_OK);
    }

    void TearDown() override
    {
        if(hvpb) ifs_release(hvpb);

        EXPECT_EQ(writes, 0) << "the volume was written";
        EXPECT_EQ(live_blocks, baseline) << "NTFS.IFS leaked memory";
        hvpb = 0;

        for(const std::string &line : logged)
            if(line.find("mounted") == std::string::npos) ADD_FAILURE() << "logged: " << line;
    }

    void target(ifs_target &t, const std::string &name) const
    {
        std::memset(&t, 0, sizeof(t));
        t.drive          = 3;
        t.hvpb           = hvpb;
        t.cur_end        = 0xFFFF;
        t.cdfsi.cdi_hVPB = hvpb;
        t.cdfsi.cdi_end  = 2;
        std::strcpy(t.cdfsi.cdi_curdir, "D:\\");
        std::snprintf(t.name, sizeof(t.name), "%s", name.c_str());
    }

    /** A directory's entries by long name, as a search gives them, and their order. */
    std::map<std::string, fs_entry> list(const std::string &pattern, std::vector<std::string> *order = nullptr,
                                         unsigned short attributes = FS_ATTR_DIRECTORY | FS_ATTR_HIDDEN |
                                                                     FS_ATTR_SYSTEM)
    {
        std::map<std::string, fs_entry> entries;
        ifs_target                      t;
        ifs_search                      search;
        fs_entry                        entry;
        uint64_t                        position;

        target(t, pattern);

        for(fs_status s = ifs_find_first(&t, attributes, &search, &entry, &position); s == FS_OK;
            s           = ifs_find_next(&search, &entry, &position))
        {
            entries[entry.name] = entry;

            if(order) order->push_back(entry.name);
        }

        ifs_find_close(&search);
        return entries;
    }

    std::vector<uint8_t> read(const std::string &name, fs_status *status = nullptr)
    {
        ifs_target           t;
        ifs_file             file;
        std::vector<uint8_t> data;

        target(t, name);

        fs_status s =
            ifs_open(&t, DOS64_OPEN_READ, OPEN_ACTION_OPEN_IF_EXISTS | OPEN_ACTION_FAIL_IF_NEW, 0, &file, nullptr);

        if(status) *status = s;

        if(s != FS_OK) return data;

        data.resize((size_t)file.fsi.sfi_sizel);

        size_t done = 0;

        EXPECT_EQ(ifs_read(&file, data.data(), data.size(), &done), FS_OK);
        EXPECT_EQ(done, data.size());
        ifs_close(&file, FS_CL_FORSYS);
        return data;
    }
};
}  // namespace

TEST_F(NtfsIfs, TakesTheVolume)
{
    EXPECT_EQ(ifs_fsd_of(hvpb), &ntfs);
    EXPECT_STREQ(ntfs.name, "NTFS");
    EXPECT_STREQ(ifs_vpb_get(hvpb)->fsi.vpi_text, NTFS_TEST_LABEL);
    EXPECT_NE(ifs_vpb_get(hvpb)->fsi.vpi_vid, 0u);

    fs_volume_info info;

    ASSERT_EQ(ifs_volume_info(hvpb, &info), FS_OK);
    EXPECT_STREQ(info.type, "NTFS");
    EXPECT_STREQ(info.label, NTFS_TEST_LABEL);
    EXPECT_EQ(info.serial, ifs_vpb_get(hvpb)->fsi.vpi_vid);
    EXPECT_EQ(info.cluster_size, 4096u);
    EXPECT_GT(info.free_clusters, 0u);
    EXPECT_LT(info.free_clusters, info.clusters);
}

TEST_F(NtfsIfs, RefusesWhatIsNotNtfs)
{
    std::vector<uint8_t> boot(512, 0);
    unsigned short       other = 0;

    std::memcpy(&boot[3], "MSDOS5.0", 8);
    EXPECT_EQ(ifs_mount(nullptr, 512, image.size() / 512, 0, 4, boot.data(), &other), FS_NOT_FS);
    // A parameter is refused, the driver saying nothing: the kernel tells the user.
    size_t before = logged.size();

    EXPECT_EQ(ntfs.init((char *)"/BOGUS", nullptr, nullptr, 1), ERROR_INVALID_PARAMETER);
    EXPECT_EQ(logged.size(), before);
    logged.clear();
}

TEST_F(NtfsIfs, ReadsFilesByEveryName)
{
    EXPECT_EQ(read("D:\\README.TXT"), expected("README.TXT"));
    EXPECT_EQ(read("D:\\readme.txt"), expected("README.TXT"));
    EXPECT_EQ(read("D:\\big.bin"), expected("big.bin"));
    EXPECT_EQ(read("D:\\deep\\er\\and\\deeper\\leaf.txt"), expected("deep/er/and/deeper/leaf.txt"));

    // Windows' short name, and the aliases made for names that have none.
    const std::vector<uint8_t> text = expected("A file with a rather long name, spaces and more.text");

    EXPECT_EQ(read("D:\\afilew~1.tex"), text);
    EXPECT_EQ(read("D:\\MIXEDC~1.TXT"), expected("MixedCase.Txt"));
    EXPECT_EQ(read("D:\\COMPRE~1\\TEXT.TXT"), expected("compressed/text.txt"));

    fs_status status;

    read("D:\\NONE.TXT", &status);
    EXPECT_EQ(status, FS_NOT_FOUND);
    read("D:\\NODIR\\NONE.TXT", &status);
    EXPECT_EQ(status, FS_NOT_FOUND);
    read("D:\\compressed", &status);
    EXPECT_EQ(status, FS_LOCKED);
}

TEST_F(NtfsIfs, ReadsCompressedSparseAndCompactFiles)
{
    for(const char *path :
        {"compressed/text.txt", "compressed/random.bin", "compressed/sparse.bin", "sparse.bin", "frag1.bin",
         "wof/xpress4k.txt", "wof/lzx.txt", "wof/xpress8k.txt", "wof/xpress16k.txt", "wof/mixed.bin"})
    {
        std::string name = std::string("D:\\") + path;

        for(char &c : name)
            if(c == '/') c = '\\';

        EXPECT_EQ(read(name), expected(path)) << path;
    }
}

TEST_F(NtfsIfs, ReadsInPiecesAndSeeks)
{
    ifs_target t;
    ifs_file   file;
    uint8_t    piece[1000];
    size_t     done = 0;

    target(t, "D:\\compressed\\text.txt");
    ASSERT_EQ(ifs_open(&t, DOS64_OPEN_READ, OPEN_ACTION_OPEN_IF_EXISTS | OPEN_ACTION_FAIL_IF_NEW, 0, &file, nullptr),
              FS_OK);

    std::vector<uint8_t> all = expected("compressed/text.txt");

    ASSERT_EQ(ntfs.chgfileptrl(&file.fsi, &file.fsd, 70000, CFP_RELBEGIN, 0), 0);
    ASSERT_EQ(ifs_read(&file, piece, sizeof(piece), &done), FS_OK);
    ASSERT_EQ(done, sizeof(piece));
    EXPECT_EQ(std::memcmp(piece, &all[70000], sizeof(piece)), 0);

    ASSERT_EQ(ntfs.chgfileptrl(&file.fsi, &file.fsd, -100, CFP_RELEND, 0), 0);
    ASSERT_EQ(ifs_read(&file, piece, sizeof(piece), &done), FS_OK);
    EXPECT_EQ(done, 100u);
    EXPECT_EQ(ntfs.chgfileptrl(&file.fsi, &file.fsd, -1, CFP_RELBEGIN, 0), ERROR_SEEK);
    ifs_close(&file, FS_CL_FORSYS);
}

TEST_F(NtfsIfs, ListsLongNamesWithTheirAliases)
{
    auto root = list("D:\\*");

    EXPECT_FALSE(root.count("."));
    EXPECT_FALSE(root.count("$MFT"));
    ASSERT_TRUE(root.count("A file with a rather long name, spaces and more.text"));
    EXPECT_STREQ(root["A file with a rather long name, spaces and more.text"].short_name, "AFILEW~1.TEX");
    ASSERT_TRUE(root.count("README.TXT"));
    EXPECT_STREQ(root["README.TXT"].short_name, "README.TXT");
    ASSERT_TRUE(root.count("empty.txt"));
    EXPECT_STREQ(root["empty.txt"].short_name, "EMPTY.TXT");
    ASSERT_TRUE(root.count("MixedCase.Txt"));
    EXPECT_STREQ(root["MixedCase.Txt"].short_name, "MIXEDC~1.TXT");
    ASSERT_TRUE(root.count("compressed"));
    EXPECT_STREQ(root["compressed"].short_name, "COMPRE~1");
    EXPECT_TRUE(root["compressed"].attributes & FS_ATTR_DIRECTORY);

    // Every alias is an 8.3 name, unique in its directory.
    std::set<std::string> aliases;

    for(const auto &[name, entry] : root)
    {
        uint8_t parsed[FS_SHORT_NAME];

        EXPECT_TRUE(fs_short_name_parse(entry.short_name, nls_codepage_find(437), parsed)) << name;
        EXPECT_TRUE(aliases.insert(entry.short_name).second) << entry.short_name;
    }

    // Hidden and system files only when asked for, and directories only when asked for.
    EXPECT_FALSE(list("D:\\*", nullptr, FS_ATTR_DIRECTORY).count("MixedCase.Txt"));
    EXPECT_FALSE(list("D:\\*", nullptr, 0).count("compressed"));

    // A pattern matches long names and aliases alike.
    EXPECT_TRUE(list("D:\\AFILEW*").count("A file with a rather long name, spaces and more.text"));
    EXPECT_TRUE(list("D:\\*.text").count("A file with a rather long name, spaces and more.text"));
}

TEST_F(NtfsIfs, GivesDotsAndEveryEntryOfLargeDirectories)
{
    std::vector<std::string> order;
    auto                     many = list("D:\\MANY\\*", &order);

    ASSERT_EQ(order.size(), (size_t)NTFS_TEST_MANY + 2);
    EXPECT_EQ(order[0], ".");
    EXPECT_EQ(order[1], "..");
    EXPECT_TRUE(many["."].attributes & FS_ATTR_DIRECTORY);

    for(unsigned i = 0; i < NTFS_TEST_MANY; i++)
    {
        char name[32];

        ntfs_test_many_name(i, name, sizeof(name));
        ASSERT_EQ(order[i + 2], name);
        EXPECT_EQ(many[name].size, 50u + i % 100);
    }

    EXPECT_EQ(list("D:\\MANY\\MANY012?.TXT").size(), 10u);
}

TEST_F(NtfsIfs, SearchesGoOnFromAPosition)
{
    ifs_target t;
    ifs_search search;
    fs_entry   entry;
    uint64_t   position = 0, third = 0;

    target(t, "D:\\MANY\\*");
    ASSERT_EQ(ifs_find_first(&t, FS_ATTR_DIRECTORY, &search, &entry, &position), FS_OK);
    ASSERT_EQ(ifs_find_next(&search, &entry, &position), FS_OK);
    ASSERT_EQ(ifs_find_next(&search, &entry, &third), FS_OK);
    std::string third_name = entry.name;
    ASSERT_EQ(ifs_find_next(&search, &entry, &position), FS_OK);
    std::string after_third = entry.name;
    ifs_find_close(&search);

    ASSERT_EQ(ifs_find_resume(&t, FS_ATTR_DIRECTORY, third, third_name.c_str(), &search, &entry, &position), FS_OK);
    EXPECT_EQ(entry.name, after_third);
    ifs_find_close(&search);
}

TEST_F(NtfsIfs, GivesLocalTimesAttributesAndIds)
{
    ifs_target t;
    fs_entry   by_long, by_alias;

    // 2022-09-01 00:14:19.88 UTC and 2016-05-08 16:53:38.26 UTC, an hour east.
    target(t, "D:\\README.TXT");
    ASSERT_EQ(ifs_info(&t, &by_long), FS_OK);
    EXPECT_EQ(by_long.modified.year, 2022);
    EXPECT_EQ(by_long.modified.month, 9);
    EXPECT_EQ(by_long.modified.day, 1);
    EXPECT_EQ(by_long.modified.hour, 1);
    EXPECT_EQ(by_long.modified.minute, 14);
    EXPECT_EQ(by_long.modified.second, 19);
    EXPECT_EQ(by_long.modified.hundredths, 88);
    EXPECT_EQ(by_long.created.year, 2016);
    EXPECT_EQ(by_long.created.month, 5);
    EXPECT_EQ(by_long.created.day, 8);
    EXPECT_EQ(by_long.created.hour, 17);
    EXPECT_EQ(by_long.created.minute, 53);
    EXPECT_EQ(by_long.attributes & (FS_ATTR_READ_ONLY | FS_ATTR_ARCHIVE), FS_ATTR_READ_ONLY | FS_ATTR_ARCHIVE);
    EXPECT_STREQ(by_long.short_name, "README.TXT");

    target(t, "D:\\A file with a rather long name, spaces and more.text");
    ASSERT_EQ(ifs_info(&t, &by_long), FS_OK);
    target(t, "D:\\AFILEW~1.TEX");
    ASSERT_EQ(ifs_info(&t, &by_alias), FS_OK);
    EXPECT_STREQ(by_long.short_name, "AFILEW~1.TEX");
    EXPECT_EQ(by_long.size, 5000u);
    EXPECT_EQ(by_long.id, by_alias.id);

    unsigned short attr = 0;

    target(t, "D:\\MixedCase.Txt");
    ASSERT_EQ(ntfs.fileattribute(FA_RETRIEVE, &t.cdfsi, &t.cdfsd, t.name, 0xFFFF, &attr), 0);
    EXPECT_EQ(attr & (FS_ATTR_HIDDEN | FS_ATTR_SYSTEM), FS_ATTR_HIDDEN | FS_ATTR_SYSTEM);

    // An open file's information, its alias included.
    ifs_file file;
    fs_entry opened;

    target(t, "D:\\COMPRE~1\\SMALL.TXT");
    ASSERT_EQ(ifs_open(&t, DOS64_OPEN_READ, OPEN_ACTION_OPEN_IF_EXISTS | OPEN_ACTION_FAIL_IF_NEW, 0, &file, nullptr),
              FS_OK);
    ASSERT_EQ(ifs_file_info(&file, &opened), FS_OK);
    EXPECT_EQ(opened.size, 200u);
    EXPECT_STREQ(opened.short_name, "SMALL.TXT");
    ifs_close(&file, FS_CL_FORSYS);
}

TEST_F(NtfsIfs, ChangesDirectoriesAndNamesPathsAsTheDiskDoes)
{
    ifs_target t;
    char       named[FS_PATH_MAX];

    target(t, "D:\\COMPRE~1");
    EXPECT_EQ(ifs_chdir(&t), FS_OK);
    target(t, "D:\\DEEP\\ER");
    EXPECT_EQ(ifs_chdir(&t), FS_OK);
    ASSERT_EQ(ifs_named(&t, named, sizeof(named)), FS_OK);
    EXPECT_STREQ(named, "D:\\deep\\er");

    target(t, "D:\\afilew~1.tex");
    ASSERT_EQ(ifs_named(&t, named, sizeof(named)), FS_OK);
    EXPECT_STREQ(named, "D:\\AFILEW~1.TEX");

    target(t, "D:\\compre~1\\SMALL.txt");
    ASSERT_EQ(ifs_named(&t, named, sizeof(named)), FS_OK);
    EXPECT_STREQ(named, "D:\\COMPRE~1\\small.txt");

    target(t, "D:\\README.TXT");
    EXPECT_EQ(ifs_chdir(&t), FS_NOT_DIRECTORY);
    target(t, "D:\\NONE");
    EXPECT_EQ(ifs_chdir(&t), FS_NOT_DIRECTORY);
}

TEST_F(NtfsIfs, RefusesEveryChange)
{
    ifs_target t, other;
    ifs_file   file;

    target(t, "D:\\README.TXT");
    EXPECT_EQ(
        ifs_open(&t, DOS64_OPEN_READ_WRITE, OPEN_ACTION_OPEN_IF_EXISTS | OPEN_ACTION_FAIL_IF_NEW, 0, &file, nullptr),
        FS_READ_ONLY);
    EXPECT_EQ(ifs_open(&t, DOS64_OPEN_READ, OPEN_ACTION_REPLACE_IF_EXISTS | OPEN_ACTION_FAIL_IF_NEW, 0, &file, nullptr),
              FS_READ_ONLY);
    EXPECT_EQ(ifs_delete(&t), FS_READ_ONLY);
    EXPECT_EQ(ifs_set_attributes(&t, 0), FS_READ_ONLY);

    target(t, "D:\\NEW.TXT");
    EXPECT_EQ(
        ifs_open(&t, DOS64_OPEN_READ_WRITE, OPEN_ACTION_FAIL_IF_EXISTS | OPEN_ACTION_CREATE_IF_NEW, 0, &file, nullptr),
        FS_READ_ONLY);
    target(t, "D:\\NODIR\\NEW.TXT");
    EXPECT_EQ(
        ifs_open(&t, DOS64_OPEN_READ_WRITE, OPEN_ACTION_FAIL_IF_EXISTS | OPEN_ACTION_CREATE_IF_NEW, 0, &file, nullptr),
        FS_NOT_DIRECTORY);

    target(t, "D:\\NEWDIR");
    EXPECT_EQ(ifs_mkdir(&t), FS_READ_ONLY);
    target(t, "D:\\compressed");
    EXPECT_EQ(ifs_rmdir(&t), FS_READ_ONLY);
    target(t, "D:\\README.TXT");
    target(other, "D:\\OTHER.TXT");
    EXPECT_EQ(ifs_move(&t, &other), FS_READ_ONLY);
    EXPECT_EQ(ifs_set_label(hvpb, "OTHER"), FS_READ_ONLY);
}

TEST_F(NtfsIfs, MakesAliasesAgainInANewCodePage)
{
    auto before = list("D:\\*");

    codepage = 850;

    unsigned short number = 850;

    ifs_fsctl_all(FSCTL_FUNC_CODEPAGE, &number, sizeof(number));

    auto after = list("D:\\*");

    codepage = 437;
    number   = 437;
    ifs_fsctl_all(FSCTL_FUNC_CODEPAGE, &number, sizeof(number));

    ASSERT_EQ(before.size(), after.size());
    EXPECT_STREQ(after["A file with a rather long name, spaces and more.text"].short_name, "AFILEW~1.TEX");
}