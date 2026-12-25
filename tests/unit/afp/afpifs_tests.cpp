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
 * @file afpifs_tests.cpp
 * @brief Tests of AFP.IFS (drivers/afp/afp.c, afpfs.c) through the kernel's router, against a fake AFP server.
 *
 * The FSD is made from its exports as the kernel makes a loaded one, and its drives attached through the router
 * (kernel/src/fs/ifs.c) as DOS64_SYS_FS_ATTACH attaches them; the dos64k_* functions are the test's, their TCP the fake
 * server's (fake_afp_server.h), the local time UTC.
 */

#include <algorithm>
#include <cstdarg>
#include <cstdlib>
#include <cstring>
#include <map>
#include <string>
#include <vector>

#include <gtest/gtest.h>

#include "fake_afp_server.h"

extern "C"
{
#include <fs/names.h>
#include <nls/codepage.h>

#include "fs/ifs.h"

    // AFP.IFS's exports.
    extern char          FS_NAME[];
    extern unsigned long FS_ATTRIBUTE;
}

namespace
{
FakeAfpServer           *server;
std::vector<std::string> logged;
unsigned long long       process  = 0x100000002ull;
unsigned short           codepage = 850;
uint64_t                 ticks;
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

    uint64_t dos64k_ticks(void) { return ticks; }

    void dos64k_random(void *buffer, size_t length) { std::memset(buffer, 0x5A, length); }

    // The tickles' timer: kept, for a test to run its function as the kernel's tick would.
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

    int64_t dos64k_tcp_connect(const char *host, uint16_t port, uint32_t)
    {
        if(std::strcmp(host, "mac") && std::strcmp(host, "10.0.2.110") && std::strcmp(host, "fe80::1"))
            return -DOS64_E_BAD_NETWORK_PATH;

        return server->Connect(port);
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

ifs_fsd afp;

struct Found
{
    std::string name, short_name;
    uint8_t     attributes;
    uint64_t    size;
    fs_time     modified;
};

class AfpIfs : public ::testing::Test
{
protected:
    FakeAfpServer  fake;
    unsigned short hvpb = 0;
    uint32_t       big = 0, mac_file = 0;

    static void SetUpTestSuite()
    {
        const char *why = nullptr;

        ASSERT_EQ(ifs_fsd_from_exports(&afp, lookup, nullptr, &why), 0) << (why ? why : "");

        static dos64_driver_info info = {sizeof(info), DOS64_DRIVER_ABI, "C:\\DOS64\\AFP.IFS", ""};

        ASSERT_EQ(afp.init((char *)"", &info, nullptr, 0), 0);
        ASSERT_TRUE(ifs_register(&afp, ""));
    }

    void SetUp() override
    {
        server = &fake;
        logged.clear();
        process  = 0x100000002ull;
        codepage = 850;
        ticks    = 1000;

        fake.Add(2, "Long file name.txt", false, "Hello from AFP");
        fake.Add(2, "empty.txt", false, "");
        uint32_t sub = fake.Add(2, "Sub Dir", true);
        fake.Add(sub, "inner.txt", false, "inner");
        fake.Add(2, "Cafe\xcc\x81 cre\xcc\x80me.txt", false, "cafe");  // decomposed, as Mac OS X keeps it
        uint32_t hidden               = fake.Add(2, "Invisible.txt", false, "i");
        fake.nodes[hidden].attributes = AFP_ATTR_INVISIBLE;
        fake.Add(2, ".dotfile", false, "d");
        uint32_t system               = fake.Add(2, "System file", false, "s");
        fake.nodes[system].attributes = AFP_ATTR_SYSTEM;
        uint32_t locked               = fake.Add(2, "Locked.txt", false, "l");
        fake.nodes[locked].attributes = AFP_ATTR_WRITE_INHIBIT | AFP_ATTR_RENAME_INHIBIT | AFP_ATTR_DELETE_INHIBIT;
        uint32_t mode                 = fake.Add(2, "Not mine.txt", false, "n");
        fake.nodes[mode].mode         = 0100644;
        fake.Add(2, "Icon\r", false, "");
        fake.Add(2, "a/b slash", false, "slash");

        mac_file                      = fake.Add(2, "Mac file.txt", false, "Classic text");
        fake.nodes[mac_file].resource = 4096;
        std::memcpy(fake.nodes[mac_file].finder, "TEXTttxt", 8);

        uint32_t greek = fake.Add(2, "Greek", true);
        fake.Add(greek, "\xce\x91\xce\xbb\xcf\x86\xce\xb1.txt", false, "alpha");  // Αλφα.txt
        uint32_t many = fake.Add(2, "Many", true);

        for(int i = 1; i <= 120; i++)
        {
            char name[32];

            std::snprintf(name, sizeof(name), "Entry number %03d.txt", i);
            fake.Add(many, name, false, name);
        }

        std::string data(200000, '\0');

        for(size_t i = 0; i < data.size(); i++) data[i] = (char)(i * 7 % 251);

        big = fake.Add(2, "big.bin", false, data);

        FakeAfpServer::Volume secret;

        secret.name     = "Secret";
        secret.password = "pw";
        secret.root     = 2;
        fake.volumes.push_back(secret);
    }

    void TearDown() override
    {
        if(hvpb) ifs_release(hvpb);

        hvpb   = 0;
        server = nullptr;
    }

    int attach(const char *name = "afp://alice@mac/Projects", const char *password = "Alice123", const char *user = "",
               const char *volume_password = nullptr, const char *drive = "X:")
    {
        dos64_net_use use;

        std::memset(&use, 0, sizeof(use));
        use.size = sizeof(use);
        std::snprintf(use.unc, sizeof(use.unc), "%s", name);
        std::snprintf(use.password, sizeof(use.password), "%s", password);
        std::snprintf(use.user, sizeof(use.user), "%s", user);

        // NET USE gives the volume's own password after the name's terminating zero.
        if(volume_password) std::strcpy(use.unc + std::strlen(use.unc) + 1, volume_password);

        unsigned short h     = 0;
        int            error = ifs_attach(&afp, drive, drive[0] - 'A', &use, sizeof(use), &h);

        if(!error) hvpb = h;

        return error;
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

    fs_status info(const std::string &name, fs_entry &entry)
    {
        ifs_target t;

        target(t, name);
        return ifs_info(&t, &entry);
    }

    bool told(const std::string &what) const
    {
        for(const std::string &line : logged)
            if(line.find(what) != std::string::npos) return true;

        return false;
    }
};
}  // namespace

TEST_F(AfpIfs, IsARemoteFsdWithLocksAndNoUncNames)
{
    EXPECT_STREQ(FS_NAME, "AFP");
    EXPECT_EQ(FS_ATTRIBUTE & (FSA_REMOTE | FSA_UNC | FSA_LOCK | FSA_LARGEFILE),
              (unsigned long)(FSA_REMOTE | FSA_LOCK | FSA_LARGEFILE));

    // UNC names are SMB's alone: AFP.IFS takes none.
    char name[] = "\\\\mac\\Projects";

    EXPECT_NE(afp.verifyuncname(VUN_PASS1, name), 0);
    EXPECT_NE(afp.verifyuncname(VUN_PASS2, name), 0);
    EXPECT_EQ(afp.mount(MOUNT_MOUNT, nullptr, nullptr, 0, nullptr), ERROR_NOT_SUPPORTED);
}

TEST_F(AfpIfs, LogsOnAsTheUrlsUserOpensTheVolumeAndDetaches)
{
    ASSERT_EQ(attach(), 0);

    // FPGetSrvrInfo on a connection of its own, then the session: AFP 3.3, the strongest method both know.
    EXPECT_EQ(fake.connected.size(), 2u);
    EXPECT_EQ(fake.Count("FPLogin Cleartxt Passwrd alice"), 1u);
    EXPECT_EQ(fake.Count("FPGetUserInfo"), 1u);
    EXPECT_EQ(fake.Count("FPOpenVol Projects"), 1u);
    EXPECT_EQ(fake.Count("FPGetSessionToken"), 1u);
    EXPECT_TRUE(told("Cleartxt Passwrd: the password crosses the network as it is"));
    EXPECT_TRUE(timer_function != nullptr);
    EXPECT_EQ(timer_milliseconds, 30000u);

    dos64_net_use_info use_info;
    unsigned short     length = sizeof(use_info);

    ASSERT_EQ(ifs_attach_info(hvpb, &use_info, &length), 0);
    EXPECT_STREQ(use_info.unc, "afp://alice@mac/Projects");
    EXPECT_STREQ(use_info.user, "alice");
    EXPECT_EQ(use_info.dialect, 0x0303);
    EXPECT_EQ(use_info.guest, 0);

    fs_volume_info volume;

    ASSERT_EQ(ifs_volume_info(hvpb, &volume), FS_OK);
    EXPECT_STREQ(volume.type, "AFP");
    EXPECT_STREQ(volume.label, "Projects");
    EXPECT_EQ(volume.cluster_size, 4096u);
    EXPECT_EQ(volume.clusters, (100ull << 30) / 4096);
    EXPECT_EQ(volume.free_clusters, (40ull << 30) / 4096);

    ifs_release(hvpb);
    hvpb = 0;
    EXPECT_EQ(fake.Count("FPCloseVol"), 1u);
    EXPECT_EQ(fake.Count("FPLogout"), 1u);
    EXPECT_EQ(fake.Count("DSICloseSession"), 1u);
    EXPECT_TRUE(timer_function == nullptr);
}

TEST_F(AfpIfs, TakesNetUsesUserOrTheGuest)
{
    // server:volume, NET USE's /USER:, its domain ignored.
    ASSERT_EQ(attach("mac:Projects", "Alice123", "alice"), 0);
    EXPECT_EQ(fake.logged_user, "alice");
    ifs_release(hvpb);
    hvpb = 0;

    // Without a user, the guest.
    ASSERT_EQ(attach("mac:projects", ""), 0);
    EXPECT_EQ(fake.Count("FPLogin guest"), 1u);
    EXPECT_EQ(fake.Count("FPGetSessionToken"), 1u);  // Only the user's session reconnects with a token.

    dos64_net_use_info use_info;
    unsigned short     length = sizeof(use_info);

    ASSERT_EQ(ifs_attach_info(hvpb, &use_info, &length), 0);
    EXPECT_EQ(use_info.guest, 1);
    ifs_release(hvpb);
    hvpb = 0;

    // An IPv4 address, an IPv6 one in brackets, the URL's port and method.
    ASSERT_EQ(attach("10.0.2.110:Projects", ""), 0);
    ifs_release(hvpb);
    hvpb = 0;
    ASSERT_EQ(attach("afp://[fe80::1]:548/Projects", ""), 0);
    ifs_release(hvpb);
    hvpb = 0;
    ASSERT_EQ(attach("afp://alice;AUTH=Cleartxt%20Passwrd@mac:548/Projects"), 0);
    ifs_release(hvpb);
    hvpb = 0;
    ASSERT_EQ(attach("afp://al%69ce;auth=cleartxt passwrd@mac/Proj%65cts"), 0);
    EXPECT_EQ(fake.logged_user, "alice");
}

TEST_F(AfpIfs, RefusesWhatItCannotAttach)
{
    EXPECT_EQ(attach("afp://alice@mac/Projects", "wrong"), DOS64_E_NETWORK_ACCESS_DENIED);
    EXPECT_EQ(attach("afp://alice@mac/Missing"), DOS64_E_BAD_NETWORK_NAME);
    EXPECT_EQ(attach("afp://alice@elsewhere/Projects"), DOS64_E_BAD_NETWORK_PATH);
    EXPECT_EQ(attach("afp://alice@mac:10548/Projects"), DOS64_E_BAD_NETWORK_PATH);
    EXPECT_EQ(attach("afp://alice:Alice123@mac/Projects"), ERROR_INVALID_PARAMETER);
    EXPECT_EQ(attach("afp://alice;AUTH=DHX2@mac/Projects"), ERROR_NOT_SUPPORTED);
    EXPECT_EQ(attach("afp://alice;AUTH=Kerberos@mac/Projects"), ERROR_NOT_SUPPORTED);
    EXPECT_EQ(attach("afp://alice;AUTH=Cleartxt%20Passwrd@mac/Projects", "much too long"), ERROR_INVALID_PARAMETER);
    EXPECT_EQ(attach("afp://alice@mac/"), DOS64_E_BAD_NETWORK_NAME);
    EXPECT_EQ(attach("afp://alice@mac/Bad%4"), DOS64_E_BAD_NETWORK_NAME);
    EXPECT_EQ(attach("mac:/Projects"), DOS64_E_BAD_NETWORK_PATH);
    EXPECT_EQ(attach("c:Projects"), DOS64_E_BAD_NETWORK_PATH);
    EXPECT_EQ(attach("\\\\mac\\Projects"), DOS64_E_BAD_NETWORK_PATH);

    // A server whose versions AFP.IFS does not speak, and a password the server says has expired.
    fake.versions = {"AFP1.1", "AFPVersion 2.0"};
    EXPECT_EQ(attach(), ERROR_NOT_SUPPORTED);
    fake.versions         = {"AFP3.3"};
    fake.user_info_result = AFP_PWD_EXPIRED_ERR;
    EXPECT_EQ(attach(), DOS64_E_NETWORK_ACCESS_DENIED);
    EXPECT_TRUE(told("has expired"));

    // A volume without fixed directory IDs.
    fake.user_info_result     = 0;
    fake.volumes[0].signature = AFP_VOL_VARIABLE_DIRID;
    EXPECT_EQ(attach(), ERROR_NOT_SUPPORTED);
}

TEST_F(AfpIfs, AsksForAVolumesOwnPassword)
{
    // Without it, ERROR_INVALID_PASSWORD tells NET USE to ask; the logon's is never sent as the volume's.
    EXPECT_EQ(attach("afp://alice@mac/Secret"), ERROR_INVALID_PASSWORD);
    EXPECT_EQ(fake.Count("FPOpenVol Secret"), 1u);
    EXPECT_EQ(attach("afp://alice@mac/Secret", "Alice123", "", "wrong"), ERROR_INVALID_PASSWORD);
    ASSERT_EQ(attach("afp://alice@mac/Secret", "Alice123", "", "pw"), 0);
    EXPECT_EQ(fake.Count("FPOpenVol Secret with a password"), 2u);
    EXPECT_TRUE(told("has a password"));
}

TEST_F(AfpIfs, ListsComposedNamesWithAliasesAndAttributes)
{
    ASSERT_EQ(attach(), 0);

    std::vector<Found> root = list("X:\\*");
    Found             *f;

    ASSERT_NE(f = in(root, "Long file name.txt"), nullptr);
    EXPECT_EQ(f->short_name, "LONGFI~1.TXT");
    EXPECT_EQ(f->attributes, FS_ATTR_ARCHIVE);
    EXPECT_EQ(f->size, 14u);

    // 2026-12-24 12:00:00 UTC, the server's clock the same as DOS64's.
    EXPECT_EQ(f->modified.year, 2026);
    EXPECT_EQ(f->modified.hour, 12);
    EXPECT_EQ(f->modified.minute, 0);

    ASSERT_NE(f = in(root, "Sub Dir"), nullptr);
    EXPECT_EQ(f->attributes, FS_ATTR_DIRECTORY);

    // A decomposed name is shown composed.
    EXPECT_NE(in(root, "Caf\xc3\xa9 cr\xc3\xa8me.txt"), nullptr);

    ASSERT_NE(f = in(root, "Invisible.txt"), nullptr);
    EXPECT_EQ(f->attributes, FS_ATTR_ARCHIVE | FS_ATTR_HIDDEN);
    ASSERT_NE(f = in(root, ".dotfile"), nullptr);
    EXPECT_EQ(f->attributes, FS_ATTR_ARCHIVE | FS_ATTR_HIDDEN);
    ASSERT_NE(f = in(root, "System file"), nullptr);
    EXPECT_EQ(f->attributes, FS_ATTR_ARCHIVE | FS_ATTR_SYSTEM);
    ASSERT_NE(f = in(root, "Locked.txt"), nullptr);
    EXPECT_EQ(f->attributes, FS_ATTR_ARCHIVE | FS_ATTR_READ_ONLY);
    ASSERT_NE(f = in(root, "Not mine.txt"), nullptr);
    EXPECT_EQ(f->attributes, FS_ATTR_ARCHIVE | FS_ATTR_READ_ONLY);  // FPUnixPrivs: the user may not write it.

    // A name DOS cannot take is shown by its alias alone; the resource fork's length is not the file's.
    EXPECT_EQ(in(root, "Icon\r"), nullptr);
    EXPECT_EQ(in(root, "a/b slash"), nullptr);
    EXPECT_NE(in(root, "ICON_~1"), nullptr);
    EXPECT_NE(in(root, "A_BSLA~1"), nullptr);
    EXPECT_EQ(read("X:\\A_BSLA~1"), "slash");
    ASSERT_NE(f = in(root, "Mac file.txt"), nullptr);
    EXPECT_EQ(f->size, 12u);

    // A listing longer than one reply takes several.
    EXPECT_EQ(list("X:\\Many\\*", 0).size(), 120u);
    EXPECT_GE(fake.Count("FPEnumerateExt2"), 4u);

    // An unchanged directory is listed once; a changed one again.
    size_t before = fake.Count("FPEnumerateExt2");

    list("X:\\Sub Dir\\*");
    list("X:\\Sub Dir\\*");
    EXPECT_EQ(fake.Count("FPEnumerateExt2"), before + 2);  // The second tells there are no more.
    fake.Add(fake.Find(2, "Sub Dir"), "added elsewhere.txt", false, "x");
    EXPECT_EQ(list("X:\\Sub Dir\\*", 0).size(), 2u);

    // Names are found without regard to case.
    EXPECT_EQ(read("X:\\long FILE name.TXT"), "Hello from AFP");
    EXPECT_EQ(read("X:\\sub dir\\INNER.TXT"), "inner");
}

TEST_F(AfpIfs, TakesTheServersClockOffsetAway)
{
    fake.server_time += 3600 + 20;  // The server's clock an hour ahead, and 20 seconds, which do not count.
    ASSERT_EQ(attach(), 0);

    std::vector<Found> root = list("X:\\*");
    Found             *f    = in(root, "Long file name.txt");

    ASSERT_NE(f, nullptr);
    EXPECT_EQ(f->modified.hour, 11);

    // Times written have it added back.
    ifs_target t;
    fs_time    when = {2026, 1, 2, 3, 4, 5, 0};

    target(t, "X:\\empty.txt");
    ASSERT_EQ(ifs_set_info(&t, nullptr, &when, nullptr, nullptr), FS_OK);
    EXPECT_EQ(fake.nodes[fake.Find(2, "empty.txt")].modified, 820638245 + 3600);
}

TEST_F(AfpIfs, ReplacingAFileTruncatesItsDataForkInPlace)
{
    ASSERT_EQ(attach(), 0);

    ASSERT_EQ(write("X:\\Mac file.txt", "Rewritten by DOS64"), FS_OK);

    const FakeAfpServer::Node &n = fake.At(mac_file);

    EXPECT_EQ(n.data, "Rewritten by DOS64");
    EXPECT_EQ(n.resource, 4096u);
    EXPECT_EQ(std::memcmp(n.finder, "TEXTttxt", 8), 0);
    EXPECT_EQ(fake.Count("FPSetForkParms 0"), 1u);
    EXPECT_EQ(fake.Count("FPDelete Mac file.txt"), 0u);

    // A new file is a soft create; one that differs only in case opens the one there.
    ASSERT_EQ(write("X:\\New file.txt", "new"), FS_OK);
    EXPECT_EQ(fake.Count("FPCreateFile New file.txt"), 1u);
    EXPECT_EQ(fake.nodes[fake.Find(2, "New file.txt")].data, "new");
    ASSERT_EQ(write("X:\\LONG FILE NAME.TXT", "replaced"), FS_OK);
    EXPECT_EQ(fake.nodes[fake.Find(2, "Long file name.txt")].data, "replaced");

    for(const std::string &call : fake.calls) EXPECT_EQ(call.find("FPCreateFile hard"), std::string::npos);

    // A new name with an accent goes decomposed.
    ASSERT_EQ(write("X:\\Ni\xc3\xb1o.txt", "n"), FS_OK);
    EXPECT_NE(fake.Find(2, "Nin\xcc\x83o.txt"), 0u);
}

TEST_F(AfpIfs, ReadsAndWritesInPiecesOfTheServersQuantum)
{
    fake.quantum = 4624;
    ASSERT_EQ(attach(), 0);

    std::string data = read("X:\\big.bin");

    ASSERT_EQ(data.size(), 200000u);
    EXPECT_EQ(data, fake.nodes[big].data);

    // A server that gives fewer bytes than asked, before the end and without kFPEOFErr, is asked for the rest.
    ifs_file          file;
    std::vector<char> buffer(100000);
    size_t            done = 0;

    fake.read_max = 30000;
    ASSERT_EQ(open("X:\\big.bin", file), FS_OK);
    ASSERT_EQ(ifs_read(&file, buffer.data(), buffer.size(), &done), FS_OK);
    EXPECT_EQ(done, buffer.size());
    EXPECT_EQ(std::string(buffer.data(), done), fake.nodes[big].data.substr(0, done));
    ifs_close(&file, FS_CL_FORSYS);
    fake.read_max = 0xFFFFFFFF;

    std::string written(50000, 'w');

    for(size_t i = 0; i < written.size(); i++) written[i] = (char)('a' + i % 26);

    ASSERT_EQ(write("X:\\written.bin", written), FS_OK);
    EXPECT_EQ(fake.nodes[fake.Find(2, "written.bin")].data, written);
    EXPECT_GE(fake.Count("FPWriteExt"), 11u);
}

TEST_F(AfpIfs, CreatesRenamesMovesAndDeletes)
{
    ASSERT_EQ(attach(), 0);

    ifs_target t, to;

    target(t, "X:\\New Folder");
    ASSERT_EQ(ifs_mkdir(&t), FS_OK);
    EXPECT_EQ(fake.Count("FPCreateDir New Folder"), 1u);
    ASSERT_EQ(write("X:\\New Folder\\a.txt", "a"), FS_OK);

    // A renamed directory keeps its ID, and its entries where they were.
    target(t, "X:\\New Folder");
    target(to, "X:\\Renamed Folder");
    ASSERT_EQ(ifs_move(&t, &to), FS_OK);
    EXPECT_EQ(read("X:\\Renamed Folder\\a.txt"), "a");

    // Moving a file keeps its forks and Finder information.
    target(t, "X:\\Mac file.txt");
    target(to, "X:\\Renamed Folder\\Moved.txt");
    ASSERT_EQ(ifs_move(&t, &to), FS_OK);
    EXPECT_EQ(fake.At(mac_file).name, "Moved.txt");
    EXPECT_EQ(fake.At(mac_file).resource, 4096u);
    EXPECT_EQ(read("X:\\Renamed Folder\\Moved.txt"), "Classic text");

    // A rename never replaces a file; it may change a name's case.
    target(t, "X:\\Renamed Folder\\a.txt");
    target(to, "X:\\EMPTY.TXT");
    EXPECT_EQ(ifs_move(&t, &to), FS_EXISTS);
    target(to, "X:\\Renamed Folder\\A.TXT");
    ASSERT_EQ(ifs_move(&t, &to), FS_OK);
    EXPECT_NE(fake.Find(fake.Find(2, "Renamed Folder"), "A.TXT"), 0u);

    target(t, "X:\\Renamed Folder");
    EXPECT_EQ(ifs_rmdir(&t), FS_NOT_EMPTY);

    target(t, "X:\\Renamed Folder\\A.TXT");
    ASSERT_EQ(ifs_delete(&t), FS_OK);
    target(t, "X:\\Renamed Folder\\Moved.txt");
    ASSERT_EQ(ifs_delete(&t), FS_OK);
    target(t, "X:\\Renamed Folder");
    ASSERT_EQ(ifs_rmdir(&t), FS_OK);
    EXPECT_EQ(fake.Find(2, "Renamed Folder"), 0u);

    // A locked file is refused, as access denied; a name longer than the server takes, as too long.
    target(t, "X:\\Locked.txt");
    EXPECT_EQ(ifs_delete(&t), FS_LOCKED);
}

TEST_F(AfpIfs, SetsTheFindersFlagsAsAttributes)
{
    ASSERT_EQ(attach(), 0);

    ifs_target t;
    uint32_t   id = fake.Find(2, "empty.txt");

    target(t, "X:\\empty.txt");
    ASSERT_EQ(ifs_set_attributes(&t, FS_ATTR_READ_ONLY | FS_ATTR_ARCHIVE), FS_OK);
    EXPECT_EQ(fake.nodes[id].attributes, AFP_ATTR_WRITE_INHIBIT | AFP_ATTR_RENAME_INHIBIT | AFP_ATTR_DELETE_INHIBIT);

    fs_entry entry;

    ASSERT_EQ(info("X:\\empty.txt", entry), FS_OK);
    EXPECT_EQ(entry.attributes, FS_ATTR_READ_ONLY | FS_ATTR_ARCHIVE);

    // A read-only file is not opened to write.
    ifs_file file;

    EXPECT_EQ(open("X:\\empty.txt", file, DOS64_OPEN_WRITE), FS_LOCKED);

    ASSERT_EQ(ifs_set_attributes(&t, FS_ATTR_HIDDEN | FS_ATTR_SYSTEM | FS_ATTR_ARCHIVE), FS_OK);
    EXPECT_EQ(fake.nodes[id].attributes, AFP_ATTR_INVISIBLE | AFP_ATTR_SYSTEM);
    EXPECT_GE(fake.Count("FPSetFileParms"), 3u);

    // A directory's are FPSetDirParms'.
    target(t, "X:\\Sub Dir");
    ASSERT_EQ(ifs_set_attributes(&t, FS_ATTR_DIRECTORY | FS_ATTR_HIDDEN), FS_OK);
    EXPECT_EQ(fake.nodes[fake.Find(2, "Sub Dir")].attributes, AFP_ATTR_INVISIBLE);
    EXPECT_EQ(fake.Count("FPSetDirParms"), 1u);

    // A file created read-only is writable through its creator's open, and read-only after it.
    ASSERT_EQ(write("X:\\Made read-only.txt", "ro", FS_ATTR_READ_ONLY), FS_OK);

    uint32_t made = fake.Find(2, "Made read-only.txt");

    EXPECT_EQ(fake.nodes[made].data, "ro");
    EXPECT_TRUE(fake.nodes[made].attributes & AFP_ATTR_WRITE_INHIBIT);
}

TEST_F(AfpIfs, SharingModesAreTheServersDenyModes)
{
    ASSERT_EQ(attach(), 0);

    ifs_file a, b;

    ASSERT_EQ(open("X:\\big.bin", a, DOS64_OPEN_READ | DOS64_OPEN_SHARE_DENY_WRITE), FS_OK);
    EXPECT_EQ(open("X:\\big.bin", b, DOS64_OPEN_READ_WRITE | DOS64_OPEN_SHARE_DENY_NONE), FS_SHARING_VIOLATION);
    ASSERT_EQ(open("X:\\big.bin", b, DOS64_OPEN_READ | DOS64_OPEN_SHARE_DENY_NONE), FS_OK);
    ifs_close(&b, FS_CL_FORSYS);
    ifs_close(&a, FS_CL_FORSYS);
    ASSERT_EQ(open("X:\\big.bin", b, DOS64_OPEN_READ_WRITE | DOS64_OPEN_SHARE_DENY_NONE), FS_OK);
    ifs_close(&b, FS_CL_FORSYS);
    EXPECT_TRUE(fake.forks.empty());
}

TEST_F(AfpIfs, LocksAreTheServersCheckedAmongDos64sOwnFirst)
{
    ASSERT_EQ(attach(), 0);

    ifs_file a, b;
    char     buffer[16];
    size_t   done = 0;

    ASSERT_EQ(open("X:\\big.bin", a, DOS64_OPEN_READ_WRITE | DOS64_OPEN_SHARE_DENY_NONE), FS_OK);
    ASSERT_EQ(open("X:\\big.bin", b, DOS64_OPEN_READ_WRITE | DOS64_OPEN_SHARE_DENY_NONE), FS_OK);
    EXPECT_TRUE(ifs_remote_locks(&a));

    ASSERT_EQ(ifs_file_lock(&a, 100, 50, true), FS_OK);
    EXPECT_EQ(fake.locks.size(), 1u);

    // An overlapping range is refused by DOS64 itself, any open's; a range elsewhere is the server's.
    process = 0x300000004ull;
    EXPECT_EQ(ifs_file_lock(&b, 120, 10, true), FS_LOCK_VIOLATION);
    EXPECT_EQ(fake.Count("FPByteRangeLock"), 1u);
    ASSERT_EQ(ifs_file_lock(&b, 200, 10, true), FS_OK);

    // Another open's read of locked bytes is refused.
    b.fsi.sfi_positionl = 110;
    EXPECT_EQ(ifs_read(&b, buffer, sizeof(buffer), &done), FS_LOCK_VIOLATION);

    // An unlock names a range exactly.
    EXPECT_EQ(ifs_file_lock(&b, 200, 5, false), FS_LOCK_VIOLATION);
    ASSERT_EQ(ifs_file_lock(&b, 200, 10, false), FS_OK);
    EXPECT_EQ(fake.Count("FPByteRangeLock unlock"), 1u);

    // A process's locks go with its last handle of the file, and the rest with the file's last close.
    ASSERT_EQ(ifs_file_lock(&b, 300, 10, true), FS_OK);
    ifs_close(&b, FS_CL_FORPROC);
    EXPECT_EQ(fake.Count("FPByteRangeLock unlock"), 2u);
    ifs_close(&b, FS_CL_FORSYS);
    process = 0x100000002ull;
    ifs_close(&a, FS_CL_FORSYS);
    EXPECT_TRUE(fake.locks.empty());
}

TEST_F(AfpIfs, ANameTheCodePageCannotSpellKeepsItsNameAndHasAnAliasThatOpensIt)
{
    const std::string alpha = "\xce\x91\xce\xbb\xcf\x86\xce\xb1.txt";

    ASSERT_EQ(attach(), 0);

    // DOS64's own calls get the name as it is; a listing in code page 850, which lacks Greek, shows the alias (D392).
    std::vector<Found> greek = list("X:\\Greek\\*", 0);

    ASSERT_EQ(greek.size(), 1u);
    EXPECT_EQ(greek[0].name, alpha);
    ASSERT_FALSE(greek[0].short_name.empty());
    EXPECT_EQ(greek[0].short_name.find('?'), std::string::npos);
    EXPECT_FALSE(nls_codepage_spells_utf8(nls_codepage_find(850), nullptr, alpha.data(), alpha.size()));
    EXPECT_TRUE(nls_codepage_spells_utf8(nls_codepage_find(850), nullptr, greek[0].short_name.data(),
                                         greek[0].short_name.size()));
    EXPECT_EQ(read("X:\\Greek\\" + greek[0].short_name), "alpha");
    EXPECT_EQ(read("X:\\Greek\\" + alpha), "alpha");

    // Code page 737 has the name's letters, which a listing then shows.
    unsigned short greek_page = 737;

    codepage = 737;
    ifs_fsctl_all(FSCTL_FUNC_CODEPAGE, &greek_page, sizeof(greek_page));
    greek = list("X:\\Greek\\*", 0);
    ASSERT_EQ(greek.size(), 1u);
    EXPECT_EQ(greek[0].name, alpha);
    EXPECT_TRUE(nls_codepage_spells_utf8(nls_codepage_find(737), nullptr, alpha.data(), alpha.size()));
    codepage = 850;
}

TEST_F(AfpIfs, SpeaksAfp2WithLongNamesInTheCodePagesMacEncoding)
{
    fake.versions = {"AFPVersion 2.1", "AFP2.2"};
    fake.afp3     = false;
    fake.Add(2, "Caf\x8E cr\x8Fme.txt", false, "mac roman");  // Mac Roman
    fake.volumes[0].attributes = 0;

    ASSERT_EQ(attach(), 0);

    std::vector<Found> root = list("X:\\*");

    EXPECT_NE(in(root, "Caf\xc3\xa9 cr\xc3\xa8me.txt"), nullptr);
    EXPECT_EQ(read("X:\\Caf\xc3\xa9 cr\xc3\xa8me.txt"), "mac roman");
    EXPECT_GE(fake.Count("FPEnumerate"), 1u);
    EXPECT_EQ(fake.Count("FPEnumerateExt2"), 0u);

    ASSERT_EQ(write("X:\\A\xc3\xb1o.txt", "year"), FS_OK);
    EXPECT_NE(fake.Find(2, "A\x96o.txt"), 0u);
    EXPECT_EQ(fake.Count("FPWrite"), 1u);

    // A Long Name holds 31 bytes.
    EXPECT_EQ(write("X:\\A name longer than thirty-one bytes.txt", "x"), FS_NAME_INVALID);

    dos64_net_use_info use_info;
    unsigned short     length = sizeof(use_info);

    ASSERT_EQ(ifs_attach_info(hvpb, &use_info, &length), 0);
    EXPECT_EQ(use_info.dialect, 0x0202);

    // A change of the code page reads the names in its encoding: Mac Cyrillic for 866.
    unsigned short cyrillic = 866;

    codepage = 866;
    ifs_fsctl_all(FSCTL_FUNC_CODEPAGE, &cyrillic, sizeof(cyrillic));
    root = list("X:\\*");
    EXPECT_EQ(in(root, "Caf\xc3\xa9 cr\xc3\xa8me.txt"), nullptr);
    codepage = 850;
}

TEST_F(AfpIfs, ReconnectsWithTheSessionTokenKeepingOpenFiles)
{
    ASSERT_EQ(attach(), 0);

    ifs_file file;
    char     buffer[5];
    size_t   done = 0;

    ASSERT_EQ(open("X:\\big.bin", file, DOS64_OPEN_READ | DOS64_OPEN_SHARE_DENY_WRITE), FS_OK);
    fake.DropConnections();

    ASSERT_EQ(ifs_read(&file, buffer, sizeof(buffer), &done), FS_OK);
    EXPECT_EQ(done, 5u);
    EXPECT_EQ(fake.Count("FPDisconnectOldSession"), 1u);
    EXPECT_EQ(fake.Count("FPOpenFork big.bin"), 1u);
    EXPECT_TRUE(told("connected again, its open files kept"));
    ifs_close(&file, FS_CL_FORSYS);
    EXPECT_TRUE(fake.forks.empty());
}

TEST_F(AfpIfs, ReconnectsWithoutATokenReopeningWhatHadNoDenyModes)
{
    fake.flags &= ~AFP_SRVR_RECONNECT;
    ASSERT_EQ(attach(), 0);
    EXPECT_EQ(fake.Count("FPGetSessionToken"), 0u);

    ifs_file plain, denying;
    char     buffer[5];
    size_t   done = 0;

    ASSERT_EQ(open("X:\\big.bin", plain, DOS64_OPEN_READ | DOS64_OPEN_SHARE_DENY_NONE), FS_OK);
    ASSERT_EQ(open("X:\\Long file name.txt", denying, DOS64_OPEN_READ | DOS64_OPEN_SHARE_DENY_WRITE), FS_OK);
    fake.DropConnections();

    ASSERT_EQ(ifs_read(&plain, buffer, sizeof(buffer), &done), FS_OK);
    EXPECT_EQ(fake.Count("FPOpenVol Projects"), 2u);
    EXPECT_EQ(fake.Count("FPOpenFork big.bin"), 2u);
    EXPECT_EQ(ifs_read(&denying, buffer, sizeof(buffer), &done), FS_NOT_READY);
    ifs_close(&denying, FS_CL_FORSYS);
    ifs_close(&plain, FS_CL_FORSYS);

    // A listing after it is the new session's.
    EXPECT_FALSE(list("X:\\*").empty());
}

TEST_F(AfpIfs, TicklesAnIdleSessionAndTakesTheServersAttentions)
{
    ASSERT_EQ(attach(), 0);
    ASSERT_TRUE(timer_function != nullptr);

    // Not before 30 seconds of silence.
    timer_function(timer_context);
    EXPECT_EQ(fake.Count("DSITickle"), 0u);
    ticks += 30000;
    timer_function(timer_context);
    EXPECT_EQ(fake.Count("DSITickle"), 1u);

    // A message's attention comes with a reply: the message is fetched and logged.
    fake.attention = AFP_ATTENTION_MESSAGE;
    fake.message   = "Maintenance at noon";
    list("X:\\Sub Dir\\*");
    EXPECT_TRUE(told("says: Maintenance at noon"));

    // The don't-reconnect bit keeps a lost connection lost.
    fake.attention = AFP_ATTENTION_SHUTDOWN | AFP_ATTENTION_DONT_RECONNECT | 5;
    list("X:\\Many\\*");
    EXPECT_TRUE(told("shuts down in 5 minutes"));
    fake.DropConnections();

    fs_entry entry;

    EXPECT_EQ(info("X:\\Sub Dir\\inner.txt", entry), FS_NOT_READY);
    EXPECT_TRUE(told("asked not to be reconnected"));
}

TEST_F(AfpIfs, NetViewListsTheVolumes)
{
    dos64_net_use use;

    std::memset(&use, 0, sizeof(use));
    use.size = sizeof(use);
    std::strcpy(use.unc, "afp://mac");

    dos64_net_share shares[4];
    unsigned long   length = 0;

    ASSERT_EQ(ifs_fsctl_fsd(&afp, FSCTL_FUNC_NET_VIEW, &use, sizeof(use), shares, sizeof(shares), &length), 0);
    ASSERT_EQ(length, 2 * sizeof(dos64_net_share));
    EXPECT_STREQ(shares[0].name, "Projects");
    EXPECT_EQ(shares[0].type, (uint32_t)DOS64_SHARE_DISK);
    EXPECT_STREQ(shares[1].name, "Secret");
    EXPECT_STREQ(shares[1].remark, "Has a volume password");
    EXPECT_EQ(fake.Count("FPLogin guest"), 1u);

    // The URL's user, with NET's password.
    std::strcpy(use.unc, "afp://alice@mac:548/");
    std::strcpy(use.password, "Alice123");
    ASSERT_EQ(ifs_fsctl_fsd(&afp, FSCTL_FUNC_NET_VIEW, &use, sizeof(use), shares, sizeof(shares), &length), 0);
    EXPECT_EQ(fake.Count("FPLogin Cleartxt Passwrd alice"), 1u);

    std::strcpy(use.unc, "afp://mac/Projects");
    EXPECT_NE(ifs_fsctl_fsd(&afp, FSCTL_FUNC_NET_VIEW, &use, sizeof(use), shares, sizeof(shares), &length), 0);
}

TEST_F(AfpIfs, NetTimeTellsTheServersClock)
{
    uint64_t      filetime = 0;
    unsigned long length   = 0;

    // A guest's session, without a drive of the server's.
    ASSERT_EQ(ifs_fsctl_fsd(&afp, FSCTL_FUNC_NET_SERVER_TIME, (void *)"afp://mac", 10, &filetime, 8, &length), 0);
    EXPECT_EQ(length, 8u);
    EXPECT_EQ(filetime, (uint64_t)(851426553ll + 946684800ll + 11644473600ll) * 10000000ull);

    // A drive's session, when there is one.
    ASSERT_EQ(attach(), 0);
    fake.uams = {"Cleartxt Passwrd"};
    ASSERT_EQ(ifs_fsctl_fsd(&afp, FSCTL_FUNC_NET_SERVER_TIME, (void *)"afp://mac", 10, &filetime, 8, &length), 0);
}

TEST_F(AfpIfs, NetPasswordIsFPChangePassword)
{
    dos64_net_password change;

    std::memset(&change, 0, sizeof(change));
    change.size = sizeof(change);
    std::strcpy(change.server, "afp://mac");
    std::strcpy(change.user, "alice");
    std::strcpy(change.old_password, "Alice123");
    std::strcpy(change.new_password, "Newpass1");

    ASSERT_EQ(ifs_fsctl_fsd(&afp, FSCTL_FUNC_NET_PASSWORD, &change, sizeof(change), nullptr, 0, nullptr), 0);
    EXPECT_EQ(fake.users["alice"], "Newpass1");
    EXPECT_EQ(fake.Count("FPChangePassword Cleartxt Passwrd"), 1u);

    // The old password must be the user's; a server without kSupportsChgPwd changes none.
    EXPECT_EQ(ifs_fsctl_fsd(&afp, FSCTL_FUNC_NET_PASSWORD, &change, sizeof(change), nullptr, 0, nullptr),
              DOS64_E_NETWORK_ACCESS_DENIED);
    std::strcpy(change.old_password, "Newpass1");
    fake.flags &= ~AFP_SRVR_CHANGE_PASSWORD;
    EXPECT_EQ(ifs_fsctl_fsd(&afp, FSCTL_FUNC_NET_PASSWORD, &change, sizeof(change), nullptr, 0, nullptr),
              ERROR_NOT_SUPPORTED);
}

TEST_F(AfpIfs, AttachesADirectoryBelowTheVolume)
{
    ASSERT_EQ(attach("afp://alice@mac/Projects/Sub%20Dir"), 0);

    std::vector<Found> root = list("X:\\*");

    ASSERT_EQ(root.size(), 1u);
    EXPECT_EQ(root[0].name, "inner.txt");
    ifs_release(hvpb);
    hvpb = 0;

    ASSERT_EQ(attach("mac:Projects/Sub Dir/", ""), 0);
    EXPECT_EQ(read("X:\\inner.txt"), "inner");
    ifs_release(hvpb);
    hvpb = 0;

    EXPECT_EQ(attach("mac:Projects/Nowhere", ""), DOS64_E_BAD_NETWORK_NAME);
}