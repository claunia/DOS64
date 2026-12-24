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
 * @file dbcs_tests.cpp
 * @brief Unit tests of an FSD's short names in a double-byte code page, with the kernel's pairs (D392).
 *
 * lib/nls is built here as in an FSD, with NLS_DBCS_SYSTEM, and drivers/fs/dbcs.c asks FSH_QSYSINFO's QSI_DBCS for the
 * pairs of code page 932, which the test's FSH_QSYSINFO gives from the build's DBCS.SYS as the kernel gives those it
 * read. Nothing is registered with nls_dbcs_register(), so the pairs the adapter uses can only be the kernel's.
 */

#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iterator>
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
}

namespace
{
bool                  give_pairs;  // Whether the kernel has read DBCS.SYS.
int                   asked;       // QSI_DBCS's calls.
std::vector<uint16_t> dbcs_file;
nls_dbcs              cp932;
}  // namespace

extern "C"
{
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
        unsigned short codepage = 932;

        if(index == QSI_CODEPAGE && cbData >= sizeof(codepage))
        {
            std::memcpy(pData, &codepage, sizeof(codepage));
            return 0;
        }

        if(index != QSI_DBCS || cbData < sizeof(QSI_DBCS_INFO)) return ERROR_INVALID_PARAMETER;

        QSI_DBCS_INFO info;

        asked++;
        std::memcpy(&info, pData, sizeof(info));

        if(!give_pairs || (info.usCodePage != 0 && info.usCodePage != 932)) return ERROR_NOT_SUPPORTED;

        info = QSI_DBCS_INFO{932,
                             cp932.lead_first,
                             cp932.lead_last,
                             cp932.trail_first,
                             cp932.trail_last,
                             cp932.to_unicode,
                             cp932.from_unicode,
                             cp932.from_count};
        std::memcpy(pData, &info, sizeof(info));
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

class DoubleByte : public ::testing::Test
{
protected:
    static inline ifs_fsd fat;
    Image                 image;
    unsigned short        hvpb = 0;

    static void SetUpTestSuite()
    {
        std::ifstream        in(DOS64_DBCS_SYS, std::ios::binary);
        std::vector<uint8_t> bytes(std::istreambuf_iterator<char>(in), {});

        dbcs_file.resize((bytes.size() + 1) / 2);
        std::memcpy(dbcs_file.data(), bytes.data(), bytes.size());
        ASSERT_TRUE(nls_dbcs_find(dbcs_file.data(), bytes.size(), 932, &cp932));

        std::strcpy(fat.name, "FAT");
        fat.attribute  = FSA_LVL7 | FSA_LARGEFILE | FSA_VERSION(DOS64_IFS_VERSION);
        fat.mount      = fat_mount;
        fat.close      = fsd_close;
        fat.findclose  = fsd_findclose;
        fat.findfirst  = fsd_findfirst;
        fat.findnext   = fsd_findnext;
        fat.opencreate = fsd_opencreate;
        fat.read       = fsd_read;
        fat.write      = fsd_write;
        ifs_register(&fat, "");
    }

    void mount()
    {
        ASSERT_EQ(ifs_mount(&image, image.sector_size, image.bytes.size() / image.sector_size, 0, 2, image.bytes.data(),
                            &hvpb),
                  FS_OK);
    }

    void release()
    {
        if(hvpb) ifs_release(hvpb);

        hvpb = 0;
    }

    void TearDown() override { release(); }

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

    /** The long and short names of the root's files. */
    std::set<std::string> names()
    {
        std::set<std::string> found;
        ifs_target            t;
        ifs_search            search;
        fs_entry              entry;
        uint64_t              position;

        target(t, "C:\\*");

        for(fs_status s = ifs_find_first(&t, 0, &search, &entry, &position); s == FS_OK;
            s           = ifs_find_next(&search, &entry, &position))
        {
            found.insert(entry.name);
            found.insert(entry.short_name);
        }

        ifs_find_close(&search);
        return found;
    }

    fs_status create(const char *name, const char *text)
    {
        ifs_target     t;
        ifs_file       file;
        unsigned short action = 0;
        size_t         done   = 0;

        target(t, name);

        fs_status status = ifs_open(&t, DOS64_OPEN_READ_WRITE, OPEN_ACTION_FAIL_IF_EXISTS | OPEN_ACTION_CREATE_IF_NEW,
                                    0, &file, &action);

        if(status != FS_OK) return status;

        status = ifs_write(&file, text, std::strlen(text), &done);
        ifs_close(&file, FS_CL_FORSYS);
        return status;
    }

    std::string read(const char *name)
    {
        ifs_target t;
        ifs_file   file;
        char       buffer[64];
        size_t     done = 0;

        target(t, name);

        if(ifs_open(&t, DOS64_OPEN_READ, OPEN_ACTION_OPEN_IF_EXISTS | OPEN_ACTION_FAIL_IF_NEW, 0, &file, nullptr) !=
           FS_OK)
            return "<none>";

        EXPECT_EQ(ifs_read(&file, buffer, sizeof(buffer), &done), FS_OK);
        ifs_close(&file, FS_CL_FORSYS);
        return std::string(buffer, done);
    }

    /** Where the image has a directory entry's 8.3 name, or std::string::npos. */
    size_t entry_of(const char name[11]) const
    {
        std::string bytes(image.bytes.begin(), image.bytes.end());

        return bytes.find(std::string(name, 11));
    }
};
}  // namespace

TEST_F(DoubleByte, ShortNamesTakeTheKernelsPairs)
{
    std::string path = image_path("fat16.img");

    if(path.empty()) GTEST_SKIP() << "test images were not built";

    ASSERT_TRUE(image.load(path));

    // A short name of two pairs of code page 932, 日本.TXT, made by writing its bytes over a file's 8.3 name.
    mount();
    ASSERT_EQ(create("C:\\AB.TXT", "kanji"), FS_OK);
    release();

    size_t at = entry_of("AB      TXT");

    ASSERT_NE(at, std::string::npos);
    std::memcpy(&image.bytes[at], "\x93\xFA\x96\x7B", 4);

    // Before the kernel has read DBCS.SYS its pairs are the replacement character, and asked for again later.
    give_pairs = false;
    asked      = 0;
    mount();

    std::set<std::string> before = names();

    EXPECT_FALSE(before.count("日本.TXT"));
    EXPECT_TRUE(before.count("\xEF\xBF\xBD\xEF\xBF\xBD.TXT"));
    EXPECT_GT(asked, 0);
    release();

    // With the kernel's pairs the name reads, and finds the file.
    give_pairs = true;
    mount();

    std::set<std::string> after = names();

    EXPECT_TRUE(after.count("日本.TXT"));
    EXPECT_EQ(read("C:\\日本.TXT"), "kanji");
    EXPECT_EQ(read("C:\\日本.txt"), "kanji");

    // A new short name of pairs is written in the code page's bytes, 漢字 as 8A BF 8E 9A.
    ASSERT_EQ(create("C:\\漢字.TXT", "more"), FS_OK);
    EXPECT_NE(entry_of("\x8A\xBF\x8E\x9A    TXT"), std::string::npos);
    EXPECT_EQ(read("C:\\漢字.TXT"), "more");

    // The pairs are asked once, then kept.
    int times = asked;

    names();
    EXPECT_EQ(asked, times);
}