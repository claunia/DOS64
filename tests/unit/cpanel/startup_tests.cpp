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
 * @file startup_tests.cpp
 * @brief Host tests of CPANEL's Start-up category: MIXER /LOAD, JOYSTICK /LOAD and Sapphire last in AUTOEXEC.BAT.
 */

#include <cctype>
#include <cstdio>
#include <cstring>
#include <string>

#include <unistd.h>

#include <gtest/gtest.h>

#include <dos64.h>

#include "../../../apps/cpanel/startup.h"

namespace
{
int alert_count = 0;
}  // namespace

extern "C"
{
    const char *cp_strings[CP_STR_COUNT] = {};

    dos64_pib *dos64_get_pib(void) { return NULL; }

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

    // Never called: Start-up has no dialog of its own; stub for dialog.c's linker need.
    int sap_dialog_run(sap_handle *h, sap_object *tree)
    {
        (void)h;
        (void)tree;
        return -1;
    }
}

namespace
{
struct TempFiles
{
    char autoexec[80], autoexec_bak[80], config[80], config_bak[80];

    TempFiles()
    {
        static int counter = 0;
        int        id      = counter++;

        snprintf(autoexec, sizeof(autoexec), "/tmp/dos64-cpanel-start-%d-%d-autoexec.bat", (int)getpid(), id);
        snprintf(autoexec_bak, sizeof(autoexec_bak), "%s.bak", autoexec);
        snprintf(config, sizeof(config), "/tmp/dos64-cpanel-start-%d-%d-config.sys", (int)getpid(), id);
        snprintf(config_bak, sizeof(config_bak), "%s.bak", config);

        for(const char *path : {autoexec, autoexec_bak, config, config_bak}) std::remove(path);
    }

    ~TempFiles()
    {
        for(const char *path : {autoexec, autoexec_bak, config, config_bak}) std::remove(path);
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

class StartupTest : public ::testing::Test
{
protected:
    TempFiles       files;
    cpanel_category cat;

    void SetUp() override
    {
        cp_startup_close(&startup_state);
        alert_count = 0;
        memset(&cat, 0, sizeof(cat));
        cat.tab_count = 3;
        cat.w         = 480;
        cat.h         = 340;

        cp_strings[CP_STR_START_MIXER_LINE1]    = "line";
        cp_strings[CP_STR_START_MIXER_LINE2]    = "line";
        cp_strings[CP_STR_START_MIXER_LINE3]    = "line";
        cp_strings[CP_STR_START_MIXER_LINE4]    = "line";
        cp_strings[CP_STR_START_MIXER_LINE5]    = "line";
        cp_strings[CP_STR_START_MIXER_LABEL]    = "Set the saved volumes at start-up:";
        cp_strings[CP_STR_START_MIXER_NO]       = "&No: every card starts at a volume of 80";
        cp_strings[CP_STR_START_MIXER_YES]      = "&Yes: MIXER /LOAD in AUTOEXEC.BAT";
        cp_strings[CP_STR_START_NO_SOUND]       = "No sound card's driver is loaded, in Hardware.";
        cp_strings[CP_STR_START_JOY_LINE1]      = "line";
        cp_strings[CP_STR_START_JOY_LINE2]      = "line";
        cp_strings[CP_STR_START_JOY_LINE3]      = "line";
        cp_strings[CP_STR_START_JOY_LINE4]      = "line";
        cp_strings[CP_STR_START_JOY_LINE5]      = "line";
        cp_strings[CP_STR_START_JOY_LINE6]      = "line";
        cp_strings[CP_STR_START_JOY_LABEL]      = "Set the saved calibrations at start-up:";
        cp_strings[CP_STR_START_JOY_NO]         = "&No: each device's driver calibrates it";
        cp_strings[CP_STR_START_JOY_YES]        = "&Yes: JOYSTICK /LOAD in AUTOEXEC.BAT";
        cp_strings[CP_STR_START_SAPPHIRE_LINE1] = "line";
        cp_strings[CP_STR_START_SAPPHIRE_LINE2] = "line";
        cp_strings[CP_STR_START_SAPPHIRE_LINE3] = "line";
        cp_strings[CP_STR_START_SAPPHIRE_LINE4] = "line";
        cp_strings[CP_STR_START_SAPPHIRE_LINE5] = "line";
        cp_strings[CP_STR_START_SAPPHIRE_LINE6] = "line";
        cp_strings[CP_STR_START_SAPPHIRE_LABEL] = "Start Sapphire at start-up:";
        cp_strings[CP_STR_START_SAPPHIRE_NO]    = "&No: the command prompt";
        cp_strings[CP_STR_START_SAPPHIRE_YES]   = "&Yes: SAPPHIRE at the end of AUTOEXEC.BAT";
        cp_strings[CP_STR_START_HELP]           = "help";
        cp_strings[CP_STR_BTN_OK]               = "OK";
        cp_strings[CP_STR_BTN_CANCEL]           = "Cancel";
    }

    void TearDown() override
    {
        for(int i = 0; i < CP_STR_COUNT; i++) cp_strings[i] = NULL;
        cp_startup_close(&startup_state);
    }

    void open_files(const std::string &autoexec, const std::string &config)
    {
        if(!autoexec.empty()) TempFiles::write(files.autoexec, autoexec);
        if(!config.empty()) TempFiles::write(files.config, config);

        ASSERT_TRUE(
            cp_startup_open_files(&startup_state, files.autoexec, files.autoexec_bak, files.config, files.config_bak));
        cp_startup_read_settings(&startup_state);
    }
};
}  // namespace

TEST_F(StartupTest, ReadsTheChoicesAndTheSoundCard)
{
    open_files("MIXER /LOAD\r\nJOYSTICK /LOAD\r\nMAXVIEW\r\n", "DEVICE=C:\\DOS64\\AC97.SYS\r\n");

    EXPECT_EQ(startup_state.mixer, 1u);
    EXPECT_EQ(startup_state.joystick, 1u);
    EXPECT_EQ(startup_state.sapphire, 1u);  // a legacy MAXVIEW line counts
    EXPECT_TRUE(startup_state.sound);
    EXPECT_EQ(startup_state.was_mixer, 1u);

    cp_startup_close(&startup_state);
    open_files("REM nothing\r\n", "DEVICE=C:\\DOS64\\NE2000.SYS\r\n");

    EXPECT_EQ(startup_state.mixer, 0u);
    EXPECT_EQ(startup_state.joystick, 0u);
    EXPECT_EQ(startup_state.sapphire, 0u);
    EXPECT_FALSE(startup_state.sound);

    cp_startup_close(&startup_state);
    open_files("SAPPHIRE C:\\DOS64\\SAPPHIRE\\CPANEL.APP\r\n", "");

    EXPECT_EQ(startup_state.sapphire, 1u);  // SAPPHIRE with a program also starts the environment
}

TEST_F(StartupTest, BuildVolumesTabWithAndWithoutSound)
{
    open_files("MIXER /LOAD\r\n", "DEVICE=C:\\DOS64\\HDA.SYS\r\n");

    sap_object objs[12];

    ASSERT_EQ(cp_startup_build(nullptr, &cat, CP_START_TAB_VOLUMES, objs, 12), 8);
    EXPECT_EQ(objs[5].kind, SAP_OBJ_TEXT);
    EXPECT_STREQ(objs[5].text, "Set the saved volumes at start-up:");
    EXPECT_EQ(objs[6].kind, SAP_OBJ_RADIO);
    EXPECT_EQ(objs[6].flags & SAP_OBJ_FLAG_RADIO_GROUP, SAP_OBJ_FLAG_RADIO_GROUP);
    EXPECT_EQ(objs[7].kind, SAP_OBJ_RADIO);
    EXPECT_EQ(objs[7].state & SAP_OBJ_STATE_CHECKED, SAP_OBJ_STATE_CHECKED);  // MIXER /LOAD is there: Yes

    cp_startup_close(&startup_state);
    open_files("", "REM no sound card\r\n");

    ASSERT_EQ(cp_startup_build(nullptr, &cat, CP_START_TAB_VOLUMES, objs, 12), 6);
    EXPECT_STREQ(objs[5].text, "No sound card's driver is loaded, in Hardware.");
}

TEST_F(StartupTest, BuildJoystickAndSapphireTabs)
{
    open_files("JOYSTICK /LOAD\r\n", "");

    sap_object objs[12];

    ASSERT_EQ(cp_startup_build(nullptr, &cat, CP_START_TAB_JOYSTICK, objs, 12), 9);
    EXPECT_STREQ(objs[6].text, "Set the saved calibrations at start-up:");
    EXPECT_EQ(objs[8].state & SAP_OBJ_STATE_CHECKED, SAP_OBJ_STATE_CHECKED);  // Yes

    ASSERT_EQ(cp_startup_build(nullptr, &cat, CP_START_TAB_SAPPHIRE, objs, 12), 9);
    EXPECT_STREQ(objs[6].text, "Start Sapphire at start-up:");
    EXPECT_EQ(objs[7].state & SAP_OBJ_STATE_CHECKED, SAP_OBJ_STATE_CHECKED);  // No: SAPPHIRE is not there
}

TEST_F(StartupTest, SyncCopiesTheRadios)
{
    open_files("", "DEVICE=C:\\DOS64\\AC97.SYS\r\n");

    sap_object objs[12];
    ASSERT_EQ(cp_startup_build(nullptr, &cat, CP_START_TAB_VOLUMES, objs, 12), 8);

    objs[6].state = 0;
    objs[7].state = SAP_OBJ_STATE_CHECKED;
    cp_startup_sync(nullptr, &cat, CP_START_TAB_VOLUMES, objs, 8);
    EXPECT_EQ(startup_state.mixer, 1u);

    ASSERT_EQ(cp_startup_build(nullptr, &cat, CP_START_TAB_SAPPHIRE, objs, 12), 9);
    objs[7].state = 0;
    objs[8].state = SAP_OBJ_STATE_CHECKED;
    cp_startup_sync(nullptr, &cat, CP_START_TAB_SAPPHIRE, objs, 9);
    EXPECT_EQ(startup_state.sapphire, 1u);
}

TEST_F(StartupTest, ApplyAddsAndRemovesTheLoadLines)
{
    open_files("REM keep\r\n", "DEVICE=C:\\DOS64\\AC97.SYS\r\n");

    startup_state.mixer    = 1;
    startup_state.joystick = 1;

    EXPECT_EQ(cp_startup_apply(nullptr, &cat), 0);

    std::string autoexec = TempFiles::read(files.autoexec);
    EXPECT_NE(autoexec.find("MIXER /LOAD"), std::string::npos);
    EXPECT_NE(autoexec.find("JOYSTICK /LOAD"), std::string::npos);
    EXPECT_NE(autoexec.find("REM keep"), std::string::npos);
    EXPECT_EQ(TempFiles::read(files.autoexec_bak), "REM keep\r\n");

    // Taken out again.
    cp_startup_close(&startup_state);
    open_files(TempFiles::read(files.autoexec), "DEVICE=C:\\DOS64\\AC97.SYS\r\n");

    startup_state.mixer    = 0;
    startup_state.joystick = 0;

    EXPECT_EQ(cp_startup_apply(nullptr, &cat), 0);

    autoexec = TempFiles::read(files.autoexec);
    EXPECT_EQ(autoexec.find("MIXER"), std::string::npos);
    EXPECT_EQ(autoexec.find("JOYSTICK"), std::string::npos);
    EXPECT_NE(autoexec.find("REM keep"), std::string::npos);
}

TEST_F(StartupTest, ApplyMovesSapphireToTheLastLine)
{
    open_files("SAPPHIRE C:\\DOS64\\SAPPHIRE\\CPANEL.APP\r\nREM after\r\n", "");

    startup_state.sapphire = 1;

    EXPECT_EQ(cp_startup_apply(nullptr, &cat), 0);

    std::string autoexec = TempFiles::read(files.autoexec);

    // The user's own line is kept, and it is the last one.
    EXPECT_NE(autoexec.find("SAPPHIRE C:\\DOS64\\SAPPHIRE\\CPANEL.APP"), std::string::npos);
    EXPECT_LT(autoexec.find("REM after"), autoexec.find("SAPPHIRE C:\\DOS64\\SAPPHIRE\\CPANEL.APP"));
    EXPECT_EQ(autoexec.find("SAPPHIRE C:\\DOS64\\SAPPHIRE\\CPANEL.APP"),
              autoexec.rfind("SAPPHIRE C:\\DOS64\\SAPPHIRE\\CPANEL.APP"));
}

TEST_F(StartupTest, ApplyAppendsSapphireWhenAbsent)
{
    open_files("REM keep\r\n", "");

    startup_state.sapphire = 1;

    EXPECT_EQ(cp_startup_apply(nullptr, &cat), 0);

    std::string autoexec = TempFiles::read(files.autoexec);
    EXPECT_NE(autoexec.find("REM keep"), std::string::npos);
    EXPECT_GT(autoexec.find("SAPPHIRE"), autoexec.find("REM keep"));
}

TEST_F(StartupTest, ApplyLeavesSapphireAloneWhenAlreadyLast)
{
    open_files("REM keep\r\nSAPPHIRE\r\n", "");

    startup_state.sapphire = 1;

    EXPECT_EQ(cp_startup_apply(nullptr, &cat), 0);
    EXPECT_EQ(TempFiles::read(files.autoexec), "REM keep\r\nSAPPHIRE\r\n");
    EXPECT_FALSE(TempFiles::exists(files.autoexec_bak));
}

TEST_F(StartupTest, ApplyRemovesSapphire)
{
    open_files("REM keep\r\nSAPPHIRE\r\n", "");

    EXPECT_EQ(startup_state.sapphire, 1u);
    startup_state.sapphire = 0;

    EXPECT_EQ(cp_startup_apply(nullptr, &cat), 0);

    std::string autoexec = TempFiles::read(files.autoexec);
    EXPECT_EQ(autoexec.find("SAPPHIRE"), std::string::npos);
    EXPECT_NE(autoexec.find("REM keep"), std::string::npos);

    // A legacy MAXVIEW line is taken out too.
    cp_startup_close(&startup_state);
    open_files("REM keep\r\nMAXVIEW\r\n", "");

    EXPECT_EQ(startup_state.sapphire, 1u);
    startup_state.sapphire = 0;

    EXPECT_EQ(cp_startup_apply(nullptr, &cat), 0);

    autoexec = TempFiles::read(files.autoexec);
    EXPECT_EQ(autoexec.find("MAXVIEW"), std::string::npos);
    EXPECT_NE(autoexec.find("REM keep"), std::string::npos);
}

TEST_F(StartupTest, ApplyKeepsOtherSapphireLines)
{
    open_files("SAPPHIRE C:\\A.APP\r\nREM mid\r\nSAPPHIRE C:\\B.APP\r\n", "");

    EXPECT_EQ(cp_startup_apply(nullptr, &cat), 0);

    // The first SAPPHIRE line moves to the end; the other is left where it was.
    EXPECT_EQ(TempFiles::read(files.autoexec), "REM mid\r\nSAPPHIRE C:\\B.APP\r\nSAPPHIRE C:\\A.APP\r\n");
}

TEST_F(StartupTest, ApplyWithoutChangesTouchesNothing)
{
    open_files("MIXER /LOAD\r\nMAXVIEW\r\n", "DEVICE=C:\\DOS64\\AC97.SYS\r\n");

    EXPECT_EQ(cp_startup_apply(nullptr, &cat), 0);
    EXPECT_EQ(TempFiles::read(files.autoexec), "MIXER /LOAD\r\nMAXVIEW\r\n");
    EXPECT_FALSE(TempFiles::exists(files.autoexec_bak));
}