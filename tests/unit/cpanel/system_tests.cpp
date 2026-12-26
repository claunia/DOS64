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
 * @file system_tests.cpp
 * @brief Host tests of CPANEL's System category: the directive reading, the validation and the CONFIG.SYS edits.
 */

#include <cstdio>
#include <cstring>
#include <string>

#include <unistd.h>

#include <gtest/gtest.h>

#include <dos64.h>

#include "../../../apps/cpanel/system.h"

namespace
{
int      alert_count = 0;
uint32_t power_flags = DOS64_POWER_CAN_SLEEP;
}  // namespace

extern "C"
{
    const char *cp_strings[CP_STR_COUNT] = {};

    dos64_pib *dos64_get_pib(void) { return NULL; }

    int64_t dos64_set_power_timers(const dos64_power_timers *timers, dos64_power_timers *old)
    {
        (void)timers;

        if(old)
        {
            memset(old, 0, sizeof(*old));
            old->size  = sizeof(*old);
            old->flags = power_flags;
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
    char config[80], config_backup[80];

    TempFiles()
    {
        static int counter = 0;
        int        id      = counter++;

        snprintf(config, sizeof(config), "/tmp/dos64-cpanel-system-%d-%d-config.sys", (int)getpid(), id);
        snprintf(config_backup, sizeof(config_backup), "%s.bak", config);

        for(const char *path : {config, config_backup}) std::remove(path);
    }

    ~TempFiles()
    {
        for(const char *path : {config, config_backup}) std::remove(path);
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

    bool open() { return cp_system_open_paths(&system_state, config, config_backup); }

    static bool exists(const char *path)
    {
        FILE *f = std::fopen(path, "rb");
        if(!f) return false;
        std::fclose(f);
        return true;
    }
};

class SystemTest : public ::testing::Test
{
protected:
    TempFiles       files;
    cpanel_category cat;

    void SetUp() override
    {
        cp_system_close(&system_state);
        alert_count = 0;
        power_flags = DOS64_POWER_CAN_SLEEP;
        memset(&cat, 0, sizeof(cat));
        cat.tab_count = 12;
        cat.tab_rows  = 3;
        cat.w         = 480;
        cat.h         = 380;

        cp_strings[CP_STR_SYSTEM_LASTDRIVE_DEFAULT] = "Z:  every letter (the default)";
        cp_strings[CP_STR_SYSTEM_NUMBER_INVALID] = "%s must be a number from %lu to %lu,\nor nothing for DOS64's own.";
        cp_strings[CP_STR_SYSTEM_HOSTNAME_INVALID] = "A name has 1 to 63 letters, digits and hyphens, and\nneither "
                                                     "starts nor ends with a hyphen.\nLeave it empty for DOS64.";
        cp_strings[CP_STR_SYSTEM_MOUSE_INVALID]        = "%s must be from 1 to 100, or empty for 50.";
        cp_strings[CP_STR_SYSTEM_MOUSE_ACROSS_NAME]    = "The speed across";
        cp_strings[CP_STR_SYSTEM_MOUSE_DOWN_NAME]      = "The speed down";
        cp_strings[CP_STR_SYSTEM_MOUSE_THRESHOLD_NAME] = "The double speed threshold";
        cp_strings[CP_STR_SYSTEM_POWER_INVALID]        = "%s must be from 1 to 1440 minutes,\nor empty for never.";
        cp_strings[CP_STR_SYSTEM_POWER_DISK_NAME]      = "The disks' time";
        cp_strings[CP_STR_SYSTEM_POWER_MONITOR_NAME]   = "The monitor's time";
        cp_strings[CP_STR_SYSTEM_POWER_SLEEP_NAME]     = "The time to sleep";
        cp_strings[CP_STR_SYSTEM_POWER_OFF_NAME]       = "The time to switch off";
        cp_strings[CP_STR_SYSTEM_CANNOT_SLEEP]         = "This computer cannot sleep:\nleave the time to sleep empty.";
    }

    void TearDown() override
    {
        cp_system_close(&system_state);

        for(int id = CP_STR_SYSTEM_LASTDRIVE_DEFAULT; id <= CP_STR_SYSTEM_CANNOT_SLEEP; id++) cp_strings[id] = nullptr;
    }
};
}  // namespace

TEST_F(SystemTest, ReadsEveryDirectiveAsConfigureDoes)
{
    const std::string config =
        "REM keep\r\nBREAK=ON\r\nBUFFERS=40,2\r\nFILES=100\r\nHOSTNAME=my-pc\r\nLASTDRIVE=M:\r\n"
        "NUMLOCK=on\r\nMOUSE=60,40,50,3\r\nPOWERSAVE=DISK:10,OFF:0\r\nSHELL=C:\\COMMAND.COM /P\r\n"
        "SWITCHES=/F /N\r\nDOS=HIGH\r\nSTACKS=9,256\r\n";

    files.write(files.config, config);
    ASSERT_TRUE(files.open());

    EXPECT_STREQ(system_state.cur.break_, "ON");
    EXPECT_STREQ(system_state.cur.buffers, "40");  // the secondary cache's number is ignored
    EXPECT_STREQ(system_state.cur.files, "100");
    EXPECT_STREQ(system_state.cur.hostname, "my-pc");
    EXPECT_STREQ(system_state.cur.lastdrive, "M");  // without its colon
    EXPECT_STREQ(system_state.cur.numlock, "ON");   // upper case, as the words are read
    EXPECT_STREQ(system_state.cur.mouse[0], "60");
    EXPECT_STREQ(system_state.cur.mouse[1], "40");
    EXPECT_STREQ(system_state.cur.mouse[2], "");  // 50 is the default, shown empty
    EXPECT_EQ(system_state.cur.profile, 2u);
    EXPECT_STREQ(system_state.cur.power[0], "10");
    EXPECT_STREQ(system_state.cur.power[3], "");  // OFF:0 is never, shown empty
    EXPECT_STREQ(system_state.cur.shell, "C:\\COMMAND.COM /P");
    EXPECT_TRUE(system_state.cur.fast);
    EXPECT_TRUE(system_state.cur.no_prompt);
    EXPECT_FALSE(system_state.cur.conventional);
    EXPECT_TRUE(system_state.ignored_present);
    EXPECT_TRUE(system_state.can_sleep);
}

TEST_F(SystemTest, UnchangedApplyLeavesTheFileAlone)
{
    const std::string config = "REM keep\r\nBREAK=ON\r\nFILES=100\r\nMOUSE=60,40,50,3\r\nSWITCHES=/F /N\r\n";

    files.write(files.config, config);
    ASSERT_TRUE(files.open());

    EXPECT_EQ(cp_system_apply(nullptr, nullptr), 0);
    EXPECT_EQ(files.read(files.config), config);
    EXPECT_FALSE(files.exists(files.config_backup));
    EXPECT_EQ(alert_count, 0);
}

TEST_F(SystemTest, ApplyWritesTheChangesAndKeepsTheBackup)
{
    const std::string config = "REM keep\r\nBREAK=OFF\r\nFILES=60\r\nDOS=HIGH\r\nSWITCHES=/K\r\n";

    files.write(files.config, config);
    ASSERT_TRUE(files.open());

    strcpy(system_state.cur.break_, "ON");
    strcpy(system_state.cur.files, "100");
    strcpy(system_state.cur.lastdrive, "M");
    strcpy(system_state.cur.numlock, "ON");
    system_state.cur.fast           = true;  // /F added to the existing /K
    system_state.cur.remove_ignored = true;

    ASSERT_EQ(cp_system_apply(nullptr, nullptr), 0);

    EXPECT_EQ(files.read(files.config),
              "REM keep\r\nBREAK=ON\r\nFILES=100\r\nSWITCHES=/F /K\r\nLASTDRIVE=M\r\nNUMLOCK=ON\r\n");
    EXPECT_EQ(files.read(files.config_backup), config);
}

TEST_F(SystemTest, MouseAndPowerLinesKeepOnlyWhatIsSet)
{
    const std::string config = "REM keep\r\nMOUSE=60,40\r\nPOWERSAVE=DISK:10\r\n";

    files.write(files.config, config);
    ASSERT_TRUE(files.open());

    // Only the profile changes: the sensitivities stay as they were, and the threshold is left empty.
    system_state.cur.profile = 2;
    strcpy(system_state.cur.power[0], "");
    strcpy(system_state.cur.power[2], "20");

    ASSERT_EQ(cp_system_apply(nullptr, nullptr), 0);

    EXPECT_EQ(files.read(files.config), "REM keep\r\nMOUSE=60,40,,3\r\nPOWERSAVE=SLEEP:20\r\n");
}

TEST_F(SystemTest, DefaultsRemoveTheirLines)
{
    const std::string config = "REM keep\r\nBREAK=ON\r\nFILES=100\r\nNUMLOCK=ON\r\nMOUSE=60\r\nPOWERSAVE=DISK:10\r\n";

    files.write(files.config, config);
    ASSERT_TRUE(files.open());

    strcpy(system_state.cur.break_, "OFF");
    strcpy(system_state.cur.files, "");
    strcpy(system_state.cur.numlock, "");
    strcpy(system_state.cur.mouse[0], "");
    strcpy(system_state.cur.power[0], "");

    ASSERT_EQ(cp_system_apply(nullptr, nullptr), 0);

    EXPECT_EQ(files.read(files.config), "REM keep\r\n");
}

TEST_F(SystemTest, InvalidValuesWriteNothing)
{
    const std::string config = "REM keep\r\nFILES=100\r\n";

    files.write(files.config, config);
    ASSERT_TRUE(files.open());

    strcpy(system_state.cur.buffers, "0");
    EXPECT_EQ(cp_system_apply(nullptr, nullptr), 1);
    EXPECT_EQ(files.read(files.config), config);
    EXPECT_FALSE(files.exists(files.config_backup));

    strcpy(system_state.cur.buffers, "");
    strcpy(system_state.cur.files, "5");
    EXPECT_EQ(cp_system_apply(nullptr, nullptr), 1);

    strcpy(system_state.cur.files, "100");
    strcpy(system_state.cur.hostname, "-bad");
    EXPECT_EQ(cp_system_apply(nullptr, nullptr), 1);

    strcpy(system_state.cur.hostname, "");
    strcpy(system_state.cur.mouse[0], "101");
    EXPECT_EQ(cp_system_apply(nullptr, nullptr), 1);

    strcpy(system_state.cur.mouse[0], "");
    strcpy(system_state.cur.power[0], "1441");
    EXPECT_EQ(cp_system_apply(nullptr, nullptr), 1);

    // A sleep time on a computer that cannot sleep is refused, too; the kernel's answer is read at open.
    strcpy(system_state.cur.power[0], "");
    power_flags = 0;
    ASSERT_TRUE(files.open());
    strcpy(system_state.cur.power[2], "10");
    EXPECT_EQ(cp_system_apply(nullptr, nullptr), 1);

    EXPECT_EQ(alert_count, 6);
    EXPECT_EQ(files.read(files.config), config);
    EXPECT_FALSE(files.exists(files.config_backup));
}

TEST_F(SystemTest, SyncCopiesFieldsRadiosListsAndChecks)
{
    files.write(files.config, "REM keep\r\nDOS=HIGH\r\n");
    ASSERT_TRUE(files.open());

    sap_object objs[20];

    ASSERT_EQ(cp_system_build(nullptr, &cat, CP_SYSTEM_TAB_BUFFERS, objs, 20), 5);
    strcpy(system_state.fields[CP_SYSTEM_FIELD_BUFFERS].text, "200");
    cp_system_sync(nullptr, &cat, CP_SYSTEM_TAB_BUFFERS, objs, 5);
    EXPECT_STREQ(system_state.cur.buffers, "200");

    ASSERT_EQ(cp_system_build(nullptr, &cat, CP_SYSTEM_TAB_BREAK, objs, 20), 6);
    objs[4].state = 0;
    objs[5].state = SAP_OBJ_STATE_CHECKED;
    cp_system_sync(nullptr, &cat, CP_SYSTEM_TAB_BREAK, objs, 6);
    EXPECT_STREQ(system_state.cur.break_, "ON");

    ASSERT_EQ(cp_system_build(nullptr, &cat, CP_SYSTEM_TAB_NUMLOCK, objs, 20), 7);
    objs[4].state = 0;
    objs[5].state = 0;
    objs[6].state = SAP_OBJ_STATE_CHECKED;
    cp_system_sync(nullptr, &cat, CP_SYSTEM_TAB_NUMLOCK, objs, 7);
    EXPECT_STREQ(system_state.cur.numlock, "OFF");

    ASSERT_EQ(cp_system_build(nullptr, &cat, CP_SYSTEM_TAB_LASTDRIVE, objs, 20), 5);
    system_state.list.selected = 12;  // 'Z' - 12 = 'N'
    cp_system_sync(nullptr, &cat, CP_SYSTEM_TAB_LASTDRIVE, objs, 5);
    EXPECT_STREQ(system_state.cur.lastdrive, "N");
    system_state.list.selected = 0;
    cp_system_sync(nullptr, &cat, CP_SYSTEM_TAB_LASTDRIVE, objs, 5);
    EXPECT_STREQ(system_state.cur.lastdrive, "");

    ASSERT_EQ(cp_system_build(nullptr, &cat, CP_SYSTEM_TAB_SWITCHES, objs, 20), 7);
    objs[4].state = SAP_OBJ_STATE_CHECKED;
    cp_system_sync(nullptr, &cat, CP_SYSTEM_TAB_SWITCHES, objs, 7);
    EXPECT_TRUE(system_state.cur.fast);

    ASSERT_EQ(cp_system_build(nullptr, &cat, CP_SYSTEM_TAB_IGNORED, objs, 20), 5);
    objs[4].state = SAP_OBJ_STATE_CHECKED;
    cp_system_sync(nullptr, &cat, CP_SYSTEM_TAB_IGNORED, objs, 5);
    EXPECT_TRUE(system_state.cur.remove_ignored);
}

TEST_F(SystemTest, IgnoredTabShowsANoteWhenThereIsNothingToRemove)
{
    files.write(files.config, "REM keep\r\n");
    ASSERT_TRUE(files.open());

    EXPECT_FALSE(system_state.ignored_present);

    sap_object objs[20];
    EXPECT_EQ(cp_system_build(nullptr, &cat, CP_SYSTEM_TAB_IGNORED, objs, 20), 4);
}

TEST_F(SystemTest, ALongShellLineSurvivesAnUneditedOk)
{
    const std::string shell  = "SHELL=C:\\COMMAND.COM /P /E:512 /MSG /K " + std::string(70, 'x');
    const std::string config = "REM keep\r\n" + shell + "\r\n";

    files.write(files.config, config);
    ASSERT_TRUE(files.open());

    EXPECT_EQ(strlen(system_state.cur.shell), shell.size() - strlen("SHELL="));
    EXPECT_EQ(strlen(system_state.fields[CP_SYSTEM_FIELD_SHELL].text), 79u);  // the field shows what fits

    EXPECT_EQ(cp_system_apply(nullptr, nullptr), 0);
    EXPECT_EQ(files.read(files.config), config);  // unedited, the long line is not truncated
    EXPECT_FALSE(files.exists(files.config_backup));
}