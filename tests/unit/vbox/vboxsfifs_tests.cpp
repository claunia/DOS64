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
 * @file vboxsfifs_tests.cpp
 * @brief Tests of VBOXSF.IFS (drivers/vbox/vboxsf.c, vboxsffs.c) through the kernel's router, against a fake VMM
 * device.
 *
 * The FSD is made from its exports as the kernel makes a loaded one, and its drives attached through the router
 * (kernel/src/fs/ifs.c) as DOS64_SYS_FS_ATTACH attaches them; the dos64k_* functions are the test's, the PCI bus holds
 * the VMM device, whose request port is the fake's (fake_vmmdev.h), and the local time is UTC.
 */

#include <cstdarg>
#include <cstdlib>
#include <cstring>
#include <map>
#include <string>
#include <vector>

#include <gtest/gtest.h>

#include "fake_vmmdev.h"

extern "C"
{
#include <fs/names.h>
#include <nls/codepage.h>

#include "fs/ifs.h"

    // VBOXSF.IFS's exports.
    extern char          FS_NAME[];
    extern unsigned long FS_ATTRIBUTE;
}

namespace
{
constexpr uint64_t PHYSICAL = 0x00300000;

FakeVmmdev              *device;
std::vector<std::string> logged;
unsigned short           codepage = 850;
uint64_t                 ticks    = 1000;
}  // namespace

extern "C"
{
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
            QSI_PROCID_INFO info = {0x100000002ull};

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
        *now = dos64_date_time{2026, 12, 25, 10, 20, 30};
        return true;
    }

    int64_t dos64k_local_time(int64_t utc) { return utc; }

    int64_t dos64k_utc_time(int64_t local) { return local; }

    uint64_t dos64k_ticks(void) { return ticks; }

    void dos64k_log(const char *format, ...)
    {
        char    line[512];
        va_list args;

        va_start(args, format);
        std::vsnprintf(line, sizeof(line), format, args);
        va_end(args);
        logged.push_back(line);
    }

    void dos64k_print(const char *format, ...)
    {
        char    line[512];
        va_list args;

        va_start(args, format);
        std::vsnprintf(line, sizeof(line), format, args);
        va_end(args);
        logged.push_back(line);
    }

    // The PCI bus: a host bridge, then the VMM device at index 1.
    int dos64k_pci_get(uint32_t index, dos64_pci_info *info)
    {
        if(index > 1) return -DOS64_E_NO_MORE_FILES;

        std::memset(info, 0, sizeof(*info));
        info->vendor_id = index ? VMMDEV_VENDOR_ID : 0x8086;
        info->device_id = index ? VMMDEV_DEVICE_ID : 0x1237;
        return 0;
    }

    bool dos64k_pci_bar(uint32_t index, uint32_t bar, uint64_t *address, uint64_t *size, bool *io)
    {
        if(index != 1 || bar != 0) return false;

        *address = 0xD020;
        *size    = 32;
        *io      = true;
        return true;
    }

    bool dos64k_pci_claim(uint32_t index) { return index == 1; }

    void dos64k_pci_enable(uint32_t) {}

    void *dos64k_dma_alloc(size_t bytes, uint64_t *physical)
    {
        void *block = std::aligned_alloc(4096, (bytes + 4095) & ~(size_t)4095);

        std::memset(block, 0, bytes);
        device->memory   = static_cast<uint8_t *>(block);
        device->physical = PHYSICAL;
        device->size     = bytes;
        *physical        = PHYSICAL;
        return block;
    }

    void dos64k_dma_free(void *block, size_t) { std::free(block); }

    // The request port: BAR 0's first port.
    void vmmdev_out32(uint16_t port, uint32_t value)
    {
        if(port == 0xD020) device->Submit(value);
    }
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

ifs_fsd vboxsf;

struct Found
{
    std::string name, short_name;
    uint8_t     attributes;
    uint64_t    size;
    fs_time     modified;
};

class VboxsfIfs : public ::testing::Test
{
protected:
    unsigned short hvpb = 0;

    static void SetUpTestSuite()
    {
        static FakeVmmdev fake;
        const char       *why = nullptr;

        device = &fake;
        ASSERT_EQ(ifs_fsd_from_exports(&vboxsf, lookup, nullptr, &why), 0) << (why ? why : "");

        static dos64_driver_info info = {sizeof(info), DOS64_DRIVER_ABI, "C:\\DOS64\\VBOXSF.IFS", ""};

        ASSERT_EQ(vboxsf.init((char *)"", &info, nullptr, 0), 0);
        ASSERT_TRUE(ifs_register(&vboxsf, ""));
    }

    void SetUp() override
    {
        logged.clear();
        codepage = 850;
        ticks += 10000;  // Past the listings kept by the last test.

        FakeVmmdev::Folder &p = device->Projects();

        p.nodes.clear();
        p.nodes[""]                   = FakeVmmdev::Dir();
        p.nodes["Long file name.txt"] = FakeVmmdev::File("Hello from VirtualBox");
        p.nodes["readme.txt"]         = FakeVmmdev::File("lower case");
        p.nodes["Sub Dir"]            = FakeVmmdev::Dir();
        p.nodes["Sub Dir\\inner.txt"] = FakeVmmdev::File("inner");
        p.nodes["Locked.txt"]         = FakeVmmdev::File("l", SHFL_DOS_READONLY | SHFL_DOS_ARCHIVED, 0444);
        p.nodes[".hidden"]            = FakeVmmdev::File("h", SHFL_DOS_HIDDEN | SHFL_DOS_ARCHIVED);
        p.nodes["a:b?c.txt"]          = FakeVmmdev::File("unix");
        p.nodes["Same.TXT"]           = FakeVmmdev::File("upper");
        p.nodes["same.txt"]           = FakeVmmdev::File("lower");
        p.nodes["Caf\xc3\xa9.txt"]    = FakeVmmdev::File("cafe");

        FakeVmmdev::Node windows = FakeVmmdev::File("w");

        windows.short_name               = "WINDOW~9.TXT";
        p.nodes["Windows long name.txt"] = windows;

        std::string data(200000, '\0');

        for(size_t i = 0; i < data.size(); i++) data[i] = (char)(i * 7 % 251);

        p.nodes["big.bin"] = FakeVmmdev::File(data);

        device->folders[1].nodes.clear();
        device->folders[1].nodes[""]        = FakeVmmdev::Dir();
        device->folders[1].nodes["doc.txt"] = FakeVmmdev::File("read only");
        device->calls.clear();
        device->locks.clear();
        device->async    = false;
        device->no_locks = false;
    }

    void TearDown() override
    {
        if(hvpb) ifs_release(hvpb);

        hvpb = 0;
    }

    int attach(const char *name = "vboxsf://Projects", const char *drive = "X:")
    {
        dos64_net_use use;

        std::memset(&use, 0, sizeof(use));
        use.size = sizeof(use);
        std::snprintf(use.unc, sizeof(use.unc), "%s", name);

        unsigned short h     = 0;
        int            error = ifs_attach(&vboxsf, drive, drive[0] - 'A', &use, sizeof(use), &h);

        if(!error) hvpb = h;

        return error;
    }

    void detach()
    {
        ifs_release(hvpb);
        hvpb = 0;
    }

    void target(ifs_target &t, const std::string &name) const
    {
        std::memset(&t, 0, sizeof(t));
        t.drive          = 23;
        t.hvpb           = hvpb;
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
            found.push_back(Found{entry.name, entry.short_name, entry.attributes, entry.size, entry.modified});

        ifs_find_close(&search);
        return found;
    }

    static Found *in(std::vector<Found> &found, const std::string &name)
    {
        for(Found &f : found)
            if(f.name == name) return &f;

        return nullptr;
    }

    fs_status open(const std::string &name, ifs_file &file, uint32_t mode = DOS64_OPEN_READ,
                   unsigned short flag = OPEN_ACTION_OPEN_IF_EXISTS | OPEN_ACTION_FAIL_IF_NEW, uint8_t attributes = 0)
    {
        ifs_target t;

        target(t, name);
        return ifs_open(&t, mode, flag, attributes, &file, nullptr);
    }

    std::string read(const std::string &name)
    {
        ifs_file    file;
        std::string data;

        if(open(name, file) != FS_OK) return "<none>";

        std::vector<char> buffer(30000);
        size_t            done = 0;

        while(ifs_read(&file, buffer.data(), buffer.size(), &done) == FS_OK && done) data.append(buffer.data(), done);

        ifs_close(&file, FS_CL_FORSYS);
        return data;
    }

    fs_status write(const std::string &name, const std::string &data, uint8_t attributes = 0)
    {
        ifs_file  file;
        fs_status s =
            open(name, file, DOS64_OPEN_WRITE, OPEN_ACTION_REPLACE_IF_EXISTS | OPEN_ACTION_CREATE_IF_NEW, attributes);

        if(s != FS_OK) return s;

        size_t done = 0;

        s = ifs_write(&file, data.data(), data.size(), &done);
        ifs_close(&file, FS_CL_FORSYS);
        return s;
    }

    bool told(const std::string &what) const
    {
        for(const std::string &line : logged)
            if(line.find(what) != std::string::npos) return true;

        return false;
    }

    const std::string &host(const std::string &path) { return device->Projects().nodes[path].data; }

    bool exists(const std::string &path) { return device->Projects().nodes.count(path) != 0; }
};
}  // namespace

TEST_F(VboxsfIfs, IsARemoteFsdWithLocksAndNoUncNames)
{
    EXPECT_STREQ(FS_NAME, "VBOXSF");
    EXPECT_EQ(FS_ATTRIBUTE & (FSA_REMOTE | FSA_UNC | FSA_LOCK | FSA_LARGEFILE),
              (unsigned long)(FSA_REMOTE | FSA_LOCK | FSA_LARGEFILE));

    char name[] = "\\\\VBOXSVR\\Projects";

    EXPECT_NE(vboxsf.verifyuncname(VUN_PASS1, name), 0);
    EXPECT_NE(vboxsf.verifyuncname(VUN_PASS2, name), 0);
    EXPECT_EQ(vboxsf.mount(MOUNT_MOUNT, nullptr, nullptr, 0, nullptr), ERROR_NOT_SUPPORTED);
}

TEST_F(VboxsfIfs, StartedOnTheVmmDevice)
{
    // FS_INIT, in the suite's start: the guest reported, the service connected, UTF-8 asked for.
    EXPECT_TRUE(device->reported);
    EXPECT_TRUE(device->utf8);
}

TEST_F(VboxsfIfs, MapsAFolderAndUnmapsItWhenDetached)
{
    ASSERT_EQ(attach("vboxsf://projects"), 0);
    EXPECT_EQ(device->Count("MAP_FOLDER projects"), 1u);
    EXPECT_EQ(device->mapped.count(0), 1u);

    dos64_net_use_info use_info;
    unsigned short     length = sizeof(use_info);

    ASSERT_EQ(ifs_attach_info(hvpb, &use_info, &length), 0);
    EXPECT_STREQ(use_info.unc, "vboxsf://projects");

    fs_volume_info volume;

    ASSERT_EQ(ifs_volume_info(hvpb, &volume), FS_OK);
    EXPECT_STREQ(volume.type, "VBOXSF");
    EXPECT_STREQ(volume.label, "projects");
    EXPECT_EQ(volume.serial, 0x12345678u);
    EXPECT_EQ(volume.cluster_size, 4096u);
    EXPECT_EQ(volume.clusters, (100ull << 30) / 4096);
    EXPECT_EQ(volume.free_clusters, (40ull << 30) / 4096);

    detach();
    EXPECT_EQ(device->Count("UNMAP_FOLDER"), 1u);
    EXPECT_EQ(device->mapped.count(0), 0u);
    EXPECT_TRUE(device->handles.empty());
}

TEST_F(VboxsfIfs, RefusesWhatItCannotAttach)
{
    EXPECT_EQ(attach("vboxsf://Missing"), DOS64_E_BAD_NETWORK_NAME);
    EXPECT_EQ(attach("vboxsf://"), DOS64_E_BAD_NETWORK_NAME);
    EXPECT_EQ(attach("vboxsf://Projects/No such dir"), DOS64_E_BAD_NETWORK_NAME);
    EXPECT_EQ(attach("vboxsf://Projects/readme.txt"), DOS64_E_BAD_NETWORK_NAME);
    EXPECT_EQ(attach("vboxsf://Bad%zz"), DOS64_E_BAD_NETWORK_NAME);
    EXPECT_EQ(attach("afp://mac/Projects"), DOS64_E_BAD_NETWORK_PATH);
    EXPECT_TRUE(device->mapped.empty());

    // Two drives of the same letter.
    ASSERT_EQ(attach(), 0);

    unsigned short second = 0;
    dos64_net_use  use;

    std::memset(&use, 0, sizeof(use));
    use.size = sizeof(use);
    std::strcpy(use.unc, "vboxsf://Projects");
    EXPECT_EQ(ifs_attach(&vboxsf, "X:", 23, &use, sizeof(use), &second), DOS64_E_ALREADY_ASSIGNED);
}

TEST_F(VboxsfIfs, ListsLongNamesWithAliasesAndAttributes)
{
    ASSERT_EQ(attach(), 0);

    std::vector<Found> found = list("X:\\*.*");

    // The root shows no "." or "..".
    EXPECT_EQ(in(found, "."), nullptr);
    EXPECT_EQ(in(found, ".."), nullptr);

    Found *f = in(found, "Long file name.txt");

    ASSERT_NE(f, nullptr);
    EXPECT_EQ(f->short_name, "LONGFI~1.TXT");
    EXPECT_EQ(f->size, 21u);
    EXPECT_EQ(f->attributes, FS_ATTR_ARCHIVE);
    EXPECT_EQ(f->modified.year, 2025);
    EXPECT_EQ(f->modified.month, 12);
    EXPECT_EQ(f->modified.day, 24);
    EXPECT_EQ(f->modified.hour, 12);

    // An 8.3 name but for its case is its own alias.
    ASSERT_NE(f = in(found, "readme.txt"), nullptr);
    EXPECT_EQ(f->short_name, "README.TXT");

    ASSERT_NE(f = in(found, "Sub Dir"), nullptr);
    EXPECT_EQ(f->attributes, FS_ATTR_DIRECTORY);
    EXPECT_EQ(f->short_name, "SUBDIR~1");

    ASSERT_NE(f = in(found, "Locked.txt"), nullptr);
    EXPECT_EQ(f->attributes, FS_ATTR_READ_ONLY | FS_ATTR_ARCHIVE);

    ASSERT_NE(f = in(found, ".hidden"), nullptr);
    EXPECT_TRUE(f->attributes & FS_ATTR_HIDDEN);

    // A Windows host's own 8.3 name.
    ASSERT_NE(f = in(found, "Windows long name.txt"), nullptr);
    EXPECT_EQ(f->short_name, "WINDOW~9.TXT");

    // Two names that differ only in case each get an alias of their own.
    Found *upper = in(found, "Same.TXT"), *lower = in(found, "same.txt");

    ASSERT_NE(upper, nullptr);
    ASSERT_NE(lower, nullptr);
    EXPECT_NE(upper->short_name, lower->short_name);

    // A name DOS cannot take is shown by its alias alone, and read by it.
    EXPECT_EQ(in(found, "a:b?c.txt"), nullptr);
    ASSERT_NE(f = in(found, "A_B_C~1.TXT"), nullptr);
    EXPECT_EQ(f->short_name, "");
    EXPECT_EQ(read("X:\\A_B_C~1.TXT"), "unix");
    EXPECT_EQ(device->Count("CREATE \\a:b?c.txt"), 1u);

    // Names in UTF-8, shown in the code page.
    ASSERT_NE(in(found, "Caf\xc3\xa9.txt"), nullptr);
}

TEST_F(VboxsfIfs, FindsNamesWithoutRegardToCaseAndSendsTheHostsSpelling)
{
    ASSERT_EQ(attach(), 0);
    EXPECT_EQ(read("X:\\LONG FILE NAME.TXT"), "Hello from VirtualBox");
    EXPECT_EQ(device->Count("CREATE \\Long file name.txt"), 1u);
    EXPECT_EQ(read("X:\\LONGFI~1.TXT"), "Hello from VirtualBox");
    EXPECT_EQ(read("X:\\sub dir\\INNER.TXT"), "inner");
    EXPECT_EQ(device->Count("CREATE \\Sub Dir\\inner.txt"), 1u);
    EXPECT_EQ(read("X:\\README.TXT"), "lower case");
    EXPECT_EQ(read("X:\\same.txt"), "lower");
    EXPECT_EQ(read("X:\\Same.TXT"), "upper");
}

TEST_F(VboxsfIfs, ReadsAndWritesLargeFilesInPieces)
{
    ASSERT_EQ(attach(), 0);

    std::string data = read("X:\\big.bin");

    EXPECT_EQ(data, host("big.bin"));
    EXPECT_GE(device->Count("READ"), 4u);  // 64 KiB at a time.

    std::string copy(150000, '\0');

    for(size_t i = 0; i < copy.size(); i++) copy[i] = (char)(i * 11 % 253);

    ASSERT_EQ(write("X:\\Copy of big.bin", copy), FS_OK);
    EXPECT_EQ(host("Copy of big.bin"), copy);
    EXPECT_GE(device->Count("WRITE"), 3u);

    // The listing the copy changed is read again.
    Found *f;
    auto   found = list("X:\\*.BIN");

    ASSERT_NE(f = in(found, "Copy of big.bin"), nullptr);
    EXPECT_EQ(f->size, 150000u);
}

TEST_F(VboxsfIfs, WorksWhenTheHostFinishesCallsLater)
{
    device->async = true;
    ASSERT_EQ(attach(), 0);
    EXPECT_EQ(read("X:\\Sub Dir\\inner.txt"), "inner");
    ASSERT_EQ(write("X:\\new.txt", "async"), FS_OK);
    EXPECT_EQ(host("new.txt"), "async");
}

TEST_F(VboxsfIfs, ReplacesTruncatesAndCreates)
{
    ASSERT_EQ(attach(), 0);

    ASSERT_EQ(write("X:\\Long file name.txt", "short"), FS_OK);
    EXPECT_EQ(host("Long file name.txt"), "short");

    ASSERT_EQ(write("X:\\New long name.txt", "new"), FS_OK);
    EXPECT_EQ(host("New long name.txt"), "new");

    // A new file gets permissions a Unix host can use, and DOS's attributes.
    EXPECT_GE(device->Count("MODE " + std::to_string(SHFL_TYPE_FILE | 0664 | SHFL_DOS_ARCHIVED)) +
                  device->Count("MODE " + std::to_string(SHFL_TYPE_FILE | 0664)),
              1u);

    ifs_file file;

    ASSERT_EQ(open("X:\\New long name.txt", file, DOS64_OPEN_READ_WRITE), FS_OK);
    ASSERT_EQ(ifs_new_size(&file, 1), FS_OK);
    ASSERT_EQ(ifs_commit(&file), FS_OK);
    ifs_close(&file, FS_CL_FORSYS);
    EXPECT_EQ(host("New long name.txt"), "n");
    EXPECT_EQ(device->Count("FLUSH"), 1u);
}

TEST_F(VboxsfIfs, MakesRenamesAndRemoves)
{
    ASSERT_EQ(attach(), 0);

    ifs_target t, to;

    target(t, "X:\\New Folder");
    ASSERT_EQ(ifs_mkdir(&t), FS_OK);
    ASSERT_TRUE(exists("New Folder"));
    EXPECT_TRUE(device->Projects().nodes["New Folder"].directory);

    ASSERT_EQ(write("X:\\New Folder\\a file.txt", "a"), FS_OK);
    ASSERT_TRUE(exists("New Folder\\a file.txt"));

    // Renaming a file, and moving it.
    target(t, "X:\\New Folder\\a file.txt");
    target(to, "X:\\New Folder\\renamed.txt");
    ASSERT_EQ(ifs_move(&t, &to), FS_OK);
    EXPECT_TRUE(exists("New Folder\\renamed.txt"));
    EXPECT_FALSE(exists("New Folder\\a file.txt"));

    target(t, "X:\\New Folder\\renamed.txt");
    target(to, "X:\\readme.txt");
    EXPECT_EQ(ifs_move(&t, &to), FS_EXISTS);

    // A directory that is not empty stays.
    target(t, "X:\\New Folder");
    EXPECT_EQ(ifs_rmdir(&t), FS_NOT_EMPTY);

    target(t, "X:\\New Folder\\renamed.txt");
    ASSERT_EQ(ifs_delete(&t), FS_OK);
    EXPECT_FALSE(exists("New Folder\\renamed.txt"));

    // Renaming a directory.
    target(t, "X:\\New Folder");
    target(to, "X:\\Other Folder");
    ASSERT_EQ(ifs_move(&t, &to), FS_OK);
    EXPECT_TRUE(exists("Other Folder"));

    target(t, "X:\\Other Folder");
    ASSERT_EQ(ifs_rmdir(&t), FS_OK);
    EXPECT_FALSE(exists("Other Folder"));
    EXPECT_EQ(device->Count("REMOVE \\Other Folder"), 1u);
}

TEST_F(VboxsfIfs, SetsAttributesWithTheUnixPermissions)
{
    ASSERT_EQ(attach(), 0);

    ifs_target t;

    target(t, "X:\\readme.txt");
    ASSERT_EQ(ifs_set_attributes(&t, FS_ATTR_READ_ONLY | FS_ATTR_ARCHIVE), FS_OK);

    uint32_t mode = device->Projects().nodes["readme.txt"].mode;

    EXPECT_EQ(mode & SHFL_UNIX_MASK, 0444u);
    EXPECT_EQ(mode & SHFL_DOS_MASK, SHFL_DOS_READONLY | SHFL_DOS_ARCHIVED);

    ASSERT_EQ(ifs_set_attributes(&t, FS_ATTR_HIDDEN), FS_OK);
    mode = device->Projects().nodes["readme.txt"].mode;
    EXPECT_EQ(mode & SHFL_UNIX_MASK, 0644u);
    EXPECT_EQ(mode & SHFL_DOS_MASK, SHFL_DOS_HIDDEN);

    // A read-only file is not written.
    EXPECT_NE(write("X:\\Locked.txt", "x"), FS_OK);
    EXPECT_EQ(host("Locked.txt"), "l");
}

TEST_F(VboxsfIfs, SetsTimes)
{
    ASSERT_EQ(attach(), 0);

    ifs_target t;
    fs_time    when = {2020, 2, 29, 23, 59, 58, 50};

    target(t, "X:\\readme.txt");
    ASSERT_EQ(ifs_set_info(&t, nullptr, &when, nullptr, nullptr), FS_OK);

    // 2020-02-29 23:59:58.50 UTC.
    EXPECT_EQ(device->Projects().nodes["readme.txt"].modified, 1583020798ll * 1000000000 + 500000000);
}

TEST_F(VboxsfIfs, AReadOnlyFolderRefusesChanges)
{
    ASSERT_EQ(attach("vboxsf://ReadOnly"), 0);
    EXPECT_EQ(read("X:\\doc.txt"), "read only");
    EXPECT_NE(write("X:\\new.txt", "x"), FS_OK);
    EXPECT_EQ(device->folders[1].nodes.count("new.txt"), 0u);
}

TEST_F(VboxsfIfs, AttachesADirectoryBelowTheFolder)
{
    ASSERT_EQ(attach("vboxsf://Projects/SUB DIR"), 0);
    EXPECT_EQ(read("X:\\inner.txt"), "inner");
    EXPECT_EQ(device->Count("CREATE \\Sub Dir\\inner.txt"), 1u);

    ASSERT_EQ(write("X:\\made here.txt", "here"), FS_OK);
    EXPECT_EQ(host("Sub Dir\\made here.txt"), "here");
}

TEST_F(VboxsfIfs, LocksAreTheHosts)
{
    ASSERT_EQ(attach(), 0);

    ifs_file a, b;

    ASSERT_EQ(open("X:\\readme.txt", a, DOS64_OPEN_READ_WRITE | DOS64_OPEN_SHARE_DENY_NONE), FS_OK);
    ASSERT_EQ(open("X:\\readme.txt", b, DOS64_OPEN_READ_WRITE | DOS64_OPEN_SHARE_DENY_NONE), FS_OK);
    EXPECT_TRUE(ifs_remote_locks(&a));
    ASSERT_EQ(ifs_file_lock(&a, 100, 50, true), FS_OK);
    EXPECT_EQ(ifs_file_lock(&b, 120, 10, true), FS_LOCK_VIOLATION);
    ASSERT_EQ(ifs_file_lock(&a, 100, 50, false), FS_OK);
    EXPECT_EQ(ifs_file_lock(&b, 120, 10, true), FS_OK);
    ifs_close(&a, FS_CL_FORSYS);
    ifs_close(&b, FS_CL_FORSYS);

    // A host that keeps no locks leaves DOS64's own.
    device->no_locks = true;
    ASSERT_EQ(open("X:\\readme.txt", a, DOS64_OPEN_READ_WRITE), FS_OK);
    EXPECT_EQ(ifs_file_lock(&a, 0, 10, true), FS_OK);
    ifs_close(&a, FS_CL_FORSYS);
}

TEST_F(VboxsfIfs, NetViewListsTheHostsFolders)
{
    dos64_net_use use;

    std::memset(&use, 0, sizeof(use));
    use.size = sizeof(use);
    std::strcpy(use.unc, "vboxsf://");

    dos64_net_share shares[8];
    unsigned long   length = 0;

    ASSERT_EQ(ifs_fsctl_fsd(&vboxsf, FSCTL_FUNC_NET_VIEW, &use, sizeof(use), shares, sizeof(shares), &length), 0);
    ASSERT_EQ(length, 2 * sizeof(dos64_net_share));
    EXPECT_STREQ(shares[0].name, "Projects");
    EXPECT_EQ(shares[0].type, (uint32_t)DOS64_SHARE_DISK);
    EXPECT_STREQ(shares[0].remark, "Mounted by itself on P:");
    EXPECT_STREQ(shares[1].name, "ReadOnly");
    EXPECT_STREQ(shares[1].remark, "Read-only");

    std::strcpy(use.unc, "vboxsf://Projects");
    EXPECT_NE(ifs_fsctl_fsd(&vboxsf, FSCTL_FUNC_NET_VIEW, &use, sizeof(use), shares, sizeof(shares), &length), 0);

    // VirtualBox has no clock or passwords to give.
    EXPECT_EQ(ifs_fsctl_fsd(&vboxsf, FSCTL_FUNC_NET_SERVER_TIME, &use, sizeof(use), shares, sizeof(shares), &length),
              ERROR_NOT_SUPPORTED);
}