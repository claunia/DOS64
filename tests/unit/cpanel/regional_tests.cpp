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
 * @file regional_tests.cpp
 * @brief Host tests of CPANEL's Regional settings file logic, using the real COUNTRY.SYS and KEYBOARD.SYS.
 */

#include <cstdio>
#include <cstring>
#include <string>

#include <unistd.h>

#include <gtest/gtest.h>

#include <dos64.h>

#include "../../../apps/cpanel/regional.h"

/* The UI is not called here; these satisfy the links from regional.c's build functions. */
extern "C"
{
    const char *cp_strings[CP_STR_COUNT] = {};

    dos64_pib *dos64_get_pib(void) { return NULL; }

    void cpanel_set_object(sap_object *obj, int kind, int x, int y, int w, int h, const char *text, uintptr_t value,
                           int flags)
    {
        (void)obj;
        (void)kind;
        (void)x;
        (void)y;
        (void)w;
        (void)h;
        (void)text;
        (void)value;
        (void)flags;
    }
}

namespace
{
struct TempFiles
{
    char config[80], config_backup[80], autoexec[80], autoexec_backup[80];

    TempFiles()
    {
        static int counter = 0;
        int        id      = counter++;

        snprintf(config, sizeof(config), "/tmp/dos64-cpanel-regional-%d-%d-config.sys", (int)getpid(), id);
        snprintf(config_backup, sizeof(config_backup), "%s.bak", config);
        snprintf(autoexec, sizeof(autoexec), "/tmp/dos64-cpanel-regional-%d-%d-autoexec.bat", (int)getpid(), id);
        snprintf(autoexec_backup, sizeof(autoexec_backup), "%s.bak", autoexec);

        for(const char *path : {config, config_backup, autoexec, autoexec_backup}) std::remove(path);
    }

    ~TempFiles()
    {
        for(const char *path : {config, config_backup, autoexec, autoexec_backup}) std::remove(path);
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

    bool open()
    {
        return cp_regional_open_paths(&regional_state, config, config_backup, autoexec, autoexec_backup,
                                      DOS64_COUNTRY_SYS, DOS64_KEYBOARD_SYS);
    }

    static bool exists(const char *path)
    {
        FILE *f = std::fopen(path, "rb");
        if(!f) return false;
        std::fclose(f);
        return true;
    }
};

class RegionalTest : public ::testing::Test
{
protected:
    TempFiles files;

    void SetUp() override { cp_regional_close(&regional_state); }

    void TearDown() override { cp_regional_close(&regional_state); }
};

void select_list(int tab, int selected)
{
    sap_list   list = {};
    sap_object obj  = {};

    list.selected = selected;
    obj.kind      = SAP_OBJ_LIST;
    obj.value     = (uintptr_t)&list;
    cp_regional_sync(nullptr, nullptr, tab, &obj, 1);
}

int country_index(uint16_t country)
{
    for(unsigned i = 0; i < regional_state.country_count; i++)
        if(regional_state.countries[i] == country) return (int)i;

    return -1;
}

int layout_index(const char *layout)
{
    for(unsigned i = 0; i < regional_state.layout_count; i++)
        if(!std::strcmp(regional_state.layout_codes[i], layout)) return (int)i;

    return -1;
}
}  // namespace

TEST_F(RegionalTest, OpenAndUnchangedApplyLeaveBothFilesAlone)
{
    const std::string config   = "REM keep\r\nCOUNTRY=049,858, C:\\DOS64\\COUNTRY.SYS\r\nFILES=40\r\n";
    const std::string autoexec = "@ECHO OFF\r\nC:\\DOS64\\KEYB.EXE gr,858\r\nPATH C:\\DOS64\r\n";

    files.write(files.config, config);
    files.write(files.autoexec, autoexec);
    ASSERT_TRUE(files.open());

    EXPECT_EQ(regional_state.country, 49);
    EXPECT_EQ(regional_state.codepage, 858);
    EXPECT_STREQ(regional_state.layout, "GR");
    EXPECT_GT(regional_state.country_count, 0u);
    EXPECT_GT(regional_state.layout_count, 1u);
    EXPECT_EQ(cp_regional_apply(nullptr, nullptr), 0);
    EXPECT_EQ(files.read(files.config), config);
    EXPECT_EQ(files.read(files.autoexec), autoexec);
    EXPECT_FALSE(files.exists(files.config_backup));
    EXPECT_FALSE(files.exists(files.autoexec_backup));
}

/* The layout is the word after KEYB's, however the line starts. */
TEST_F(RegionalTest, TheLayoutIsReadAfterKeybLoadedHighOrIndented)
{
    files.write(files.config, "COUNTRY=034,850\r\n");
    files.write(files.autoexec, "@ECHO OFF\r\nLH KEYB sp,850\r\n");
    ASSERT_TRUE(files.open());
    EXPECT_STREQ(regional_state.layout, "SP");

    files.write(files.autoexec, "@ECHO OFF\r\n  @LOADHIGH C:\\DOS64\\KEYB.COM fr\r\n");
    ASSERT_TRUE(files.open());
    EXPECT_STREQ(regional_state.layout, "FR");
}

TEST_F(RegionalTest, CountryChangeResetsCodepageAndApplyPreservesOtherLines)
{
    const std::string config   = "REM keep\r\nCOUNTRY=001,437, C:\\DOS64\\COUNTRY.SYS\r\nFILES=40\r\n";
    const std::string autoexec = "@ECHO OFF\r\nPATH C:\\DOS64\r\n";

    files.write(files.config, config);
    files.write(files.autoexec, autoexec);
    ASSERT_TRUE(files.open());

    int country = country_index(49);
    int layout  = layout_index("GR");
    ASSERT_GE(country, 0);
    ASSERT_GT(layout, 0);
    select_list(CP_REGIONAL_TAB_COUNTRY, country);

    EXPECT_EQ(regional_state.country, 49);
    EXPECT_EQ(regional_state.codepage, 850);

    select_list(CP_REGIONAL_TAB_KEYBOARD, layout);
    ASSERT_EQ(cp_regional_apply(nullptr, nullptr), 0);

    EXPECT_EQ(files.read(files.config), "REM keep\r\nCOUNTRY=049,850, C:\\DOS64\\COUNTRY.SYS\r\nFILES=40\r\n");
    EXPECT_EQ(files.read(files.autoexec), "@ECHO OFF\r\nPATH C:\\DOS64\r\nKEYB GR,850\r\n");
    EXPECT_EQ(files.read(files.config_backup), config);
    EXPECT_EQ(files.read(files.autoexec_backup), autoexec);
}

/* With no KEYB line, looking at the Keyboard tab and pressing OK adds none: the tab keeps the layout none. */
TEST_F(RegionalTest, TheKeyboardTabKeepsNoLayout)
{
    const std::string config   = "COUNTRY=049,850\r\n";
    const std::string autoexec = "@ECHO OFF\r\nPATH C:\\DOS64\r\n";

    files.write(files.config, config);
    files.write(files.autoexec, autoexec);
    ASSERT_TRUE(files.open());

    cpanel_category cat     = {};
    sap_object      objs[8] = {};

    cat.tab_count = 1;
    ASSERT_EQ(cp_regional_build(nullptr, &cat, CP_REGIONAL_TAB_KEYBOARD, objs, 8), 5);
    EXPECT_EQ(regional_state.list.selected, 0);

    select_list(CP_REGIONAL_TAB_KEYBOARD, regional_state.list.selected);
    ASSERT_EQ(cp_regional_apply(nullptr, nullptr), 0);
    EXPECT_EQ(files.read(files.autoexec), autoexec);
}

TEST_F(RegionalTest, NoKeyboardRemovesKeybAndNormalizesEchoOff)
{
    const std::string config   = "COUNTRY=049,850\r\n";
    const std::string autoexec = "ECHO OFF\r\nKEYB GR,850\r\nPATH C:\\DOS64\r\n";

    files.write(files.config, config);
    files.write(files.autoexec, autoexec);
    ASSERT_TRUE(files.open());
    ASSERT_STREQ(regional_state.layout, "GR");

    select_list(CP_REGIONAL_TAB_KEYBOARD, 0);
    ASSERT_EQ(cp_regional_apply(nullptr, nullptr), 0);

    EXPECT_EQ(files.read(files.config), config);
    EXPECT_EQ(files.read(files.autoexec), "@ECHO OFF\r\nPATH C:\\DOS64\r\n");
    EXPECT_FALSE(files.exists(files.config_backup));
    EXPECT_EQ(files.read(files.autoexec_backup), autoexec);
}