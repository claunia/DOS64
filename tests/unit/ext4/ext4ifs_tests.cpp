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
 * @file ext4ifs_tests.cpp
 * @brief Unit tests of EXT4.IFS (drivers/fs/ext4/ext4ifs.c) through the kernel's router, on mke2fs's images.
 *
 * The FSD is made from its exports as the kernel makes a loaded one, and the volumes are mounted through the router
 * (kernel/src/fs/ifs.c) as the kernel mounts them; the FSH_* helpers and the dos64k_* functions are the test's, the
 * local time UTC.
 */

#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <map>
#include <set>
#include <string>
#include <vector>

#include <gtest/gtest.h>

extern "C"
{
#include <fs/names.h>
#include <nls/codepage.h>

#include "fs/ifs.h"

    // EXT4.IFS's exports.
    extern char          FS_NAME[];
    extern unsigned long FS_ATTRIBUTE;
}

namespace
{
std::vector<uint8_t> *current_image(unsigned short hvpb)
{
    ifs_vpb *v = ifs_vpb_get(hvpb);

    return v ? static_cast<std::vector<uint8_t> *>(v->fsi.vpi_hDEV) : nullptr;
}

unsigned short codepage = 437;
}  // namespace

extern "C"
{
    int FSH_DOVOLIO(unsigned short operation, unsigned short, unsigned short hVPB, void *pData, unsigned long *pcSec,
                    unsigned long long iSec)
    {
        std::vector<uint8_t> *image = current_image(hVPB);

        if(!image) return ERROR_INVALID_PARAMETER;

        uint64_t offset = iSec * 512, length = (uint64_t)*pcSec * 512;

        // The volume is never written.
        EXPECT_EQ(operation & DVIO_OPWRITE, 0);

        if((operation & DVIO_OPWRITE) || offset + length > image->size())
        {
            *pcSec = 0;
            return ERROR_SEEK;
        }

        std::memcpy(pData, image->data() + offset, length);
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

    void *dos64k_alloc(size_t bytes) { return bytes ? std::calloc(1, bytes) : nullptr; }

    void dos64k_free(void *block) { std::free(block); }

    bool dos64k_date_time(dos64_date_time *now)
    {
        *now = dos64_date_time{2026, 12, 24, 11, 22, 33};
        return true;
    }

    int64_t dos64k_local_time(int64_t utc) { return utc; }

    void dos64k_log(const char *, ...) {}

    void dos64k_print(const char *, ...) {}
}

namespace
{
std::string image_path(const char *name)
{
    std::string   path = std::string(DOS64_EXT4_IMAGES) + "/" + name;
    std::ifstream file(path);

    return file ? path : std::string();
}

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

ifs_fsd ext4;

/** A directory's entry, as a search gives it. */
struct Found
{
    std::string name, short_name;
    uint8_t     attributes;
    uint64_t    size;
    fs_time     modified;
};

class Ext4Ifs : public ::testing::Test
{
protected:
    std::vector<uint8_t> image;
    unsigned short       hvpb = 0;

    static void SetUpTestSuite()
    {
        const char *why = nullptr;

        ASSERT_EQ(ifs_fsd_from_exports(&ext4, lookup, nullptr, &why), 0) << (why ? why : "");
        ASSERT_TRUE(ifs_register(&ext4, ""));
    }

    void TearDown() override
    {
        if(hvpb) ifs_release(hvpb);
    }

    /** Mounts an image: false when the images were not built, or when no FSD takes it. */
    bool mount(const char *name)
    {
        std::string path = image_path(name);

        if(path.empty()) return false;

        std::ifstream file(path, std::ios::binary | std::ios::ate);

        image.resize((size_t)file.tellg());
        file.seekg(0);
        file.read((char *)image.data(), (std::streamsize)image.size());
        return ifs_mount(&image, 512, image.size() / 512, 0, 2, image.data(), &hvpb) == FS_OK;
    }

    void target(ifs_target &t, const std::string &name) const
    {
        std::memset(&t, 0, sizeof(t));
        t.drive          = 2;
        t.hvpb           = hvpb;
        t.cur_end        = 0xFFFF;
        t.cdfsi.cdi_hVPB = hvpb;
        t.cdfsi.cdi_end  = 2;
        std::strcpy(t.cdfsi.cdi_curdir, "C:\\");
        std::snprintf(t.name, sizeof(t.name), "%s", name.c_str());
    }

    std::vector<Found> list(const std::string &pattern,
                            unsigned short     attributes = FS_ATTR_DIRECTORY | FS_ATTR_HIDDEN | FS_ATTR_SYSTEM)
    {
        std::vector<Found> found;
        ifs_target         t;
        ifs_search         search;
        fs_entry           entry;
        uint64_t           position;

        target(t, pattern);

        for(fs_status s = ifs_find_first(&t, attributes, &search, &entry, &position); s == FS_OK;
            s           = ifs_find_next(&search, &entry, &position))
            found.push_back(Found{entry.name, entry.short_name, entry.attributes, entry.size, entry.modified});

        ifs_find_close(&search);
        return found;
    }

    std::vector<std::string> names(const std::string &pattern)
    {
        std::vector<std::string> out;

        for(const Found &f : list(pattern)) out.push_back(f.name);

        return out;
    }

    fs_status open(const std::string &name, ifs_file &file, uint32_t mode = DOS64_OPEN_READ,
                   unsigned short flag = OPEN_ACTION_OPEN_IF_EXISTS | OPEN_ACTION_FAIL_IF_NEW)
    {
        ifs_target t;

        target(t, name);
        return ifs_open(&t, mode, flag, 0, &file, nullptr);
    }

    std::string read(const std::string &name, size_t chunk = 4096)
    {
        ifs_file    file;
        std::string data;

        if(open(name, file) != FS_OK) return "<none>";

        std::vector<char> buffer(chunk);
        size_t            done = 0;

        while(ifs_read(&file, buffer.data(), buffer.size(), &done) == FS_OK && done) data.append(buffer.data(), done);

        ifs_close(&file, FS_CL_FORSYS);
        return data;
    }

    fs_status info(const std::string &name, fs_entry &entry)
    {
        ifs_target t;

        target(t, name);
        return ifs_info(&t, &entry);
    }

    std::string named(const std::string &name)
    {
        ifs_target t;
        char       out[CCHMAXPATH];

        target(t, name);
        return ifs_named(&t, out, sizeof(out)) == FS_OK ? std::string(out) : std::string("<none>");
    }
};

#define MOUNT(name)                                                                                    \
    do                                                                                                 \
    {                                                                                                  \
        if(image_path(name).empty()) GTEST_SKIP() << "test images were not built (mke2fs is missing)"; \
        ASSERT_TRUE(mount(name));                                                                      \
    } while(0)

bool has(const std::vector<std::string> &list, const std::string &name)
{ return std::find(list.begin(), list.end(), name) != list.end(); }
}  // namespace

TEST_F(Ext4Ifs, TakesExt2Ext3AndExt4Volumes)
{
    const struct
    {
        const char *image, *type, *label;
    } volumes[] = {
        {    "ext2.img", "ext2",   "EXT2VOL"},
        {    "ext3.img", "ext3",   "EXT3VOL"},
        {    "ext4.img", "ext4",   "EXT4VOL"},
        { "ext4-1k.img", "ext4", "EXT4SMALL"},
        {  "inline.img", "ext4",    "INLINE"},
        {   "dirty.img", "ext4",     "DIRTY"},
        {"dirty-1k.img", "ext3",     "DIRTY"}
    };

    for(const auto &volume : volumes)
    {
        SCOPED_TRACE(volume.image);

        if(image_path(volume.image).empty()) GTEST_SKIP() << "test images were not built (mke2fs is missing)";

        ASSERT_TRUE(mount(volume.image));
        EXPECT_EQ(ifs_fsd_of(hvpb), &ext4);
        EXPECT_STREQ(ifs_vpb_get(hvpb)->fsi.vpi_text, volume.label);
        EXPECT_NE(ifs_vpb_get(hvpb)->fsi.vpi_vid, 0u);

        fs_volume_info info;

        ASSERT_EQ(ifs_volume_info(hvpb, &info), FS_OK);
        EXPECT_STREQ(info.type, volume.type);
        EXPECT_STREQ(info.label, volume.label);
        EXPECT_GT(info.clusters, info.free_clusters);
        ifs_release(hvpb);
        hvpb = 0;
    }
}

TEST_F(Ext4Ifs, RefusesWhatIsNotExt)
{
    image.assign(8 << 20, 0);
    EXPECT_NE(ifs_mount(&image, 512, image.size() / 512, 0, 2, image.data(), &hvpb), FS_OK);
    hvpb = 0;
}

TEST_F(Ext4Ifs, ReadsFilesByLongNamesAliasesAndAnyCase)
{
    MOUNT("ext4.img");

    EXPECT_EQ(read("C:\\hello.txt"), "Hello, ext4!\n");
    EXPECT_EQ(read("C:\\HELLO.TXT"), "Hello, ext4!\n");
    EXPECT_EQ(read("C:\\A file with a rather long name that DOS never had.txt"),
              "A name longer than DOS ever allowed\n");
    EXPECT_EQ(read("C:\\a FILE with a rather long name that dos never had.TXT"),
              "A name longer than DOS ever allowed\n");
    EXPECT_EQ(read("C:\\AFILEW~1.TXT"), "A name longer than DOS ever allowed\n");
    EXPECT_EQ(read("C:\\SUBDIR\\NESTED\\DEEP.TXT"), "deep\n");
    EXPECT_EQ(read("C:\\Gr\xc3\xbc\xc3\x9f"
                   "e.txt"),
              "UTF-8\n");
    EXPECT_EQ(read("C:\\GR\xc3\x9c\xc3\x9f"
                   "E.TXT"),
              "UTF-8\n");
    EXPECT_EQ(read("C:\\zero.txt"), "");
    EXPECT_EQ(read("C:\\NONE.TXT"), "<none>");
    EXPECT_EQ(read("C:\\many\\FILE1999.TXT"), "this is file 1999\n");
}

TEST_F(Ext4Ifs, ReadsLargeAndSparseFiles)
{
    MOUNT("ext4.img");

    std::string big = read("C:\\big.bin", 100000);

    ASSERT_EQ(big.size(), 5u << 20);

    for(size_t i = 0; i < big.size(); i += 4093) ASSERT_EQ((uint8_t)big[i], (i * 7) % 251) << i;

    std::string sparse = read("C:\\sparse.bin", 65536);

    ASSERT_EQ(sparse.size(), (3u << 20) + 4096);
    EXPECT_EQ(sparse[0], 'S');
    EXPECT_EQ(sparse[4096], '\0');
    EXPECT_EQ(sparse[(3u << 20) + 1], 'E');

    // A seek past 4 GiB in the sparse 5 GiB file, through the position.
    ifs_file file;

    ASSERT_EQ(open("C:\\huge.bin", file), FS_OK);
    EXPECT_EQ(file.fsi.sfi_sizel, 5ll << 30);
    file.fsi.sfi_positionl = (5ll << 30) - 4096;

    char   tail[8];
    size_t done = 0;

    ASSERT_EQ(ifs_read(&file, tail, sizeof(tail), &done), FS_OK);
    EXPECT_EQ(std::string(tail, done), "ZZZZZZZZ");
    ifs_close(&file, FS_CL_FORSYS);
}

TEST_F(Ext4Ifs, ListsDirectoriesAsDosDoes)
{
    MOUNT("ext4.img");

    std::vector<Found>    root = list("C:\\*.*");
    std::set<std::string> shown;

    for(const Found &f : root) shown.insert(f.name);

    // The root has no "." and ".."; the others have them first.
    EXPECT_FALSE(shown.count("."));
    EXPECT_TRUE(shown.count("hello.txt"));
    EXPECT_TRUE(shown.count("subdir"));
    EXPECT_TRUE(shown.count("lost+found"));

    std::vector<std::string> sub = names("C:\\subdir\\*");

    ASSERT_GE(sub.size(), 3u);
    EXPECT_EQ(sub[0], ".");
    EXPECT_EQ(sub[1], "..");
    EXPECT_TRUE(has(sub, "nested"));

    for(const Found &f : root)
        if(f.name == "hello.txt")
        {
            EXPECT_EQ(f.short_name, "HELLO.TXT");
            EXPECT_EQ(f.size, 13u);
            EXPECT_EQ(f.attributes, FS_ATTR_ARCHIVE);
            EXPECT_EQ(f.modified.year, 2001);
            EXPECT_EQ(f.modified.month, 2);
            EXPECT_EQ(f.modified.day, 3);
            EXPECT_EQ(f.modified.hour, 4);
            EXPECT_EQ(f.modified.minute, 5);
            EXPECT_EQ(f.modified.second, 6);
        }
        else if(f.name == "subdir")
            EXPECT_EQ(f.attributes, FS_ATTR_DIRECTORY);
        else if(f.name == "A file with a rather long name that DOS never had.txt")
            EXPECT_EQ(f.short_name, "AFILEW~1.TXT");

    // Patterns match long names and aliases, without regard to case.
    EXPECT_EQ(names("C:\\HELLO.*"), std::vector<std::string>{"hello.txt"});
    EXPECT_EQ(names("C:\\afilew~1.txt").size(), 1u);
    EXPECT_EQ(names("C:\\many\\*.txt").size(), 2000u);

    // Times outside 1980 to 2107: 2040 with its nanoseconds, and 1969.
    fs_entry entry;

    ASSERT_EQ(info("C:\\subdir\\nested\\deep.txt", entry), FS_OK);
    EXPECT_EQ(entry.modified.year, 2040);
    EXPECT_EQ(entry.modified.hundredths, 12);
    ASSERT_EQ(info("C:\\zero.txt", entry), FS_OK);
    EXPECT_EQ(entry.modified.year, 1969);
}

TEST_F(Ext4Ifs, ShowsSymbolicLinksAsWhatTheyPointTo)
{
    MOUNT("ext4.img");

    std::map<std::string, Found> shown;

    for(const Found &f : list("C:\\*")) shown[f.name] = f;

    ASSERT_TRUE(shown.count("link"));
    EXPECT_EQ(shown["link"].attributes, FS_ATTR_ARCHIVE);
    EXPECT_EQ(shown["link"].size, 13u);
    ASSERT_TRUE(shown.count("abslink"));
    EXPECT_EQ(shown["abslink"].attributes, FS_ATTR_DIRECTORY);
    EXPECT_TRUE(shown.count("slowlink"));

    // Links into a loop are not shown, nor found.
    EXPECT_FALSE(shown.count("loop1"));
    EXPECT_FALSE(shown.count("loop2"));
    EXPECT_EQ(read("C:\\loop1"), "<none>");

    EXPECT_EQ(read("C:\\link"), "Hello, ext4!\n");
    EXPECT_EQ(read("C:\\abslink\\deep.txt"), "deep\n");
    EXPECT_EQ(read("C:\\slowlink"), "deep\n");
    EXPECT_TRUE(has(names("C:\\abslink\\*"), "deep.txt"));
}

TEST_F(Ext4Ifs, RefusesEveryChange)
{
    MOUNT("ext2.img");

    ifs_file   file;
    ifs_target t;

    EXPECT_EQ(open("C:\\hello.txt", file, DOS64_OPEN_READ_WRITE), FS_READ_ONLY);
    EXPECT_EQ(open("C:\\hello.txt", file, DOS64_OPEN_READ, OPEN_ACTION_REPLACE_IF_EXISTS), FS_READ_ONLY);
    EXPECT_EQ(open("C:\\new.txt", file, DOS64_OPEN_READ_WRITE, OPEN_ACTION_CREATE_IF_NEW | OPEN_ACTION_FAIL_IF_EXISTS),
              FS_READ_ONLY);
    EXPECT_EQ(open("C:\\subdir", file), ifs_status(ERROR_ACCESS_DENIED));
    target(t, "C:\\newdir");
    EXPECT_EQ(ifs_mkdir(&t), FS_READ_ONLY);
    target(t, "C:\\hello.txt");
    EXPECT_EQ(ifs_delete(&t), FS_READ_ONLY);
    EXPECT_EQ(ifs_set_attributes(&t, FS_ATTR_HIDDEN), FS_READ_ONLY);
    EXPECT_EQ(ifs_set_label(hvpb, "OTHER"), FS_READ_ONLY);

    ASSERT_EQ(open("C:\\hello.txt", file), FS_OK);

    size_t done = 0;

    EXPECT_EQ(ifs_write(&file, "x", 1, &done), FS_READ_ONLY);
    EXPECT_EQ(done, 0u);
    ifs_close(&file, FS_CL_FORSYS);
}

TEST_F(Ext4Ifs, ChangesToDirectoriesInAnyCase)
{
    MOUNT("ext3.img");

    ifs_target t;

    target(t, "C:\\SUBDIR\\Nested");
    EXPECT_EQ(ifs_chdir(&t), FS_OK);
    target(t, "C:\\hello.txt");
    EXPECT_NE(ifs_chdir(&t), FS_OK);
    target(t, "C:\\nothing");
    EXPECT_NE(ifs_chdir(&t), FS_OK);
}

TEST_F(Ext4Ifs, GivesPathsAsTheDiskNamesThem)
{
    MOUNT("ext4.img");

    EXPECT_EQ(named("C:\\SUBDIR\\NESTED\\DEEP.TXT"), "C:\\subdir\\nested\\deep.txt");
    EXPECT_EQ(named("C:\\afilew~1.txt"), "C:\\AFILEW~1.TXT");
    EXPECT_EQ(named("C:\\"), "C:\\");
}

/** A path written in code page @p from rewritten for the active one, as the kernel's current directories are. */
static std::string recode(ifs_target &t, unsigned short from)
{
    char path[CCHMAXPATH];

    std::snprintf(path, sizeof(path), "%s", t.name);

    unsigned long returned = 0;

    return ifs_fsctl_path(&t, FSCTL_FUNC_RECODE, &from, sizeof(from), path, sizeof(path), &returned) == FS_OK
               ? std::string(path)
               : std::string("<none>");
}

TEST_F(Ext4Ifs, KeepsPathsGivenByAliasesNamingTheSameEntriesAfterACodePageChange)
{
    MOUNT("names.img");

    const std::string greek = "\xce\x95\xce\xbb\xce\xbb\xce\xb7\xce\xbd\xce\xb9\xce\xba\xce\xac";  // Ελληνικά
    const std::string colon = "\xce\x95\xce\xbb\xce\xbb:\xce\xac.txt";                             // Ελλ:ά.txt
    std::string       directory, inside;

    for(const Found &f : list("C:\\*"))
        if(f.name == greek) directory = f.short_name;

    ASSERT_FALSE(directory.empty());

    // The name DOS cannot take is listed by its alias alone, which is made of what the code page spells of it.
    for(const Found &f : list("C:\\" + directory + "\\*"))
        if(f.name == f.short_name && f.name != "." && f.name != "..") inside = f.short_name;

    ASSERT_FALSE(inside.empty());
    EXPECT_EQ(read("C:\\" + directory + "\\" + inside), "greek colon\n");

    // Code page 437 has no Greek; 737 makes other aliases. A path written by 437's aliases names the same entries in
    // 737: by the long name where DOS can take it, by 737's alias where it cannot.
    ifs_target t;

    codepage = 737;
    target(t, "C:\\" + directory + "\\" + inside);

    std::string recoded = recode(t, 437);

    ASSERT_EQ(recoded.substr(0, greek.size() + 2), "\\" + greek + "\\");
    EXPECT_NE(recoded.substr(greek.size() + 2), inside);
    EXPECT_EQ(read("C:" + recoded), "greek colon\n");
    target(t, "C:\\sub");
    EXPECT_EQ(recode(t, 437), "\\sub");
    codepage = 437;

    // The kernel keeps the long names of the names given by their aliases; a name that is not there stays as given.
    char     path[CCHMAXPATH];
    fs_entry entry;

    target(t, "C:\\");
    std::snprintf(path, sizeof(path), "C:\\%s\\%s", directory.c_str(), inside.c_str());
    ASSERT_EQ(ifs_long_names(&t, &entry, path, sizeof(path)), FS_OK);
    EXPECT_EQ(std::string(path), "C:\\" + greek + "\\" + inside) << "a name DOS cannot take is its own alias";
    std::snprintf(path, sizeof(path), "C:\\sub\\%s", directory.c_str());
    ASSERT_EQ(ifs_long_names(&t, &entry, path, sizeof(path)), FS_OK);
    EXPECT_EQ(std::string(path), "C:\\sub\\" + directory);
    EXPECT_EQ(ifs_long_names(&t, &entry, path, 8), FS_OK) << "nothing to write";
    std::snprintf(path, sizeof(path), "C:\\%s", directory.c_str());
    EXPECT_EQ(ifs_long_names(&t, &entry, path, 8), FS_NAME_INVALID);
}

TEST_F(Ext4Ifs, ReadsDirtyVolumesAsTheyWereLast)
{
    for(const char *name : {"dirty.img", "dirty-csum.img", "dirty-1k.img"})
    {
        SCOPED_TRACE(name);

        if(image_path(name).empty()) GTEST_SKIP() << "test images were not built (mke2fs is missing)";

        ASSERT_TRUE(mount(name));
        EXPECT_EQ(read("C:\\JOURNAL.TXT"), "after! after! ");
        EXPECT_EQ(read("C:\\revoked.txt"), "keep");
        EXPECT_EQ(read("C:\\torn.txt"), "intact");
        ifs_release(hvpb);
        hvpb = 0;
    }
}

TEST_F(Ext4Ifs, ReadsInlineData)
{
    MOUNT("inline.img");

    EXPECT_EQ(read("C:\\short.txt"), "inline!\n");
    EXPECT_EQ(read("C:\\LONGER.TXT").size(), 100u);
    EXPECT_EQ(read("C:\\blocks.txt").size(), 3000u);
    EXPECT_EQ(read("C:\\inlink"), "inline!\n");
    EXPECT_EQ(names("C:\\tiny\\*"), (std::vector<std::string>{".", "..", "a", "x1", "x2", "x3", "x4", "x5"}));
    EXPECT_EQ(read("C:\\TINY\\X3"), "inline!\n");
}

TEST_F(Ext4Ifs, GivesNamesDosCannotTakeAndCaseTwinsAliasesOfTheirOwn)
{
    MOUNT("names.img");

    std::vector<Found>           root = list("C:\\*");
    std::map<std::string, Found> shown;
    std::set<std::string>        aliases;

    for(const Found &f : root)
    {
        shown[f.name] = f;
        EXPECT_FALSE(f.short_name.empty()) << f.name;
        EXPECT_TRUE(aliases.insert(f.short_name).second) << "alias " << f.short_name << " twice";

        // No name DOS cannot take.
        EXPECT_EQ(f.name.find_first_of(":\\*?\"<>|\xff"), std::string::npos) << f.name;
        EXPECT_NE(f.name.back(), '.');
    }

    // README is an 8.3 name in upper case already: its own alias. readme and ReadMe get theirs.
    ASSERT_TRUE(shown.count("README"));
    ASSERT_TRUE(shown.count("readme"));
    ASSERT_TRUE(shown.count("ReadMe"));
    EXPECT_EQ(shown["README"].short_name, "README");
    EXPECT_NE(shown["readme"].short_name, "README");
    EXPECT_NE(shown["ReadMe"].short_name, "README");

    // Each is found by its name as written, the first in the directory's order by another case, each by its alias.
    EXPECT_EQ(read("C:\\README"), "upper\n");
    EXPECT_EQ(read("C:\\readme"), "lower\n");
    EXPECT_EQ(read("C:\\ReadMe"), "mixed\n");
    EXPECT_NE(read("C:\\rEADME"), "<none>");
    EXPECT_EQ(read("C:\\" + shown["readme"].short_name), "lower\n");
    EXPECT_EQ(read("C:\\" + shown["ReadMe"].short_name), "mixed\n");

    // The long names whose aliases would be the same.
    EXPECT_NE(shown["Long File Name One.txt"].short_name, shown["Long File Name Two.txt"].short_name);
    EXPECT_EQ(read("C:\\" + shown["Long File Name Two.txt"].short_name), "two\n");

    // Names DOS cannot take are shown by their aliases, and read by them.
    size_t by_alias = 0;

    for(const Found &f : root)
        if(f.name == f.short_name && f.name != "README" && f.name != "SUB" && f.name != "FIFO")
        {
            std::string data = read("C:\\" + f.name);

            EXPECT_TRUE(data == "colon\n" || data == "bad\n" || data == "dot\n") << f.name << ": " << data;
            by_alias++;
        }

    EXPECT_EQ(by_alias, 3u);

    // Hidden, read-only and system files; a link to a directory; one to nothing, not shown.
    EXPECT_EQ(shown[".profile"].attributes, FS_ATTR_ARCHIVE | FS_ATTR_HIDDEN);
    EXPECT_EQ(shown["readonly.txt"].attributes, FS_ATTR_ARCHIVE | FS_ATTR_READ_ONLY);
    EXPECT_EQ(shown["fifo"].attributes, FS_ATTR_SYSTEM);
    EXPECT_EQ(shown["fifo"].size, 0u);
    EXPECT_EQ(shown["dirlink"].attributes, FS_ATTR_DIRECTORY);
    EXPECT_FALSE(shown.count("dangling"));
    EXPECT_EQ(read("C:\\DIRLINK\\INNER.TXT"), "inner\n");

    ifs_file file;

    EXPECT_NE(open("C:\\fifo", file), FS_OK);

    // A search without the hidden and system attributes leaves them out.
    std::vector<std::string> plain = names("C:\\*");

    std::vector<Found>    normal = list("C:\\*", FS_ATTR_DIRECTORY);
    std::set<std::string> seen;

    for(const Found &f : normal) seen.insert(f.name);

    EXPECT_FALSE(seen.count(".profile"));
    EXPECT_FALSE(seen.count("fifo"));
    EXPECT_TRUE(seen.count("README"));
    EXPECT_FALSE(plain.empty());
}

TEST_F(Ext4Ifs, ResumesSearchesFromTheirPositions)
{
    MOUNT("ext4.img");

    ifs_target  t;
    ifs_search  search;
    fs_entry    entry;
    uint64_t    position, tenth = 0;
    std::string after;

    target(t, "C:\\many\\*");
    ASSERT_EQ(ifs_find_first(&t, FS_ATTR_DIRECTORY, &search, &entry, &position), FS_OK);

    for(int i = 1; i < 10; i++) ASSERT_EQ(ifs_find_next(&search, &entry, &position), FS_OK);

    tenth = position;
    ASSERT_EQ(ifs_find_next(&search, &entry, &position), FS_OK);
    after = entry.name;
    ifs_find_close(&search);

    target(t, "C:\\many\\*");
    ASSERT_EQ(ifs_find_resume(&t, FS_ATTR_DIRECTORY, tenth, "", &search, &entry, &position), FS_OK);
    EXPECT_EQ(std::string(entry.name), after);
    ifs_find_close(&search);
}