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
 * @file loader_tests.cpp
 * @brief Host tests of CPANEL's Loader category: LOADER.INI's reading, validation and edits.
 */

#include <cstdio>
#include <cstring>
#include <string>

#include <gtest/gtest.h>

#include <dos64.h>

#include "../../../apps/cpanel/loader.h"

namespace
{
int         alert_count      = 0;
int         write_count      = 0;
bool        ini_exists       = false;
bool        attributes_exist = true;
std::string ini_file, bak_file;
}  // namespace

extern "C"
{
    const char *cp_strings[CP_STR_COUNT] = {};

    dos64_pib *dos64_get_pib(void) { return NULL; }

    // efiboot.h has no extern "C" guards, so the stubs are declared here with the C linkage loader.c calls them with.
    uint8_t *efiboot_read_file(const char *path, size_t *size);
    bool     efiboot_write_file(const char *path, const uint8_t *data, size_t size);

    int64_t dos64_get_attributes(const char *path)
    {
        (void)path;
        return attributes_exist ? 0 : -1;
    }

    uint8_t *efiboot_read_file(const char *path, size_t *size)
    {
        (void)path;

        if(!ini_exists)
        {
            *size = 0;
            return NULL;
        }

        *size      = ini_file.size();
        uint8_t *p = (uint8_t *)malloc(*size ? *size : 1);
        memcpy(p, ini_file.data(), *size);
        return p;
    }

    bool efiboot_write_file(const char *path, const uint8_t *data, size_t size)
    {
        write_count++;

        if(!strcmp(path, CP_LOADER_BAK))
            bak_file.assign((const char *)data, size);
        else
        {
            ini_file.assign((const char *)data, size);
            ini_exists = true;
        }

        return true;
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
class LoaderTest : public ::testing::Test
{
protected:
    cpanel_category cat;

    void SetUp() override
    {
        cp_loader_close(&loader_state);
        alert_count      = 0;
        write_count      = 0;
        ini_exists       = false;
        attributes_exist = true;
        ini_file.clear();
        bak_file.clear();
        memset(&cat, 0, sizeof(cat));
        cat.tab_count = 6;
        cat.tab_rows  = 2;
        cat.w         = 480;
        cat.h         = 300;

        cp_strings[CP_STR_LOADER_PICTURE_INVALID] =
            "Type the picture's whole path on C:, such as\nC:\\PICTURES\\LOGO.BMP.";
        cp_strings[CP_STR_LOADER_PICTURE_MISSING] = "%s is not there.";
    }

    void TearDown() override
    {
        cp_loader_close(&loader_state);
        cp_strings[CP_STR_LOADER_PICTURE_INVALID] = nullptr;
        cp_strings[CP_STR_LOADER_PICTURE_MISSING] = nullptr;
    }

    void open(const std::string &ini)
    {
        ini_file   = ini;
        ini_exists = true;
        cp_loader_open(nullptr, &cat);
    }
};
}  // namespace

TEST_F(LoaderTest, ReadsSettingsAsConfigureDoes)
{
    open("log=both\r\nruntime=off\r\nedid=dump\r\nlogo=off\r\nusb-storage.quirks=0781:55AA:u+s\r\n");

    EXPECT_EQ(loader_state.log, 2u);  // both
    EXPECT_EQ(loader_state.runtime, 1u);
    EXPECT_EQ(loader_state.edid, 1u);
    EXPECT_EQ(loader_state.logo, (unsigned)CP_LOADER_LOGO_NONE);
    EXPECT_STREQ(loader_state.quirks, "0781:55AA:u+s");

    open("logo=C:\\PICTURES\\LOGO.BMP\r\n");

    EXPECT_EQ(loader_state.logo, (unsigned)CP_LOADER_LOGO_OTHER);
    EXPECT_STREQ(loader_state.picture, "C:\\PICTURES\\LOGO.BMP");

    open("REM empty of settings\r\n");

    EXPECT_EQ(loader_state.log, 0u);  // serial, the default
    EXPECT_EQ(loader_state.runtime, 0u);
    EXPECT_EQ(loader_state.edid, 0u);
    EXPECT_EQ(loader_state.logo, (unsigned)CP_LOADER_LOGO_DOS64);
    EXPECT_STREQ(loader_state.picture, "C:\\LOGO.SYS");
    EXPECT_STREQ(loader_state.quirks, "");
}

TEST_F(LoaderTest, UnchangedApplyWritesNothing)
{
    const std::string ini = "REM keep\r\nlog=both\r\nruntime=off\r\n";

    open(ini);

    EXPECT_EQ(cp_loader_apply(nullptr, nullptr), 0);
    EXPECT_EQ(write_count, 0);
    EXPECT_EQ(ini_file, ini);
    EXPECT_TRUE(bak_file.empty());
    EXPECT_EQ(alert_count, 0);
}

TEST_F(LoaderTest, ApplyWritesTheChangesAndKeepsTheBackup)
{
    const std::string ini = "REM keep\r\nlog=serial\r\n";

    open(ini);

    loader_state.log     = CP_LOADER_LOG_SCREEN;
    loader_state.runtime = 1;
    loader_state.edid    = 1;
    loader_state.logo    = CP_LOADER_LOGO_NONE;
    strcpy(loader_state.quirks, "0781:55AA:u");

    ASSERT_EQ(cp_loader_apply(nullptr, nullptr), 0);

    EXPECT_EQ(ini_file,
              "REM keep\r\nlog=screen\r\nruntime=off\r\nedid=dump\r\nlogo=off\r\nusb-storage.quirks=0781:55AA:u\r\n");
    EXPECT_EQ(bak_file, ini);
    EXPECT_EQ(alert_count, 0);
}

TEST_F(LoaderTest, DefaultsRemoveTheirLines)
{
    const std::string ini =
        "log=screen\r\nruntime=off\r\nedid=dump\r\nlogo=off\r\nusb-storage.quirks=0781:55AA:u\r\nREM keep\r\n";

    open(ini);

    loader_state.log     = CP_LOADER_LOG_SERIAL;
    loader_state.runtime = 0;
    loader_state.edid    = 0;
    loader_state.logo    = CP_LOADER_LOGO_DOS64;
    strcpy(loader_state.quirks, "");

    ASSERT_EQ(cp_loader_apply(nullptr, nullptr), 0);

    EXPECT_EQ(ini_file, "REM keep\r\n");
    EXPECT_EQ(bak_file, ini);
}

TEST_F(LoaderTest, AnotherPictureWritesItsPath)
{
    open("REM keep\r\n");

    loader_state.logo = CP_LOADER_LOGO_OTHER;
    strcpy(loader_state.picture, "C:\\PICTURES\\LOGO.BMP");

    ASSERT_EQ(cp_loader_apply(nullptr, nullptr), 0);
    EXPECT_EQ(ini_file, "REM keep\r\nlogo=C:\\PICTURES\\LOGO.BMP\r\n");

    // DOS64's own picture needs no line, even when chosen as another picture.
    open("REM keep\r\nlogo=C:\\PICTURES\\LOGO.BMP\r\n");

    loader_state.logo = CP_LOADER_LOGO_OTHER;
    strcpy(loader_state.picture, "C:\\LOGO.SYS");

    ASSERT_EQ(cp_loader_apply(nullptr, nullptr), 0);
    EXPECT_EQ(ini_file, "REM keep\r\n");
}

TEST_F(LoaderTest, ABadPictureWritesNothing)
{
    const std::string ini = "REM keep\r\n";

    open(ini);

    loader_state.logo = CP_LOADER_LOGO_OTHER;
    strcpy(loader_state.picture, "D:\\LOGO.BMP");  // not on C:
    EXPECT_EQ(cp_loader_apply(nullptr, nullptr), 1);

    strcpy(loader_state.picture, "C:\\MISSING.BMP");
    attributes_exist = false;
    EXPECT_EQ(cp_loader_apply(nullptr, nullptr), 1);

    EXPECT_EQ(alert_count, 2);
    EXPECT_EQ(write_count, 0);
    EXPECT_EQ(ini_file, ini);
    EXPECT_TRUE(bak_file.empty());
}

TEST_F(LoaderTest, BadQuirksWriteNothing)
{
    const std::string ini = "REM keep\r\n";

    open(ini);

    strcpy(loader_state.quirks, "not-a-quirk");
    EXPECT_EQ(cp_loader_apply(nullptr, nullptr), 1);

    EXPECT_EQ(alert_count, 1);
    EXPECT_EQ(write_count, 0);
    EXPECT_EQ(ini_file, ini);
}

TEST_F(LoaderTest, WrittenKeysLeaveNoDuplicates)
{
    open("log=serial\r\nlog=both\r\nREM keep\r\n");

    loader_state.log = CP_LOADER_LOG_SCREEN;

    ASSERT_EQ(cp_loader_apply(nullptr, nullptr), 0);

    // Both old lines are replaced by one canonical one, not left duplicated.
    EXPECT_EQ(ini_file, "REM keep\r\nlog=screen\r\n");
}

TEST_F(LoaderTest, SyncCopiesRadiosAndFields)
{
    open("REM keep\r\n");

    sap_object objs[20];

    ASSERT_EQ(cp_loader_build(nullptr, &cat, CP_LOADER_TAB_LOG, objs, 20), 8);

    for(int i = 4; i < 8; i++) objs[i].state = 0;

    objs[6].state = SAP_OBJ_STATE_CHECKED;
    cp_loader_sync(nullptr, &cat, CP_LOADER_TAB_LOG, objs, 8);
    EXPECT_EQ(loader_state.log, 2u);  // both

    ASSERT_EQ(cp_loader_build(nullptr, &cat, CP_LOADER_TAB_PICTURE, objs, 20), 5);
    strcpy(loader_state.picture_field.text, "C:\\PICTURES\\LOGO.BMP");
    cp_loader_sync(nullptr, &cat, CP_LOADER_TAB_PICTURE, objs, 5);
    EXPECT_STREQ(loader_state.picture, "C:\\PICTURES\\LOGO.BMP");

    ASSERT_EQ(cp_loader_build(nullptr, &cat, CP_LOADER_TAB_QUIRKS, objs, 20), 5);
    strcpy(loader_state.quirks_field.text, "0781:55AA:u");
    cp_loader_sync(nullptr, &cat, CP_LOADER_TAB_QUIRKS, objs, 5);
    EXPECT_STREQ(loader_state.quirks, "0781:55AA:u");
}