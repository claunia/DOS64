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
 * @file router_tests.cpp
 * @brief Unit tests of the IFS manager's router with a fake file system driver (D392).
 *
 * The fake FSD keeps a directory of files in memory, takes volumes whose first sector starts with its letter, and
 * records how it was called: the router's poll, its error codes, its splitting of transfers, its searches started
 * again from a position, and its VPBs' users.
 */

#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <map>
#include <string>
#include <vector>

#include <gtest/gtest.h>

extern "C"
{
#include "fs/ifs.h"
}

namespace
{
struct FakeFile
{
    std::string          name;
    std::vector<uint8_t> data;
    unsigned long long   id;
};

struct Fake
{
    char                  letter;  ///< The first byte of the volumes it takes.
    std::vector<FakeFile> files;
    std::vector<int>      mounts;  ///< The flags of FS_MOUNT, in order.
    int                   reads = 0, largest_read = 0, closes[3] = {0, 0, 0}, ctl = 0, exits = 0;
    unsigned long long    resumed_at = 0;
};

Fake fakes[2];

Fake *fake_of(unsigned short hvpb)
{
    const ifs_fsd *fsd = ifs_fsd_of(hvpb);

    return fsd && fsd->name[0] == 'A' ? &fakes[0] : &fakes[1];
}

const FakeFile *find(Fake *f, const char *name)
{
    const char *last = std::strrchr(name, '\\');

    for(auto &file : f->files)
        if(last && !strcasecmp(file.name.c_str(), last + 1)) return &file;

    return nullptr;
}

template <int N>
int fake_mount(unsigned short flag, vpfsi *fsi, vpfsd *, unsigned short, char *boot)
{
    fakes[N].mounts.push_back(flag);

    if(flag != MOUNT_MOUNT) return 0;

    // A refusal with a DOS error of its own, which is no error of the program's.
    if(boot && boot[0] == 'W') return ERROR_WRITE_FAULT;

    if(!boot || boot[0] != fakes[N].letter) return ERROR_VOLUME_NOT_MOUNTED;

    fsi->vpi_vid = (unsigned long)(unsigned char)boot[1];
    std::snprintf(fsi->vpi_text, sizeof(fsi->vpi_text), "VOL%c", boot[1]);
    return 0;
}

void status_of(const FakeFile &file, FILESTATUS_DOS64 *fs)
{
    std::memset(fs, 0, sizeof(*fs));
    fs->cbFile      = file.data.size();
    fs->ullFileId   = file.id;
    fs->attrFile    = FS_ATTR_ARCHIVE;
    fs->ftLastWrite = {2026, 12, 24, 10, 0, 0, 50};
    std::snprintf(fs->szShortName, sizeof(fs->szShortName), "%.8s", file.name.c_str());
}

int fake_pathinfo(unsigned short flag, cdfsi *cdi, cdfsd *, char *name, unsigned short, unsigned short level,
                  char *data, unsigned short size)
{
    // A device that fails under the FSD: whatever it returns is the device's error.
    if(std::strstr(name, "IOFAIL"))
    {
        ifs_note_io_failure();
        return ERROR_FILE_NOT_FOUND;
    }

    if(std::strstr(name, "OWN")) return 0xEF01;

    // "C:\\ERROR<n>" fails with the error n.
    if(const char *error = std::strstr(name, "ERROR")) return std::atoi(error + 5);

    const FakeFile *file = find(fake_of(cdi->cdi_hVPB), name);

    if(!file) return std::strchr(name + 3, '\\') ? ERROR_PATH_NOT_FOUND : ERROR_FILE_NOT_FOUND;

    if(level == FIL_CASEPRESERVED)
    {
        std::snprintf(data, size, "%c:\\%s", name[0], file->name.c_str());
        return 0;
    }

    if(level != FIL_DOS64 || flag != PI_RETRIEVE) return ERROR_NOT_SUPPORTED;

    if(size < sizeof(FILESTATUS_DOS64)) return ERROR_BUFFER_OVERFLOW;

    status_of(*file, (FILESTATUS_DOS64 *)data);
    return 0;
}

struct Open
{ const FakeFile *file; };

int fake_opencreate(cdfsi *cdi, cdfsd *, char *name, unsigned short, sffsi *fsi, sffsd *fsd, unsigned long,
                    unsigned short, unsigned short *action, unsigned short, char *, unsigned short *)
{
    const FakeFile *file = find(fake_of(cdi->cdi_hVPB), name);

    if(!file) return ERROR_FILE_NOT_FOUND;

    std::memcpy(fsd->sfd_work, &file, sizeof(file));
    fsi->sfi_sizel  = (long long)file->data.size();
    fsi->sfi_fileid = file->id;
    *action         = FILE_EXISTED;
    return 0;
}

int fake_read(sffsi *fsi, sffsd *fsd, char *data, unsigned long *length, unsigned short)
{
    const FakeFile *file;
    Fake           *f = fake_of(fsi->sfi_hVPB);

    std::memcpy(&file, fsd->sfd_work, sizeof(file));
    f->reads++;

    if((int)*length > f->largest_read) f->largest_read = (int)*length;

    unsigned long left = fsi->sfi_positionl >= (long long)file->data.size()
                             ? 0
                             : (unsigned long)(file->data.size() - (size_t)fsi->sfi_positionl);
    unsigned long done = std::min<unsigned long>(*length, left);

    std::memcpy(data, file->data.data() + fsi->sfi_positionl, done);
    fsi->sfi_positionl += (long long)done;
    *length = done;
    return 0;
}

/** Whether an open file is LOST.TXT, whose server lost what was written to it. */
bool lost(sffsd *fsd)
{
    const FakeFile *file;

    std::memcpy(&file, fsd->sfd_work, sizeof(file));
    return file->name == "LOST.TXT";
}

int fake_close(unsigned short type, unsigned short, sffsi *fsi, sffsd *fsd)
{
    fake_of(fsi->sfi_hVPB)->closes[type]++;
    return type == FS_CL_FORSYS && lost(fsd) ? ERROR_WRITE_FAULT : 0;
}

int fake_commit(unsigned short, unsigned short, sffsi *, sffsd *fsd) { return lost(fsd) ? ERROR_WRITE_FAULT : 0; }

/** A search: its directory's next file, in fsd_work. */
int fake_findsome(Fake *f, fsfsd *fsd, char *data, unsigned short size, unsigned short *count, unsigned short flags)
{
    size_t next;

    std::memcpy(&next, fsd->fsd_work, sizeof(next));

    if(next >= f->files.size())
    {
        *count = 0;
        return ERROR_NO_MORE_FILES;
    }

    const FakeFile &file   = f->files[next];
    size_t          needed = FINDBUF_DOS64_SIZE(file.name.size()) + ((flags & FF_GETPOS) ? 8 : 0);

    if(needed > size) return ERROR_BUFFER_OVERFLOW;

    unsigned long long position = next + 100;

    if(flags & FF_GETPOS)
    {
        std::memcpy(data, &position, 8);
        data += 8;
    }

    auto *record = (FINDBUF_DOS64 *)data;

    status_of(file, &record->fs);
    record->cbName = (unsigned short)file.name.size();
    std::strcpy(record->szName, file.name.c_str());

    next++;
    std::memcpy(fsd->fsd_work, &next, sizeof(next));
    *count = 1;
    return 0;
}

int fake_findfirst(cdfsi *cdi, cdfsd *, char *, unsigned short, unsigned short, fsfsi *, fsfsd *fsd, char *data,
                   unsigned short size, unsigned short *count, unsigned short level, unsigned short flags)
{
    size_t start = 0;

    if(level != FIL_DOS64) return ERROR_NOT_SUPPORTED;

    std::memcpy(fsd->fsd_work, &start, sizeof(start));
    return fake_findsome(fake_of(cdi->cdi_hVPB), fsd, data, size, count, flags);
}

int fake_findnext(fsfsi *fsi, fsfsd *fsd, char *data, unsigned short size, unsigned short *count, unsigned short,
                  unsigned short flags)
{ return fake_findsome(fake_of(fsi->fsi_hVPB), fsd, data, size, count, flags); }

int fake_findfromname(fsfsi *fsi, fsfsd *fsd, char *data, unsigned short size, unsigned short *count, unsigned short,
                      unsigned long long position, char *, unsigned short flags)
{
    size_t next = (size_t)(position - 100 + 1);

    fake_of(fsi->fsi_hVPB)->resumed_at = position;
    std::memcpy(fsd->fsd_work, &next, sizeof(next));
    return fake_findsome(fake_of(fsi->fsi_hVPB), fsd, data, size, count, flags);
}

int fake_findclose(fsfsi *, fsfsd *) { return 0; }

int fake_fsctl(union argdat *arg, unsigned short type, unsigned short func, char *, unsigned long, unsigned long *,
               char *, unsigned long, unsigned long *)
{
    if(type == FSCTL_ARG_NULL && func == FSCTL_FUNC_CODEPAGE) fakes[arg->fsdname.pName[0] == 'A' ? 0 : 1].ctl++;

    return 0;
}

template <int N>
void fake_exit(unsigned short, unsigned long long, unsigned short)
{ fakes[N].exits++; }

ifs_fsd first_fsd, second_fsd;

void fill(ifs_fsd &fsd, const char *name)
{
    std::memset(&fsd, 0, sizeof(fsd));
    std::strcpy(fsd.name, name);
    fsd.attribute    = FSA_LARGEFILE | FSA_LVL7 | FSA_VERSION(DOS64_IFS_VERSION);
    fsd.pathinfo     = fake_pathinfo;
    fsd.opencreate   = fake_opencreate;
    fsd.read         = fake_read;
    fsd.close        = fake_close;
    fsd.commit       = fake_commit;
    fsd.findfirst    = fake_findfirst;
    fsd.findnext     = fake_findnext;
    fsd.findfromname = fake_findfromname;
    fsd.findclose    = fake_findclose;
    fsd.fsctl        = fake_fsctl;
}

class Router : public ::testing::Test
{
protected:
    static void SetUpTestSuite()
    {
        fill(first_fsd, "ALPHA");
        fill(second_fsd, "BETA");
        first_fsd.mount  = fake_mount<0>;
        second_fsd.mount = fake_mount<1>;
        first_fsd.exit   = fake_exit<0>;
        second_fsd.exit  = fake_exit<1>;
        ifs_register(&first_fsd, "");
        ifs_register(&second_fsd, "");
    }

    void SetUp() override
    {
        fakes[0]       = Fake{'A', {}, {}};
        fakes[1]       = Fake{'B', {}, {}};
        fakes[1].files = {
            {        "README.TXT", {'H', 'e', 'l', 'l', 'o', ',', ' ', 'I', 'F', 'S'}, 7},
            {"Long File Name.txt",                                              {'x'}, 8},
            {         "THIRD.BIN",                                                 {}, 9}
        };
    }

    void TearDown() override
    {
        for(unsigned short h = 1; h <= IFS_VPBS; h++)
            if(ifs_vpb_get(h)) ifs_release(h);
    }

    unsigned short mount(const char *boot, fs_status expected = FS_OK)
    {
        unsigned short hvpb        = 0;
        char           sector[512] = {};

        std::memcpy(sector, boot, std::strlen(boot));
        EXPECT_EQ(ifs_mount(nullptr, 512, 2048, 0, 2, sector, &hvpb), expected);
        return hvpb;
    }

    static void target(ifs_target &t, unsigned short hvpb, const char *name)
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

TEST_F(Router, PollsTheDriversInTheirOrderUntilOneTakesTheVolume)
{
    unsigned short hvpb = mount("B1");

    ASSERT_NE(hvpb, 0);
    EXPECT_EQ(ifs_fsd_of(hvpb), &second_fsd);
    EXPECT_EQ(fakes[0].mounts, std::vector<int>{MOUNT_MOUNT});
    EXPECT_EQ(fakes[1].mounts, std::vector<int>{MOUNT_MOUNT});
    EXPECT_EQ(std::string(ifs_vpb_get(hvpb)->fsi.vpi_text), "VOL1");
    EXPECT_EQ(ifs_vpb_get(hvpb)->fsi.vpi_bsize, 512u);
    EXPECT_EQ(ifs_vpb_get(hvpb)->fsi.vpi_drive, 2);

    // A volume none takes is no volume of DOS's, and leaves no VPB behind.
    mount("Z1", FS_NOT_FS);
    EXPECT_EQ(ifs_find_fsd("beta"), &second_fsd);
    EXPECT_EQ(ifs_next_fsd(nullptr), &first_fsd);
    EXPECT_EQ(ifs_next_fsd(&first_fsd), &second_fsd);
}

TEST_F(Router, TellsTheSameVolumeByItsNumberAndLabel)
{
    unsigned short a = mount("B1"), b = mount("B1"), c = mount("B2");

    EXPECT_TRUE(ifs_same_volume(a, b));
    EXPECT_FALSE(ifs_same_volume(a, c));

    // Its medium gone, a volume is told so, and let go once released.
    ifs_volume_removed(c);
    EXPECT_TRUE(ifs_vpb_get(c)->removed);
    ifs_release(c);
    EXPECT_EQ(ifs_vpb_get(c), nullptr);
    EXPECT_EQ(fakes[1].mounts.back(), MOUNT_RELEASE);
    EXPECT_EQ(fakes[1].mounts[fakes[1].mounts.size() - 2], MOUNT_VOL_REMOVED);
}

TEST_F(Router, TurnsTheDriversErrorsIntoStatuses)
{
    unsigned short hvpb = mount("B1");
    ifs_target     t;
    fs_entry       entry;

    target(t, hvpb, "C:\\README.TXT");
    ASSERT_EQ(ifs_info(&t, &entry), FS_OK);
    EXPECT_EQ(entry.size, 10u);
    EXPECT_EQ(entry.id, 7u);
    EXPECT_EQ(entry.position, 7u);
    EXPECT_EQ(entry.modified.year, 2026);
    EXPECT_EQ(entry.modified.hundredths, 50);
    EXPECT_STREQ(entry.short_name, "README.T");

    target(t, hvpb, "C:\\NONE.TXT");
    EXPECT_EQ(ifs_info(&t, &entry), FS_NOT_FOUND);
    target(t, hvpb, "C:\\NODIR\\NONE.TXT");
    EXPECT_EQ(ifs_info(&t, &entry), FS_NOT_DIRECTORY);

    // An error met after the device failed is the device's, whatever the driver said.
    target(t, hvpb, "C:\\IOFAIL");
    EXPECT_EQ(ifs_info(&t, &entry), FS_IO_ERROR);

    // The next call starts afresh; a driver's own code is a general failure.
    target(t, hvpb, "C:\\OWN");
    EXPECT_EQ(ifs_info(&t, &entry), FS_CORRUPT);
    EXPECT_EQ(ifs_status(ERROR_ACCESS_DENIED), FS_LOCKED);
    EXPECT_EQ(ifs_status(ERROR_DIR_NOT_EMPTY), FS_NOT_EMPTY);
    EXPECT_EQ(ifs_status(112), FS_NO_SPACE);
}

TEST_F(Router, PassesAnFsdsDosErrorsThrough)
{
    unsigned short hvpb = mount("B1");
    ifs_target     t;
    fs_entry       entry;

    // What lib/fs has no status for reaches the program as the FSD gave it, through ifs_error().
    const int passed[] = {ERROR_WRITE_FAULT,
                          ERROR_READ_FAULT,
                          ERROR_SEEK,
                          ERROR_NOT_SAME_DEVICE,
                          ERROR_CANNOT_MAKE,
                          ERROR_TOO_MANY_OPEN_FILES,
                          ERROR_INVALID_HANDLE,
                          ERROR_INVALID_ACCESS,
                          ERROR_INVALID_DATA,
                          ERROR_INVALID_DRIVE,
                          ERROR_CURRENT_DIRECTORY,
                          ERROR_SHARING_BUFFER_EXCEEDED,
                          ERROR_INVALID_PARAMETER,
                          ERROR_INVALID_ADDRESS,
                          DOS64_E_BAD_NETWORK_PATH,
                          DOS64_E_NETWORK_ACCESS_DENIED,
                          DOS64_E_BAD_NETWORK_NAME,
                          DOS64_E_TIMED_OUT};

    for(int error : passed)
    {
        char name[32];

        std::snprintf(name, sizeof(name), "C:\\ERROR%d", error);
        target(t, hvpb, name);
        EXPECT_EQ(ifs_info(&t, &entry), FS_IO_ERROR) << error;
        EXPECT_EQ(ifs_error(), error);
        EXPECT_EQ(ifs_error(), 0) << "told once";
    }

    // OS/2's ERROR_BUFFER_OVERFLOW is DOS64's buffer too small.
    target(t, hvpb, "C:\\ERROR111");
    EXPECT_EQ(ifs_info(&t, &entry), FS_IO_ERROR);
    EXPECT_EQ(ifs_error(), DOS64_E_BUFFER_TOO_SMALL);

    // Those lib/fs has a status for keep it; a general failure stays one, as do the kernel's and the FSD's own codes.
    const struct
    {
        int       error;
        fs_status status;
    } kept[] = {
        {  ERROR_ACCESS_DENIED,         FS_LOCKED},
        {  ERROR_WRITE_PROTECT,      FS_READ_ONLY},
        {      ERROR_NOT_READY,      FS_NOT_READY},
        { ERROR_LOCK_VIOLATION, FS_LOCK_VIOLATION},
        {    ERROR_GEN_FAILURE,        FS_CORRUPT},
        {    ERROR_CANNOT_COPY,    FS_UNSUPPORTED},
        {ERROR_UNCERTAIN_MEDIA,        FS_CORRUPT},
        {               0xEF02,        FS_CORRUPT},
    };

    for(const auto &k : kept)
    {
        char name[32];

        std::snprintf(name, sizeof(name), "C:\\ERROR%d", k.error);
        target(t, hvpb, name);
        EXPECT_EQ(ifs_info(&t, &entry), k.status) << k.error;
        EXPECT_EQ(ifs_error(), 0) << k.error;
    }

    // A device's failure under the FSD is the device's error, not one the FSD kept before.
    target(t, hvpb, "C:\\ERROR29");
    EXPECT_EQ(ifs_info(&t, &entry), FS_IO_ERROR);
    target(t, hvpb, "C:\\IOFAIL");
    EXPECT_EQ(ifs_info(&t, &entry), FS_IO_ERROR);
    EXPECT_EQ(ifs_error(), 0);

    // A system call starts without one.
    target(t, hvpb, "C:\\ERROR17");
    EXPECT_EQ(ifs_info(&t, &entry), FS_IO_ERROR);
    ifs_error_forget();
    EXPECT_EQ(ifs_error(), 0);
}

TEST_F(Router, TakesAnFsdsDosErrorFromItsMountAsARefusal)
{
    mount("W1", FS_NOT_FS);
    EXPECT_EQ(ifs_error(), 0);
    EXPECT_EQ(fakes[0].mounts, (std::vector<int>{MOUNT_MOUNT}));
}

TEST_F(Router, GivesTheNamesAsTheDiskHasThem)
{
    unsigned short hvpb = mount("B1");
    ifs_target     t;
    char           named[FS_PATH_MAX];

    target(t, hvpb, "C:\\long file name.TXT");
    ASSERT_EQ(ifs_named(&t, named, sizeof(named)), FS_OK);
    EXPECT_STREQ(named, "C:\\Long File Name.txt");

    // A driver that does not keep the case gives the name as it was written, once it is found.
    second_fsd.attribute &= ~FSA_LVL7;
    EXPECT_EQ(ifs_named(&t, named, sizeof(named)), FS_OK);
    EXPECT_STREQ(named, "C:\\long file name.TXT");
    second_fsd.attribute |= FSA_LVL7;
}

TEST_F(Router, OpensReadsAndClosesCountingTheVolumesUsers)
{
    unsigned short hvpb = mount("B1");
    ifs_target     t;
    ifs_file       file;
    char           buffer[32] = {};
    size_t         done;

    target(t, hvpb, "C:\\README.TXT");
    ASSERT_EQ(ifs_open(&t, DOS64_OPEN_READ, OPEN_ACTION_OPEN_IF_EXISTS | OPEN_ACTION_FAIL_IF_NEW, 0, &file, nullptr),
              FS_OK);
    EXPECT_EQ(ifs_vpb_get(hvpb)->users, 1u);
    EXPECT_EQ(file.fsi.sfi_fileid, 7u);
    EXPECT_EQ(file.fsi.sfi_sizel, 10);

    // Fewer bytes than asked are the end of the file, where the driver is not asked again.
    ASSERT_EQ(ifs_read(&file, buffer, sizeof(buffer), &done), FS_OK);
    EXPECT_EQ(done, 10u);
    EXPECT_STREQ(buffer, "Hello, IFS");
    EXPECT_EQ(file.fsi.sfi_positionl, 10);
    EXPECT_EQ(fakes[1].reads, 1);
    EXPECT_EQ(ifs_read(&file, buffer, sizeof(buffer), &done), FS_OK);
    EXPECT_EQ(done, 0u);

    ifs_close(&file, FS_CL_ORDINARY);
    EXPECT_EQ(ifs_vpb_get(hvpb)->users, 1u);
    ifs_close(&file, FS_CL_FORSYS);
    EXPECT_EQ(ifs_vpb_get(hvpb)->users, 0u);
    EXPECT_EQ(fakes[1].closes[FS_CL_ORDINARY], 1);
    EXPECT_EQ(fakes[1].closes[FS_CL_FORSYS], 1);

    // The kernel checks a local driver's sharing modes and locks itself.
    EXPECT_FALSE(ifs_remote_shares(&file));
    EXPECT_FALSE(ifs_remote_locks(&file));
}

TEST_F(Router, TellsWhatTheFsdCouldNotWriteAsItCommitsAndCloses)
{
    unsigned short hvpb = mount("B1");
    ifs_target     t;
    ifs_file       file;

    fakes[1].files.push_back({"LOST.TXT", {}, 10});
    target(t, hvpb, "C:\\LOST.TXT");
    ASSERT_EQ(
        ifs_open(&t, DOS64_OPEN_READ_WRITE, OPEN_ACTION_OPEN_IF_EXISTS | OPEN_ACTION_FAIL_IF_NEW, 0, &file, nullptr),
        FS_OK);

    EXPECT_EQ(ifs_commit(&file), FS_IO_ERROR);
    EXPECT_EQ(ifs_error(), ERROR_WRITE_FAULT);
    EXPECT_EQ(ifs_close(&file, FS_CL_ORDINARY), FS_OK);

    // The file is closed all the same, its volume's user given back.
    EXPECT_EQ(ifs_close(&file, FS_CL_FORSYS), FS_IO_ERROR);
    EXPECT_EQ(ifs_error(), ERROR_WRITE_FAULT);
    EXPECT_EQ(ifs_vpb_get(hvpb)->users, 0u);
}

TEST_F(Router, SearchesAndStartsThemAgainFromWhereTheyWere)
{
    unsigned short hvpb = mount("B1");
    ifs_target     t;
    ifs_search     search;
    fs_entry       entry;
    uint64_t       position;

    target(t, hvpb, "C:\\*");
    ASSERT_EQ(ifs_find_first(&t, FS_ATTR_DIRECTORY, &search, &entry, &position), FS_OK);
    EXPECT_STREQ(entry.name, "README.TXT");
    EXPECT_EQ(position, 100u);
    EXPECT_EQ(ifs_vpb_get(hvpb)->users, 1u);
    ASSERT_EQ(ifs_find_next(&search, &entry, &position), FS_OK);
    EXPECT_STREQ(entry.name, "Long File Name.txt");
    ifs_find_close(&search);
    EXPECT_EQ(ifs_vpb_get(hvpb)->users, 0u);

    // Closed to make room, it goes on after its last entry.
    ASSERT_EQ(ifs_find_resume(&t, FS_ATTR_DIRECTORY, position, "Long File Name.txt", &search, &entry, &position),
              FS_OK);
    EXPECT_EQ(fakes[1].resumed_at, 101u);
    EXPECT_STREQ(entry.name, "THIRD.BIN");
    EXPECT_EQ(ifs_find_next(&search, &entry, &position), FS_END);
    ifs_find_close(&search);
    EXPECT_EQ(ifs_vpb_get(hvpb)->users, 0u);
}

TEST_F(Router, SendsWhatConcernsEveryDriverToEach)
{
    uint16_t codepage = 850;

    ifs_fsctl_all(FSCTL_FUNC_CODEPAGE, &codepage, sizeof(codepage));
    EXPECT_EQ(fakes[0].ctl, 1);
    EXPECT_EQ(fakes[1].ctl, 1);

    ifs_exit(42);
    EXPECT_EQ(fakes[0].exits, 1);
    EXPECT_EQ(fakes[1].exits, 1);
}

TEST_F(Router, RunsOutOfVolumesWithoutLosingTrack)
{
    std::vector<unsigned short> taken;

    for(int i = 0; i < IFS_VPBS; i++) taken.push_back(ifs_vpb_new(&second_fsd, 3));

    EXPECT_EQ(ifs_vpb_new(&second_fsd, 3), 0);
    mount("B1", FS_NO_MEMORY);
    ifs_release(taken[5]);
    EXPECT_EQ(ifs_vpb_new(&second_fsd, 3), taken[5]);
}

namespace
{
/** What a fake remote FSD was asked: its attachments and detachments, and the passes that asked it of names. */
struct Remote
{
    std::vector<std::string> attached, detached, verified;
    int                      refuse = 0;  ///< FS_ATTACH's error, or 0.
    std::string              fsctl_parameters;
};

Remote remotes[2];

/** The first knows the server KNOWN from what it holds; the second answers for any server, asking the network. */
template <int N>
int remote_verify(unsigned short flag, char *name)
{
    remotes[N].verified.push_back(std::to_string(flag) + " " + name);

    if(N == 0) return flag == VUN_PASS1 && !strncasecmp(name, "\\\\KNOWN", 7) ? 0 : ERROR_INVALID_NAME;

    return flag == VUN_PASS2 ? 0 : ERROR_INVALID_NAME;
}

template <int N>
int remote_attach(unsigned short flag, char *dev, vpfsd *, cdfsd *, void *data, unsigned short *length)
{
    if(flag == FSA_DETACH)
    {
        remotes[N].detached.push_back(dev);
        return 0;
    }

    if(flag == FSA_ATTACH_INFO)
    {
        if(*length < 4) return ERROR_BUFFER_OVERFLOW;

        std::memcpy(data, "INFO", 4);
        *length = 4;
        return 0;
    }

    if(remotes[N].refuse) return remotes[N].refuse;

    remotes[N].attached.push_back(std::string(dev) + "=" + std::string(static_cast<char *>(data), *length));
    return 0;
}

template <int N>
int remote_fsctl(union argdat *arg, unsigned short type, unsigned short func, char *parm, unsigned long parm_length,
                 unsigned long *, char *data, unsigned long data_length, unsigned long *data_io)
{
    if(type != FSCTL_ARG_NULL || func != FSCTL_FUNC_NET_SERVER_TIME) return ERROR_NOT_SUPPORTED;

    remotes[N].fsctl_parameters = std::string(arg->fsdname.pName) + ":" + std::string(parm, parm_length - 1);

    // It tells more than fits, as NET VIEW's shares do.
    std::memset(data, 'T', data_length);
    *data_io = data_length + 8;
    return 0;
}

ifs_fsd remote_fsds[2];

/**
 * An FSD whose shares' names hold several names, as NFS exports' paths: \\NFS\srv\nfs and \\NFS\srv\nfs\docs, the
 * longest taken; for \\NFS\BAD it ends the name inside the server's, for \\NFS\ODD it changes it.
 */
int cutting_verify(unsigned short flag, char *name)
{
    if(flag != VUN_PASS1) return ERROR_INVALID_NAME;

    for(const char *share : {"\\\\NFS\\srv\\nfs\\docs\\", "\\\\NFS\\srv\\nfs\\"})
        if(!std::strncmp(name, share, std::strlen(share)))
        {
            name[std::strlen(share) - 1] = '\0';
            return 0;
        }

    if(!std::strncmp(name, "\\\\NFS\\BAD", 9))
    {
        name[4] = '\0';
        return 0;
    }

    if(!std::strncmp(name, "\\\\NFS\\ODD", 9))
    {
        name[6]                     = 'X';
        name[std::strlen(name) - 1] = '\0';
        return 0;
    }

    return ERROR_INVALID_NAME;
}

class Remote_FSD : public ::testing::Test
{
protected:
    static void SetUpTestSuite()
    {
        for(int i = 0; i < 2; i++)
        {
            std::memset(&remote_fsds[i], 0, sizeof(remote_fsds[i]));
            std::strcpy(remote_fsds[i].name, i ? "NETB" : "NETA");
            remote_fsds[i].attribute = FSA_REMOTE | FSA_UNC | FSA_LOCK | FSA_LARGEFILE | FSA_VERSION(DOS64_IFS_VERSION);
        }

        remote_fsds[0].verifyuncname = remote_verify<0>;
        remote_fsds[1].verifyuncname = remote_verify<1>;
        remote_fsds[0].attach        = remote_attach<0>;
        remote_fsds[1].attach        = remote_attach<1>;
        remote_fsds[0].fsctl         = remote_fsctl<0>;
        remote_fsds[1].fsctl         = remote_fsctl<1>;
        ifs_register(&remote_fsds[0], "");
        ifs_register(&remote_fsds[1], "");
    }

    void SetUp() override
    {
        remotes[0] = Remote{};
        remotes[1] = Remote{};
    }

    void TearDown() override
    {
        for(unsigned short h = 1; h <= IFS_VPBS; h++)
            if(ifs_vpb_get(h)) ifs_release(h);
    }
};
}  // namespace

TEST_F(Remote_FSD, UncNamesTakeTheFirstPassFirst)
{
    EXPECT_EQ(ifs_unc_fsd("\\\\KNOWN\\SHARE"), &remote_fsds[0]);
    EXPECT_EQ(remotes[1].verified.size(), 0u);

    // Nobody knows OTHER from what it holds: the second pass asks the network.
    EXPECT_EQ(ifs_unc_fsd("\\\\OTHER\\SHARE"), &remote_fsds[1]);
    EXPECT_EQ(remotes[0].verified,
              (std::vector<std::string>{"0 \\\\KNOWN\\SHARE", "0 \\\\OTHER\\SHARE", "1 \\\\OTHER\\SHARE"}));
    EXPECT_EQ(remotes[1].verified, (std::vector<std::string>{"0 \\\\OTHER\\SHARE", "1 \\\\OTHER\\SHARE"}));
}

TEST_F(Remote_FSD, AttachedDrivesAreDetachedAsTheyAreReleased)
{
    unsigned short hvpb   = 0;
    char           data[] = "\\\\S\\P";

    ASSERT_EQ(ifs_attach(&remote_fsds[1], "X:", 23, data, 5, &hvpb), 0);
    ASSERT_NE(hvpb, 0);
    EXPECT_EQ(remotes[1].attached, (std::vector<std::string>{"X:=\\\\S\\P"}));
    EXPECT_STREQ(ifs_vpb_get(hvpb)->attached, "X:");
    EXPECT_EQ(ifs_vpb_get(hvpb)->fsi.vpi_drive, 23);

    char           info[8];
    unsigned short length = sizeof(info);

    EXPECT_EQ(ifs_attach_info(hvpb, info, &length), 0);
    EXPECT_EQ(std::string(info, length), "INFO");

    // No FS_MOUNT for a remote FSD's drive: MOUNT_VOL_REMOVED is not sent, and the release detaches it.
    ifs_volume_removed(hvpb);
    ifs_release(hvpb);
    EXPECT_EQ(remotes[1].detached, (std::vector<std::string>{"X:"}));
    EXPECT_EQ(ifs_vpb_get(hvpb), nullptr);
}

TEST_F(Remote_FSD, AShareWithoutALetterIsAttachedByItsName)
{
    unsigned short hvpb = 0;

    ASSERT_EQ(ifs_attach(&remote_fsds[0], "\\\\KNOWN\\SHARE", -1, nullptr, 0, &hvpb), 0);
    ifs_release(hvpb);
    EXPECT_EQ(remotes[0].detached, (std::vector<std::string>{"\\\\KNOWN\\SHARE"}));
}

TEST_F(Remote_FSD, ARefusedAttachmentLeavesNoVolume)
{
    unsigned short hvpb = 0;

    remotes[0].refuse = DOS64_E_BAD_NETWORK_NAME;
    EXPECT_EQ(ifs_attach(&remote_fsds[0], "Y:", 24, nullptr, 0, &hvpb), DOS64_E_BAD_NETWORK_NAME);
    EXPECT_EQ(hvpb, 0);

    // A local FSD is never attached.
    EXPECT_EQ(ifs_attach(&first_fsd, "Y:", 24, nullptr, 0, &hvpb), ERROR_NOT_SUPPORTED);

    for(unsigned short h = 1; h <= IFS_VPBS; h++) EXPECT_EQ(ifs_vpb_get(h), nullptr);

    EXPECT_TRUE(remotes[0].detached.empty());
}

TEST_F(Remote_FSD, FsctlByNameTellsWhatItsAnswerTakes)
{
    char          server[] = "SERVER";
    char          data[8];
    unsigned long length = 0;

    EXPECT_EQ(
        ifs_fsctl_fsd(&remote_fsds[1], FSCTL_FUNC_NET_SERVER_TIME, server, sizeof(server), data, sizeof(data), &length),
        0);
    EXPECT_EQ(remotes[1].fsctl_parameters, "NETB:SERVER");
    EXPECT_EQ(length, sizeof(data) + 8);
    EXPECT_EQ(ifs_fsctl_fsd(&remote_fsds[1], FSCTL_FUNC_NET_VIEW, server, sizeof(server), data, sizeof(data), &length),
              ERROR_NOT_SUPPORTED);
}

TEST_F(Remote_FSD, TheServersFsdTellsWhereAShareEnds)
{
    ifs_fsd cutting;

    std::memset(&cutting, 0, sizeof(cutting));
    cutting.verifyuncname = cutting_verify;

    // The longest share the name is on, which may be the whole name.
    EXPECT_EQ(ifs_unc_share(&cutting, "\\\\NFS\\srv\\nfs\\docs\\file.txt"), std::strlen("\\\\NFS\\srv\\nfs\\docs"));
    EXPECT_EQ(ifs_unc_share(&cutting, "\\\\NFS\\srv\\nfs\\docs"), std::strlen("\\\\NFS\\srv\\nfs\\docs"));
    EXPECT_EQ(ifs_unc_share(&cutting, "\\\\NFS\\srv\\nfs\\other\\file.txt"), std::strlen("\\\\NFS\\srv\\nfs"));

    // Refused, ended inside the server's name or changed: the first name after the server.
    EXPECT_EQ(ifs_unc_share(&cutting, "\\\\NFS\\srv\\file.txt"), std::strlen("\\\\NFS\\srv"));
    EXPECT_EQ(ifs_unc_share(&cutting, "\\\\NFS\\BAD\\x"), std::strlen("\\\\NFS\\BAD"));
    EXPECT_EQ(ifs_unc_share(&cutting, "\\\\NFS\\ODD\\x\\y"), std::strlen("\\\\NFS\\ODD"));

    // An FSD that leaves the name whole has shares of one name, as SMB's; it is given the name with a backslash after.
    EXPECT_EQ(ifs_unc_share(&remote_fsds[0], "\\\\KNOWN\\SHARE\\DIR\\FILE"), std::strlen("\\\\KNOWN\\SHARE"));
    EXPECT_EQ(remotes[0].verified, (std::vector<std::string>{"0 \\\\KNOWN\\SHARE\\DIR\\FILE\\"}));
    EXPECT_EQ(ifs_unc_share(&remote_fsds[0], "\\\\KNOWN\\SHARE"), std::strlen("\\\\KNOWN\\SHARE"));

    // No share named.
    EXPECT_EQ(ifs_unc_share(&cutting, "\\\\NFS"), 0u);
    EXPECT_EQ(ifs_unc_share(&cutting, "\\\\NFS\\"), 0u);
    EXPECT_EQ(ifs_unc_share(&cutting, "C:\\DIR"), 0u);
}