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
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program. If not, see <https://www.gnu.org/licenses/>.
 */
/**
 * @file disks_tests.cpp
 * @brief Host tests of CPANEL's Disks category: the IFS= lines, delete protection, MIRROR, XDF and disk security.
 */

#include <cctype>
#include <cstdio>
#include <cstring>
#include <string>

#include <unistd.h>

#include <gtest/gtest.h>

#include <dos64.h>

#include "../../../apps/cpanel/disks.h"

namespace
{
int alert_count = 0;

bool        stub_floppy              = false;
bool        stub_secured             = false;
int64_t     stub_security_set_result = 0;
char        stub_master[16]          = "secret";
int         security_set_calls       = 0;
char        security_set_master[16], security_set_new_master[16], security_set_new_user[16];
bool        security_set_saw_login = true;  ///< Whether CONFIG.SYS already had LOGIN when the action ran.
std::string config_path;
}  // namespace

extern "C"
{
    const char *cp_strings[CP_STR_COUNT] = {};

    dos64_pib *dos64_get_pib(void) { return NULL; }

    int64_t dos64_ioctl(int64_t handle, unsigned function, uint64_t argument)
    {
        if(function != DOS64_IOCTL_FLOPPY_INFO || !stub_floppy) return -1;

        dos64_floppy_info *info = (dos64_floppy_info *)(uintptr_t)argument;

        memset(info, 0, sizeof(*info));
        info->drive_type = 4;
        (void)handle;
        return 0;
    }

    int64_t dos64_security_get(dos64_security_info *info)
    {
        memset(info, 0, sizeof(*info));
        info->on = stub_secured ? 1 : 0;
        return 0;
    }

    int64_t dos64_security_key(const char *key)
    { return dos64_stricmp(key, stub_master) ? DOS64_SECURITY_USER : DOS64_SECURITY_MASTER; }

    int64_t dos64_security_set(const char *master, const char *new_master, const char *new_user)
    {
        security_set_calls++;
        snprintf(security_set_master, sizeof(security_set_master), "%s", master ? master : "");
        snprintf(security_set_new_master, sizeof(security_set_new_master), "%s", new_master ? new_master : "");
        snprintf(security_set_new_user, sizeof(security_set_new_user), "%s", new_user ? new_user : "");

        // The action runs before any file is written: CONFIG.SYS cannot have LOGIN yet.
        FILE *f                = fopen(config_path.c_str(), "rb");
        security_set_saw_login = false;

        if(f)
        {
            char   buffer[512];
            size_t size;

            while((size = fread(buffer, 1, sizeof(buffer), f)) > 0)
                for(size_t i = 0; i + 5 <= size; i++)
                    if(!memcmp(buffer + i, "LOGIN", 5)) security_set_saw_login = true;

            fclose(f);
        }

        return stub_security_set_result;
    }

    // Never called by the tests, which hand the state its driver list; stubs for the linker.
    int64_t dos64_find_first(const char *pattern, unsigned attributes, dos64_find_data *data)
    {
        (void)pattern;
        (void)attributes;
        (void)data;
        return -1;
    }

    int64_t dos64_find_next(int64_t search, dos64_find_data *data)
    {
        (void)search;
        (void)data;
        return -1;
    }

    int64_t dos64_find_close(int64_t search)
    {
        (void)search;
        return -1;
    }

    int64_t dos64_get_drive_info(int drive, dos64_drive_info *info)
    {
        (void)drive;
        (void)info;
        return -1;
    }

    int dos64_stricmp(const char *a, const char *b)
    {
        while(*a && *b)
        {
            int ca = toupper((unsigned char)*a), cb = toupper((unsigned char)*b);

            if(ca != cb) return ca - cb;

            a++;
            b++;
        }

        return toupper((unsigned char)*a) - toupper((unsigned char)*b);
    }

    int dos64_strnicmp(const char *a, const char *b, size_t count)
    {
        for(size_t i = 0; i < count; i++)
        {
            int ca = toupper((unsigned char)a[i]), cb = toupper((unsigned char)b[i]);

            if(ca != cb || !a[i]) return ca - cb;
        }

        return 0;
    }

    int sap_dialog_alert(sap_handle *h, int icon, const char *text, const char *buttons, int default_button)
    {
        (void)h;
        (void)icon;
        (void)text;
        (void)buttons;
        (void)default_button;
        alert_count++;
        return 0;
    }

    void cpanel_set_object(sap_object *obj, int kind, int x, int y, int w, int h, const char *text, uintptr_t value,
                           int flags)
    {
        memset(obj, 0, sizeof(*obj));
        obj->kind  = kind;
        obj->flags = flags;
        obj->x     = x;
        obj->y     = y;
        obj->w     = w;
        obj->h     = h;
        obj->text  = text;
        obj->value = value;
    }
}

namespace
{
struct TempFiles
{
    char config[80], config_backup[80], autoexec[80], autoexec_backup[80], undelete[80], undelete_backup[80];

    TempFiles()
    {
        static int counter = 0;
        int        id      = counter++;

        snprintf(config, sizeof(config), "/tmp/dos64-cpanel-disks-%d-%d-config.sys", (int)getpid(), id);
        snprintf(config_backup, sizeof(config_backup), "%s.bak", config);
        snprintf(autoexec, sizeof(autoexec), "/tmp/dos64-cpanel-disks-%d-%d-autoexec.bat", (int)getpid(), id);
        snprintf(autoexec_backup, sizeof(autoexec_backup), "%s.bak", autoexec);
        snprintf(undelete, sizeof(undelete), "/tmp/dos64-cpanel-disks-%d-%d-undelete.ini", (int)getpid(), id);
        snprintf(undelete_backup, sizeof(undelete_backup), "%s.bak", undelete);

        for(const char *path : {config, config_backup, autoexec, autoexec_backup, undelete, undelete_backup})
            std::remove(path);

        config_path = config;
    }

    ~TempFiles()
    {
        for(const char *path : {config, config_backup, autoexec, autoexec_backup, undelete, undelete_backup})
            std::remove(path);
    }

    static void write(const char *path, const std::string &content)
    {
        FILE *f = std::fopen(path, "wb");
        ASSERT_NE(f, nullptr);
        ASSERT_EQ(std::fwrite(content.data(), 1, content.size(), f), content.size());
        ASSERT_EQ(std::fclose(f), 0);
    }

    static std::string read(const char *path)
    {
        FILE *f = std::fopen(path, "rb");
        EXPECT_NE(f, nullptr);
        if(!f) return "";

        std::string out;
        char        buffer[512];
        size_t      size;

        while((size = std::fread(buffer, 1, sizeof(buffer), f)) > 0) out.append(buffer, size);

        std::fclose(f);
        return out;
    }

    static bool exists(const char *path)
    {
        FILE *f = std::fopen(path, "rb");
        if(!f) return false;
        std::fclose(f);
        return true;
    }
};

class DisksTest : public ::testing::Test
{
protected:
    TempFiles       files;
    cpanel_category cat;

    void SetUp() override
    {
        cp_disks_close(&disks_state);
        alert_count              = 0;
        stub_floppy              = false;
        stub_secured             = false;
        stub_security_set_result = 0;
        strcpy(stub_master, "secret");
        security_set_calls     = 0;
        security_set_saw_login = true;
        memset(&cat, 0, sizeof(cat));
        cat.tab_count = 7;
        cat.tab_rows  = 2;
        cat.w         = 480;
        cat.h         = 340;

        cp_strings[CP_STR_HW_MARK_SET]             = "[X]";
        cp_strings[CP_STR_HW_MARK_CLEAR]           = "[ ]";
        cp_strings[CP_STR_HW_TOGGLE]               = "&Check / clear";
        cp_strings[CP_STR_NET_NO]                  = "&No";
        cp_strings[CP_STR_BTN_OK]                  = "OK";
        cp_strings[CP_STR_DISK_FSDS_LINE1]         = "line";
        cp_strings[CP_STR_DISK_FSDS_LINE2]         = "line";
        cp_strings[CP_STR_DISK_FSDS_LINE3]         = "line";
        cp_strings[CP_STR_DISK_PROTECT_LINE1]      = "line";
        cp_strings[CP_STR_DISK_PROTECT_LINE2]      = "line";
        cp_strings[CP_STR_DISK_PROTECT_LINE3]      = "line";
        cp_strings[CP_STR_DISK_MIRROR_LINE1]       = "line";
        cp_strings[CP_STR_DISK_MIRROR_LINE2]       = "line";
        cp_strings[CP_STR_DISK_MIRROR_LINE3]       = "line";
        cp_strings[CP_STR_DISK_XDF_LINE1]          = "line";
        cp_strings[CP_STR_DISK_XDF_LINE2]          = "line";
        cp_strings[CP_STR_DISK_XDF_LINE3]          = "line";
        cp_strings[CP_STR_DISK_SEC_LINE1]          = "line";
        cp_strings[CP_STR_DISK_SEC_LINE2]          = "line";
        cp_strings[CP_STR_DISK_SEC_LINE3]          = "line";
        cp_strings[CP_STR_DISK_MASTER_LINE1]       = "line";
        cp_strings[CP_STR_DISK_MASTER_LINE2]       = "line";
        cp_strings[CP_STR_DISK_MASTER_LINE3]       = "line";
        cp_strings[CP_STR_DISK_KEYS_LINE1]         = "line";
        cp_strings[CP_STR_DISK_KEYS_LINE2]         = "line";
        cp_strings[CP_STR_DISK_KEYS_LINE3]         = "line";
        cp_strings[CP_STR_DISK_FSDS_LABEL]         = "File system drivers to load:";
        cp_strings[CP_STR_DISK_BOOT_SUFFIX]        = "the boot drive's";
        cp_strings[CP_STR_DISK_PROTECT_LABEL]      = "Protect deleted files with:";
        cp_strings[CP_STR_DISK_PROTECT_NONE]       = "&None: only while nothing is written over them";
        cp_strings[CP_STR_DISK_PROTECT_SENTRY]     = "Delete &Sentry: deleted files kept in \\SENTRY";
        cp_strings[CP_STR_DISK_PROTECT_TRACKER]    = "Delete &Tracker: where deleted files were";
        cp_strings[CP_STR_DISK_DRIVES_LABEL]       = "Drives, as C: D:";
        cp_strings[CP_STR_DISK_DAYS_LABEL]         = "Days, from 0 to 999:";
        cp_strings[CP_STR_DISK_PERCENT_LABEL]      = "Percentage, 1 to 100:";
        cp_strings[CP_STR_DISK_MIRROR_LABEL]       = "Save the drives' system area at start-up:";
        cp_strings[CP_STR_DISK_MIRROR_YES]         = "&Yes: MIRROR in AUTOEXEC.BAT";
        cp_strings[CP_STR_DISK_XDF_LABEL]          = "Use XDF diskettes from start-up:";
        cp_strings[CP_STR_DISK_XDF_YES]            = "&Yes: XDF in AUTOEXEC.BAT";
        cp_strings[CP_STR_DISK_NO_FLOPPY]          = "No floppy drive: the kernel finds none.";
        cp_strings[CP_STR_DISK_SEC_OFF_LABEL]      = "Security is off:";
        cp_strings[CP_STR_DISK_SEC_ON_LABEL]       = "Security is on:";
        cp_strings[CP_STR_DISK_SEC_OFF_LEAVE]      = "&Leave it off";
        cp_strings[CP_STR_DISK_SEC_OFF_ON]         = "&Turn it on, with the keys typed on the Keys tab";
        cp_strings[CP_STR_DISK_SEC_ON_KEEP]        = "&Keep it as it is";
        cp_strings[CP_STR_DISK_SEC_ON_CHANGE]      = "&Change its keys";
        cp_strings[CP_STR_DISK_SEC_ON_OFF]         = "&Turn it off";
        cp_strings[CP_STR_DISK_MASTER_LABEL]       = "Master Key now:";
        cp_strings[CP_STR_DISK_NO_MASTER]          = "Security is off or kept as it is: no key is needed.";
        cp_strings[CP_STR_DISK_NEW_MASTER_LABEL]   = "New Master Key:";
        cp_strings[CP_STR_DISK_AGAIN_MASTER_LABEL] = "Master Key again:";
        cp_strings[CP_STR_DISK_NEW_USER_LABEL]     = "New User Key:";
        cp_strings[CP_STR_DISK_AGAIN_USER_LABEL]   = "User Key again:";
        cp_strings[CP_STR_DISK_NO_KEYS]            = "Turn security on, or choose to change its keys, first.";
        cp_strings[CP_STR_DISK_DRIVES_INVALID]     = "Give the drives by their letters, as C: D:.";
        cp_strings[CP_STR_DISK_DAYS_INVALID]       = "The days must be a number from 0 to 999.";
        cp_strings[CP_STR_DISK_PERCENT_INVALID]    = "The percentage must be a number from 1 to 100.";
        cp_strings[CP_STR_DISK_KEY_INVALID]  = "Keys are 1 to 12 letters, digits, apostrophes, underscores or hyphens.";
        cp_strings[CP_STR_DISK_MASTER_AGAIN] = "The Master Key typed again is not the same.";
        cp_strings[CP_STR_DISK_USER_AGAIN]   = "The User Key typed again is not the same.";
        cp_strings[CP_STR_DISK_USER_MASTER]  = "The User Key must not be the Master Key.";
        cp_strings[CP_STR_DISK_MASTER_WRONG] = "That is not the Master Key.";
        cp_strings[CP_STR_DISK_SEC_NOT_SUPPORTED] = "Disk security needs DOS64 started from a partitioned disk.";
        cp_strings[CP_STR_DISK_SEC_WRONG_MASTER]  = "The Master Key was not right; security is as it was.";
        cp_strings[CP_STR_DISK_SEC_BAD_KEY]       = "A key was not valid; security is as it was.";
        cp_strings[CP_STR_DISK_SEC_WRITE_FAILED]  = "The disk could not be written; security may be as it was.";
        cp_strings[CP_STR_DISK_SEC_OFF_DONE]      = "Disk security turned off.";
        cp_strings[CP_STR_DISK_SEC_KEYS_DONE]     = "Disk security's keys changed";
        cp_strings[CP_STR_DISK_SEC_ON_DONE]       = "Disk security turned on.";
    }

    void TearDown() override
    {
        cp_disks_close(&disks_state);
        for(int i = 1; i < CP_STR_COUNT; i++) cp_strings[i] = nullptr;
    }

    /** Opens the three files with their contents; the driver list is the test's to hand over. */
    void open_files(const std::string &config, const std::string &autoexec, const std::string &undelete)
    {
        TempFiles::write(files.config, config);
        TempFiles::write(files.autoexec, autoexec);
        TempFiles::write(files.undelete, undelete);
        ASSERT_TRUE(cp_disks_open_files(&disks_state, files.config, files.config_backup, files.autoexec,
                                        files.autoexec_backup, files.undelete, files.undelete_backup, "C:\\DOS64"));
    }

    void add_fsd(const char *name)
    { snprintf(disks_state.fsd_names[disks_state.fsd_count++], sizeof(disks_state.fsd_names[0]), "%s", name); }

    int build(int tab, sap_object *objs, int cap = 20) { return cp_disks_build(nullptr, &cat, tab, objs, cap); }
};
}  // namespace

TEST_F(DisksTest, ReadsProtectionAsConfigureDoes)
{
    open_files("REM keep\r\n", "UNDELETE /LOAD\r\n",
               "[sentry.drives]\r\nC=\r\nD=\r\n[configuration]\r\ndays=10\r\npercentage=30\r\n");
    cp_disks_read_settings(&disks_state);

    EXPECT_EQ(disks_state.protect, (unsigned)CP_DISK_PROTECT_SENTRY);
    EXPECT_STREQ(disks_state.drives, "C: D:");
    EXPECT_STREQ(disks_state.days, "10");
    EXPECT_STREQ(disks_state.percent, "30");

    open_files("REM keep\r\n", "UNDELETE /LOAD\r\n", "[mirror.drives]\r\nE=\r\n");
    cp_disks_read_settings(&disks_state);

    EXPECT_EQ(disks_state.protect, (unsigned)CP_DISK_PROTECT_TRACKER);
    EXPECT_STREQ(disks_state.drives, "E:");

    // Without UNDELETE /LOAD, no protection, and UNDELETE's own defaults.
    open_files("REM keep\r\n", "REM keep\r\n", "[sentry.drives]\r\nC=\r\n");
    cp_disks_read_settings(&disks_state);

    EXPECT_EQ(disks_state.protect, (unsigned)CP_DISK_PROTECT_NONE);
    EXPECT_STREQ(disks_state.drives, "C:");
    EXPECT_STREQ(disks_state.days, "7");
    EXPECT_STREQ(disks_state.percent, "20");
}

TEST_F(DisksTest, ReadsMirrorAsConfigureDoes)
{
    open_files("REM keep\r\n", "MIRROR C: D: /U\r\n", "");
    cp_disks_read_settings(&disks_state);

    EXPECT_EQ(disks_state.mirror, 1u);
    EXPECT_STREQ(disks_state.mirror_drives, "C: D:");
    EXPECT_STREQ(disks_state.mirror_rest, "/U");

    open_files("REM keep\r\n", "REM keep\r\n", "");
    cp_disks_read_settings(&disks_state);

    EXPECT_EQ(disks_state.mirror, 0u);
    EXPECT_STREQ(disks_state.mirror_drives, "C:");
}

TEST_F(DisksTest, FsdChecksBootDriveAndToggle)
{
    open_files("IFS=C:\\DOS64\\CDFS.IFS\r\n", "REM keep\r\n", "");
    add_fsd("CDFS.IFS");
    add_fsd("FAT.IFS");
    add_fsd("UDF.IFS");
    strcpy(disks_state.boot_fsd, "FAT.IFS");
    cp_disks_read_settings(&disks_state);

    ASSERT_EQ(disks_state.fsd_count, 3u);
    EXPECT_TRUE(disks_state.fsd_checks[0]);   // CDFS.IFS, loaded
    EXPECT_TRUE(disks_state.fsd_checks[1]);   // FAT.IFS, the boot drive's
    EXPECT_FALSE(disks_state.fsd_checks[2]);  // UDF.IFS

    sap_object objs[20];

    ASSERT_EQ(build(CP_DISK_TAB_FSDS, objs), 6);
    EXPECT_NE(strstr(disks_state.fsd_list_text, "[X] CDFS.IFS"), nullptr);
    EXPECT_NE(strstr(disks_state.fsd_list_text, "[X] FAT.IFS (the boot drive's)"), nullptr);
    EXPECT_NE(strstr(disks_state.fsd_list_text, "[ ] UDF.IFS"), nullptr);

    // The Check/clear button flips the selected driver's mark.
    disks_state.fsd_list.selected = 2;
    cp_disks_sync(nullptr, &cat, CP_DISK_TAB_FSDS, objs, 6);
    EXPECT_EQ(disks_state.fsd_selected, 2);

    cp_disks_command(nullptr, &cat, CP_DISK_TAB_FSDS, CP_CMD_BASE);
    EXPECT_TRUE(disks_state.fsd_checks[2]);
}

TEST_F(DisksTest, ApplyAddsAndRemovesIfsLines)
{
    open_files("IFS=C:\\DOS64\\CDFS.IFS\r\n", "REM keep\r\n", "");
    add_fsd("CDFS.IFS");
    add_fsd("FAT.IFS");
    add_fsd("UDF.IFS");
    strcpy(disks_state.boot_fsd, "FAT.IFS");
    cp_disks_read_settings(&disks_state);

    // UDF.IFS checked: its line goes before CDFS.IFS's, which takes the discs with both file systems.
    disks_state.fsd_checks[2] = true;
    disks_state.fsd_checks[0] = false;  // CDFS.IFS out
    disks_state.fsd_checks[1] = false;  // the boot drive's: clearing it changes nothing

    ASSERT_EQ(cp_disks_apply(nullptr, nullptr), 0);
    EXPECT_EQ(TempFiles::read(files.config), "IFS=C:\\DOS64\\UDF.IFS\r\n");
}

TEST_F(DisksTest, ApplyWritesProtection)
{
    open_files("REM keep\r\n", "REM keep\r\n", "[configuration]\r\ndays=7\r\npercentage=20\r\n");
    cp_disks_read_settings(&disks_state);

    disks_state.protect = CP_DISK_PROTECT_SENTRY;
    strcpy(disks_state.drives, "C: D:");
    strcpy(disks_state.days, "10");
    strcpy(disks_state.percent, "30");

    ASSERT_EQ(cp_disks_apply(nullptr, nullptr), 0);

    const std::string ini = TempFiles::read(files.undelete);

    EXPECT_NE(ini.find("[sentry.drives]"), std::string::npos);
    EXPECT_NE(ini.find("C="), std::string::npos);
    EXPECT_NE(ini.find("D="), std::string::npos);
    EXPECT_NE(ini.find("days=10"), std::string::npos);
    EXPECT_NE(ini.find("percentage=30"), std::string::npos);
    EXPECT_EQ(ini.find("days=7"), std::string::npos);
    EXPECT_EQ(TempFiles::read(files.autoexec), "REM keep\r\nUNDELETE /LOAD\r\n");

    // Back to none: the drives' entries and UNDELETE /LOAD go.
    open_files("REM keep\r\n", TempFiles::read(files.autoexec), ini);
    cp_disks_read_settings(&disks_state);

    ASSERT_EQ(disks_state.protect, (unsigned)CP_DISK_PROTECT_SENTRY);

    disks_state.protect = CP_DISK_PROTECT_NONE;

    ASSERT_EQ(cp_disks_apply(nullptr, nullptr), 0);
    EXPECT_EQ(TempFiles::read(files.autoexec), "REM keep\r\n");
    EXPECT_EQ(TempFiles::read(files.undelete).find("C="), std::string::npos);
}

TEST_F(DisksTest, ApplyWritesMirrorAndXdf)
{
    stub_floppy = true;
    open_files("REM keep\r\n", "MIRROR C: /U\r\n", "");
    cp_disks_read_settings(&disks_state);

    ASSERT_EQ(disks_state.mirror, 1u);
    EXPECT_STREQ(disks_state.mirror_rest, "/U");
    EXPECT_TRUE(disks_state.floppy);

    strcpy(disks_state.mirror_drives, "C: D:");
    disks_state.xdf = 1;

    ASSERT_EQ(cp_disks_apply(nullptr, nullptr), 0);
    EXPECT_EQ(TempFiles::read(files.autoexec), "MIRROR C: D: /U\r\nXDF\r\n");

    // Taken out again.
    open_files("REM keep\r\n", TempFiles::read(files.autoexec), "");
    cp_disks_read_settings(&disks_state);

    disks_state.mirror = 0;
    disks_state.xdf    = 0;

    ASSERT_EQ(cp_disks_apply(nullptr, nullptr), 0);
    EXPECT_EQ(TempFiles::read(files.autoexec), "");
}

TEST_F(DisksTest, SecurityActionRunsBeforeAnyFileWrite)
{
    open_files("REM keep\r\n", "REM keep\r\n", "");
    cp_disks_read_settings(&disks_state);

    ASSERT_FALSE(disks_state.secured);

    disks_state.security = CP_DISK_SECURITY_ON;
    strcpy(disks_state.new_master, "master1");
    strcpy(disks_state.again_master, "master1");
    strcpy(disks_state.new_user, "user1");
    strcpy(disks_state.again_user, "user1");

    ASSERT_EQ(cp_disks_apply(nullptr, nullptr), 0);

    EXPECT_EQ(security_set_calls, 1);
    EXPECT_STREQ(security_set_master, "");  // turning on needs no current Master Key
    EXPECT_STREQ(security_set_new_master, "master1");
    EXPECT_STREQ(security_set_new_user, "user1");
    EXPECT_FALSE(security_set_saw_login);  // no file was written when the action ran
    EXPECT_NE(TempFiles::read(files.config).find("INSTALL=C:\\DOS64\\LOGIN.EXE C:\\DOS64"), std::string::npos);
    EXPECT_EQ(alert_count, 1);                 // the note that security is on
    EXPECT_STREQ(disks_state.new_master, "");  // the keys are wiped
}

TEST_F(DisksTest, SecurityFailuresWriteNothing)
{
    // The Master Key typed is not the disk's: refused before any action.
    stub_secured = true;
    open_files("REM keep\r\n", "REM keep\r\n", "");
    cp_disks_read_settings(&disks_state);

    ASSERT_TRUE(disks_state.secured);

    disks_state.security = CP_DISK_SECURITY_OFF;
    strcpy(disks_state.master, "wrong");

    EXPECT_EQ(cp_disks_apply(nullptr, nullptr), 1);
    EXPECT_EQ(security_set_calls, 0);
    EXPECT_EQ(TempFiles::read(files.config), "REM keep\r\n");

    // The right Master Key, but the disk refuses the action: still no file written.
    strcpy(disks_state.master, "secret");
    stub_security_set_result = -DOS64_E_INVALID_PASSWORD;

    EXPECT_EQ(cp_disks_apply(nullptr, nullptr), 1);
    EXPECT_EQ(security_set_calls, 1);
    EXPECT_EQ(TempFiles::read(files.config), "REM keep\r\n");
    EXPECT_EQ(TempFiles::read(files.autoexec), "REM keep\r\n");
    EXPECT_STREQ(disks_state.master, "");  // wiped after the attempt

    // Bad new keys: refused before the action.
    stub_security_set_result = 0;
    disks_state.security     = CP_DISK_SECURITY_ON;
    strcpy(disks_state.new_master, "master1");
    strcpy(disks_state.again_master, "master2");

    EXPECT_EQ(cp_disks_apply(nullptr, nullptr), 1);
    EXPECT_EQ(security_set_calls, 1);

    strcpy(disks_state.again_master, "master1");
    strcpy(disks_state.new_user, "master1");
    strcpy(disks_state.again_user, "master1");

    EXPECT_EQ(cp_disks_apply(nullptr, nullptr), 1);  // the User Key must not be the Master Key
    EXPECT_EQ(security_set_calls, 1);

    strcpy(disks_state.new_user, "bad key");
    strcpy(disks_state.again_user, "bad key");

    EXPECT_EQ(cp_disks_apply(nullptr, nullptr), 1);  // a space is not valid in a key
    EXPECT_EQ(security_set_calls, 1);
    EXPECT_EQ(TempFiles::read(files.config), "REM keep\r\n");
}

TEST_F(DisksTest, BadDrivesDaysAndPercentWriteNothing)
{
    open_files("REM keep\r\n", "REM keep\r\n", "[configuration]\r\ndays=7\r\npercentage=20\r\n");
    cp_disks_read_settings(&disks_state);

    disks_state.protect = CP_DISK_PROTECT_SENTRY;
    strcpy(disks_state.drives, "1:");
    EXPECT_EQ(cp_disks_apply(nullptr, nullptr), 1);

    strcpy(disks_state.drives, "C:");
    strcpy(disks_state.days, "1000");
    EXPECT_EQ(cp_disks_apply(nullptr, nullptr), 1);

    strcpy(disks_state.days, "7");
    strcpy(disks_state.percent, "0");
    EXPECT_EQ(cp_disks_apply(nullptr, nullptr), 1);

    strcpy(disks_state.percent, "20");
    disks_state.protect = CP_DISK_PROTECT_NONE;
    disks_state.mirror  = 1;
    strcpy(disks_state.mirror_drives, "1:");
    EXPECT_EQ(cp_disks_apply(nullptr, nullptr), 1);

    EXPECT_EQ(alert_count, 4);
    EXPECT_EQ(TempFiles::read(files.config), "REM keep\r\n");
    EXPECT_EQ(TempFiles::read(files.autoexec), "REM keep\r\n");
    EXPECT_EQ(TempFiles::read(files.undelete), "[configuration]\r\ndays=7\r\npercentage=20\r\n");
}

TEST_F(DisksTest, SyncCopiesFieldsAndRadios)
{
    open_files("REM keep\r\n", "REM keep\r\n", "");
    cp_disks_read_settings(&disks_state);

    sap_object objs[20];

    ASSERT_EQ(build(CP_DISK_TAB_PROTECT, objs), 13);
    strcpy(disks_state.fields[CP_DISK_FIELD_DRIVES].text, "D:");
    objs[4].state = 0;
    objs[5].state = SAP_OBJ_STATE_CHECKED;
    cp_disks_sync(nullptr, &cat, CP_DISK_TAB_PROTECT, objs, 13);
    EXPECT_STREQ(disks_state.drives, "D:");
    EXPECT_EQ(disks_state.protect, (unsigned)CP_DISK_PROTECT_SENTRY);

    ASSERT_EQ(build(CP_DISK_TAB_SECURITY, objs), 6);  // security off: two radios
    objs[4].state = 0;
    objs[5].state = SAP_OBJ_STATE_CHECKED;
    cp_disks_sync(nullptr, &cat, CP_DISK_TAB_SECURITY, objs, 6);
    EXPECT_EQ(disks_state.security, (unsigned)CP_DISK_SECURITY_ON);
}

TEST_F(DisksTest, ConditionalTabsShowNotes)
{
    open_files("REM keep\r\n", "REM keep\r\n", "");
    cp_disks_read_settings(&disks_state);

    sap_object objs[20];

    EXPECT_EQ(build(CP_DISK_TAB_XDF, objs), 4);  // no floppy drive
    EXPECT_STREQ(objs[3].text, "No floppy drive: the kernel finds none.");

    EXPECT_EQ(build(CP_DISK_TAB_MASTER, objs), 4);  // security off
    EXPECT_STREQ(objs[3].text, "Security is off or kept as it is: no key is needed.");

    EXPECT_EQ(build(CP_DISK_TAB_KEYS, objs), 4);  // security kept as it is
    EXPECT_STREQ(objs[3].text, "Turn security on, or choose to change its keys, first.");

    stub_floppy = true;
    cp_disks_read_settings(&disks_state);
    EXPECT_EQ(build(CP_DISK_TAB_XDF, objs), 6);

    disks_state.secured  = true;
    disks_state.security = CP_DISK_SECURITY_ON;
    EXPECT_EQ(build(CP_DISK_TAB_MASTER, objs), 5);
    EXPECT_EQ(objs[4].kind, SAP_OBJ_FIELD);
    EXPECT_TRUE(objs[4].flags & SAP_OBJ_FLAG_SECRET);  // The Master Key is never shown as typed (D431).
    EXPECT_EQ(build(CP_DISK_TAB_KEYS, objs), 11);
    for(int i = 0; i < 4; i++)
        EXPECT_TRUE(objs[4 + i * 2].flags & SAP_OBJ_FLAG_SECRET);  // The keys are never shown as typed (D431).
    EXPECT_EQ(build(CP_DISK_TAB_SECURITY, objs), 7);  // security on: three radios
}

TEST_F(DisksTest, RowsLandInsideTheReturnedCount)
{
    open_files("REM keep\r\n", "REM keep\r\n", "");
    cp_disks_read_settings(&disks_state);

    sap_object objs[20];

    // Every row's label and field are inside the count the tab returns, below the radios and clear of them.
    ASSERT_EQ(build(CP_DISK_TAB_PROTECT, objs), 13);
    EXPECT_EQ(objs[7].kind, SAP_OBJ_TEXT);
    EXPECT_EQ(objs[8].kind, SAP_OBJ_FIELD);
    EXPECT_EQ(objs[11].kind, SAP_OBJ_TEXT);
    EXPECT_EQ(objs[12].kind, SAP_OBJ_FIELD);
    EXPECT_EQ(objs[12].value, (uintptr_t)&disks_state.fields[CP_DISK_FIELD_PERCENT]);
    EXPECT_GT(objs[7].y, objs[6].y + objs[6].h);
    EXPECT_GT(objs[9].y, objs[8].y + objs[8].h);
    EXPECT_GT(objs[11].y, objs[10].y + objs[10].h);

    ASSERT_EQ(build(CP_DISK_TAB_MIRROR, objs), 8);
    EXPECT_EQ(objs[6].kind, SAP_OBJ_TEXT);
    EXPECT_EQ(objs[7].kind, SAP_OBJ_FIELD);
    EXPECT_EQ(objs[7].value, (uintptr_t)&disks_state.fields[CP_DISK_FIELD_MIRROR_DRIVES]);
    EXPECT_GT(objs[6].y, objs[5].y + objs[5].h);

    disks_state.secured  = true;
    disks_state.security = CP_DISK_SECURITY_ON;
    ASSERT_EQ(build(CP_DISK_TAB_MASTER, objs), 5);
    EXPECT_EQ(objs[3].kind, SAP_OBJ_TEXT);
    EXPECT_EQ(objs[4].kind, SAP_OBJ_FIELD);

    ASSERT_EQ(build(CP_DISK_TAB_KEYS, objs), 11);
    for(int i = 0; i < 4; i++)
    {
        EXPECT_EQ(objs[3 + i * 2].kind, SAP_OBJ_TEXT);
        EXPECT_EQ(objs[4 + i * 2].kind, SAP_OBJ_FIELD);
        if(i) EXPECT_GT(objs[3 + i * 2].y, objs[2 + i * 2].y + objs[2 + i * 2].h);
    }
}