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
 * @file vdm_tests.cpp
 * @brief Host tests of CPANEL's VDM category: the settings list, the change dialog and VDM.INI's writes.
 */

#include <cctype>
#include <cstdio>
#include <cstring>
#include <string>

#include <unistd.h>

#include <gtest/gtest.h>

#include <dos64.h>

#include "../../../apps/configure/vdmtable.h"
#include "../../../apps/cpanel/vdm.h"

namespace
{
int alert_count      = 0;
int dialog_run_calls = 0;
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

    // Never left by the tests' commands: the change dialog's loop is not driven here.
    int sap_dialog_run(sap_handle *h, sap_object *tree)
    {
        (void)h;
        (void)tree;
        dialog_run_calls++;
        return -1;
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
    char ini[80], backup[80];

    TempFiles()
    {
        static int counter = 0;
        int        id      = counter++;

        snprintf(ini, sizeof(ini), "/tmp/dos64-cpanel-vdm-%d-%d-vdm.ini", (int)getpid(), id);
        snprintf(backup, sizeof(backup), "%s.bak", ini);

        std::remove(ini);
        std::remove(backup);
    }

    ~TempFiles()
    {
        std::remove(ini);
        std::remove(backup);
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

int find_setting(const char *section, const char *name)
{
    for(unsigned i = 0; i < vdm_setting_count; i++)
        if(!strcmp(vdm_settings[i].section, section) && !strcmp(vdm_settings[i].name, name)) return (int)i;

    return -1;
}

int find_choice(const vdm_setting *s, const char *value)
{
    for(unsigned k = 0; k < s->choice_count; k++)
        if(!dos64_stricmp(s->choices[k].value, value)) return (int)k;

    return -1;
}

class VdmTest : public ::testing::Test
{
protected:
    TempFiles       files;
    cpanel_category cat;

    void SetUp() override
    {
        cp_vdm_close(&vdm_state);
        alert_count      = 0;
        dialog_run_calls = 0;
        memset(&cat, 0, sizeof(cat));
        cat.tab_count = 1;
        cat.w         = 480;
        cat.h         = 380;

        cp_strings[CP_STR_VDM_LINE1]          = "line";
        cp_strings[CP_STR_VDM_LINE2]          = "line";
        cp_strings[CP_STR_VDM_LINE3]          = "line";
        cp_strings[CP_STR_VDM_LINE4]          = "line";
        cp_strings[CP_STR_VDM_LINE5]          = "line";
        cp_strings[CP_STR_VDM_SETTINGS_LABEL] = "Settings:";
        cp_strings[CP_STR_VDM_CHANGE]         = "&Change";
        cp_strings[CP_STR_VDM_WHAT]           = "&What it does";
        cp_strings[CP_STR_VDM_DEFAULT_BUTTON] = "&Default";
        cp_strings[CP_STR_VDM_DEFAULT_LINE]   = "Default: %s";
        cp_strings[CP_STR_VDM_NOTHING]        = "nothing";
        cp_strings[CP_STR_VDM_VALUE_LABEL]    = "&Value:";
        cp_strings[CP_STR_VDM_NO_SELECTION]   = "Select a setting in the list first.";
        cp_strings[CP_STR_VDM_TOO_LONG]       = "This value is too long to edit here: 79 characters at most.";
        cp_strings[CP_STR_VDM_TITLE]          = "[%s] %s";
        cp_strings[CP_STR_VDM_HELP]           = "help";
        cp_strings[CP_STR_BTN_OK]             = "OK";
        cp_strings[CP_STR_BTN_CANCEL]         = "Cancel";
    }

    void TearDown() override
    {
        for(int i = 0; i < CP_STR_COUNT; i++) cp_strings[i] = NULL;
        cp_vdm_close(&vdm_state);
    }

    void open_files(const std::string &content)
    {
        if(!content.empty()) TempFiles::write(files.ini, content);

        ASSERT_TRUE(cp_vdm_open_files(&vdm_state, files.ini, files.backup, "C:\\DOS64"));
        cp_vdm_read_settings(&vdm_state);
    }
};
}  // namespace

TEST_F(VdmTest, ReadsIniValuesAndDefaults)
{
    open_files("[dosbox]\r\nmemsize=32\r\nmachine=ega\r\n\r\n[cpu]\r\ncpu_cycles=5000\r\n");

    int memsize  = find_setting("dosbox", "memsize");
    int machine  = find_setting("dosbox", "machine");
    int language = find_setting("dosbox", "language");
    int cycles   = find_setting("cpu", "cpu_cycles");

    ASSERT_GE(memsize, 0);
    ASSERT_GE(machine, 0);
    ASSERT_GE(language, 0);
    ASSERT_GE(cycles, 0);

    EXPECT_EQ(vdm_state.count, vdm_setting_count);
    EXPECT_STREQ(vdm_state.values[memsize], "32");
    EXPECT_TRUE(vdm_state.in_ini[memsize]);
    EXPECT_STREQ(vdm_state.values[machine], "ega");
    EXPECT_TRUE(vdm_state.in_ini[machine]);
    EXPECT_STREQ(vdm_state.values[cycles], "5000");
    EXPECT_STREQ(vdm_state.values[language], "en");  // not in the INI: its default
    EXPECT_FALSE(vdm_state.in_ini[language]);
    EXPECT_STREQ(vdm_state.was[memsize], "32");
    EXPECT_STREQ(vdm_state.was[language], "en");
    EXPECT_EQ(vdm_state.selected, 0);
    EXPECT_EQ(vdm_state.list.selected, 0);
}

TEST_F(VdmTest, ListLinesMarkIniSettingsAndJoin)
{
    open_files("[dosbox]\r\nmemsize=32\r\n");

    int memsize  = find_setting("dosbox", "memsize");
    int language = find_setting("dosbox", "language");

    ASSERT_GE(memsize, 0);
    ASSERT_GE(language, 0);

    EXPECT_STREQ(vdm_state.lines[memsize], "* [dosbox] memsize = 32");
    EXPECT_STREQ(vdm_state.lines[language], "  [dosbox] language = en");

    // The list's text is the lines joined with \n.
    std::string expected;

    for(unsigned i = 0; i < vdm_state.count; i++)
    {
        if(i) expected += '\n';
        expected += vdm_state.lines[i];
    }

    EXPECT_EQ(std::string(vdm_state.list_text), expected);
}

TEST_F(VdmTest, ApplyWritesOnlyChangedSettings)
{
    open_files("[dosbox]\r\nmemsize=32\r\n");

    int memsize = find_setting("dosbox", "memsize");
    int machine = find_setting("dosbox", "machine");

    ASSERT_GE(memsize, 0);
    ASSERT_GE(machine, 0);

    strcpy(vdm_state.values[machine], "ega");

    EXPECT_EQ(cp_vdm_apply(nullptr, &cat), 0);

    std::string ini = TempFiles::read(files.ini);

    EXPECT_NE(ini.find("memsize=32"), std::string::npos);   // unchanged: kept
    EXPECT_NE(ini.find("machine=ega"), std::string::npos);  // changed: written
    EXPECT_EQ(TempFiles::read(files.backup), "[dosbox]\r\nmemsize=32\r\n");
}

TEST_F(VdmTest, ApplyRemovesASettingSetBackToItsDefault)
{
    open_files("[dosbox]\r\nmachine=ega\r\n");

    int machine = find_setting("dosbox", "machine");

    ASSERT_GE(machine, 0);
    ASSERT_STREQ(vdm_state.values[machine], "ega");

    strcpy(vdm_state.values[machine], "svga_s3");  // its default

    EXPECT_EQ(cp_vdm_apply(nullptr, &cat), 0);

    std::string ini = TempFiles::read(files.ini);

    EXPECT_EQ(ini.find("machine="), std::string::npos);
    EXPECT_TRUE(TempFiles::exists(files.backup));
}

TEST_F(VdmTest, ApplyWithoutChangesTouchesNothing)
{
    // An explicit default-valued line is not a change: it stays, and no backup is made.
    open_files("[dosbox]\r\nmemsize=16\r\n");

    int memsize = find_setting("dosbox", "memsize");

    ASSERT_GE(memsize, 0);
    EXPECT_TRUE(vdm_state.in_ini[memsize]);
    EXPECT_STREQ(vdm_state.values[memsize], "16");

    EXPECT_EQ(cp_vdm_apply(nullptr, &cat), 0);
    EXPECT_EQ(TempFiles::read(files.ini), "[dosbox]\r\nmemsize=16\r\n");
    EXPECT_FALSE(TempFiles::exists(files.backup));
}

TEST_F(VdmTest, BuildListsTheSettingsWithAChangeButton)
{
    open_files("");

    sap_object objs[16];

    ASSERT_EQ(cp_vdm_build(nullptr, &cat, 0, objs, 16), 8);
    EXPECT_EQ(objs[5].kind, SAP_OBJ_TEXT);
    EXPECT_STREQ(objs[5].text, "Settings:");
    EXPECT_EQ(objs[6].kind, SAP_OBJ_BUTTON);
    EXPECT_EQ(objs[6].value, (uintptr_t)CP_CMD_BASE);
    EXPECT_EQ(objs[7].kind, SAP_OBJ_LIST);
    EXPECT_EQ(objs[7].value, (uintptr_t)&vdm_state.list);
    EXPECT_STREQ(objs[7].text, vdm_state.list_text);
    EXPECT_GT(objs[7].h, 100);
}

TEST_F(VdmTest, ChangeBeginInitializesTheChoiceList)
{
    open_files("");

    int machine = find_setting("dosbox", "machine");

    ASSERT_GE(machine, 0);
    ASSERT_TRUE(cp_vdm_change_begin(&vdm_state, (unsigned)machine));

    const vdm_setting *s = &vdm_settings[machine];

    EXPECT_EQ(vdm_state.editing, (unsigned)machine);
    EXPECT_STREQ(vdm_state.edit, "svga_s3");
    EXPECT_EQ(vdm_state.choice_list.selected, find_choice(s, "svga_s3"));

    sap_object objs[8];

    ASSERT_EQ(cp_vdm_build_change(&vdm_state, objs, 8), 8);
    EXPECT_EQ(objs[0].kind, SAP_OBJ_BOX);
    EXPECT_STREQ(objs[0].text, "[dosbox] machine");
    EXPECT_STREQ(objs[1].text, "Default: svga_s3");
    EXPECT_EQ(objs[3].kind, SAP_OBJ_LIST);
    EXPECT_EQ(objs[3].value, (uintptr_t)&vdm_state.choice_list);
    EXPECT_EQ(objs[4].value, (uintptr_t)CP_VDM_CMD_WHAT);
    EXPECT_EQ(objs[5].value, (uintptr_t)CP_VDM_CMD_DEFAULT);
    EXPECT_EQ(objs[6].value, (uintptr_t)CP_VDM_CMD_OK);
    EXPECT_EQ(objs[7].value, (uintptr_t)CP_VDM_CMD_CANCEL);

    // The choice list's text is the choices' values joined with \n.
    std::string expected;

    for(unsigned k = 0; k < s->choice_count; k++)
    {
        if(k) expected += '\n';
        expected += s->choices[k].value;
    }

    EXPECT_EQ(std::string(vdm_state.choice_text), expected);
}

TEST_F(VdmTest, ChangeBeginInitializesTheFieldForFreeValues)
{
    open_files("[dosbox]\r\nmemsize=32\r\n");

    int memsize = find_setting("dosbox", "memsize");

    ASSERT_GE(memsize, 0);
    ASSERT_TRUE(cp_vdm_change_begin(&vdm_state, (unsigned)memsize));

    EXPECT_STREQ(vdm_state.edit, "32");
    EXPECT_STREQ(vdm_state.field.text, "32");
    EXPECT_EQ(vdm_state.field.max, 79);

    sap_object objs[8];

    ASSERT_EQ(cp_vdm_build_change(&vdm_state, objs, 8), 8);
    EXPECT_EQ(objs[3].kind, SAP_OBJ_FIELD);
    EXPECT_EQ(objs[3].value, (uintptr_t)&vdm_state.field);
    EXPECT_STREQ(objs[1].text, "Default: 16");
}

TEST_F(VdmTest, ChangeBeginRefusesAValueTooLongForTheField)
{
    open_files("");

    int memsize = find_setting("dosbox", "memsize");

    ASSERT_GE(memsize, 0);

    memset(vdm_state.values[memsize], 'a', 80);
    vdm_state.values[memsize][80] = 0;

    EXPECT_FALSE(cp_vdm_change_begin(&vdm_state, (unsigned)memsize));
}

TEST_F(VdmTest, ChangeDefaultSelectsTheDefaultChoice)
{
    open_files("");

    int machine = find_setting("dosbox", "machine");
    int memsize = find_setting("dosbox", "memsize");

    ASSERT_GE(machine, 0);
    ASSERT_GE(memsize, 0);

    ASSERT_TRUE(cp_vdm_change_begin(&vdm_state, (unsigned)machine));
    vdm_state.choice_list.selected = 0;
    cp_vdm_change_default(&vdm_state);

    const vdm_setting *s = &vdm_settings[machine];

    EXPECT_STREQ(vdm_state.edit, "svga_s3");
    EXPECT_EQ(vdm_state.choice_list.selected, find_choice(s, "svga_s3"));

    ASSERT_TRUE(cp_vdm_change_begin(&vdm_state, (unsigned)memsize));
    strcpy(vdm_state.field.text, "64");
    cp_vdm_change_default(&vdm_state);

    EXPECT_STREQ(vdm_state.edit, "16");
    EXPECT_STREQ(vdm_state.field.text, "16");
}

TEST_F(VdmTest, ChangeAcceptCommitsAndRelabels)
{
    open_files("[dosbox]\r\nmemsize=32\r\n");

    int memsize = find_setting("dosbox", "memsize");

    ASSERT_GE(memsize, 0);
    ASSERT_TRUE(cp_vdm_change_begin(&vdm_state, (unsigned)memsize));

    strcpy(vdm_state.edit, "64");
    cp_vdm_change_accept(&vdm_state);

    EXPECT_STREQ(vdm_state.values[memsize], "64");
    EXPECT_STREQ(vdm_state.lines[memsize], "* [dosbox] memsize = 64");
    EXPECT_NE(strstr(vdm_state.list_text, "* [dosbox] memsize = 64"), nullptr);
}

TEST_F(VdmTest, HelpTextJoinsTheSettingAndChoiceHelps)
{
    open_files("");

    int machine = find_setting("dosbox", "machine");
    int memsize = find_setting("dosbox", "memsize");

    ASSERT_GE(machine, 0);
    ASSERT_GE(memsize, 0);

    ASSERT_TRUE(cp_vdm_change_begin(&vdm_state, (unsigned)machine));

    const vdm_setting *s   = &vdm_settings[machine];
    int                ega = find_choice(s, "ega");

    ASSERT_GE(ega, 0);
    vdm_state.choice_list.selected = ega;
    cp_vdm_help_text(&vdm_state);

    std::string expected = std::string(s->help) + "\n\n" + s->choices[ega].help;

    EXPECT_EQ(std::string(vdm_state.alert), expected);

    ASSERT_TRUE(cp_vdm_change_begin(&vdm_state, (unsigned)memsize));
    cp_vdm_help_text(&vdm_state);

    EXPECT_EQ(std::string(vdm_state.alert), std::string(vdm_settings[memsize].help));
}

TEST_F(VdmTest, SyncCopiesTheListSelection)
{
    open_files("");

    vdm_state.list.selected = 7;
    cp_vdm_sync(nullptr, &cat, 0, NULL, 0);

    EXPECT_EQ(vdm_state.selected, 7);
}

TEST_F(VdmTest, CommandWithoutASelectionAlerts)
{
    open_files("");

    vdm_state.selected = -1;
    cp_vdm_command(nullptr, &cat, 0, CP_CMD_BASE);

    EXPECT_EQ(alert_count, 1);
    EXPECT_EQ(dialog_run_calls, 0);
}

TEST_F(VdmTest, CommandOpensTheChangeDialog)
{
    open_files("");

    int memsize = find_setting("dosbox", "memsize");

    ASSERT_GE(memsize, 0);

    vdm_state.selected = memsize;
    cp_vdm_command(nullptr, &cat, 0, CP_CMD_BASE);

    // The stubbed sap_dialog_run answers -1 (Escape): the dialog closes, changing nothing.
    EXPECT_EQ(dialog_run_calls, 1);
    EXPECT_EQ(alert_count, 0);
    EXPECT_STREQ(vdm_state.values[memsize], "16");
}

TEST_F(VdmTest, CommandRefusesAValueTooLongForTheField)
{
    open_files("");

    int memsize = find_setting("dosbox", "memsize");

    ASSERT_GE(memsize, 0);

    memset(vdm_state.values[memsize], 'a', 80);
    vdm_state.values[memsize][80] = 0;
    vdm_state.selected            = memsize;

    cp_vdm_command(nullptr, &cat, 0, CP_CMD_BASE);

    EXPECT_EQ(alert_count, 1);
    EXPECT_EQ(dialog_run_calls, 0);
}