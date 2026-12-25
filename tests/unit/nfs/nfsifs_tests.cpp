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
 * @file nfsifs_tests.cpp
 * @brief Tests of NFS.IFS (drivers/nfs/nfs.c, nfsfs.c) through the kernel's router, against a fake NFS server.
 *
 * The FSD is made from its exports as the kernel makes a loaded one, and its drives attached through the router
 * (kernel/src/fs/ifs.c) as DOS64_SYS_FS_ATTACH attaches them; the dos64k_* functions are the test's, their TCP the fake
 * server's (fake_nfs_server.h), NFS.INI a string, the local time UTC.
 */

#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <map>
#include <set>
#include <string>
#include <vector>

#include <gtest/gtest.h>

#include "fake_nfs_server.h"

extern "C"
{
#include <fs/names.h>
#include <nls/codepage.h>

#include "fs/ifs.h"

    // NFS.IFS's exports.
    extern char          FS_NAME[];
    extern unsigned long FS_ATTRIBUTE;
}

namespace
{
FakeNfsServer           *server;
std::string              ini;  ///< NFS.INI's text; empty for no file.
std::vector<std::string> logged;
unsigned long long       process  = 0x100000002ull;
unsigned short           codepage = 437;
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

    void dos64k_random(void *buffer, size_t length) { std::memset(buffer, 0x5A, length); }

    // NFSv4's lease timer: kept, for a test to run its function as the kernel's tick would.
    dos64_callback timer_function;
    void          *timer_context;
    uint32_t       timer_milliseconds;

    int dos64k_timer_add(uint32_t milliseconds, dos64_callback function, void *context)
    {
        timer_function     = function;
        timer_context      = context;
        timer_milliseconds = milliseconds;
        return 3;
    }

    void dos64k_timer_remove(int timer)
    {
        if(timer == 3) timer_function = nullptr;
    }

    const char *dos64k_host_name(void) { return "RETRO"; }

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

    void *dos64k_read_file(const char *path, size_t max, size_t *size, int *error)
    {
        EXPECT_STREQ(path, "C:\\DOS64\\NFS.INI");

        if(ini.empty() || ini.size() > max)
        {
            *error = DOS64_E_FILE_NOT_FOUND;
            return nullptr;
        }

        void *copy = std::malloc(ini.size());

        std::memcpy(copy, ini.data(), ini.size());
        *size = ini.size();
        return copy;
    }

    int64_t dos64k_tcp_connect(const char *host, uint16_t port, uint32_t)
    {
        if(std::strcmp(host, "nas") && std::strcmp(host, "10.0.2.100")) return -DOS64_E_BAD_NETWORK_PATH;

        return server->Connect(port, false);
    }

    int64_t dos64k_tcp_connect_reserved(const char *host, uint16_t port, uint32_t)
    {
        if(std::strcmp(host, "nas") && std::strcmp(host, "10.0.2.100")) return -DOS64_E_BAD_NETWORK_PATH;

        return server->Connect(port, true);
    }

    bool dos64k_tcp_send(int64_t tcp, const void *data, size_t length, uint32_t)
    { return server->Send(tcp, data, length); }

    bool dos64k_tcp_receive(int64_t tcp, void *data, size_t length, uint32_t)
    { return server->Receive(tcp, data, length); }

    void dos64k_tcp_close(int64_t tcp) { server->Close(tcp); }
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

ifs_fsd nfs;

struct Found
{
    std::string name, short_name;
    uint8_t     attributes;
    uint64_t    size;
};

class NfsIfs : public ::testing::Test
{
protected:
    FakeNfsServer  fake;
    unsigned short hvpb   = 0;
    uint64_t       big_id = 0;

    static void SetUpTestSuite()
    {
        const char *why = nullptr;

        ASSERT_EQ(ifs_fsd_from_exports(&nfs, lookup, nullptr, &why), 0) << (why ? why : "");

        static dos64_driver_info info = {sizeof(info), DOS64_DRIVER_ABI, "C:\\DOS64\\NFS.IFS", ""};

        ASSERT_EQ(nfs.init((char *)"", &info, nullptr, 0), 0);
        ASSERT_TRUE(ifs_register(&nfs, ""));
    }

    void SetUp() override
    {
        server = &fake;
        logged.clear();
        process = 0x100000002ull;
        ini     = "[Default]\nUID=1000\nGID=1000\nGroups=27,100\n";

        uint64_t root = FakeNfsServer::Root();

        fake.Add(root, "Long file name.txt", NF3REG, 0644, "Hello from NFS");
        fake.Add(root, "empty.txt", NF3REG, 0644, "");
        uint64_t sub = fake.Add(root, "Sub Dir", NF3DIR, 0755);
        fake.Add(sub, "inner.txt", NF3REG, 0644, "inner");
        fake.Add(root, "Caf\xc3\xa9 cr\xc3\xa8me.txt", NF3REG, 0644, "cafe");
        uint64_t cases = fake.Add(root, "Case", NF3DIR, 0755);
        fake.Add(cases, "Name.txt", NF3REG, 0644, "mixed");
        fake.Add(cases, "NAME.TXT", NF3REG, 0644, "upper");
        uint64_t modes = fake.Add(root, "Modes", NF3DIR, 0755);
        fake.Add(modes, "read-only.txt", NF3REG, 0444, "ro");
        fake.Add(modes, "group-write.txt", NF3REG, 0664, "gw", 0, 100);
        fake.Add(modes, "others.txt", NF3REG, 0644, "o", 0, 0);
        fake.Add(modes, ".hidden", NF3REG, 0644, "h");
        fake.Add(modes, "fifo", NF3FIFO, 0644);
        fake.Add(modes, "bad:name", NF3REG, 0644, "colon");
        uint64_t greek = fake.Add(root, "Greek", NF3DIR, 0755);
        fake.Add(greek, "\xce\x91\xce\xbb\xcf\x86\xce\xb1.txt", NF3REG, 0644, "alpha");  // Αλφα.txt
        uint64_t many = fake.Add(root, "Many", NF3DIR, 0755);

        for(int i = 1; i <= 120; i++)
        {
            char name[32];

            std::snprintf(name, sizeof(name), "Entry number %03d.txt", i);
            fake.Add(many, name, NF3REG, 0644, name);
        }

        std::string big(100000, '\0');

        for(size_t i = 0; i < big.size(); i++) big[i] = (char)(i * 7 % 251);

        big_id = fake.Add(root, "big.bin", NF3REG, 0644, big);
        fake.Add(root, "link to Long file name.txt", NF3LNK, 0777, "Long file name.txt");
        fake.Add(sub, "up link", NF3LNK, 0777, "../Case");
        fake.Add(root, "absolute link", NF3LNK, 0777, "/export/Sub Dir/inner.txt");
        fake.Add(root, "outside link", NF3LNK, 0777, "/etc/passwd");
        fake.Add(root, "dangling link", NF3LNK, 0777, "nowhere");
        fake.Add(root, "loop a", NF3LNK, 0777, "loop b");
        fake.Add(root, "loop b", NF3LNK, 0777, "loop a");
    }

    void TearDown() override
    {
        if(hvpb) ifs_release(hvpb);

        hvpb   = 0;
        server = nullptr;
    }

    int attach(const char *name = "nas:/export", const char *drive = "X:", unsigned short *out = nullptr)
    {
        dos64_net_use use;

        std::memset(&use, 0, sizeof(use));
        use.size = sizeof(use);
        std::snprintf(use.unc, sizeof(use.unc), "%s", name);

        unsigned short h     = 0;
        int            error = ifs_attach(&nfs, drive, drive[1] == ':' ? drive[0] - 'A' : -1, &use, sizeof(use), &h);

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
                   unsigned short flag = OPEN_ACTION_OPEN_IF_EXISTS | OPEN_ACTION_FAIL_IF_NEW, unsigned short h = 0)
    {
        ifs_target t;

        target(t, name, h);
        return ifs_open(&t, mode, flag, 0, &file, nullptr);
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

    size_t count(const std::string &call) const
    { return (size_t)std::count(fake.calls.begin(), fake.calls.end(), call); }
};
}  // namespace

TEST_F(NfsIfs, IsARemoteFsdWithLocksAndNoUncNames)
{
    EXPECT_STREQ(FS_NAME, "NFS");
    EXPECT_EQ(FS_ATTRIBUTE & (FSA_REMOTE | FSA_UNC | FSA_LOCK | FSA_LARGEFILE),
              (unsigned long)(FSA_REMOTE | FSA_LOCK | FSA_LARGEFILE));

    // UNC names are SMB's alone: NFS.IFS takes none.
    char name[] = "\\\\nas\\export";

    EXPECT_NE(nfs.verifyuncname(VUN_PASS1, name), 0);
    EXPECT_NE(nfs.verifyuncname(VUN_PASS2, name), 0);

    // A drive is attached, never mounted.
    EXPECT_EQ(nfs.mount(MOUNT_MOUNT, nullptr, nullptr, 0, nullptr), ERROR_NOT_SUPPORTED);
}

TEST_F(NfsIfs, AttachesWithRpcbindsPortsAndDetachesWithUmnt)
{
    ASSERT_EQ(attach(), 0);
    EXPECT_STREQ(ifs_vpb_get(hvpb)->attached, "X:");

    // Version=Auto asked for NFSv4 on port 2049 first, which this server has not; then rpcbind gave MOUNT's port and
    // NFS's; MNT, then the drive's own connection to NFS.
    EXPECT_EQ(count("RPCBIND GETPORT 100005"), 1u);
    EXPECT_EQ(count("RPCBIND GETPORT 100003"), 1u);
    EXPECT_EQ(count("MOUNT EXPORT"), 0u);
    EXPECT_EQ(count("MOUNT MNT /export"), 1u);
    EXPECT_EQ(fake.connected, (std::vector<uint16_t>{2049, 111, 111, 20048, 2049}));
    EXPECT_EQ(std::count(fake.reserved.begin(), fake.reserved.end(), true), 0);

    dos64_net_use_info use_info;
    unsigned short     length = sizeof(use_info);

    ASSERT_EQ(ifs_attach_info(hvpb, &use_info, &length), 0);
    EXPECT_STREQ(use_info.unc, "nas:/export");
    EXPECT_EQ(use_info.connected, 1);

    fs_volume_info volume;

    ASSERT_EQ(ifs_volume_info(hvpb, &volume), FS_OK);
    EXPECT_STREQ(volume.type, "NFS");
    EXPECT_STREQ(volume.label, "export");
    EXPECT_EQ(volume.cluster_size, 4096u);
    EXPECT_EQ(volume.clusters, (100ull << 20) / 4096);
    EXPECT_EQ(volume.free_clusters, (40ull << 20) / 4096);  // What the user may take, abytes.

    ifs_release(hvpb);
    hvpb = 0;
    EXPECT_EQ(count("MOUNT UMNT /export"), 1u);
    EXPECT_TRUE(fake.connections.empty());
}

TEST_F(NfsIfs, RefusesWhatItCannotMount)
{
    EXPECT_EQ(attach("nas:/missing"), DOS64_E_BAD_NETWORK_NAME);
    EXPECT_EQ(attach("elsewhere:/export"), DOS64_E_BAD_NETWORK_PATH);
    EXPECT_EQ(attach("\\\\"), DOS64_E_BAD_NETWORK_PATH);
    EXPECT_EQ(attach("c:/export"), DOS64_E_BAD_NETWORK_PATH);

    // Kerberos alone is not spoken.
    fake.flavors = {MOUNT_AUTH_RPCSEC_GSS};
    EXPECT_EQ(attach(), DOS64_E_NETWORK_ACCESS_DENIED);

    // NFSv4 is a later task.
    fake.flavors = {ONCRPC_AUTH_SYS};
    ini          = "[nas]\nVersion=4.1\n";
    EXPECT_EQ(attach(), ERROR_NOT_SUPPORTED);
    EXPECT_TRUE(fake.connections.empty());
}

TEST_F(NfsIfs, TakesPortsAndTheReservedSourcePortFromNfsIni)
{
    ini          = "[Default]\nUID=1000\n[nas:/export]\nPort=2049\nMountPort=20048\nSecure=Yes\n";
    fake.rpcbind = false;

    ASSERT_EQ(attach(), 0);
    EXPECT_EQ(count("RPCBIND GETPORT 100005"), 0u);
    EXPECT_EQ(fake.connected, (std::vector<uint16_t>{2049, 20048, 2049}));  // NFSv4 asked first, on Port=.
    EXPECT_EQ(fake.reserved, (std::vector<bool>{true, true, true}));
}

TEST_F(NfsIfs, ListsLongNamesWithAliasesAndAttributes)
{
    ASSERT_EQ(attach(), 0);

    std::vector<Found> root = list("X:\\*");
    Found             *f    = in(root, "Long file name.txt");

    ASSERT_NE(f, nullptr);
    EXPECT_EQ(f->short_name, "LONGFI~1.TXT");
    EXPECT_EQ(f->attributes, FS_ATTR_ARCHIVE);
    EXPECT_EQ(f->size, 14u);

    ASSERT_NE(f = in(root, "Sub Dir"), nullptr);
    EXPECT_EQ(f->attributes, FS_ATTR_DIRECTORY);
    EXPECT_EQ(f->size, 0u);
    ASSERT_NE(in(root, "Caf\xc3\xa9 cr\xc3\xa8me.txt"), nullptr);
    ASSERT_NE(f = in(root, "empty.txt"), nullptr);
    EXPECT_EQ(f->short_name, "EMPTY.TXT");

    // "." and ".." are never the root's; nor the server's of a directory, which the adapter makes.
    EXPECT_EQ(in(root, "."), nullptr);

    std::vector<Found> sub = list("X:\\Sub Dir\\*");

    ASSERT_GE(sub.size(), 2u);
    EXPECT_EQ(sub[0].name, ".");
    EXPECT_EQ(sub[1].name, "..");
    EXPECT_EQ(std::count_if(sub.begin(), sub.end(), [](const Found &x) { return x.name == "."; }), 1);

    // Modes: read-only by the user's write permission, owner, group or others'; dot names hidden; a FIFO system.
    std::vector<Found> modes = list("X:\\Modes\\*");

    ASSERT_NE(f = in(modes, "read-only.txt"), nullptr);
    EXPECT_EQ(f->attributes, FS_ATTR_ARCHIVE | FS_ATTR_READ_ONLY);
    ASSERT_NE(f = in(modes, "group-write.txt"), nullptr);
    EXPECT_EQ(f->attributes, FS_ATTR_ARCHIVE);  // Group 100 is one of NFS.INI's.
    ASSERT_NE(f = in(modes, "others.txt"), nullptr);
    EXPECT_EQ(f->attributes, FS_ATTR_ARCHIVE | FS_ATTR_READ_ONLY);
    ASSERT_NE(f = in(modes, ".hidden"), nullptr);
    EXPECT_EQ(f->attributes, FS_ATTR_ARCHIVE | FS_ATTR_HIDDEN);
    ASSERT_NE(f = in(modes, "fifo"), nullptr);
    EXPECT_EQ(f->attributes, FS_ATTR_SYSTEM);
    EXPECT_EQ(f->size, 0u);

    // A name DOS cannot take is shown by its alias alone.
    EXPECT_EQ(in(modes, "bad:name"), nullptr);
    EXPECT_EQ(std::count_if(modes.begin(), modes.end(), [](const Found &x) { return x.name == x.short_name; }), 1);

    // Hidden files are left out of a search that does not ask for them.
    std::vector<Found> shown = list("X:\\Modes\\*", 0);

    EXPECT_EQ(in(shown, ".hidden"), nullptr);
}

TEST_F(NfsIfs, ANameTheCodePageCannotSpellKeepsItsNameAndHasAnAliasThatOpensIt)
{
    const std::string alpha = "\xce\x91\xce\xbb\xcf\x86\xce\xb1.txt";

    ASSERT_EQ(attach(), 0);

    // DOS64's own calls get the name as it is; a listing in code page 437, which lacks Greek, shows the alias (D392).
    std::vector<Found> greek = list("X:\\Greek\\*", 0);

    ASSERT_EQ(greek.size(), 1u);
    EXPECT_EQ(greek[0].name, alpha);
    ASSERT_FALSE(greek[0].short_name.empty());
    EXPECT_EQ(greek[0].short_name.find('?'), std::string::npos);
    EXPECT_FALSE(nls_codepage_spells_utf8(nls_codepage_find(437), nullptr, alpha.data(), alpha.size()));
    EXPECT_TRUE(nls_codepage_spells_utf8(nls_codepage_find(437), nullptr, greek[0].short_name.data(),
                                         greek[0].short_name.size()));
    EXPECT_EQ(read("X:\\Greek\\" + greek[0].short_name), "alpha");
    EXPECT_EQ(read("X:\\Greek\\" + alpha), "alpha");

    const std::string alias = greek[0].short_name;

    // Code page 737 has the name's letters, which a listing then shows.
    unsigned short greek_page = 737;

    codepage = 737;
    ifs_fsctl_all(FSCTL_FUNC_CODEPAGE, &greek_page, sizeof(greek_page));
    greek = list("X:\\Greek\\*", 0);
    ASSERT_EQ(greek.size(), 1u);
    EXPECT_EQ(greek[0].name, alpha);
    EXPECT_TRUE(nls_codepage_spells_utf8(nls_codepage_find(737), nullptr, alpha.data(), alpha.size()));

    // A path written by 437's alias, which 737 does not make, names the file by its long name now, as the kernel's
    // current directories are rewritten.
    ifs_target     t;
    char           path[CCHMAXPATH];
    unsigned short from = 437;

    std::snprintf(path, sizeof(path), "X:\\Greek\\%s", alias.c_str());
    target(t, path);
    ASSERT_EQ(ifs_fsctl_path(&t, FSCTL_FUNC_RECODE, &from, sizeof(from), path, sizeof(path), nullptr), FS_OK);
    EXPECT_EQ(std::string(path), "\\Greek\\" + alpha);
    codepage = 437;
}

TEST_F(NfsIfs, ShowsDotFilesWhenNfsIniSaysSo)
{
    ini = "[Default]\nHideDotFiles=No\n";
    ASSERT_EQ(attach(), 0);

    std::vector<Found> modes = list("X:\\Modes\\*", 0);
    Found             *f     = in(modes, ".hidden");

    ASSERT_NE(f, nullptr);
    EXPECT_EQ(f->attributes & FS_ATTR_HIDDEN, 0);
}

TEST_F(NfsIfs, NamesThatDifferOnlyInCaseEachHaveAnAlias)
{
    ASSERT_EQ(attach(), 0);

    std::vector<Found> cases = list("X:\\Case\\*", 0);

    ASSERT_EQ(cases.size(), 2u);

    Found *mixed = in(cases, "Name.txt"), *upper = in(cases, "NAME.TXT");

    ASSERT_NE(mixed, nullptr);
    ASSERT_NE(upper, nullptr);
    EXPECT_EQ(upper->short_name, "");  // Its own short name.
    EXPECT_EQ(mixed->short_name, "NAME~1.TXT");
    EXPECT_EQ(read("X:\\Case\\NAME~1.TXT"), "mixed");

    // A name as given wins over one that differs from it only in case; the first in the listing otherwise.
    EXPECT_EQ(read("X:\\Case\\NAME.TXT"), "upper");
    EXPECT_EQ(read("X:\\Case\\Name.txt"), "mixed");
    EXPECT_EQ(read("X:\\Case\\name.TXT"), "mixed");
    EXPECT_EQ(read("X:\\case\\inner.txt"), "<none>");
    EXPECT_EQ(read("X:\\sub dir\\INNER.TXT"), "inner");
}

TEST_F(NfsIfs, ListingsTakeSeveralRepliesAndAreKeptWhileTheDirectoryIsUnchanged)
{
    ASSERT_EQ(attach(), 0);

    std::vector<Found> many = list("X:\\Many\\*", 0);

    EXPECT_EQ(many.size(), 120u);
    EXPECT_EQ(in(many, "Entry number 007.txt")->short_name, "ENTRYN~7.TXT");
    EXPECT_GE(count("NFS3 READDIRPLUS"), 3u);

    size_t listed = count("NFS3 READDIRPLUS");

    // A ? before the dot also matches nothing, as on DOS: 012, 112 and 120.
    EXPECT_EQ(list("X:\\Many\\*12?.txt", 0).size(), 3u);
    EXPECT_EQ(count("NFS3 READDIRPLUS"), listed);

    // Another client's change, which the directory's times tell, is seen at the next listing.
    fake.Add(fake.Find("Many"), "From elsewhere.txt", NF3REG, 0644, "x");
    EXPECT_EQ(list("X:\\Many\\*", 0).size(), 121u);
}

TEST_F(NfsIfs, ListsWithReaddirAndLookupWhereTheServerHasNoReaddirplus)
{
    fake.readdirplus = false;
    ASSERT_EQ(attach(), 0);

    std::vector<Found> root = list("X:\\*");

    ASSERT_NE(in(root, "Long file name.txt"), nullptr);
    EXPECT_EQ(in(root, "Long file name.txt")->size, 14u);
    EXPECT_EQ(count("NFS3 READDIRPLUS"), 1u);  // Asked once, then never again.
    EXPECT_GE(count("NFS3 READDIR"), 1u);
    EXPECT_GE(count("NFS3 LOOKUP"), 10u);

    list("X:\\Many\\*");
    EXPECT_EQ(count("NFS3 READDIRPLUS"), 1u);
}

TEST_F(NfsIfs, FollowsSymbolicLinksWithinTheExport)
{
    ASSERT_EQ(attach(), 0);

    std::vector<Found> root = list("X:\\*");
    Found             *f    = in(root, "link to Long file name.txt");

    ASSERT_NE(f, nullptr);
    EXPECT_EQ(f->size, 14u);
    EXPECT_EQ(f->attributes, FS_ATTR_ARCHIVE);
    EXPECT_EQ(read("X:\\link to Long file name.txt"), "Hello from NFS");
    EXPECT_EQ(read("X:\\absolute link"), "inner");

    // Those that leave the export, point nowhere or loop are left out.
    EXPECT_EQ(in(root, "outside link"), nullptr);
    EXPECT_EQ(in(root, "dangling link"), nullptr);
    EXPECT_EQ(in(root, "loop a"), nullptr);

    // A link to a directory is a directory, its relative target from the link's own.
    std::vector<Found> up = list("X:\\Sub Dir\\up link\\*", 0);

    EXPECT_EQ(up.size(), 2u);
    EXPECT_EQ(read("X:\\Sub Dir\\up link\\NAME.TXT"), "upper");

    // Deleting a link deletes the link.
    ifs_target t;

    target(t, "X:\\link to Long file name.txt");
    ASSERT_EQ(ifs_delete(&t), FS_OK);
    EXPECT_EQ(fake.Find("link to Long file name.txt"), 0u);
    EXPECT_NE(fake.Find("Long file name.txt"), 0u);
}

TEST_F(NfsIfs, ReadsInPiecesOfTheServersSize)
{
    ASSERT_EQ(attach(), 0);

    std::string data = read("X:\\big.bin");

    ASSERT_EQ(data.size(), 100000u);
    EXPECT_EQ(data, fake.nodes[big_id].data);
    EXPECT_GE(count("NFS3 READ"), 13u);  // rtmax 8192.
}

TEST_F(NfsIfs, WritesUnstablyAndCommitsAtTheClose)
{
    ASSERT_EQ(attach(), 0);

    std::string data(20000, 'w');

    ASSERT_EQ(write("X:\\New file.txt", data), FS_OK);

    uint64_t id = fake.Find("New file.txt");

    ASSERT_NE(id, 0u);
    EXPECT_EQ(fake.nodes[id].data, data);
    EXPECT_EQ(fake.nodes[id].mode, 0644u);
    EXPECT_EQ(fake.unstable_writes, 3u);  // wtmax 8192.
    EXPECT_EQ(fake.commits, 1u);
    EXPECT_TRUE(fake.unstable.empty());

    // The listing knows the new file and its size.
    std::vector<Found> root = list("X:\\*");

    ASSERT_NE(in(root, "New file.txt"), nullptr);
    EXPECT_EQ(in(root, "New file.txt")->size, 20000u);
    EXPECT_EQ(read("X:\\NEWFIL~1.TXT"), data);
}

TEST_F(NfsIfs, WritesFileSyncWhenNfsIniAsksAndDoesNotCommitThem)
{
    ini = "[Default]\nUID=1000\nGID=1000\nSync=Yes\n";
    ASSERT_EQ(attach(), 0);

    ASSERT_EQ(write("X:\\Sync.txt", "stable"), FS_OK);
    EXPECT_EQ(fake.file_sync_writes, 1u);
    EXPECT_EQ(fake.unstable_writes, 0u);
    EXPECT_EQ(fake.commits, 0u);
}

TEST_F(NfsIfs, AChangedVerifierFailsTheClose)
{
    ASSERT_EQ(attach(), 0);

    ifs_file file;
    size_t   done = 0;

    ASSERT_EQ(open("X:\\empty.txt", file, DOS64_OPEN_READ_WRITE), FS_OK);
    ASSERT_EQ(ifs_write(&file, "abc", 3, &done), FS_OK);

    // The server restarted: what it had not committed may be lost.
    fake.verifier[0] ^= 0xFF;
    EXPECT_EQ(ifs_commit(&file), FS_IO_ERROR);
    EXPECT_EQ(ifs_error(), ERROR_WRITE_FAULT);
    ifs_close(&file, FS_CL_FORSYS);

    bool told = false;

    for(const std::string &line : logged) told = told || line.find("may be lost") != std::string::npos;

    EXPECT_TRUE(told);
}

TEST_F(NfsIfs, CreatesRenamesAndDeletes)
{
    ASSERT_EQ(attach(), 0);

    ifs_target t, to;

    target(t, "X:\\New Folder");
    ASSERT_EQ(ifs_mkdir(&t), FS_OK);
    EXPECT_EQ(fake.nodes[fake.Find("New Folder")].type, (uint32_t)NF3DIR);
    EXPECT_EQ(fake.nodes[fake.Find("New Folder")].mode, 0755u);

    ASSERT_EQ(write("X:\\New Folder\\a.txt", "a"), FS_OK);
    target(t, "X:\\New Folder");
    target(to, "X:\\Renamed Folder");
    ASSERT_EQ(ifs_move(&t, &to), FS_OK);
    EXPECT_EQ(read("X:\\Renamed Folder\\a.txt"), "a");

    // A rename never replaces a file, as DOS's never does.
    target(t, "X:\\Renamed Folder\\a.txt");
    target(to, "X:\\EMPTY.TXT");
    EXPECT_EQ(ifs_move(&t, &to), FS_EXISTS);

    // But it may change a name's case.
    target(to, "X:\\Renamed Folder\\A.TXT");
    ASSERT_EQ(ifs_move(&t, &to), FS_OK);
    EXPECT_NE(fake.Find("Renamed Folder/A.TXT"), 0u);

    target(t, "X:\\Renamed Folder");
    EXPECT_EQ(ifs_rmdir(&t), FS_NOT_EMPTY);

    target(t, "X:\\Renamed Folder\\a.txt");
    ASSERT_EQ(ifs_delete(&t), FS_OK);
    target(t, "X:\\Renamed Folder");
    ASSERT_EQ(ifs_rmdir(&t), FS_OK);
    EXPECT_EQ(fake.Find("Renamed Folder"), 0u);

    // A name created where another differs from it only in case opens that one.
    ASSERT_EQ(write("X:\\LONG FILE NAME.TXT", "replaced"), FS_OK);
    EXPECT_EQ(fake.nodes[fake.Find("Long file name.txt")].data, "replaced");
    EXPECT_EQ(fake.Find("LONG FILE NAME.TXT"), 0u);
}

TEST_F(NfsIfs, ErrorsLibFsHasNoStatusForReachTheProgram)
{
    ASSERT_EQ(attach(), 0);

    ifs_target t, to;

    // The server's NFS3ERR_XDEV and NFS3ERR_MLINK are DOS's errors, not the adapter's general failure.
    target(t, "X:\\empty.txt");
    target(to, "X:\\Sub Dir\\moved.txt");
    fake.rename_status = NFS3ERR_XDEV;
    EXPECT_EQ(ifs_move(&t, &to), FS_IO_ERROR);
    EXPECT_EQ(ifs_error(), ERROR_NOT_SAME_DEVICE);
    fake.rename_status = NFS3ERR_MLINK;
    EXPECT_EQ(ifs_move(&t, &to), FS_IO_ERROR);
    EXPECT_EQ(ifs_error(), ERROR_CANNOT_MAKE);

    // A general failure stays one, the error kept before forgotten.
    fake.rename_status = NFS3ERR_IO;
    EXPECT_EQ(ifs_move(&t, &to), ifs_status(ERROR_GEN_FAILURE));
    EXPECT_EQ(ifs_error(), 0);
    fake.rename_status = NFS3_OK;
    ASSERT_EQ(ifs_move(&t, &to), FS_OK);
}

TEST_F(NfsIfs, RefusedAccessIsAccessDenied)
{
    ASSERT_EQ(attach(), 0);

    ifs_file file;

    // The mode says so: the adapter refuses it before the server is asked.
    EXPECT_EQ(open("X:\\Modes\\read-only.txt", file, DOS64_OPEN_WRITE), FS_LOCKED);

    // The server says so.
    fake.nodes[fake.Find("Modes/others.txt")].mode = 0600;
    fake.nodes[fake.Find("Modes")].mode            = 0755;
    fake.nodes[fake.Find("Modes")].uid             = 0;
    ASSERT_EQ(open("X:\\Modes\\others.txt", file), FS_OK);

    char   buffer[8];
    size_t done = 0;

    EXPECT_EQ(ifs_read(&file, buffer, sizeof(buffer), &done), FS_LOCKED);
    ifs_close(&file, FS_CL_FORSYS);

    ifs_target t;

    target(t, "X:\\Modes\\New.txt");
    EXPECT_EQ(ifs_open(&t, DOS64_OPEN_WRITE, OPEN_ACTION_CREATE_IF_NEW | OPEN_ACTION_FAIL_IF_EXISTS, 0, &file, nullptr),
              FS_LOCKED);
    EXPECT_EQ(ifs_status(ERROR_ACCESS_DENIED), FS_LOCKED);

    // A device is not opened.
    EXPECT_EQ(open("X:\\Modes\\fifo", file), FS_LOCKED);
}

TEST_F(NfsIfs, SetsReadOnlyThroughTheModeAndTimesAsTheClientsOwn)
{
    ASSERT_EQ(attach(), 0);

    ifs_target t;
    uint64_t   id = fake.Find("empty.txt");

    target(t, "X:\\empty.txt");
    ASSERT_EQ(ifs_set_attributes(&t, FS_ATTR_READ_ONLY | FS_ATTR_ARCHIVE), FS_OK);
    EXPECT_EQ(fake.nodes[id].mode, 0444u);

    fs_entry entry;

    ASSERT_EQ(info("X:\\empty.txt", entry), FS_OK);
    EXPECT_EQ(entry.attributes, FS_ATTR_READ_ONLY | FS_ATTR_ARCHIVE);

    ASSERT_EQ(ifs_set_attributes(&t, FS_ATTR_ARCHIVE), FS_OK);
    EXPECT_EQ(fake.nodes[id].mode, 0644u);

    // Hidden and system are not kept: setting them changes nothing.
    ASSERT_EQ(ifs_set_attributes(&t, FS_ATTR_HIDDEN | FS_ATTR_SYSTEM | FS_ATTR_ARCHIVE), FS_OK);
    EXPECT_EQ(fake.nodes[id].mode, 0644u);

    fs_time when = {2025, 6, 1, 10, 20, 30, 50};

    ASSERT_EQ(ifs_set_info(&t, nullptr, &when, nullptr, nullptr), FS_OK);
    EXPECT_EQ(fake.nodes[id].mtime.seconds, 1748773230u);
    EXPECT_EQ(fake.nodes[id].mtime.nseconds, 500000000u);
    ASSERT_EQ(info("X:\\empty.txt", entry), FS_OK);
    EXPECT_EQ(entry.modified.year, 2025);
    EXPECT_EQ(entry.modified.second, 30);
    EXPECT_EQ(entry.modified.hundredths, 50);
}

TEST_F(NfsIfs, LocksAreNlmsFreedOnceAServerAndGoWithTheirOwner)
{
    ASSERT_EQ(attach(), 0);

    ifs_file a, b;

    ASSERT_EQ(open("X:\\big.bin", a, DOS64_OPEN_READ_WRITE | DOS64_OPEN_SHARE_DENY_NONE), FS_OK);
    ASSERT_EQ(open("X:\\big.bin", b, DOS64_OPEN_READ_WRITE | DOS64_OPEN_SHARE_DENY_NONE), FS_OK);
    EXPECT_TRUE(ifs_remote_locks(&a));

    ASSERT_EQ(ifs_file_lock(&a, 100, 50, true), FS_OK);
    EXPECT_EQ(fake.freed, (std::vector<std::string>{"RETRO"}));
    EXPECT_EQ(count("NLM NM_LOCK 100 50"), 1u);
    ASSERT_EQ(fake.locks.size(), 1u);
    EXPECT_EQ(fake.locks[0].svid, 2);
    EXPECT_EQ(fake.locks[0].owner, std::string("RETRO\x02\0\0\0\x01\0\0\0", 13));

    // An overlapping range is refused by DOS64 itself, any process's; another process's elsewhere by the server.
    process = 0x300000004ull;
    EXPECT_EQ(ifs_file_lock(&b, 120, 10, true), FS_LOCK_VIOLATION);
    EXPECT_EQ(count("NLM NM_LOCK 120 10"), 0u);
    ASSERT_EQ(ifs_file_lock(&b, 200, 10, true), FS_OK);

    // Another computer's lock is the server's to refuse.
    fake.locks.push_back(FakeNfsServer::Lock{"other", 9, big_id, 500, 10});
    EXPECT_EQ(ifs_file_lock(&b, 505, 1, true), FS_LOCK_VIOLATION);

    // An unlock names a range exactly.
    EXPECT_EQ(ifs_file_lock(&b, 200, 5, false), FS_LOCK_VIOLATION);
    ASSERT_EQ(ifs_file_lock(&b, 200, 10, false), FS_OK);
    EXPECT_EQ(count("NLM UNLOCK 200 10"), 1u);

    // A process's locks go with its last handle of the file, and the rest with the file's last close.
    ASSERT_EQ(ifs_file_lock(&b, 300, 10, true), FS_OK);
    ifs_close(&b, FS_CL_FORPROC);
    EXPECT_EQ(count("NLM UNLOCK 300 10"), 1u);
    ifs_close(&b, FS_CL_FORSYS);
    process = 0x100000002ull;
    ifs_close(&a, FS_CL_FORSYS);
    EXPECT_EQ(count("NLM UNLOCK 100 50"), 1u);
    EXPECT_EQ(fake.locks.size(), 1u);  // The other computer's.

    // FREE_ALL was sent once.
    ASSERT_EQ(open("X:\\big.bin", a, DOS64_OPEN_READ_WRITE), FS_OK);
    ASSERT_EQ(ifs_file_lock(&a, 0, 1, true), FS_OK);
    ifs_close(&a, FS_CL_FORSYS);
    EXPECT_EQ(fake.freed.size(), 1u);
}

TEST_F(NfsIfs, ReadsAndWritesMeetTheLocksOfDos64sOtherOwners)
{
    ASSERT_EQ(attach(), 0);

    ifs_file a, b;
    char     buffer[16];
    size_t   done = 0;

    ASSERT_EQ(open("X:\\big.bin", a, DOS64_OPEN_READ_WRITE | DOS64_OPEN_SHARE_DENY_NONE), FS_OK);
    ASSERT_EQ(open("X:\\big.bin", b, DOS64_OPEN_READ_WRITE | DOS64_OPEN_SHARE_DENY_NONE), FS_OK);
    ASSERT_EQ(ifs_file_lock(&a, 0, 10, true), FS_OK);

    // The owner, the open and the process that locked, reads and writes; the others do not, as NLM never refuses.
    EXPECT_EQ(ifs_read(&a, buffer, sizeof(buffer), &done), FS_OK);
    EXPECT_EQ(done, sizeof(buffer));
    EXPECT_EQ(ifs_read(&b, buffer, sizeof(buffer), &done), FS_LOCK_VIOLATION);
    process             = 0x500000006ull;
    a.fsi.sfi_positionl = 0;
    EXPECT_EQ(ifs_write(&a, "x", 1, &done), FS_LOCK_VIOLATION);
    EXPECT_EQ(ifs_file_lock(&a, 0, 10, false), FS_LOCK_VIOLATION);  // Not this process's lock.

    // Past the locked range anyone may.
    b.fsi.sfi_positionl = 10;
    EXPECT_EQ(ifs_read(&b, buffer, sizeof(buffer), &done), FS_OK);

    process = 0x100000002ull;
    ASSERT_EQ(ifs_file_lock(&a, 0, 10, false), FS_OK);
    b.fsi.sfi_positionl = 0;
    EXPECT_EQ(ifs_read(&b, buffer, sizeof(buffer), &done), FS_OK);
    ifs_close(&b, FS_CL_FORSYS);
    ifs_close(&a, FS_CL_FORSYS);
}

TEST_F(NfsIfs, AServerWithoutALockManagerSupportsNoLocks)
{
    fake.nlm = false;
    ASSERT_EQ(attach(), 0);

    ifs_file a;

    ASSERT_EQ(open("X:\\big.bin", a, DOS64_OPEN_READ_WRITE), FS_OK);
    EXPECT_EQ(ifs_file_lock(&a, 0, 10, true), FS_UNSUPPORTED);
    EXPECT_EQ(ifs_file_lock(&a, 0, 10, true), FS_UNSUPPORTED);
    ifs_close(&a, FS_CL_FORSYS);

    size_t told = (size_t)std::count_if(logged.begin(), logged.end(), [](const std::string &line)
                                        { return line.find("no lock manager") != std::string::npos; });

    EXPECT_EQ(told, 1u);
}

TEST_F(NfsIfs, SharingModesAreCheckedAmongDos64sOwnOpensOfEveryDrive)
{
    ASSERT_EQ(attach(), 0);

    unsigned short second = 0;

    ASSERT_EQ(attach("nas:/export", "Y:", &second), 0);

    ifs_file a, b;

    ASSERT_EQ(open("X:\\empty.txt", a, DOS64_OPEN_READ | DOS64_OPEN_SHARE_DENY_WRITE), FS_OK);
    EXPECT_FALSE(ifs_remote_shares(&a) == false);

    // The same file through another drive of the export meets it.
    EXPECT_EQ(
        open("Y:\\empty.txt", b, DOS64_OPEN_WRITE | DOS64_OPEN_SHARE_DENY_NONE, OPEN_ACTION_OPEN_IF_EXISTS, second),
        FS_SHARING_VIOLATION);
    ASSERT_EQ(
        open("Y:\\empty.txt", b, DOS64_OPEN_READ | DOS64_OPEN_SHARE_DENY_NONE, OPEN_ACTION_OPEN_IF_EXISTS, second),
        FS_OK);
    ifs_close(&b, FS_CL_FORSYS);
    ifs_close(&a, FS_CL_FORSYS);

    ASSERT_EQ(open("Y:\\empty.txt", b, DOS64_OPEN_WRITE, OPEN_ACTION_OPEN_IF_EXISTS, second), FS_OK);
    ifs_close(&b, FS_CL_FORSYS);
    ifs_release(second);
}

TEST_F(NfsIfs, ConnectsAgainWhenTheServerDroppedTheConnection)
{
    ASSERT_EQ(attach(), 0);
    EXPECT_EQ(read("X:\\empty.txt"), "");

    fake.DropConnections();
    EXPECT_EQ(read("X:\\Long file name.txt"), "Hello from NFS");
    // Version=Auto's NFSv4 asked first, the drive's connection, and that one again.
    EXPECT_EQ(std::count(fake.connected.begin(), fake.connected.end(), FakeNfsServer::kNfsPort), 3);
}

TEST_F(NfsIfs, AttachesNfsUrlsAndNoUncNames)
{
    // nfs://server/export is server:/export.
    ASSERT_EQ(attach("nfs://nas/export/"), 0);
    EXPECT_EQ(count("MOUNT MNT /export"), 1u);
    EXPECT_EQ(read("X:\\Sub Dir\\inner.txt"), "inner");

    dos64_net_use_info use_info;
    unsigned short     length = sizeof(use_info);

    ASSERT_EQ(ifs_attach_info(hvpb, &use_info, &length), 0);
    EXPECT_STREQ(use_info.unc, "nas:/export");
    ifs_release(hvpb);
    hvpb = 0;

    EXPECT_EQ(attach("NFS://10.0.2.100/export"), 0);
    ifs_release(hvpb);
    hvpb = 0;

    // A port in the URL, no export, or a UNC name are refused.
    EXPECT_EQ(attach("nfs://nas:2049/export"), DOS64_E_BAD_NETWORK_PATH);
    EXPECT_EQ(attach("nfs://nas"), DOS64_E_BAD_NETWORK_PATH);
    EXPECT_EQ(attach("\\\\nas\\export"), DOS64_E_BAD_NETWORK_PATH);
}

TEST_F(NfsIfs, NetViewListsTheExports)
{
    dos64_net_use use;

    std::memset(&use, 0, sizeof(use));
    use.size = sizeof(use);
    std::strcpy(use.unc, "nas:");

    dos64_net_share shares[4];
    unsigned long   length = 0;

    ASSERT_EQ(ifs_fsctl_fsd(&nfs, FSCTL_FUNC_NET_VIEW, &use, sizeof(use), shares, sizeof(shares), &length), 0);
    ASSERT_EQ(length, 2 * sizeof(dos64_net_share));
    EXPECT_STREQ(shares[0].name, "/export");
    EXPECT_STREQ(shares[0].remark, "10.0.2.0/24");
    EXPECT_EQ(shares[0].type, (uint32_t)DOS64_SHARE_DISK);
    EXPECT_STREQ(shares[1].name, "/other");

    // nfs://server names the server too; \\server is SMB's.
    for(const char *server : {"nfs://nas", "nfs://nas/", "nas"})
    {
        std::strcpy(use.unc, server);
        EXPECT_EQ(ifs_fsctl_fsd(&nfs, FSCTL_FUNC_NET_VIEW, &use, sizeof(use), shares, sizeof(shares), &length), 0)
            << server;
    }

    EXPECT_EQ(ifs_fsctl_fsd(&nfs, FSCTL_FUNC_NET_SERVER_TIME, (void *)"nas", 4, shares, 8, &length),
              ERROR_NOT_SUPPORTED);
}

// NFSv4: the same export, its server keeping share reservations and locks of its own.

namespace
{
class NfsIfs4 : public NfsIfs, public ::testing::WithParamInterface<uint32_t>
{
protected:
    void SetUp() override
    {
        NfsIfs::SetUp();

        // 4.1 offered with 4.0, which Version=Auto takes first; or 4.0 alone, which it falls back to.
        fake.v4_minors = GetParam() ? 3 : 1;
        fake.v4_names  = true;
        ini            = "[Default]\nUID=1000\nGID=1000\nGroups=27,100\nDomain=example.org\nUser=dos\nGroup=staff\n";
    }

    uint32_t Minor() const { return GetParam(); }

    bool Logged(const std::string &text) const
    {
        return std::any_of(logged.begin(), logged.end(),
                           [&](const std::string &line) { return line.find(text) != std::string::npos; });
    }
};
}  // namespace

TEST_P(NfsIfs4, AttachesWithoutMountOrRpcbindAndLetsTheClientGo)
{
    ASSERT_EQ(attach(), 0);

    // Straight on port 2049: no rpcbind, no MOUNT; 4.1's session, or 4.0's confirmed client id.
    EXPECT_EQ(fake.connected, (std::vector<uint16_t>{2049}));
    EXPECT_EQ(count("MOUNT MNT /export"), 0u);
    EXPECT_EQ(count("NFS4 EXCHANGE_ID"), Minor());
    EXPECT_EQ(count("NFS4 CREATE_SESSION"), Minor());
    EXPECT_EQ(count("NFS4 RECLAIM_COMPLETE"), Minor());
    EXPECT_EQ(count("NFS4 SETCLIENTID"), 1 - Minor());
    EXPECT_EQ(count("NFS4 SETCLIENTID_CONFIRM"), 1 - Minor());
    EXPECT_TRUE(Logged(Minor() ? "is nas:/export, NFSv4.1, user 1000" : "is nas:/export, NFSv4.0, user 1000"));

    fs_volume_info volume;

    ASSERT_EQ(ifs_volume_info(hvpb, &volume), FS_OK);
    EXPECT_STREQ(volume.label, "export");
    EXPECT_EQ(volume.clusters, (100ull << 20) / 4096);
    EXPECT_EQ(volume.free_clusters, (40ull << 20) / 4096);  // space_avail.

    // The lease, 30 seconds, is renewed every 10.
    ASSERT_NE(timer_function, nullptr);
    EXPECT_EQ(timer_milliseconds, 10000u);

    ifs_release(hvpb);
    hvpb = 0;
    EXPECT_EQ(count("NFS4 DESTROY_SESSION"), Minor());
    EXPECT_EQ(count("NFS4 DESTROY_CLIENTID"), Minor());
    EXPECT_EQ(timer_function, nullptr);
    EXPECT_TRUE(fake.connections.empty());
}

TEST_P(NfsIfs4, ListsWithReaddirsHandlesAndOwnersNames)
{
    ASSERT_EQ(attach(), 0);

    std::vector<Found> found = list("X:\\*");

    ASSERT_NE(in(found, "Long file name.txt"), nullptr);
    EXPECT_EQ(in(found, "Long file name.txt")->size, 14u);
    EXPECT_EQ(in(found, "Long file name.txt")->attributes, FS_ATTR_ARCHIVE);  // "dos@example.org"'s, the user's.
    ASSERT_NE(in(found, "Case"), nullptr);
    EXPECT_EQ(in(found, "Case")->attributes, FS_ATTR_DIRECTORY);
    EXPECT_EQ(in(found, "link to Long file name.txt")->size, 14u);  // A link shown as what it points to.

    // Owners' numbers: root's 0, a group the user is in.
    std::vector<Found> modes = list("X:\\Modes\\*");

    EXPECT_EQ(in(modes, "read-only.txt")->attributes, FS_ATTR_ARCHIVE | FS_ATTR_READ_ONLY);
    EXPECT_EQ(in(modes, "others.txt")->attributes, FS_ATTR_ARCHIVE | FS_ATTR_READ_ONLY);
    EXPECT_EQ(in(modes, "group-write.txt")->attributes, FS_ATTR_ARCHIVE);

    // A listing takes several replies, which give every entry's handle and attributes: nothing is looked up.
    size_t readdirs = count("NFS4 READDIR"), lookups = count("NFS4 LOOKUP");

    EXPECT_EQ(list("X:\\Many\\*", 0).size(), 120u);
    EXPECT_EQ(count("NFS4 READDIR"), readdirs + 3u);
    EXPECT_EQ(count("NFS4 LOOKUP"), lookups);
}

TEST_P(NfsIfs4, ReadsAndWritesThroughTheOpensState)
{
    ASSERT_EQ(attach(), 0);

    EXPECT_EQ(read("X:\\Sub Dir\\inner.txt"), "inner");
    EXPECT_EQ(read("X:\\link to Long file name.txt"), "Hello from NFS");
    EXPECT_EQ(read("X:\\big.bin"), fake.nodes[big_id].data);

    // An open is OPEN (4.0's confirmed) and CLOSE; each read carried its state.
    EXPECT_EQ(count("NFS4 OPEN"), 3u);
    EXPECT_EQ(count("NFS4 OPEN_CONFIRM"), Minor() ? 0u : 3u);
    EXPECT_EQ(count("NFS4 CLOSE"), 3u);
    EXPECT_TRUE(fake.opens4.empty());

    // A new file: made by a GUARDED OPEN closed at once, then opened, written unstably and committed at its close.
    ASSERT_EQ(write("X:\\A new file.txt", "written over NFSv4"), FS_OK);
    EXPECT_EQ(fake.nodes[fake.Find("A new file.txt")].data, "written over NFSv4");
    EXPECT_EQ(fake.nodes[fake.Find("A new file.txt")].mode, 0644u);
    EXPECT_EQ(fake.unstable_writes, 1u);
    EXPECT_EQ(fake.commits, 1u);
    EXPECT_TRUE(fake.unstable.empty());
    EXPECT_TRUE(fake.opens4.empty());
    EXPECT_EQ(read("X:\\A new file.txt"), "written over NFSv4");

    // A server that answers a READ past the end with zeros and eof: the file ends where its size says.
    fake.pad_past_end = true;
    EXPECT_EQ(read("X:\\Long file name.txt"), "Hello from NFS");
    EXPECT_EQ(read("X:\\big.bin"), fake.nodes[big_id].data);
}

TEST_P(NfsIfs4, SharingModesAreTheServersReservations)
{
    ASSERT_EQ(attach(), 0);

    ifs_file a, b;
    uint64_t id = fake.Find("empty.txt");

    // Another computer's open that denies writing.
    fake.opens4[std::string(12, 'x')] = FakeNfsServer::Open4{id, OPEN4_SHARE_ACCESS_READ, OPEN4_SHARE_DENY_WRITE, "pc"};
    EXPECT_EQ(open("X:\\empty.txt", a, DOS64_OPEN_WRITE | DOS64_OPEN_SHARE_DENY_NONE), FS_SHARING_VIOLATION);
    ASSERT_EQ(open("X:\\empty.txt", a, DOS64_OPEN_READ | DOS64_OPEN_SHARE_DENY_NONE), FS_OK);

    // DOS64's deny write reaches the server, which refuses another computer's writer.
    fake.opens4.erase(std::string(12, 'x'));
    ifs_close(&a, FS_CL_FORSYS);
    ASSERT_EQ(open("X:\\empty.txt", a, DOS64_OPEN_READ | DOS64_OPEN_SHARE_DENY_WRITE), FS_OK);
    ASSERT_EQ(fake.opens4.size(), 1u);
    EXPECT_EQ(fake.opens4.begin()->second.deny, (uint32_t)OPEN4_SHARE_DENY_WRITE);
    EXPECT_EQ(fake.opens4.begin()->second.access, (uint32_t)OPEN4_SHARE_ACCESS_READ);

    // Two opens of DOS64's meet each other, each an open owner of its own.
    EXPECT_EQ(open("X:\\empty.txt", b, DOS64_OPEN_WRITE | DOS64_OPEN_SHARE_DENY_NONE), FS_SHARING_VIOLATION);
    ASSERT_EQ(open("X:\\empty.txt", b, DOS64_OPEN_READ | DOS64_OPEN_SHARE_DENY_NONE), FS_OK);
    EXPECT_EQ(fake.opens4.size(), 2u);
    ifs_close(&b, FS_CL_FORSYS);
    ifs_close(&a, FS_CL_FORSYS);
    EXPECT_TRUE(fake.opens4.empty());
}

TEST_P(NfsIfs4, LocksAreTheServersOwn)
{
    ASSERT_EQ(attach(), 0);

    ifs_file a, b, c;
    char     buffer[16];
    size_t   done = 0;

    ASSERT_EQ(open("X:\\big.bin", a, DOS64_OPEN_READ_WRITE | DOS64_OPEN_SHARE_DENY_NONE), FS_OK);
    ASSERT_EQ(open("X:\\big.bin", b, DOS64_OPEN_READ_WRITE | DOS64_OPEN_SHARE_DENY_NONE), FS_OK);
    ASSERT_EQ(ifs_file_lock(&a, 100, 50, true), FS_OK);
    ASSERT_EQ(fake.locks4.size(), 1u);
    EXPECT_TRUE(fake.locks4[0].exclusive);
    EXPECT_EQ(count("NLM NM_LOCK 100 50"), 0u);  // NLM is not NFSv4's.

    // DOS64's other opens meet it; another computer's lock is the server's to refuse.
    EXPECT_EQ(ifs_file_lock(&b, 120, 10, true), FS_LOCK_VIOLATION);
    a.fsi.sfi_positionl = 100;
    EXPECT_EQ(ifs_read(&a, buffer, sizeof(buffer), &done), FS_OK);
    b.fsi.sfi_positionl = 100;
    EXPECT_EQ(ifs_read(&b, buffer, sizeof(buffer), &done), FS_LOCK_VIOLATION);
    fake.locks4.push_back(FakeNfsServer::Lock4{big_id, "pc", 500, 10, true});
    EXPECT_EQ(ifs_file_lock(&b, 505, 1, true), FS_LOCK_VIOLATION);

    ASSERT_EQ(ifs_file_lock(&a, 100, 50, false), FS_OK);
    EXPECT_EQ(count("NFS4 LOCKU"), 1u);
    EXPECT_EQ(fake.locks4.size(), 1u);  // The other computer's.

    // Through an open that only reads, a lock is shared, as servers take a write lock only through one that writes.
    ASSERT_EQ(open("X:\\big.bin", c, DOS64_OPEN_READ | DOS64_OPEN_SHARE_DENY_NONE), FS_OK);
    ASSERT_EQ(ifs_file_lock(&c, 0, 10, true), FS_OK);
    ASSERT_EQ(fake.locks4.size(), 2u);
    EXPECT_FALSE(fake.locks4[1].exclusive);

    // Its locks go with its close, and its lock owner too.
    ifs_close(&c, FS_CL_FORSYS);
    EXPECT_EQ(fake.locks4.size(), 1u);
    EXPECT_EQ(count(Minor() ? "NFS4 FREE_STATEID" : "NFS4 RELEASE_LOCKOWNER"), 1u);
    ifs_close(&b, FS_CL_FORSYS);
    ifs_close(&a, FS_CL_FORSYS);
}

TEST_P(NfsIfs4, CreatesRenamesSetsAndDeletes)
{
    ASSERT_EQ(attach(), 0);

    ifs_target t, to;

    target(t, "X:\\New Folder");
    ASSERT_EQ(ifs_mkdir(&t), FS_OK);
    EXPECT_EQ(fake.nodes[fake.Find("New Folder")].type, (uint32_t)NF3DIR);
    EXPECT_EQ(fake.nodes[fake.Find("New Folder")].mode, 0755u);
    ASSERT_EQ(write("X:\\New Folder\\a.txt", "a"), FS_OK);

    target(t, "X:\\New Folder");
    target(to, "X:\\Renamed Folder");
    ASSERT_EQ(ifs_move(&t, &to), FS_OK);
    EXPECT_EQ(read("X:\\Renamed Folder\\a.txt"), "a");

    target(t, "X:\\Renamed Folder\\a.txt");
    ASSERT_EQ(ifs_set_attributes(&t, FS_ATTR_READ_ONLY | FS_ATTR_ARCHIVE), FS_OK);
    EXPECT_EQ(fake.nodes[fake.Find("Renamed Folder/a.txt")].mode, 0444u);
    ASSERT_EQ(ifs_set_attributes(&t, FS_ATTR_ARCHIVE), FS_OK);
    EXPECT_EQ(fake.nodes[fake.Find("Renamed Folder/a.txt")].mode, 0644u);

    fs_time when = {2025, 6, 1, 10, 20, 30, 50};

    ASSERT_EQ(ifs_set_info(&t, nullptr, &when, nullptr, nullptr), FS_OK);
    EXPECT_EQ(fake.nodes[fake.Find("Renamed Folder/a.txt")].mtime.seconds, 1748773230u);
    EXPECT_EQ(fake.nodes[fake.Find("Renamed Folder/a.txt")].mtime.nseconds, 500000000u);

    target(t, "X:\\Renamed Folder");
    EXPECT_EQ(ifs_rmdir(&t), FS_NOT_EMPTY);
    target(t, "X:\\Renamed Folder\\a.txt");
    ASSERT_EQ(ifs_delete(&t), FS_OK);
    target(t, "X:\\Renamed Folder");
    ASSERT_EQ(ifs_rmdir(&t), FS_OK);
    EXPECT_EQ(fake.Find("Renamed Folder"), 0u);

    // Truncated through the open's state.
    ASSERT_EQ(write("X:\\Long file name.txt", "short"), FS_OK);
    EXPECT_EQ(fake.nodes[fake.Find("Long file name.txt")].data, "short");
}

TEST_P(NfsIfs4, RenewsTheLeaseAndMakesAForgottenClientKnownAgain)
{
    ASSERT_EQ(attach(), 0);
    ASSERT_NE(timer_function, nullptr);

    timer_function(timer_context);
    EXPECT_EQ(fake.renewals, 1u);

    // The server restarted: the next call makes the client known again and is sent again.
    fake.ForgetClients();
    EXPECT_EQ(read("X:\\Long file name.txt"), "Hello from NFS");
    EXPECT_EQ(count(Minor() ? "NFS4 EXCHANGE_ID" : "NFS4 SETCLIENTID"), 2u);
    EXPECT_TRUE(Logged("forgot this client"));

    timer_function(timer_context);
    EXPECT_EQ(fake.renewals, 2u);

    // A dropped connection is made again by the timer too.
    fake.DropConnections();
    timer_function(timer_context);
    EXPECT_EQ(fake.renewals, 3u);
}

INSTANTIATE_TEST_SUITE_P(Minor, NfsIfs4, ::testing::Values(0u, 1u),
                         [](const ::testing::TestParamInfo<uint32_t> &info) { return info.param ? "V41" : "V40"; });

TEST_F(NfsIfs, VersionChoosesNfsv4sMinorOrNfsv3)
{
    // A server of 4.0 alone: Version=4.1 is refused, Auto takes 4.0.
    fake.v4_minors = 1;
    ini            = "[Default]\nUID=1000\nVersion=4.1\n";
    EXPECT_EQ(attach(), ERROR_NOT_SUPPORTED);
    EXPECT_TRUE(fake.connections.empty());

    ini = "[Default]\nUID=1000\nVersion=4.0\n";
    ASSERT_EQ(attach(), 0);
    EXPECT_EQ(count("NFS4 EXCHANGE_ID"), 0u);  // Version=4.0 asks for 4.0 alone.
    EXPECT_EQ(count("NFS4 SETCLIENTID"), 1u);
    ifs_release(hvpb);
    hvpb = 0;

    ini = "[Default]\nUID=1000\n";
    ASSERT_EQ(attach(), 0);
    // Auto: 4.1's COMPOUND refused whole (NFS4ERR_MINOR_VERS_MISMATCH), then 4.0.
    EXPECT_EQ(count("NFS4 EXCHANGE_ID"), 0u);
    EXPECT_EQ(count("NFS4 SETCLIENTID"), 2u);
    EXPECT_TRUE(std::any_of(logged.begin(), logged.end(), [](const std::string &line)
                            { return line.find("NFSv4.0, user 1000") != std::string::npos; }));
    ifs_release(hvpb);
    hvpb = 0;

    // Version=3 speaks NFSv3 to a server that has both.
    ini = "[Default]\nUID=1000\nVersion=3\n";
    ASSERT_EQ(attach(), 0);
    EXPECT_EQ(count("MOUNT MNT /export"), 1u);
    EXPECT_EQ(count("NFS4 SETCLIENTID"), 2u);
    ifs_release(hvpb);
    hvpb = 0;

    // NFSv4 asked of a server without it.
    fake.v4_minors = 0;
    ini            = "[Default]\nUID=1000\nVersion=4.0\n";
    EXPECT_EQ(attach(), ERROR_NOT_SUPPORTED);

    // An export the server has not.
    fake.v4_minors = 3;
    ini            = "[Default]\nUID=1000\n";
    EXPECT_EQ(attach("nas:/missing"), DOS64_E_BAD_NETWORK_NAME);
    EXPECT_TRUE(fake.connections.empty());
}