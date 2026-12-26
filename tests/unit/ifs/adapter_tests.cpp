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
 * @file adapter_tests.cpp
 * @brief Unit tests of drivers/fs's adapter from FS_* to lib/fs, on the filesystem tests' images (D392).
 *
 * The images are mounted through the router as the kernel mounts its volumes, the FSD made of the adapter as the
 * kernel's built-in ones are, and the FSH_* helpers the adapter calls are the test's: FSH_DOVOLIO reads and writes the
 * image in memory.
 */

#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <set>
#include <string>
#include <vector>

#include <gtest/gtest.h>

#include "image.h"

extern "C"
{
#include <fs/names.h>
#include <nls/codepage.h>

#include "fs/ifs.h"
#include "fsd.h"

    // The helpers DOS64.SYS exports, as the test gives them.

    int FSH_DOVOLIO(unsigned short operation, unsigned short, unsigned short hVPB, void *pData, unsigned long *pcSec,
                    unsigned long long iSec)
    {
        ifs_vpb *v     = ifs_vpb_get(hVPB);
        auto    *image = v ? static_cast<Image *>(v->fsi.vpi_hDEV) : nullptr;

        if(!image) return ERROR_INVALID_PARAMETER;

        bool done = (operation & DVIO_OPWRITE) ? Image::write(image, iSec, (uint32_t)*pcSec, pData)
                                               : Image::read(image, iSec, (uint32_t)*pcSec, pData);

        if(done) return 0;

        *pcSec = 0;
        ifs_note_io_failure();
        return ERROR_SEEK;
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
        unsigned short codepage = 437;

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
}

namespace
{
int fat_mount(unsigned short flag, vpfsi *fsi, vpfsd *fsd, unsigned short h, char *boot)
{ return fsd_mount(&fs_fat_driver, flag, fsi, fsd, h, boot); }

int exfat_mount(unsigned short flag, vpfsi *fsi, vpfsd *fsd, unsigned short h, char *boot)
{ return fsd_mount(&fs_exfat_driver, flag, fsi, fsd, h, boot); }

int cdfs_mount(unsigned short flag, vpfsi *fsi, vpfsd *fsd, unsigned short h, char *boot)
{ return fsd_mount(&fs_iso9660_driver, flag, fsi, fsd, h, boot); }

ifs_fsd fat, exfat, cdfs;

void adapter(ifs_fsd &fsd, const char *name, __typeof__(FS_MOUNT) *mount)
{
    fsd = ifs_fsd{};
    std::strcpy(fsd.name, name);
    fsd.attribute     = FSA_LVL7 | FSA_LARGEFILE | FSA_VERSION(DOS64_IFS_VERSION);
    fsd.mount         = mount;
    fsd.chdir         = fsd_chdir;
    fsd.close         = fsd_close;
    fsd.commit        = fsd_commit;
    fsd.delete_file   = fsd_delete;
    fsd.fileattribute = fsd_fileattribute;
    fsd.fileinfo      = fsd_fileinfo;
    fsd.findclose     = fsd_findclose;
    fsd.findfirst     = fsd_findfirst;
    fsd.findfromname  = fsd_findfromname;
    fsd.findnext      = fsd_findnext;
    fsd.flushbuf      = fsd_flushbuf;
    fsd.fsctl         = fsd_fsctl;
    fsd.fsinfo        = fsd_fsinfo;
    fsd.ioctl         = fsd_ioctl;
    fsd.mkdir         = fsd_mkdir;
    fsd.move          = fsd_move;
    fsd.newsizel      = fsd_newsizel;
    fsd.opencreate    = fsd_opencreate;
    fsd.pathinfo      = fsd_pathinfo;
    fsd.read          = fsd_read;
    fsd.rmdir         = fsd_rmdir;
    fsd.write         = fsd_write;
}

class Adapter : public ::testing::TestWithParam<const char *>
{
protected:
    Image          image;
    unsigned short hvpb = 0;

    static void SetUpTestSuite()
    {
        adapter(fat, "FAT", fat_mount);
        adapter(exfat, "EXFAT", exfat_mount);
        adapter(cdfs, "CDFS", cdfs_mount);
        ifs_register(&fat, "");
        ifs_register(&exfat, "");
        ifs_register(&cdfs, "");
    }

    void SetUp() override
    {
        std::string path = image_path(GetParam());

        if(path.empty()) GTEST_SKIP() << "test images were not built";

        ASSERT_TRUE(image.load(path));

        if(std::string(GetParam()).find(".iso") != std::string::npos) image.sector_size = 2048;

        ASSERT_EQ(ifs_mount(&image, image.sector_size, image.bytes.size() / image.sector_size, 0, 2, image.bytes.data(),
                            &hvpb),
                  FS_OK);
    }

    void TearDown() override
    {
        if(hvpb) ifs_release(hvpb);
    }

    bool cd() const { return std::string(GetParam()).find(".iso") != std::string::npos; }

    void target(ifs_target &t, const char *name) const
    {
        std::memset(&t, 0, sizeof(t));
        t.drive          = 2;
        t.hvpb           = hvpb;
        t.cur_end        = 0xFFFF;
        t.cdfsi.cdi_hVPB = hvpb;
        t.cdfsi.cdi_end  = 2;
        std::strcpy(t.cdfsi.cdi_curdir, "C:\\");
        std::snprintf(t.name, sizeof(t.name), "%s", name);
    }

    /**
     * A UNC name on the volume as a share for UNC names, whose name ends at @p share: cdi_end there and the share's
     * root as the current directory, as the kernel gives them.
     */
    void unc_target(ifs_target &t, const char *name, const char *share) const
    {
        target(t, name);
        t.cdfsi.cdi_end = (unsigned short)std::strlen(share);
        std::snprintf(t.cdfsi.cdi_curdir, sizeof(t.cdfsi.cdi_curdir), "%s\\", share);
    }

    /** The names of a directory, as a search for "*" gives them. */
    std::vector<std::string> list(const char *pattern, unsigned short attributes = FS_ATTR_DIRECTORY)
    {
        std::vector<std::string> names;
        ifs_target               t;
        ifs_search               search;
        fs_entry                 entry;
        uint64_t                 position;

        target(t, pattern);

        for(fs_status s = ifs_find_first(&t, attributes, &search, &entry, &position); s == FS_OK;
            s           = ifs_find_next(&search, &entry, &position))
            names.push_back(entry.name);

        ifs_find_close(&search);
        return names;
    }

    std::string read(const char *name)
    {
        ifs_target t;
        ifs_file   file;
        char       buffer[4096];
        size_t     done = 0;

        target(t, name);

        if(ifs_open(&t, DOS64_OPEN_READ, OPEN_ACTION_OPEN_IF_EXISTS | OPEN_ACTION_FAIL_IF_NEW, 0, &file, nullptr) !=
           FS_OK)
            return "<none>";

        EXPECT_EQ(ifs_read(&file, buffer, sizeof(buffer), &done), FS_OK);
        ifs_close(&file, FS_CL_FORSYS);
        return std::string(buffer, done);
    }
};
}  // namespace

INSTANTIATE_TEST_SUITE_P(Images, Adapter,
                         ::testing::Values("fat12.img", "fat16.img", "fat32.img", "exfat.img", "plain.iso",
                                           "joliet.iso"));

TEST_P(Adapter, TheirDriversTakeTheirVolumes)
{
    const ifs_fsd *fsd      = ifs_fsd_of(hvpb);
    std::string    name     = GetParam();
    const ifs_fsd *expected = name.find(".iso") != std::string::npos ? &cdfs : name == "exfat.img" ? &exfat : &fat;

    EXPECT_EQ(fsd, expected);
    EXPECT_NE(ifs_vpb_get(hvpb)->fsi.vpi_vid, 0u);

    fs_volume_info info;

    ASSERT_EQ(ifs_volume_info(hvpb, &info), FS_OK);
    EXPECT_STREQ(ifs_vpb_get(hvpb)->fsi.vpi_text, info.label);
}

TEST_P(Adapter, OpensAndReadsFilesByEitherName)
{
    EXPECT_EQ(read("C:\\README.TXT"), "Hello from DOS64\r\n");
    EXPECT_EQ(read("C:\\readme.txt"), "Hello from DOS64\r\n");

    if(GetParam() != std::string("plain.iso"))
        EXPECT_EQ(read("C:\\DIR1\\Nested Directory\\deep.txt"), "Deep inside.\r\n");

    EXPECT_EQ(read("C:\\NONE.TXT"), "<none>");

    // An entry's information, and the same file's id by its alias.
    ifs_target t;
    fs_entry   by_name, by_alias;

    target(t, "C:\\BIG.BIN");
    ASSERT_EQ(ifs_info(&t, &by_name), FS_OK);
    EXPECT_EQ(by_name.size, 300000u);

    if(by_name.short_name[0] && std::string(GetParam()) != "plain.iso")
    {
        target(t, "C:\\DIR1");
        ASSERT_EQ(ifs_info(&t, &by_alias), FS_OK);
        EXPECT_TRUE(by_alias.attributes & FS_ATTR_DIRECTORY);
    }

    // A directory missing on the way is a name not found, as lib/fs walks it; creating there is a path not found.
    target(t, "C:\\NODIR\\X");
    EXPECT_EQ(ifs_info(&t, &by_alias), FS_NOT_FOUND);
}

TEST_P(Adapter, ReadsLargeFilesWhole)
{
    ifs_target           t;
    ifs_file             file;
    std::vector<uint8_t> data(300000);
    size_t               done = 0;

    target(t, "C:\\BIG.BIN");
    ASSERT_EQ(ifs_open(&t, DOS64_OPEN_READ, OPEN_ACTION_OPEN_IF_EXISTS | OPEN_ACTION_FAIL_IF_NEW, 0, &file, nullptr),
              FS_OK);
    ASSERT_EQ(ifs_read(&file, data.data(), data.size(), &done), FS_OK);
    EXPECT_EQ(done, data.size());

    for(size_t i = 0; i < data.size(); i += 4099) ASSERT_EQ(data[i], (i * 7) % 251) << i;

    EXPECT_EQ(ifs_vpb_get(hvpb)->users, 1u);
    ifs_close(&file, FS_CL_FORSYS);
    EXPECT_EQ(ifs_vpb_get(hvpb)->users, 0u);
}

TEST_P(Adapter, SearchesGiveDotsInEveryDirectoryButTheRoot)
{
    std::vector<std::string> root = list("C:\\*");
    std::set<std::string>    names(root.begin(), root.end());

    EXPECT_FALSE(names.count("."));
    EXPECT_TRUE(names.count("README.TXT"));
    EXPECT_TRUE(names.count("DIR1"));

    // Directories only when asked for.
    std::vector<std::string> files = list("C:\\*", 0);

    EXPECT_EQ(std::set<std::string>(files.begin(), files.end()).count("DIR1"), 0u);

    std::vector<std::string> many = list("C:\\MANY\\*");

    ASSERT_GE(many.size(), 152u);
    EXPECT_EQ(many[0], ".");
    EXPECT_EQ(many[1], "..");
    EXPECT_EQ(std::count(many.begin(), many.end(), "."), 1);

    // A pattern matches long names and aliases alike.
    std::vector<std::string> matched = list("C:\\MANY\\*12?.txt", 0);
    std::set<std::string>    found(matched.begin(), matched.end());

    // ISO 9660's level 1 keeps only its own 8.3 names.
    for(int i = 120; i < 130 && std::string(GetParam()) != "plain.iso"; i++)
        EXPECT_TRUE(found.count("file number " + std::to_string(i) + ".txt")) << i;
}

TEST_P(Adapter, SearchesGoOnFromAPosition)
{
    ifs_target  t;
    ifs_search  search;
    fs_entry    entry;
    uint64_t    position = 0, third = 0;
    std::string after_third;

    target(t, "C:\\MANY\\*");
    ASSERT_EQ(ifs_find_first(&t, FS_ATTR_DIRECTORY, &search, &entry, &position), FS_OK);
    ASSERT_EQ(ifs_find_next(&search, &entry, &position), FS_OK);
    ASSERT_EQ(ifs_find_next(&search, &entry, &third), FS_OK);
    std::string third_name = entry.name;
    ASSERT_EQ(ifs_find_next(&search, &entry, &position), FS_OK);
    after_third = entry.name;
    ifs_find_close(&search);

    ASSERT_EQ(ifs_find_resume(&t, FS_ATTR_DIRECTORY, third, third_name.c_str(), &search, &entry, &position), FS_OK);
    EXPECT_EQ(entry.name, after_third);
    ifs_find_close(&search);
}

TEST_P(Adapter, ChangesDirectoriesAndNamesPathsAsTheDiskDoes)
{
    ifs_target t;
    char       named[FS_PATH_MAX];

    target(t, "C:\\dir1");
    EXPECT_EQ(ifs_chdir(&t), FS_OK);
    ASSERT_EQ(ifs_named(&t, named, sizeof(named)), FS_OK);
    EXPECT_STREQ(named, "C:\\DIR1");

    target(t, "C:\\README.TXT");
    EXPECT_EQ(ifs_chdir(&t), FS_NOT_DIRECTORY);
    target(t, "C:\\NONE");
    EXPECT_EQ(ifs_chdir(&t), FS_NOT_DIRECTORY);
}

TEST_P(Adapter, WritesTheLongNamesOfTheNamesAPathGivesByTheirAliases)
{
    if(GetParam() == std::string("plain.iso")) GTEST_SKIP() << "no long names";

    // The alias of "Nested Directory", as a search gives it.
    ifs_target  t;
    fs_entry    entry;
    ifs_search  search;
    uint64_t    position;
    std::string alias;

    target(t, "C:\\DIR1\\Nested Directory");
    ASSERT_EQ(ifs_find_first(&t, FS_ATTR_DIRECTORY, &search, &entry, &position), FS_OK);
    alias = entry.short_name;
    ifs_find_close(&search);
    ASSERT_FALSE(alias.empty());
    ASSERT_NE(alias, "Nested Directory");

    // Each name given by its alias becomes its entry's long name; long names, 8.3 names and names not there stay.
    char path[FS_PATH_MAX];

    std::snprintf(path, sizeof(path), "C:\\DIR1\\%s\\deep.txt", alias.c_str());
    ASSERT_EQ(ifs_long_names(&t, &entry, path, sizeof(path)), FS_OK);
    EXPECT_STREQ(path, "C:\\DIR1\\Nested Directory\\deep.txt");
    std::snprintf(path, sizeof(path), "C:\\DIR1\\%s", alias.c_str());
    ASSERT_EQ(ifs_long_names(&t, &entry, path, sizeof(path)), FS_OK);
    EXPECT_STREQ(path, "C:\\DIR1\\Nested Directory");
    std::snprintf(path, sizeof(path), "C:\\README.TXT");
    ASSERT_EQ(ifs_long_names(&t, &entry, path, sizeof(path)), FS_OK);
    EXPECT_STREQ(path, "C:\\README.TXT");
    std::snprintf(path, sizeof(path), "C:\\NOWHERE\\%s", alias.c_str());
    ASSERT_EQ(ifs_long_names(&t, &entry, path, sizeof(path)), FS_OK);
    EXPECT_EQ(std::string(path), "C:\\NOWHERE\\" + alias);
    std::snprintf(path, sizeof(path), "C:\\");
    ASSERT_EQ(ifs_long_names(&t, &entry, path, sizeof(path)), FS_OK);
    EXPECT_STREQ(path, "C:\\");

    // Without room for the long name the path is left whole.
    std::snprintf(path, sizeof(path), "C:\\DIR1\\%s", alias.c_str());
    EXPECT_EQ(ifs_long_names(&t, &entry, path, std::strlen(path) + 2), FS_NAME_INVALID);

    // A UNC name's names start where its share ends, which may hold several.
    unc_target(t, "\\\\SERVER\\srv\\nfs", "\\\\SERVER\\srv\\nfs");
    std::snprintf(path, sizeof(path), "\\\\SERVER\\srv\\nfs\\DIR1\\%s", alias.c_str());
    ASSERT_EQ(ifs_long_names(&t, &entry, path, sizeof(path)), FS_OK);
    EXPECT_STREQ(path, "\\\\SERVER\\srv\\nfs\\DIR1\\Nested Directory");
}

TEST_P(Adapter, WritesWhereTheVolumeCanBeWritten)
{
    ifs_target     t, other;
    ifs_file       file;
    unsigned short action = 0;
    size_t         done   = 0;

    target(t, "C:\\NEW FILE.TXT");

    fs_status made =
        ifs_open(&t, DOS64_OPEN_READ_WRITE, OPEN_ACTION_FAIL_IF_EXISTS | OPEN_ACTION_CREATE_IF_NEW, 0, &file, &action);

    if(cd())
    {
        EXPECT_EQ(made, FS_READ_ONLY);
        target(t, "C:\\DIR2");
        EXPECT_EQ(ifs_mkdir(&t), FS_READ_ONLY);
        return;
    }

    ASSERT_EQ(made, FS_OK);
    EXPECT_EQ(action, FILE_CREATED);
    ASSERT_EQ(ifs_write(&file, "written", 7, &done), FS_OK);
    EXPECT_EQ(file.fsi.sfi_sizel, 7);

    // Times the program set stay after the close stamped the file.
    fs_time set = {2001, 2, 3, 4, 5, 6, 0};

    ASSERT_EQ(ifs_set_file_times(&file, nullptr, &set, nullptr), FS_OK);
    ifs_close(&file, FS_CL_FORSYS);
    EXPECT_EQ(read("C:\\new file.txt"), "written");

    fs_entry entry;

    ASSERT_EQ(ifs_info(&t, &entry), FS_OK);
    EXPECT_EQ(entry.modified.year, 2001);
    EXPECT_EQ(entry.modified.minute, 5);

    // Opened anew, emptied.
    ASSERT_EQ(
        ifs_open(&t, DOS64_OPEN_READ_WRITE, OPEN_ACTION_REPLACE_IF_EXISTS | OPEN_ACTION_FAIL_IF_NEW, 0, &file, &action),
        FS_OK);
    EXPECT_EQ(action, FILE_TRUNCATED);
    EXPECT_EQ(file.fsi.sfi_sizel, 0);
    ifs_close(&file, FS_CL_FORSYS);

    // Directories, moves, attributes and deletes.
    target(t, "C:\\DIR2");
    ASSERT_EQ(ifs_mkdir(&t), FS_OK);
    EXPECT_EQ(ifs_mkdir(&t), FS_EXISTS);
    target(t, "C:\\NEW FILE.TXT");
    target(other, "C:\\DIR2\\moved.txt");
    ASSERT_EQ(ifs_move(&t, &other), FS_OK);
    EXPECT_EQ(read("C:\\DIR2\\MOVED.TXT"), "");
    ASSERT_EQ(ifs_set_attributes(&other, FS_ATTR_READ_ONLY), FS_OK);
    ASSERT_EQ(ifs_info(&other, &entry), FS_OK);
    EXPECT_TRUE(entry.attributes & FS_ATTR_READ_ONLY);
    EXPECT_EQ(
        ifs_open(&other, DOS64_OPEN_WRITE, OPEN_ACTION_OPEN_IF_EXISTS | OPEN_ACTION_FAIL_IF_NEW, 0, &file, nullptr),
        FS_LOCKED);
    ASSERT_EQ(ifs_set_attributes(&other, 0), FS_OK);
    target(t, "C:\\DIR2");
    EXPECT_EQ(ifs_rmdir(&t), FS_NOT_EMPTY);
    ASSERT_EQ(ifs_delete(&other), FS_OK);
    EXPECT_EQ(ifs_rmdir(&t), FS_OK);
    EXPECT_EQ(ifs_info(&t, &entry), FS_NOT_FOUND);

    // The label goes through FS_FSINFO.
    fs_volume_info info;

    ASSERT_EQ(ifs_set_label(hvpb, "RELABELED"), FS_OK);
    ASSERT_EQ(ifs_volume_info(hvpb, &info), FS_OK);
    EXPECT_STREQ(info.label, "RELABELED");
}

TEST_P(Adapter, ACommitOrTheCloseOfAnotherHandleWritesTheEntryOfAnOpenFile)
{
    if(cd()) GTEST_SKIP() << "nothing is written to a CD";

    ifs_target t;
    ifs_file   file;
    size_t     done = 0;
    fs_entry   entry;

    target(t, "C:\\GROWING.TXT");
    ASSERT_EQ(
        ifs_open(&t, DOS64_OPEN_READ_WRITE, OPEN_ACTION_FAIL_IF_EXISTS | OPEN_ACTION_CREATE_IF_NEW, 0, &file, nullptr),
        FS_OK);
    ASSERT_EQ(ifs_write(&file, "first part", 10, &done), FS_OK);

    // Written but not committed: another open finds the file empty, as created.
    EXPECT_EQ(read("C:\\GROWING.TXT"), "");

    // FS_COMMIT writes its entry, with the time the program set over the commit's.
    fs_time set = {2001, 2, 3, 4, 5, 6, 0};

    ASSERT_EQ(ifs_set_file_times(&file, nullptr, &set, nullptr), FS_OK);
    ASSERT_EQ(ifs_commit(&file), FS_OK);
    EXPECT_EQ(read("C:\\GROWING.TXT"), "first part");
    ASSERT_EQ(ifs_info(&t, &entry), FS_OK);
    EXPECT_EQ(entry.size, 10u);
    EXPECT_EQ(entry.modified.year, 2001);
    EXPECT_TRUE(entry.attributes & FS_ATTR_ARCHIVE);

    // The close of a handle that is not the file's last, as of a duplicated handle, commits it too.
    ASSERT_EQ(ifs_write(&file, ", second", 8, &done), FS_OK);
    EXPECT_EQ(read("C:\\GROWING.TXT"), "first part");
    ASSERT_EQ(ifs_close(&file, FS_CL_ORDINARY), FS_OK);
    EXPECT_EQ(read("C:\\GROWING.TXT"), "first part, second");

    // The file is still open, and its last close ends it.
    ASSERT_EQ(ifs_write(&file, ".", 1, &done), FS_OK);
    ASSERT_EQ(ifs_close(&file, FS_CL_FORSYS), FS_OK);
    EXPECT_EQ(read("C:\\GROWING.TXT"), "first part, second.");
}

TEST_P(Adapter, ANameTheCodePageCannotSpellKeepsItsNameAndHasAnAliasThatOpensIt)
{
    const std::string alpha = "\xce\x91\xce\xbb\xcf\x86\xce\xb1.txt";  // Αλφα.txt
    ifs_target        t;
    ifs_file          file;
    size_t            done = 0;

    if(cd()) GTEST_SKIP() << "read-only";

    target(t, ("C:\\" + alpha).c_str());
    ASSERT_EQ(
        ifs_open(&t, DOS64_OPEN_READ_WRITE, OPEN_ACTION_FAIL_IF_EXISTS | OPEN_ACTION_CREATE_IF_NEW, 0, &file, nullptr),
        FS_OK);
    ASSERT_EQ(ifs_write(&file, "alpha", 5, &done), FS_OK);
    ifs_close(&file, FS_CL_FORSYS);

    // DOS64's own calls get the name as it is; a listing in code page 437, which lacks Greek, shows the alias (D392).
    ifs_search search;
    fs_entry   entry;
    uint64_t   position;
    bool       found = false;

    target(t, "C:\\*");

    for(fs_status s = ifs_find_first(&t, 0, &search, &entry, &position); s == FS_OK && !found;
        s           = ifs_find_next(&search, &entry, &position))
        found = entry.name == alpha;

    ifs_find_close(&search);
    ASSERT_TRUE(found);
    ASSERT_NE(entry.short_name[0], '\0');
    EXPECT_EQ(std::strchr(entry.short_name, '?'), nullptr);
    EXPECT_FALSE(nls_codepage_spells_utf8(nls_codepage_find(437), nullptr, alpha.data(), alpha.size()));
    EXPECT_TRUE(
        nls_codepage_spells_utf8(nls_codepage_find(437), nullptr, entry.short_name, std::strlen(entry.short_name)));
    EXPECT_EQ(read(("C:\\" + std::string(entry.short_name)).c_str()), "alpha");
    EXPECT_EQ(read(("C:\\" + alpha).c_str()), "alpha");
}

TEST_P(Adapter, TellsWhetherTheVolumeKeepsDrDosPasswords)
{
    ifs_target           t;
    FSCTL_DRDOS_PASSWORD password = {0, 0};

    target(t, "C:\\");

    fs_status status = ifs_fsctl_path(&t, FSCTL_FUNC_DRDOS_PASSWORD, &password, sizeof(password), nullptr, 0, nullptr);
    bool      drdos  = std::string(GetParam()) == "fat12.img" || std::string(GetParam()) == "fat16.img";

    EXPECT_EQ(status == FS_OK, drdos) << fs_status_text(status);
}

TEST_P(Adapter, WalksAUncNameFromWhereItsShareEnds)
{
    if(GetParam() == std::string("plain.iso")) GTEST_SKIP() << "no long names";

    ifs_target t;
    fs_entry   entry;
    char       named[FS_PATH_MAX];

    // A share whose name holds several, as an NFS export's path.
    unc_target(t, "\\\\SERVER\\srv\\nfs\\DIR1\\Nested Directory\\deep.txt", "\\\\SERVER\\srv\\nfs");
    ASSERT_EQ(ifs_info(&t, &entry), FS_OK);
    EXPECT_EQ(entry.size, 14u);
    unc_target(t, "\\\\SERVER\\srv\\nfs\\dir1\\nested directory\\DEEP.TXT", "\\\\SERVER\\srv\\nfs");
    ASSERT_EQ(ifs_named(&t, named, sizeof(named)), FS_OK);
    EXPECT_STREQ(named, "\\\\SERVER\\srv\\nfs\\DIR1\\Nested Directory\\deep.txt");

    // The share's root itself.
    unc_target(t, "\\\\SERVER\\srv\\nfs\\*", "\\\\SERVER\\srv\\nfs");

    ifs_search search;
    uint64_t   position;

    EXPECT_EQ(ifs_find_first(&t, FS_ATTR_DIRECTORY, &search, &entry, &position), FS_OK);
    ifs_find_close(&search);

    // A share of one name, as SMB's, and a cdfsi that does not name the share: the first name after the server.
    unc_target(t, "\\\\SERVER\\share\\README.TXT", "\\\\SERVER\\share");
    EXPECT_EQ(ifs_info(&t, &entry), FS_OK);
    unc_target(t, "\\\\SERVER\\share\\README.TXT", "\\\\OTHER\\share\\README.TXT");
    EXPECT_EQ(ifs_info(&t, &entry), FS_OK);
}