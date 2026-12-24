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
 * @file mini_tests.cpp
 * @brief Unit tests of the mini drivers' build: the adapter and lib/fs's drivers without their writing code (D392).
 *
 * drivers/fs's adapter is built with FSD_MINI and lib/fs's FAT, exFAT and ISO 9660 drivers with FS_READ_ONLY_BUILD, as
 * FAT.MFS, EXFAT.MFS and CDFS.MFS are, and read the filesystem tests' images.
 */

#include <cstdlib>
#include <cstring>
#include <set>
#include <string>

#include <gtest/gtest.h>

#include "image.h"

extern "C"
{
#include <fs/names.h>
#include <nls/codepage.h>

#include "fs/ifs.h"
#include "fsd.h"

    // The helpers DOS64.SYS exports, as the test gives them: the image is only read.

    int FSH_DOVOLIO(unsigned short operation, unsigned short, unsigned short hVPB, void *pData, unsigned long *pcSec,
                    unsigned long long iSec)
    {
        ifs_vpb *v     = ifs_vpb_get(hVPB);
        auto    *image = v ? static_cast<Image *>(v->fsi.vpi_hDEV) : nullptr;

        if(!image || (operation & DVIO_OPWRITE)) return ERROR_WRITE_PROTECT;

        if(Image::read(image, iSec, (uint32_t)*pcSec, pData)) return 0;

        *pcSec = 0;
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
}

namespace
{
template <const fs_driver *driver>
int mount(unsigned short flag, vpfsi *fsi, vpfsd *fsd, unsigned short h, char *boot)
{
    // As the mini drivers' FS_MOUNT: nothing is written while DOS64 starts.
    if(flag == MOUNT_MOUNT) fsi->vpi_flags |= VPI_READONLY;

    return fsd_mount(driver, flag, fsi, fsd, h, boot);
}

ifs_fsd fat, exfat, cdfs;

void mini(ifs_fsd &fsd, const char *name, __typeof__(FS_MOUNT) *entry)
{
    fsd = ifs_fsd{};
    std::strcpy(fsd.name, name);
    fsd.attribute  = FSA_LVL7 | FSA_LARGEFILE | FSA_VERSION(DOS64_IFS_VERSION);
    fsd.mount      = entry;
    fsd.opencreate = fsd_opencreate;
    fsd.read       = fsd_read;
    fsd.close      = fsd_close;
    fsd.fileinfo   = fsd_fileinfo;
}

class Mini : public ::testing::TestWithParam<const char *>
{
protected:
    Image          image;
    unsigned short hvpb = 0;

    static void SetUpTestSuite()
    {
        mini(fat, "FAT", mount<&fs_fat_driver>);
        mini(exfat, "EXFAT", mount<&fs_exfat_driver>);
        mini(cdfs, "CDFS", mount<&fs_iso9660_driver>);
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
};
}  // namespace

INSTANTIATE_TEST_SUITE_P(Images, Mini,
                         ::testing::Values("fat12.img", "fat16.img", "fat32.img", "exfat.img", "plain.iso",
                                           "joliet.iso"));

TEST(MiniDrivers, HaveNoWritingEntries)
{
    for(const fs_driver *d : {&fs_fat_driver, &fs_exfat_driver, &fs_iso9660_driver})
    {
        EXPECT_EQ(d->file_write, nullptr) << d->name;
        EXPECT_EQ(d->file_truncate, nullptr) << d->name;
        EXPECT_EQ(d->create, nullptr) << d->name;
        EXPECT_EQ(d->remove, nullptr) << d->name;
        EXPECT_EQ(d->rename, nullptr) << d->name;
        EXPECT_EQ(d->set_attributes, nullptr) << d->name;
        EXPECT_EQ(d->set_times, nullptr) << d->name;
        EXPECT_EQ(d->set_label, nullptr) << d->name;
        EXPECT_EQ(d->set_serial, nullptr) << d->name;
        EXPECT_EQ(d->flush, nullptr) << d->name;
        EXPECT_EQ(d->set_drdos_password, nullptr) << d->name;
    }
}

TEST_P(Mini, ReadsFilesWithoutWriting)
{
    ifs_target t;
    ifs_file   file;
    char       buffer[64];
    size_t     done = 0;

    const char *names[] = {"C:\\README.TXT", "C:\\readme.txt", "C:\\BIG.BIN"};

    for(const char *name : names)
    {
        target(t, name);
        ASSERT_EQ(
            ifs_open(&t, DOS64_OPEN_READ, OPEN_ACTION_OPEN_IF_EXISTS | OPEN_ACTION_FAIL_IF_NEW, 0, &file, nullptr),
            FS_OK)
            << name;
        EXPECT_EQ(ifs_read(&file, buffer, sizeof(buffer), &done), FS_OK);
        ifs_close(&file, FS_CL_FORSYS);
    }

    target(t, "C:\\README.TXT");
    ASSERT_EQ(ifs_open(&t, DOS64_OPEN_READ, OPEN_ACTION_OPEN_IF_EXISTS | OPEN_ACTION_FAIL_IF_NEW, 0, &file, nullptr),
              FS_OK);
    ASSERT_EQ(ifs_read(&file, buffer, sizeof(buffer), &done), FS_OK);
    EXPECT_EQ(std::string(buffer, done), "Hello from DOS64\r\n");
    ifs_close(&file, FS_CL_FORSYS);

    // Nothing is created, written or truncated.
    target(t, "C:\\NEW.TXT");
    EXPECT_NE(
        ifs_open(&t, DOS64_OPEN_READ_WRITE, OPEN_ACTION_FAIL_IF_EXISTS | OPEN_ACTION_CREATE_IF_NEW, 0, &file, nullptr),
        FS_OK);
    target(t, "C:\\README.TXT");
    EXPECT_NE(ifs_open(&t, DOS64_OPEN_WRITE, OPEN_ACTION_OPEN_IF_EXISTS, 0, &file, nullptr), FS_OK);
}