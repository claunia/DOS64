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
 * @file mouse_tests.cpp
 * @brief Host tests of CPANEL's Mouse category: MOUSE='s reading, validation and edits.
 */

#include <cstdio>
#include <cstring>
#include <string>

#include <unistd.h>

#include <gtest/gtest.h>

#include <dos64.h>

#include "../../../apps/cpanel/mouse.h"

namespace
{
int alert_count = 0;
}

extern "C"
{
    const char *cp_strings[CP_STR_COUNT] = {};

    dos64_pib *dos64_get_pib(void) { return NULL; }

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

        snprintf(config, sizeof(config), "/tmp/dos64-cpanel-mouse-%d-%d-config.sys", (int)getpid(), id);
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

    bool open() { return cp_mouse_open_paths(&mouse_state, config, config_backup); }

    static bool exists(const char *path)
    {
        FILE *f = std::fopen(path, "rb");
        if(!f) return false;
        std::fclose(f);
        return true;
    }
};

class MouseTest : public ::testing::Test
{
protected:
    TempFiles       files;
    cpanel_category cat;

    void SetUp() override
    {
        cp_mouse_close(&mouse_state);
        alert_count = 0;
        memset(&cat, 0, sizeof(cat));
        cat.tab_count = 2;
        cat.w         = 480;
        cat.h         = 300;

        cp_strings[CP_STR_MOUSE_INVALID]        = "%s must be from 1 to 100, or empty for 50.";
        cp_strings[CP_STR_MOUSE_ACROSS_NAME]    = "The speed across";
        cp_strings[CP_STR_MOUSE_DOWN_NAME]      = "The speed down";
        cp_strings[CP_STR_MOUSE_THRESHOLD_NAME] = "The double speed threshold";
    }

    void TearDown() override
    {
        cp_mouse_close(&mouse_state);
        cp_strings[CP_STR_MOUSE_INVALID]        = nullptr;
        cp_strings[CP_STR_MOUSE_ACROSS_NAME]    = nullptr;
        cp_strings[CP_STR_MOUSE_DOWN_NAME]      = nullptr;
        cp_strings[CP_STR_MOUSE_THRESHOLD_NAME] = nullptr;
    }
};
}  // namespace

TEST_F(MouseTest, ReadsMouseAsConfigureDoes)
{
    files.write(files.config, "REM keep\r\nMOUSE=60,40,50,3\r\n");
    ASSERT_TRUE(files.open());

    EXPECT_STREQ(mouse_state.cur.mouse[0], "60");
    EXPECT_STREQ(mouse_state.cur.mouse[1], "40");
    EXPECT_STREQ(mouse_state.cur.mouse[2], "");  // 50 is the default, shown empty
    EXPECT_EQ(mouse_state.cur.profile, 2u);

    files.write(files.config, "MOUSE=50\r\n");
    ASSERT_TRUE(files.open());

    EXPECT_STREQ(mouse_state.cur.mouse[0], "");
    EXPECT_STREQ(mouse_state.cur.mouse[1], "");
    EXPECT_STREQ(mouse_state.cur.mouse[2], "");
    EXPECT_EQ(mouse_state.cur.profile, 0u);
}

TEST_F(MouseTest, UnchangedApplyLeavesTheFileAlone)
{
    const std::string config = "REM keep\r\nMOUSE=60,40,50,3\r\n";

    files.write(files.config, config);
    ASSERT_TRUE(files.open());

    EXPECT_EQ(cp_mouse_apply(nullptr, nullptr), 0);
    EXPECT_EQ(files.read(files.config), config);
    EXPECT_FALSE(files.exists(files.config_backup));
    EXPECT_EQ(alert_count, 0);
}

TEST_F(MouseTest, ApplyWritesTheLineAndKeepsTheBackup)
{
    const std::string config = "REM keep\r\nMOUSE=60,40\r\n";

    files.write(files.config, config);
    ASSERT_TRUE(files.open());

    // Only the profile changes: the sensitivities stay as they were, and the threshold is left empty.
    mouse_state.cur.profile = 2;

    ASSERT_EQ(cp_mouse_apply(nullptr, nullptr), 0);

    EXPECT_EQ(files.read(files.config), "REM keep\r\nMOUSE=60,40,,3\r\n");
    EXPECT_EQ(files.read(files.config_backup), config);
}

TEST_F(MouseTest, DefaultsRemoveTheLine)
{
    const std::string config = "REM keep\r\nMOUSE=60\r\n";

    files.write(files.config, config);
    ASSERT_TRUE(files.open());

    strcpy(mouse_state.cur.mouse[0], "");

    ASSERT_EQ(cp_mouse_apply(nullptr, nullptr), 0);

    EXPECT_EQ(files.read(files.config), "REM keep\r\n");
    EXPECT_EQ(files.read(files.config_backup), config);
}

TEST_F(MouseTest, InvalidSensitivitiesWriteNothing)
{
    const std::string config = "REM keep\r\nMOUSE=60\r\n";

    files.write(files.config, config);
    ASSERT_TRUE(files.open());

    strcpy(mouse_state.cur.mouse[0], "101");
    EXPECT_EQ(cp_mouse_apply(nullptr, nullptr), 1);

    strcpy(mouse_state.cur.mouse[0], "60");
    strcpy(mouse_state.cur.mouse[1], "abc");
    EXPECT_EQ(cp_mouse_apply(nullptr, nullptr), 1);

    EXPECT_EQ(alert_count, 2);
    EXPECT_EQ(files.read(files.config), config);
    EXPECT_FALSE(files.exists(files.config_backup));
}

TEST_F(MouseTest, SyncCopiesFieldsAndProfileRadios)
{
    files.write(files.config, "REM keep\r\nMOUSE=60,40\r\n");
    ASSERT_TRUE(files.open());

    sap_object objs[20];

    ASSERT_EQ(cp_mouse_build(nullptr, &cat, CP_MOUSE_TAB_SPEED, objs, 20), 9);
    strcpy(mouse_state.fields[0].text, "75");
    cp_mouse_sync(nullptr, &cat, CP_MOUSE_TAB_SPEED, objs, 9);
    EXPECT_STREQ(mouse_state.cur.mouse[0], "75");

    ASSERT_EQ(cp_mouse_build(nullptr, &cat, CP_MOUSE_TAB_ACCELERATION, objs, 20), 8);

    for(int i = 4; i < 8; i++) objs[i].state = 0;

    objs[6].state = SAP_OBJ_STATE_CHECKED;
    cp_mouse_sync(nullptr, &cat, CP_MOUSE_TAB_ACCELERATION, objs, 8);
    EXPECT_EQ(mouse_state.cur.profile, 2u);
}