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
 * @file vmhgfsifs_tests.cpp
 * @brief Tests of VMHGFS.IFS (drivers/vmware/vmhgfs.c, hgfsfs.c) through the kernel's router, against a fake VMware
 * virtual machine.
 *
 * The FSD is made from its exports as the kernel makes a loaded one, and its drives attached through the router
 * (kernel/src/fs/ifs.c) as DOS64_SYS_FS_ATTACH attaches them; the dos64k_* functions are the test's, the backdoor's
 * port the fake's (fake_vmware.h), the local time UTC.
 */

#include <algorithm>
#include <cstdarg>
#include <cstdlib>
#include <cstring>
#include <map>
#include <string>
#include <vector>

#include <gtest/gtest.h>

#include "fake_vmware.h"

extern "C"
{
#include <fs/names.h>
#include <nls/codepage.h>

#include "fs/ifs.h"

    // VMHGFS.IFS's exports.
    extern char          FS_NAME[];
    extern unsigned long FS_ATTRIBUTE;
}

namespace
{
FakeVmware              *vm;
bool                     vmware = true;  ///< CPUID says VMware.
std::vector<std::string> logged;
unsigned long long       process  = 0x100000002ull;
unsigned short           codepage = 437;

void ForwardIn(void *, guestrpc_regs *r) { vm->Port()->in(vm->Port()->context, r); }

void ForwardOut(void *, guestrpc_regs *r) { vm->Port()->hb_out(vm->Port()->context, r); }

void ForwardHbIn(void *, guestrpc_regs *r) { vm->Port()->hb_in(vm->Port()->context, r); }
}  // namespace

extern "C"
{
    extern const guestrpc_port vmhgfs_test_port;
    const guestrpc_port        vmhgfs_test_port = {ForwardIn, ForwardOut, ForwardHbIn, nullptr};

    bool vmhgfs_test_in_vmware(void) { return vmware; }

    int FSH_DOVOLIO(unsigned short, unsigned short, unsigned short, void *, unsigned long *pcSec, unsigned long long)
    {
        *pcSec = 0;
        return ERROR_NOT_SUPPORTED;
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
        if(index == QSI_CODEPAGE && cbData >= sizeof(codepage))
        {
            std::memcpy(pData, &codepage, sizeof(codepage));
            return 0;
        }

        if(index == QSI_PROCID && cbData >= sizeof(QSI_PROCID_INFO))
        {
            QSI_PROCID_INFO info = {process};

            std::memcpy(pData, &info, sizeof(info));
            return 0;
        }

        return ERROR_INVALID_PARAMETER;
    }

    int FSH_WILDMATCH(char *pPat, char *pStr) { return fs_wildcard_match(pPat, pStr) ? 0 : ERROR_NO_META_MATCH; }

    void FSH_YIELD(void) {}

    void *dos64k_alloc(size_t bytes) { return bytes ? std::calloc(1, bytes) : nullptr; }

    void dos64k_free(void *block) { std::free(block); }

    bool dos64k_date_time(dos64_date_time *now)
    {
        *now = dos64_date_time{2026, 12, 24, 11, 22, 33};
        return true;
    }

    int64_t dos64k_local_time(int64_t utc) { return utc; }

    int64_t dos64k_utc_time(int64_t local) { return local; }

    uint64_t dos64k_ticks(void)
    {
        static uint64_t ticks;

        return ticks += 100;
    }

    void dos64k_log(const char *format, ...)
    {
        char    line[512];
        va_list args;

        va_start(args, format);
        std::vsnprintf(line, sizeof(line), format, args);
        va_end(args);
        logged.push_back(line);
    }

    void dos64k_print(const char *, ...) {}
}

namespace
{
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

ifs_fsd vmhgfs;

struct Found
{
    std::string name, short_name;
    uint8_t     attributes;
    uint64_t    size;
};

class VmhgfsIfs : public ::testing::Test
{
protected:
    FakeVmware     fake;
    unsigned short hvpb = 0;

    static void SetUpTestSuite()
    {
        const char *why = nullptr;

        ASSERT_EQ(ifs_fsd_from_exports(&vmhgfs, lookup, nullptr, &why), 0) << (why ? why : "");

        static dos64_driver_info info = {sizeof(info), DOS64_DRIVER_ABI, "C:\\DOS64\\VMHGFS.IFS", ""};
        static FakeVmware        probe;

        vm = &probe;

        // Outside VMware the driver does not load.
        vmware = false;
        ASSERT_EQ(vmhgfs.init((char *)"", &info, nullptr, 0), ERROR_NOT_SUPPORTED);
        vmware = true;
        ASSERT_EQ(vmhgfs.init((char *)"/X", &info, nullptr, 0), ERROR_INVALID_PARAMETER);
        ASSERT_EQ(vmhgfs.init((char *)"", &info, nullptr, 0), 0);
        ASSERT_TRUE(ifs_register(&vmhgfs, ""));
        vm = nullptr;
    }

    void SetUp() override
    {
        vm = &fake;
        logged.clear();

        fake.Dir("docs");
        fake.File("docs/Long file name.txt", "Hello from the host");
        fake.File("docs/empty.txt", "");
        fake.Dir("docs/Sub Dir");
        fake.File("docs/Sub Dir/inner.txt", "inner");
        fake.File("docs/Caf\xc3\xa9 cr\xc3\xa8me.txt", "cafe");
        fake.Dir("docs/Case");
        fake.File("docs/Case/Name.txt", "mixed");
        fake.File("docs/Case/NAME.TXT", "upper");
        fake.Dir("docs/Modes");
        fake.File("docs/Modes/read-only.txt", "ro").owner = 4;
        fake.File("docs/Modes/.hidden", "h", HGFS_ATTR_HIDDEN | HGFS_ATTR_HIDDEN_FORCED);
        fake.File("docs/Modes/windows.txt", "w", HGFS_ATTR_ARCHIVE | HGFS_ATTR_SYSTEM).unix_perms = false;
        fake.Dir("docs/Many");

        for(int i = 1; i <= 40; i++)
        {
            char name[48];

            std::snprintf(name, sizeof(name), "docs/Many/Entry number %03d.txt", i);
            fake.File(name, name);
        }

        std::string big(150000, '\0');

        for(size_t i = 0; i < big.size(); i++) big[i] = (char)(i * 7 % 251);

        fake.File("docs/big.bin", big);
        fake.Dir("photos");
        fake.File("photos/cat.jpg", "meow");
    }

    void TearDown() override
    {
        if(hvpb) ifs_release(hvpb);

        hvpb = 0;
        vm   = nullptr;
    }

    int attach(const char *name = ".host:/docs", const char *drive = "X:", unsigned short *out = nullptr)
    {
        dos64_net_use use;

        std::memset(&use, 0, sizeof(use));
        use.size = sizeof(use);
        std::snprintf(use.unc, sizeof(use.unc), "%s", name);

        unsigned short h     = 0;
        int            error = ifs_attach(&vmhgfs, drive, drive[1] == ':' ? drive[0] - 'A' : -1, &use, sizeof(use), &h);

        if(!error) (out ? *out : hvpb) = h;

        return error;
    }

    void target(ifs_target &t, const std::string &name, unsigned short h = 0) const
    {
        std::memset(&t, 0, sizeof(t));
        t.drive          = 23;
        t.hvpb           = h ? h : hvpb;
        t.cur_end        = 0xFFFF;
        t.cdfsi.cdi_hVPB = t.hvpb;
        t.cdfsi.cdi_end  = 2;
        std::strcpy(t.cdfsi.cdi_curdir, "X:\\");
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

        for(fs_status s = ifs_find_first(&t, attributes | FILE_NON83, &search, &entry, &position); s == FS_OK;
            s           = ifs_find_next(&search, &entry, &position))
            found.push_back(Found{entry.name, entry.short_name, entry.attributes, entry.size});

        ifs_find_close(&search);
        return found;
    }

    Found *in(std::vector<Found> &found, const std::string &name)
    {
        for(Found &f : found)
            if(f.name == name) return &f;

        return nullptr;
    }

    fs_status open(const std::string &name, ifs_file &file, uint32_t mode = DOS64_OPEN_READ,
                   unsigned short flag = OPEN_ACTION_OPEN_IF_EXISTS | OPEN_ACTION_FAIL_IF_NEW)
    {
        ifs_target t;

        target(t, name);
        return ifs_open(&t, mode, flag, 0, &file, nullptr);
    }

    std::string read(const std::string &name)
    {
        ifs_file    file;
        std::string data;

        if(open(name, file) != FS_OK) return "<none>";

        std::vector<char> buffer(70000);
        size_t            done = 0;

        while(ifs_read(&file, buffer.data(), buffer.size(), &done) == FS_OK && done) data.append(buffer.data(), done);

        ifs_close(&file, FS_CL_FORSYS);
        return data;
    }

    fs_status write(const std::string &name, const std::string &data)
    {
        ifs_file  file;
        fs_status s = open(name, file, DOS64_OPEN_WRITE, OPEN_ACTION_REPLACE_IF_EXISTS | OPEN_ACTION_CREATE_IF_NEW);

        if(s != FS_OK) return s;

        size_t done = 0;

        s = ifs_write(&file, data.data(), data.size(), &done);
        ifs_close(&file, FS_CL_FORSYS);
        return s;
    }

    fs_status info(const std::string &name, fs_entry &entry)
    {
        ifs_target t;

        target(t, name);
        return ifs_info(&t, &entry);
    }
};
}  // namespace

TEST_F(VmhgfsIfs, IsARemoteFsdWithoutLocksOrUncNames)
{
    EXPECT_STREQ(FS_NAME, "VMHGFS");
    EXPECT_EQ(FS_ATTRIBUTE & (FSA_REMOTE | FSA_UNC | FSA_LOCK | FSA_LARGEFILE),
              (unsigned long)(FSA_REMOTE | FSA_LARGEFILE));

    char name[] = "\\\\.host\\docs";

    EXPECT_NE(vmhgfs.verifyuncname(VUN_PASS1, name), 0);
    EXPECT_EQ(vmhgfs.mount(MOUNT_MOUNT, nullptr, nullptr, 0, nullptr), ERROR_NOT_SUPPORTED);
}

TEST_F(VmhgfsIfs, AttachesAShareInASessionAndLetsTheChannelGoWithTheLastDrive)
{
    ASSERT_EQ(attach(), 0);
    EXPECT_STREQ(ifs_vpb_get(hvpb)->attached, "X:");
    EXPECT_EQ(fake.opened_channels, 1);
    EXPECT_EQ(fake.sessions_made, 1);

    dos64_net_use_info use_info;
    unsigned short     length = sizeof(use_info);

    ASSERT_EQ(ifs_attach_info(hvpb, &use_info, &length), 0);
    EXPECT_STREQ(use_info.unc, ".host:/docs");
    EXPECT_EQ(use_info.connected, 1);
    EXPECT_EQ(use_info.dialect, 0x0400);

    fs_volume_info volume;

    ASSERT_EQ(ifs_volume_info(hvpb, &volume), FS_OK);
    EXPECT_STREQ(volume.type, "HGFS");
    EXPECT_STREQ(volume.label, "docs");
    EXPECT_EQ(volume.clusters, (100ull << 20) / 4096);
    EXPECT_EQ(volume.free_clusters, (40ull << 20) / 4096);

    // A second drive shares the channel; the channel goes with the last one.
    unsigned short second;

    ASSERT_EQ(attach(".host:/photos", "Y:", &second), 0);
    EXPECT_EQ(fake.opened_channels, 1);
    EXPECT_EQ(attach(".host:/photos", "Y:"), DOS64_E_ALREADY_ASSIGNED);
    ifs_release(second);
    EXPECT_EQ(fake.closed_channels, 0);
    ifs_release(hvpb);
    hvpb = 0;
    EXPECT_EQ(fake.sessions_destroyed, 1);
    EXPECT_EQ(fake.closed_channels, 1);
}

TEST_F(VmhgfsIfs, RefusesWhatItCannotAttach)
{
    EXPECT_EQ(attach(".host:/missing"), DOS64_E_BAD_NETWORK_NAME);
    EXPECT_EQ(attach(".host:docs"), DOS64_E_BAD_NETWORK_PATH);
    EXPECT_EQ(attach("nas:/docs"), DOS64_E_BAD_NETWORK_PATH);
    EXPECT_EQ(attach(".host:/docs/empty.txt"), DOS64_E_BAD_NETWORK_NAME);

    // The shared folders turned off in the machine's settings.
    fake.enabled = false;
    EXPECT_EQ(attach(), DOS64_E_BAD_NETWORK_PATH);
    EXPECT_EQ(fake.opened_channels, fake.closed_channels);
}

TEST_F(VmhgfsIfs, AttachesVmwareUrlsAsTheSameFolders)
{
    ASSERT_EQ(attach("vmware://docs/Sub Dir"), 0);
    EXPECT_EQ(read("X:\\inner.txt"), "inner");

    dos64_net_use_info use_info;
    unsigned short     length = sizeof(use_info);

    ASSERT_EQ(ifs_attach_info(hvpb, &use_info, &length), 0);
    EXPECT_STREQ(use_info.unc, "vmware://docs/Sub Dir");
    ifs_release(hvpb);
    hvpb = 0;

    ASSERT_EQ(attach("VMWARE://photos"), 0);
    EXPECT_EQ(read("X:\\cat.jpg"), "meow");
}

TEST_F(VmhgfsIfs, SpeaksVersion3sHeaderToHostsWithoutSessions)
{
    fake.sessions = false;
    ASSERT_EQ(attach(), 0);
    EXPECT_EQ(read("X:\\Long file name.txt"), "Hello from the host");

    dos64_net_use_info use_info;
    unsigned short     length = sizeof(use_info);

    ASSERT_EQ(ifs_attach_info(hvpb, &use_info, &length), 0);
    EXPECT_EQ(use_info.dialect, 0x0300);
}

TEST_F(VmhgfsIfs, AttachesADirectoryBelowAShareAndTheHostsRoot)
{
    ASSERT_EQ(attach(".host:/docs/Sub Dir/"), 0);
    EXPECT_EQ(read("X:\\inner.txt"), "inner");
    ifs_release(hvpb);
    hvpb = 0;

    // ".host:/" is the host's root: its directories are the shares, which cannot be changed.
    ASSERT_EQ(attach(".host:/"), 0);

    std::vector<Found> shares = list("X:\\*");

    ASSERT_EQ(shares.size(), 2u);
    EXPECT_EQ(shares[0].name, "docs");
    EXPECT_EQ(read("X:\\photos\\cat.jpg"), "meow");

    ifs_target t;

    target(t, "X:\\New share");
    EXPECT_EQ(ifs_mkdir(&t), FS_LOCKED);
    target(t, "X:\\photos");
    EXPECT_EQ(ifs_rmdir(&t), FS_LOCKED);
    EXPECT_EQ(write("X:\\file.txt", "x"), FS_LOCKED);
    EXPECT_EQ(write("X:\\photos\\new.txt", "x"), FS_OK);
}

TEST_F(VmhgfsIfs, ListsLongNamesWithAliasesAndAttributes)
{
    ASSERT_EQ(attach(), 0);

    std::vector<Found> root = list("X:\\*");
    Found             *f    = in(root, "Long file name.txt");

    ASSERT_NE(f, nullptr);
    EXPECT_EQ(f->short_name, "LONGFI~1.TXT");
    EXPECT_EQ(f->attributes, 0);
    EXPECT_EQ(f->size, 19u);
    ASSERT_NE(f = in(root, "Sub Dir"), nullptr);
    EXPECT_EQ(f->attributes, FS_ATTR_DIRECTORY);
    ASSERT_NE(in(root, "Caf\xc3\xa9 cr\xc3\xa8me.txt"), nullptr);
    EXPECT_EQ(in(root, "."), nullptr);

    std::vector<Found> sub = list("X:\\Sub Dir\\*");

    ASSERT_EQ(sub.size(), 3u);
    EXPECT_EQ(sub[0].name, ".");
    EXPECT_EQ(sub[1].name, "..");

    std::vector<Found> modes = list("X:\\Modes\\*");

    ASSERT_NE(f = in(modes, "read-only.txt"), nullptr);
    EXPECT_EQ(f->attributes, FS_ATTR_READ_ONLY);
    ASSERT_NE(f = in(modes, ".hidden"), nullptr);
    EXPECT_EQ(f->attributes, FS_ATTR_HIDDEN);
    ASSERT_NE(f = in(modes, "windows.txt"), nullptr);
    EXPECT_EQ(f->attributes, FS_ATTR_ARCHIVE | FS_ATTR_SYSTEM);
    std::vector<Found> shown = list("X:\\Modes\\*", 0);

    EXPECT_EQ(in(shown, ".hidden"), nullptr);

    // Names that differ only in case each have a name of their own.
    std::vector<Found> cases = list("X:\\Case\\*");

    ASSERT_EQ(cases.size(), 4u);
    EXPECT_NE(cases[2].short_name.empty() ? cases[2].name : cases[2].short_name,
              cases[3].short_name.empty() ? cases[3].name : cases[3].short_name);
    EXPECT_EQ(list("X:\\Many\\*.txt").size(), 40u);

    fs_entry entry;

    ASSERT_EQ(info("X:\\LONGFI~1.TXT", entry), FS_OK);
    EXPECT_EQ(entry.size, 19u);
    EXPECT_EQ(entry.modified.year, 2024);
}

TEST_F(VmhgfsIfs, ReadsAndWritesLargeFilesInPieces)
{
    ASSERT_EQ(attach(), 0);
    EXPECT_EQ(read("X:\\big.bin"), fake.nodes["docs/big.bin"].data);
    EXPECT_EQ(read("X:\\long file name.txt"), "Hello from the host");

    std::string data(100000, 'z');

    ASSERT_EQ(write("X:\\New file with a long name.dat", data), FS_OK);
    EXPECT_EQ(fake.nodes["docs/New file with a long name.dat"].data, data);
    ASSERT_EQ(write("X:\\NEW FILE WITH A LONG NAME.DAT", "short"), FS_OK);
    EXPECT_EQ(fake.nodes["docs/New file with a long name.dat"].data, "short");
    EXPECT_FALSE(fake.Has("docs/NEW FILE WITH A LONG NAME.DAT"));
    EXPECT_LE(fake.largest_request, (size_t)HGFS_LARGE_MAX + 2);
    EXPECT_EQ(fake.OpenHandles(), 0u);

    // Read-only files open for reading alone.
    ifs_file file;

    EXPECT_NE(open("X:\\Modes\\read-only.txt", file, DOS64_OPEN_WRITE), FS_OK);
    ASSERT_EQ(open("X:\\Modes\\read-only.txt", file), FS_OK);
    ifs_close(&file, FS_CL_FORSYS);
}

TEST_F(VmhgfsIfs, CreatesRenamesAndDeletes)
{
    ASSERT_EQ(attach(), 0);

    ifs_target t, to;

    target(t, "X:\\New Folder");
    ASSERT_EQ(ifs_mkdir(&t), FS_OK);
    EXPECT_TRUE(fake.nodes["docs/New Folder"].directory);
    EXPECT_EQ(ifs_mkdir(&t), FS_EXISTS);

    ASSERT_EQ(write("X:\\New Folder\\a.txt", "a"), FS_OK);
    target(to, "X:\\Renamed Folder");
    ASSERT_EQ(ifs_move(&t, &to), FS_OK);
    EXPECT_EQ(read("X:\\Renamed Folder\\a.txt"), "a");

    // A rename never replaces a file.
    target(t, "X:\\Renamed Folder\\a.txt");
    target(to, "X:\\EMPTY.TXT");
    EXPECT_EQ(ifs_move(&t, &to), FS_EXISTS);

    // But it may change a name's case.
    target(to, "X:\\Renamed Folder\\A.TXT");
    ASSERT_EQ(ifs_move(&t, &to), FS_OK);
    EXPECT_TRUE(fake.Has("docs/Renamed Folder/A.TXT"));

    target(t, "X:\\Renamed Folder");
    EXPECT_EQ(ifs_rmdir(&t), FS_NOT_EMPTY);
    target(t, "X:\\Renamed Folder\\A.TXT");
    ASSERT_EQ(ifs_delete(&t), FS_OK);
    target(t, "X:\\Renamed Folder");
    ASSERT_EQ(ifs_rmdir(&t), FS_OK);
    EXPECT_FALSE(fake.Has("docs/Renamed Folder"));
    target(t, "X:\\missing.txt");
    EXPECT_EQ(ifs_delete(&t), FS_NOT_FOUND);
}

TEST_F(VmhgfsIfs, SetsReadOnlyThroughThePermissionsHiddenAndTimes)
{
    ASSERT_EQ(attach(), 0);

    ifs_target t;

    target(t, "X:\\empty.txt");
    ASSERT_EQ(ifs_set_attributes(&t, FS_ATTR_READ_ONLY | FS_ATTR_HIDDEN), FS_OK);
    EXPECT_EQ(fake.nodes["docs/empty.txt"].owner, 4);
    EXPECT_EQ(fake.nodes["docs/empty.txt"].flags, (uint64_t)HGFS_ATTR_HIDDEN);

    fs_entry entry;

    ASSERT_EQ(info("X:\\empty.txt", entry), FS_OK);
    EXPECT_EQ(entry.attributes, FS_ATTR_READ_ONLY | FS_ATTR_HIDDEN);

    ASSERT_EQ(ifs_set_attributes(&t, 0), FS_OK);
    EXPECT_EQ(fake.nodes["docs/empty.txt"].owner, 6);
    ASSERT_EQ(info("X:\\empty.txt", entry), FS_OK);
    EXPECT_EQ(entry.attributes, 0);

    fs_time when = {2025, 6, 1, 10, 20, 30, 50};

    ASSERT_EQ(ifs_set_info(&t, nullptr, &when, nullptr, nullptr), FS_OK);
    EXPECT_EQ(fake.nodes["docs/empty.txt"].written, (1748773230ull + 11644473600ull) * 10000000 + 5000000);
    ASSERT_EQ(info("X:\\empty.txt", entry), FS_OK);
    EXPECT_EQ(entry.modified.year, 2025);
    EXPECT_EQ(entry.modified.second, 30);
    EXPECT_EQ(entry.modified.hundredths, 50);
}

TEST_F(VmhgfsIfs, OpensTheChannelAndTheSessionAgainAfterASuspend)
{
    ASSERT_EQ(attach(), 0);
    EXPECT_EQ(read("X:\\empty.txt"), "");

    fake.Suspend();
    EXPECT_EQ(read("X:\\Long file name.txt"), "Hello from the host");
    EXPECT_EQ(fake.opened_channels, 2);
    EXPECT_EQ(fake.sessions_made, 2);
}

TEST_F(VmhgfsIfs, NetViewListsTheSharedFolders)
{
    dos64_net_use use;

    std::memset(&use, 0, sizeof(use));
    use.size = sizeof(use);

    dos64_net_share shares[4];
    unsigned long   length = 0;

    for(const char *name : {".host:", ".HOST:/", "vmware://", "VMware:///"})
    {
        std::strcpy(use.unc, name);
        ASSERT_EQ(ifs_fsctl_fsd(&vmhgfs, FSCTL_FUNC_NET_VIEW, &use, sizeof(use), shares, sizeof(shares), &length), 0);
        ASSERT_EQ(length, 2 * sizeof(dos64_net_share));
        EXPECT_STREQ(shares[0].name, "docs");
        EXPECT_STREQ(shares[1].name, "photos");
        EXPECT_EQ(shares[0].type, (uint32_t)DOS64_SHARE_DISK);
    }

    // The channel opened for the listing is closed with it, when no drive keeps it.
    EXPECT_EQ(fake.opened_channels, fake.closed_channels);

    std::strcpy(use.unc, ".host:/docs");
    EXPECT_EQ(ifs_fsctl_fsd(&vmhgfs, FSCTL_FUNC_NET_VIEW, &use, sizeof(use), shares, sizeof(shares), &length),
              DOS64_E_BAD_NETWORK_PATH);
    EXPECT_EQ(ifs_fsctl_fsd(&vmhgfs, FSCTL_FUNC_NET_SERVER_TIME, (void *)".host:", 7, shares, 8, &length),
              ERROR_NOT_SUPPORTED);
}