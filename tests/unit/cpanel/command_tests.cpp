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
 * @file command_tests.cpp
 * @brief Host tests of CPANEL's COMMAND.COM category: the prompt and its preview, and COMMAND.INI's directives.
 */

#include <cctype>
#include <cstdio>
#include <cstring>
#include <string>

#include <unistd.h>

#include <gtest/gtest.h>

#include <dos64.h>

#include "../../../apps/cpanel/command.h"

namespace
{
int alert_count      = 0;
int dialog_run_calls = 0;

int        stub_drive           = 2;  // C:
char       stub_directory[260]  = "C:\\DOS64";
bool       stub_getcwd_fails    = false;
dos64_time stub_time            = {2026, 12, 27, 10, 30, 0, 0};
unsigned   stub_version         = 0x0507;
unsigned   stub_date_form       = DOS64_DATE_MDY;
char       stub_date_separator  = '-';
int64_t    stub_country_result  = 1;
int64_t    stub_get_info_result = -1;
char       stub_get_info_path[300];
}  // namespace

extern "C"
{
    const char *cp_strings[CP_STR_COUNT] = {};

    dos64_pib *dos64_get_pib(void) { return NULL; }

    int64_t dos64_get_drive(void) { return stub_drive; }

    int64_t dos64_getcwd(int drive, char *buffer, size_t size)
    {
        (void)drive;

        if(stub_getcwd_fails) return -1;

        snprintf(buffer, size, "%s", stub_directory);
        return 0;
    }

    int64_t dos64_get_time(dos64_time *time)
    {
        *time = stub_time;
        return 0;
    }

    int64_t dos64_version(unsigned *dos_version)
    {
        if(dos_version) *dos_version = stub_version;
        return 0;
    }

    int64_t dos64_get_country(unsigned country, unsigned codepage, dos64_country_info *info)
    {
        (void)country;
        (void)codepage;

        memset(info, 0, sizeof(*info));
        info->info.date_format       = (uint16_t)stub_date_form;
        info->info.date_separator[0] = stub_date_separator;

        return stub_country_result;
    }

    int64_t dos64_get_info(const char *path, dos64_file_info *info)
    {
        (void)info;
        snprintf(stub_get_info_path, sizeof(stub_get_info_path), "%s", path);
        return stub_get_info_result;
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

    // Never left by the tests' commands: the change dialog's loop is not driven here.
    int sap_dialog_run(sap_handle *h, sap_object *tree)
    {
        (void)h;
        (void)tree;
        dialog_run_calls++;
        return -1;
    }
}

namespace
{
struct TempFiles
{
    char autoexec[80], autoexec_bak[80], config[80], config_bak[80], ini[80], ini_bak[80];

    TempFiles()
    {
        static int counter = 0;
        int        id      = counter++;

        snprintf(autoexec, sizeof(autoexec), "/tmp/dos64-cpanel-cmd-%d-%d-autoexec.bat", (int)getpid(), id);
        snprintf(autoexec_bak, sizeof(autoexec_bak), "%s.bak", autoexec);
        snprintf(config, sizeof(config), "/tmp/dos64-cpanel-cmd-%d-%d-config.sys", (int)getpid(), id);
        snprintf(config_bak, sizeof(config_bak), "%s.bak", config);
        snprintf(ini, sizeof(ini), "/tmp/dos64-cpanel-cmd-%d-%d-command.ini", (int)getpid(), id);
        snprintf(ini_bak, sizeof(ini_bak), "%s.bak", ini);

        for(const char *path : {autoexec, autoexec_bak, config, config_bak, ini, ini_bak}) std::remove(path);
    }

    ~TempFiles()
    {
        for(const char *path : {autoexec, autoexec_bak, config, config_bak, ini, ini_bak}) std::remove(path);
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

int find_directive(const char *name)
{
    for(unsigned i = 0; i < command_state.count; i++)
        if(!strcmp(command_state.directives[i]->name, name)) return (int)i;

    return -1;
}

class CommandTest : public ::testing::Test
{
protected:
    TempFiles       files;
    cpanel_category cat;

    void SetUp() override
    {
        cp_command_close(&command_state);
        alert_count      = 0;
        dialog_run_calls = 0;
        stub_drive       = 2;
        strcpy(stub_directory, "C:\\DOS64");
        stub_getcwd_fails     = false;
        stub_time             = {2026, 12, 27, 10, 30, 0, 0};
        stub_version          = 0x0507;
        stub_date_form        = DOS64_DATE_MDY;
        stub_date_separator   = '-';
        stub_country_result   = 1;
        stub_get_info_result  = -1;
        stub_get_info_path[0] = 0;
        memset(&cat, 0, sizeof(cat));
        cat.tab_count = 2;
        cat.w         = 480;
        cat.h         = 344;

        cp_strings[CP_STR_CMD_LINE1]            = "line";
        cp_strings[CP_STR_CMD_LINE2]            = "line";
        cp_strings[CP_STR_CMD_LINE3]            = "line";
        cp_strings[CP_STR_CMD_LINE4]            = "line";
        cp_strings[CP_STR_CMD_PROMPT_LABEL]     = "&Prompt:";
        cp_strings[CP_STR_CMD_PREVIEW_LABEL]    = "Preview:";
        cp_strings[CP_STR_CMD_CODES_LABEL]      = "&Codes:";
        cp_strings[CP_STR_CMD_ADD_CODE]         = "&Add code";
        cp_strings[CP_STR_CMD_REFRESH]          = "&Refresh";
        cp_strings[CP_STR_CMD_PREVIEW_NOTE]     = "Escape sequences are left out of this preview.";
        cp_strings[CP_STR_CMD_DIR_LINE1]        = "line";
        cp_strings[CP_STR_CMD_DIR_LINE2]        = "line";
        cp_strings[CP_STR_CMD_DIR_LINE3]        = "line";
        cp_strings[CP_STR_CMD_DIR_LINE4]        = "line";
        cp_strings[CP_STR_CMD_DIR_LABEL]        = "&Directives:";
        cp_strings[CP_STR_CMD_NO_SELECTION]     = "Select a directive in the list first.";
        cp_strings[CP_STR_CMD_VALID_NUMBER]     = "%s takes a number from %ld to %ld.";
        cp_strings[CP_STR_CMD_VALID_SEPARATOR]  = "%s takes a character, or Auto for the country's.";
        cp_strings[CP_STR_CMD_VALID_CHAR]       = "%s takes a character, or its code, but | < > , = or a blank.";
        cp_strings[CP_STR_CMD_ITS_OWN]          = "(its own)";
        cp_strings[CP_STR_CMD_DEFAULT_THE_TEXT] = "as the text says";
        cp_strings[CP_STR_CMD_HELP]             = "help";
        cp_strings[CP_STR_BTN_CHANGE]           = "&Change";
        cp_strings[CP_STR_BTN_WHAT_IT_DOES]     = "&What it does";
        cp_strings[CP_STR_BTN_DEFAULT]          = "&Default";
        cp_strings[CP_STR_DEFAULT_LINE]         = "Default: %s";
        cp_strings[CP_STR_NOTHING]              = "nothing";
        cp_strings[CP_STR_VALUE_LABEL]          = "&Value:";
        cp_strings[CP_STR_VALUE_TOO_LONG]       = "This value is too long to edit here: 79 characters at most.";
        cp_strings[CP_STR_BTN_OK]               = "OK";
        cp_strings[CP_STR_BTN_CANCEL]           = "Cancel";

        static const int code_ids[CP_CMD_CODES] = {
            CP_STR_CMD_CODE_DIR,       CP_STR_CMD_CODE_DIR_LOWER, CP_STR_CMD_CODE_DIR_SHORT,  CP_STR_CMD_CODE_DRIVE,
            CP_STR_CMD_CODE_GT,        CP_STR_CMD_CODE_LT,        CP_STR_CMD_CODE_BAR,        CP_STR_CMD_CODE_EQ,
            CP_STR_CMD_CODE_LPAREN,    CP_STR_CMD_CODE_RPAREN,    CP_STR_CMD_CODE_BLANK,      CP_STR_CMD_CODE_DOLLAR,
            CP_STR_CMD_CODE_NEWLINE,   CP_STR_CMD_CODE_DATE_LONG, CP_STR_CMD_CODE_DATE_SHORT, CP_STR_CMD_CODE_DATE_ISO,
            CP_STR_CMD_CODE_TIME_12,   CP_STR_CMD_CODE_TIME_24,   CP_STR_CMD_CODE_HHMM_12,    CP_STR_CMD_CODE_HHMM_24,
            CP_STR_CMD_CODE_EXIT_CODE, CP_STR_CMD_CODE_LOGINNAME, CP_STR_CMD_CODE_VERSION,    CP_STR_CMD_CODE_LEVEL,
            CP_STR_CMD_CODE_PUSHD,     CP_STR_CMD_CODE_XDRIVE,    CP_STR_CMD_CODE_BACKSPACE,  CP_STR_CMD_CODE_ESCAPE,
        };

        static const char *const code_texts[CP_CMD_CODES] = {
            "$P  The current drive and directory",
            "$p  The same, in lower case",
            "$W  The directory, shortened",
            "$N  The current drive",
            "$G  >",
            "$L  <",
            "$B  |",
            "$Q  =",
            "$C  (",
            "$F  )",
            "$S  A blank",
            "$$  $",
            "$_  A new line",
            "$D  The date, long form",
            "$d  The date, short form",
            "$J  The date, as yyyy-mm-dd",
            "$T  The time, 12-hour",
            "$t  The time, 24-hour",
            "$M  hh:mm, 12-hour",
            "$m  hh:mm, 24-hour",
            "$R  The last exit code",
            "$U  The LOGINNAME variable",
            "$V  The DOS version",
            "$Z  The shell's level",
            "$+  A + for each directory PUSHD saved",
            "$XC: The directory of drive C:",
            "$H  A backspace",
            "$E  Escape, for ANSI.SYS: $E[1;33m",
        };

        for(int i = 0; i < CP_CMD_CODES; i++) cp_strings[code_ids[i]] = code_texts[i];
    }

    void TearDown() override
    {
        for(int i = 0; i < CP_STR_COUNT; i++) cp_strings[i] = NULL;
        cp_command_close(&command_state);
    }

    void open_files(const std::string &autoexec, const std::string &config, const std::string &ini)
    {
        if(!autoexec.empty()) TempFiles::write(files.autoexec, autoexec);
        if(!config.empty()) TempFiles::write(files.config, config);
        if(!ini.empty()) TempFiles::write(files.ini, ini);

        ASSERT_TRUE(cp_command_open_files(&command_state, files.autoexec, files.autoexec_bak, files.config,
                                          files.config_bak, "C:\\DOS64"));
        ASSERT_TRUE(cp_command_open_ini(&command_state, files.ini, files.ini_bak));
        cp_command_read_settings(&command_state);
    }
};
}  // namespace

TEST_F(CommandTest, ReadsPromptFromAutoexec)
{
    open_files("PROMPT $P$G\r\n", "", "");

    EXPECT_STREQ(command_state.prompt, "$P$G");
    EXPECT_STREQ(command_state.was_prompt, "$P$G");

    cp_command_close(&command_state);
    open_files("SET PROMPT=$T\r\n", "", "");

    EXPECT_STREQ(command_state.prompt, "$T");

    cp_command_close(&command_state);
    open_files("REM no prompt\r\n", "", "");

    EXPECT_STREQ(command_state.prompt, "");
}

TEST_F(CommandTest, ReadsDirectivesAndMarksThem)
{
    open_files("", "", "[COMMAND]\r\nBeepFreq=880\r\n\r\n[4DOS]\r\nCompleteHidden=Yes\r\n");

    int beepfreq       = find_directive("BeepFreq");
    int completehidden = find_directive("CompleteHidden");
    int logname        = find_directive("LogName");
    int history        = find_directive("History");

    ASSERT_GE(beepfreq, 0);
    ASSERT_GE(completehidden, 0);
    ASSERT_GE(logname, 0);
    ASSERT_GE(history, 0);

    EXPECT_EQ(command_state.count, 38u);  // the table's non-ignored directives

    EXPECT_STREQ(command_state.values[beepfreq], "880");
    EXPECT_STREQ(command_state.sections[beepfreq], "COMMAND");
    EXPECT_STREQ(command_state.values[completehidden], "Yes");
    EXPECT_STREQ(command_state.sections[completehidden], "4DOS");
    EXPECT_STREQ(command_state.values[history], "1024");  // not in the INI: its default
    EXPECT_EQ(command_state.sections[history], nullptr);
    EXPECT_STREQ(command_state.values[logname], "");  // NULL default: empty
    EXPECT_EQ(command_state.sections[logname], nullptr);

    EXPECT_STRNE(command_state.lines[beepfreq], nullptr);
    EXPECT_EQ(command_state.lines[beepfreq][0], '*');
    EXPECT_EQ(command_state.lines[history][0], ' ');
    EXPECT_NE(strstr(command_state.lines[logname], "(its own)"), nullptr);
    EXPECT_NE(strstr(command_state.list_text, "* BeepFreq = 880"), nullptr);
}

/* The default shown is a label's text: ParameterChar's &, a label's letter mark, is doubled so that it shows. */
TEST_F(CommandTest, TheDefaultLineShowsAnAmpersand)
{
    open_files("", "", "");

    int parameterchar = find_directive("ParameterChar");

    ASSERT_GE(parameterchar, 0);

    sap_object objs[8] = {};

    command_state.editing = (unsigned)parameterchar;
    ASSERT_GE(cp_command_build_change(&command_state, objs, 8), 0);
    EXPECT_STREQ(command_state.default_line, "Default: &&");
}

TEST_F(CommandTest, ApplyWritesThePrompt)
{
    open_files("SET PROMPT=$T\r\nREM keep\r\n", "", "");

    strcpy(command_state.prompt, "$P$G");

    EXPECT_EQ(cp_command_apply(nullptr, &cat), 0);

    std::string autoexec = TempFiles::read(files.autoexec);

    EXPECT_NE(autoexec.find("PROMPT $P$G"), std::string::npos);
    EXPECT_EQ(autoexec.find("SET PROMPT"), std::string::npos);  // SET PROMPT= gives its place to PROMPT
    EXPECT_NE(autoexec.find("REM keep"), std::string::npos);
    EXPECT_EQ(TempFiles::read(files.autoexec_bak), "SET PROMPT=$T\r\nREM keep\r\n");
}

TEST_F(CommandTest, ApplyRemovesAnEmptiedPrompt)
{
    open_files("PROMPT $P$G\r\nREM keep\r\n", "", "");

    command_state.prompt[0] = 0;

    EXPECT_EQ(cp_command_apply(nullptr, &cat), 0);

    std::string autoexec = TempFiles::read(files.autoexec);

    EXPECT_EQ(autoexec.find("PROMPT"), std::string::npos);
    EXPECT_NE(autoexec.find("REM keep"), std::string::npos);
}

TEST_F(CommandTest, ApplyWritesChangedDirectives)
{
    open_files("", "", "[COMMAND]\r\nBeepFreq=880\r\n");

    int beepfreq = find_directive("BeepFreq");
    int history  = find_directive("History");

    ASSERT_GE(beepfreq, 0);
    ASSERT_GE(history, 0);

    strcpy(command_state.values[beepfreq], "440");  // back to its default: the line goes
    strcpy(command_state.values[history], "2048");  // new value: written to [COMMAND]

    EXPECT_EQ(cp_command_apply(nullptr, &cat), 0);

    std::string ini = TempFiles::read(files.ini);

    EXPECT_EQ(ini.find("BeepFreq"), std::string::npos);
    EXPECT_NE(ini.find("History=2048"), std::string::npos);
    EXPECT_NE(ini.find("[COMMAND]"), std::string::npos);
    EXPECT_EQ(TempFiles::read(files.ini_bak), "[COMMAND]\r\nBeepFreq=880\r\n");
}

TEST_F(CommandTest, ApplyKeepsDirectivesInTheirSection)
{
    open_files("", "", "[4DOS]\r\nEditMode=Insert\r\n");

    int editmode = find_directive("EditMode");

    ASSERT_GE(editmode, 0);

    strcpy(command_state.values[editmode], "InitInsert");  // not the default "Overstrike"

    EXPECT_EQ(cp_command_apply(nullptr, &cat), 0);

    std::string ini = TempFiles::read(files.ini);

    EXPECT_NE(ini.find("[4DOS]"), std::string::npos);
    EXPECT_NE(ini.find("EditMode=InitInsert"), std::string::npos);
}

TEST_F(CommandTest, ApplyRemovesADefaultValuedDirectiveFromItsSection)
{
    open_files("", "", "[4DOS]\r\nCompleteHidden=Yes\r\n");

    int completehidden = find_directive("CompleteHidden");

    ASSERT_GE(completehidden, 0);

    strcpy(command_state.values[completehidden], "No");  // its default: the line goes

    EXPECT_EQ(cp_command_apply(nullptr, &cat), 0);

    std::string ini = TempFiles::read(files.ini);

    EXPECT_EQ(ini.find("CompleteHidden"), std::string::npos);
}

TEST_F(CommandTest, ApplyWithoutChangesTouchesNothing)
{
    open_files("PROMPT $P$G\r\n", "", "[COMMAND]\r\nBeepFreq=880\r\n");

    EXPECT_EQ(cp_command_apply(nullptr, &cat), 0);
    EXPECT_EQ(TempFiles::read(files.autoexec), "PROMPT $P$G\r\n");
    EXPECT_EQ(TempFiles::read(files.ini), "[COMMAND]\r\nBeepFreq=880\r\n");
    EXPECT_FALSE(TempFiles::exists(files.autoexec_bak));
    EXPECT_FALSE(TempFiles::exists(files.ini_bak));
}

TEST_F(CommandTest, PreviewExpandsTheCodes)
{
    open_files("PROMPT $P$G\r\n", "", "");

    cp_command_preview(&command_state);

    EXPECT_STREQ(command_state.preview[0], "C:\\DOS64>_");
    EXPECT_FALSE(command_state.preview_escaped);
}

TEST_F(CommandTest, PreviewUsesTheCountrysDateForm)
{
    open_files("PROMPT $d\r\n", "", "");

    cp_command_preview(&command_state);

    // 2026-12-27 is a Sunday by Sakamoto's method; MDY with '-'.
    EXPECT_STREQ(command_state.preview[0], "Sun 12-27-26_");

    stub_date_form      = DOS64_DATE_DMY;
    stub_date_separator = '/';
    cp_command_preview(&command_state);

    EXPECT_STREQ(command_state.preview[0], "Sun 27/12/26_");
}

TEST_F(CommandTest, PreviewLeavesEscapeSequencesOut)
{
    open_files("PROMPT $E[1;33m$P$G\r\n", "", "");

    cp_command_preview(&command_state);

    EXPECT_STREQ(command_state.preview[0], "C:\\DOS64>_");
    EXPECT_TRUE(command_state.preview_escaped);
}

TEST_F(CommandTest, PreviewSplitsLinesAndRubsOutBackspaces)
{
    open_files("PROMPT A$_B\r\n", "", "");

    cp_command_preview(&command_state);

    EXPECT_STREQ(command_state.preview[0], "A");
    EXPECT_STREQ(command_state.preview[1], "B_");

    cp_command_close(&command_state);
    open_files("PROMPT AB$H\r\n", "", "");

    cp_command_preview(&command_state);

    EXPECT_STREQ(command_state.preview[0], "A_");
}

TEST_F(CommandTest, PreviewDefaultsAnEmptyPrompt)
{
    open_files("", "", "");

    cp_command_preview(&command_state);

    EXPECT_STREQ(command_state.preview[0], "c:\\dos64>_");  // drive C: takes $p$g, in lower case

    stub_drive = 0;  // A: takes $n$g
    cp_command_preview(&command_state);

    EXPECT_STREQ(command_state.preview[0], "A>_");
}

TEST_F(CommandTest, PreviewShowsNoUserWithoutAnEnvironment)
{
    open_files("PROMPT $U$V\r\n", "", "");

    cp_command_preview(&command_state);

    EXPECT_STREQ(command_state.preview[0], "5.07_");  // $U nothing, $V the version
}

TEST_F(CommandTest, BuildPromptTab)
{
    open_files("PROMPT $P$G\r\n", "", "");

    sap_object objs[20];

    ASSERT_EQ(cp_command_build(nullptr, &cat, CP_CMD_TAB_PROMPT, objs, 20), 15);
    EXPECT_EQ(objs[5].kind, SAP_OBJ_FIELD);
    EXPECT_EQ(objs[5].value, (uintptr_t)&command_state.prompt_field);
    EXPECT_EQ(objs[12].kind, SAP_OBJ_LIST);
    EXPECT_EQ(objs[12].value, (uintptr_t)&command_state.codes_list);
    EXPECT_EQ(objs[13].value, (uintptr_t)CP_CMD_BASE);
    EXPECT_EQ(objs[14].value, (uintptr_t)(CP_CMD_BASE + 1));
    EXPECT_STREQ(objs[7].text, "C:\\DOS64>_");  // the preview, expanded at build
    EXPECT_NE(strstr(objs[12].text, "$P  The current drive and directory"), nullptr);
}

TEST_F(CommandTest, BuildDirectivesTab)
{
    open_files("", "", "[COMMAND]\r\nBeepFreq=880\r\n");

    sap_object objs[20];

    ASSERT_EQ(cp_command_build(nullptr, &cat, CP_CMD_TAB_DIRECTIVES, objs, 20), 7);
    EXPECT_EQ(objs[5].kind, SAP_OBJ_BUTTON);
    EXPECT_EQ(objs[5].value, (uintptr_t)CP_CMD_BASE);
    EXPECT_EQ(objs[6].kind, SAP_OBJ_LIST);
    EXPECT_EQ(objs[6].value, (uintptr_t)&command_state.list);
    EXPECT_NE(strstr(objs[6].text, "* BeepFreq = 880"), nullptr);
}

TEST_F(CommandTest, AddCodeAppendsTheSelectedCode)
{
    open_files("PROMPT $P\r\n", "", "");

    command_state.code_selected = 4;  // $G
    cp_command_command(nullptr, &cat, CP_CMD_TAB_PROMPT, CP_CMD_BASE);

    EXPECT_STREQ(command_state.prompt, "$P$G");

    command_state.code_selected = 25;  // $XC:
    cp_command_command(nullptr, &cat, CP_CMD_TAB_PROMPT, CP_CMD_BASE);

    EXPECT_STREQ(command_state.prompt, "$P$G$XC:");
}

TEST_F(CommandTest, SyncCopiesOnlyEditedFields)
{
    open_files("PROMPT $P$G\r\n", "", "");

    sap_object objs[20];
    ASSERT_EQ(cp_command_build(nullptr, &cat, CP_CMD_TAB_PROMPT, objs, 20), 15);

    // Untouched: the prompt keeps its value.
    cp_command_sync(nullptr, &cat, CP_CMD_TAB_PROMPT, objs, 15);
    EXPECT_STREQ(command_state.prompt, "$P$G");

    // Edited: the field's text replaces it.
    strcpy(command_state.prompt_field.text, "$T");
    cp_command_sync(nullptr, &cat, CP_CMD_TAB_PROMPT, objs, 15);
    EXPECT_STREQ(command_state.prompt, "$T");
}

TEST_F(CommandTest, SyncKeepsALongPromptUntouched)
{
    open_files("", "", "");

    memset(command_state.prompt, 'x', 100);
    command_state.prompt[100] = 0;
    snprintf(command_state.was_prompt, sizeof(command_state.was_prompt), "%s", command_state.prompt);

    sap_object objs[20];
    ASSERT_EQ(cp_command_build(nullptr, &cat, CP_CMD_TAB_PROMPT, objs, 20), 15);

    EXPECT_EQ(strlen(command_state.prompt_field.text), 79u);  // the field shows the first 79

    cp_command_sync(nullptr, &cat, CP_CMD_TAB_PROMPT, objs, 15);

    EXPECT_EQ(strlen(command_state.prompt), 100u);  // untouched: the full value stays
}

TEST_F(CommandTest, ChangeBeginInitializesFieldAndChoices)
{
    open_files("", "", "[COMMAND]\r\nBeepFreq=880\r\n");

    int beepfreq       = find_directive("BeepFreq");
    int completehidden = find_directive("CompleteHidden");

    ASSERT_GE(beepfreq, 0);
    ASSERT_GE(completehidden, 0);

    // A number directive: a field with its value.
    ASSERT_TRUE(cp_command_change_begin(&command_state, (unsigned)beepfreq));
    EXPECT_STREQ(command_state.edit, "880");
    EXPECT_STREQ(command_state.field.text, "880");

    sap_object objs[8];
    ASSERT_EQ(cp_command_build_change(&command_state, objs, 8), 8);
    EXPECT_EQ(objs[0].kind, SAP_OBJ_BOX);
    EXPECT_STREQ(objs[0].text, "BeepFreq");
    EXPECT_STREQ(objs[1].text, "Default: 440");
    EXPECT_EQ(objs[3].kind, SAP_OBJ_FIELD);

    // A bool directive: a choice list with its value selected.
    ASSERT_TRUE(cp_command_change_begin(&command_state, (unsigned)completehidden));
    EXPECT_EQ(command_state.choice_list.selected, 1);  // "No" is the second choice
    ASSERT_EQ(cp_command_build_change(&command_state, objs, 8), 8);
    EXPECT_EQ(objs[3].kind, SAP_OBJ_LIST);
    EXPECT_STREQ(objs[1].text, "Default: No");
    EXPECT_NE(strstr(command_state.choice_text, "Yes\nNo"), nullptr);
}

TEST_F(CommandTest, ChangeBeginRefusesAValueTooLongForTheField)
{
    open_files(
        "", "",
        "[COMMAND]\r\nLogName=aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa\r\n");

    int logname = find_directive("LogName");

    ASSERT_GE(logname, 0);
    EXPECT_FALSE(cp_command_change_begin(&command_state, (unsigned)logname));
}

TEST_F(CommandTest, ChangeAcceptValidatesTypedValues)
{
    open_files("", "", "");

    int beepfreq = find_directive("BeepFreq");

    ASSERT_GE(beepfreq, 0);
    ASSERT_TRUE(cp_command_change_begin(&command_state, (unsigned)beepfreq));

    strcpy(command_state.edit, "abc");
    EXPECT_FALSE(cp_command_change_accept(&command_state));
    EXPECT_NE(strstr(command_state.alert, "BeepFreq takes a number from 0 to 20000."), nullptr);
    EXPECT_STREQ(command_state.values[beepfreq], "440");  // not committed

    strcpy(command_state.edit, "20001");
    EXPECT_FALSE(cp_command_change_accept(&command_state));

    strcpy(command_state.edit, "880");
    EXPECT_TRUE(cp_command_change_accept(&command_state));
    EXPECT_STREQ(command_state.values[beepfreq], "880");
    EXPECT_NE(strstr(command_state.lines[beepfreq], "BeepFreq = 880"), nullptr);
}

TEST_F(CommandTest, ChangeDefaultCommitsTheDefault)
{
    open_files("", "", "[COMMAND]\r\nBeepFreq=880\r\n");

    int beepfreq = find_directive("BeepFreq");

    ASSERT_GE(beepfreq, 0);
    ASSERT_TRUE(cp_command_change_begin(&command_state, (unsigned)beepfreq));

    cp_command_change_default(&command_state);
    EXPECT_STREQ(command_state.edit, "440");

    cp_command_change_commit(&command_state);
    EXPECT_STREQ(command_state.values[beepfreq], "440");
}

TEST_F(CommandTest, HelpTextJoinsTheDirectiveAndChoiceHelps)
{
    open_files("", "", "");

    int completehidden = find_directive("CompleteHidden");
    int beepfreq       = find_directive("BeepFreq");

    ASSERT_GE(completehidden, 0);
    ASSERT_GE(beepfreq, 0);

    ASSERT_TRUE(cp_command_change_begin(&command_state, (unsigned)completehidden));
    command_state.choice_list.selected = 0;  // "Yes"
    cp_command_help_text(&command_state);

    const shell_directive *d        = command_state.directives[completehidden];
    std::string            expected = std::string(d->help) + "\n\n" + d->choices[0].help;

    EXPECT_EQ(std::string(command_state.alert), expected);

    ASSERT_TRUE(cp_command_change_begin(&command_state, (unsigned)beepfreq));
    cp_command_help_text(&command_state);

    EXPECT_EQ(std::string(command_state.alert), std::string(command_state.directives[beepfreq]->help));
}

TEST_F(CommandTest, CommandWithoutASelectionAlerts)
{
    open_files("", "", "");

    command_state.selected = -1;
    cp_command_command(nullptr, &cat, CP_CMD_TAB_DIRECTIVES, CP_CMD_BASE);

    EXPECT_EQ(alert_count, 1);
    EXPECT_EQ(dialog_run_calls, 0);
}

TEST_F(CommandTest, CommandOpensTheChangeDialog)
{
    open_files("", "", "");

    int beepfreq = find_directive("BeepFreq");

    ASSERT_GE(beepfreq, 0);

    command_state.selected = beepfreq;
    cp_command_command(nullptr, &cat, CP_CMD_TAB_DIRECTIVES, CP_CMD_BASE);

    // The stubbed sap_dialog_run answers -1 (Escape): the dialog closes, changing nothing.
    EXPECT_EQ(dialog_run_calls, 1);
    EXPECT_EQ(alert_count, 0);
    EXPECT_STREQ(command_state.values[beepfreq], "440");
}

TEST_F(CommandTest, IniPathFollowsTheShell)
{
    open_files("", "SHELL=C:\\DOS64\\COMMAND.COM /P\r\n", "");

    char path[300], backup[300];

    stub_get_info_result = 0;  // COMMAND.INI exists beside the shell
    cp_command_ini_path(&command_state, 'C', path, sizeof(path), backup, sizeof(backup));

    EXPECT_STREQ(path, "C:\\DOS64\\COMMAND.INI");
    EXPECT_STREQ(backup, "C:\\DOS64\\COMMAND.BAK");
    EXPECT_STREQ(stub_get_info_path, "C:\\DOS64\\COMMAND.INI");

    stub_get_info_result = -1;  // not there: the boot drive's root
    cp_command_ini_path(&command_state, 'C', path, sizeof(path), backup, sizeof(backup));

    EXPECT_STREQ(path, "C:\\COMMAND.INI");
    EXPECT_STREQ(backup, "C:\\COMMAND.BAK");
}

TEST_F(CommandTest, IniPathFallsBackToTheBootRoot)
{
    open_files("", "REM no SHELL=\r\n", "");

    char path[300], backup[300];

    cp_command_ini_path(&command_state, 'D', path, sizeof(path), backup, sizeof(backup));

    EXPECT_STREQ(path, "D:\\COMMAND.INI");
    EXPECT_STREQ(backup, "D:\\COMMAND.BAK");
}