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
 * @file settings.c
 * @brief COMMAND.COM's settings: COMMAND.INI and its directives.
 *
 * COMMAND.INI takes 4DOS.INI's sections and directives. It is looked for where @inifile on the command line says,
 * next to COMMAND.COM, then in the root of the boot drive. Its global section, [COMMAND] or 4DOS's [4DOS], applies to
 * every shell, [Primary] to the first and [Secondary] to the others, which read the file again without reporting its
 * errors, as the first one did. The directives that mean something on DOS64 set the shell up; those for hardware and
 * systems DOS64 is not, such as swapping, UMBs, OS/2 and Windows, are accepted and left. A directive 4DOS never had is
 * an error.
 */

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <dos64/dos64.h>
#include <shell/ini.h>

#include "command.h"

typedef struct
{
    const char *file;
    bool        primary;
    int         errors;
    int         depth;  ///< Of Include.
} ini_reading;

/** Errors in COMMAND.INI are not shown: a secondary shell reads what the primary one already reported. */
static bool quiet;

/** Directives 4DOS has that DOS64 accepts and leaves: they are about hardware, systems and memory it does not have. */
static const char *const ignored[] = {
    "ANSI",
    "AmPm",
    "CDDWinColors",
    "CDDWinHeight",
    "CDDWinLeft",
    "CDDWinTop",
    "CDDWinWidth",
    "ClearKeyMap",
    "DVCleanup",
    "Debug",
    "DiskReset",
    "Environment",
    "EnvFree",
    "Alias",
    "Function",
    "FullINT2E",
    "FuzzyCD",
    "HelpOptions",
    "HelpPath",
    "INIQuery",
    "Inherit",
    "InstallPath",
    "LFNToggle",
    "ListColors",
    "ListStatBarColors",
    "ListboxBarColors",
    "LocalAliases",
    "LocalDirHistory",
    "LocalFunctions",
    "LocalHistory",
    "MessageServer",
    "Mouse",
    "NetwareNames",
    "NextINIFile",
    "OutputBIOS",
    "PopupWinColors",
    "PopupWinHeight",
    "PopupWinLeft",
    "PopupWinTop",
    "PopupWinWidth",
    "Printer",
    "REXXPath",
    "SDFlush",
    "ScreenColumns",
    "SelectColors",
    "SelectStatBarColors",
    "StackSize",
    "SwapReopen",
    "Swapping",
    "TreePath",
    "UMBAlias",
    "UMBDirHistory",
    "UMBEnvironment",
    "UMBFunction",
    "UMBHistory",
    "UMBLoad",
    "UniqueSwapName",
    "Win95LFN",
    "Win95SFNSearch",
    "TabStops",
    "DescriptionMax",
    "FileCompletion",
    "CopyPrompt",
    "InputColors",
    "StdColors",
    "AddFile",
    "AliasExpand",
    "Backspace",
    "BeginLine",
    "CommandEscape",
    "Del",
    "DelHistory",
    "DelToBeginning",
    "DelToEnd",
    "DelWordLeft",
    "DelWordRight",
    "DirWinOpen",
    "Down",
    "EndHistory",
    "EndLine",
    "EraseLine",
    "ExecLine",
    "Help",
    "HistWinOpen",
    "Ins",
    "Left",
    "LineToEnd",
    "ListExit",
    "ListFind",
    "ListFindReverse",
    "ListHex",
    "ListHighBit",
    "ListInfo",
    "ListNext",
    "ListPrevious",
    "ListPrint",
    "ListWrap",
    "NextFile",
    "NextHistory",
    "NormalEditKey",
    "NormalKey",
    "NormalListKey",
    "NormalPopupKey",
    "PopFile",
    "PopupWinBegin",
    "PopupWinDel",
    "PopupWinEdit",
    "PopupWinEnd",
    "PopupWinExec",
    "PrevFile",
    "PrevHistory",
    "RepeatFile",
    "Right",
    "SaveHistory",
    "Up",
    "WordLeft",
    "WordRight",
};

static bool is(const char *name, const char *wanted) { return !dos64_stricmp(name, wanted); }

static void ini_error(const char *file, unsigned line, const char *what, const char *text)
{
    if(quiet) return;

    if(file)
        err_print("Error on line %u of %s: %s \"%.32s\"\n", line, file, what, text);
    else
        err_print("%s \"%.32s\"\n", what, text);
}

static bool number_value(const char *value, long *result)
{
    char *end;

    *result = strtol(value, &end, 10);

    return end != value && !*end;
}

/** Applies one directive; false after saying why it is not valid. */
bool setting_apply(const char *name, const char *raw_value, const char *file, unsigned line)
{
    char value[LINE_MAX_BYTES];
    long n;
    bool b;
    char c;

    snprintf(value, sizeof(value), "%s", raw_value);

    // Strings keep everything after the =; other values lose a comment after them.
    bool string = is(name, "AutoExecPath") || is(name, "AutoExecParms") || is(name, "4StartPath") ||
                  is(name, "ColorDir") || is(name, "DescriptionName") || is(name, "LogName") || is(name, "HistLogName");

    if(!string) shell_ini_uncomment(value);

#define BOOL_SETTING(directive, field)               \
    if(is(name, directive))                          \
    {                                                \
        if(!shell_ini_bool(value, &b)) goto invalid; \
        shell.field = b;                             \
        return true;                                 \
    }
#define NUMBER_SETTING(directive, field, low, high)                           \
    if(is(name, directive))                                                   \
    {                                                                         \
        if(!number_value(value, &n) || n < (low) || n > (high)) goto invalid; \
        shell.field = (unsigned)n;                                            \
        return true;                                                          \
    }
#define CHAR_SETTING(directive, field)                                        \
    if(is(name, directive))                                                   \
    {                                                                         \
        if(!shell_ini_char(value, &c) || strchr("|<> \t,=", c)) goto invalid; \
        shell.field = c;                                                      \
        return true;                                                          \
    }
// DecimalChar and ThousandsChar may be Auto, the country's.
#define SEPARATOR_SETTING(directive, field)                  \
    if(is(name, directive) && !dos64_stricmp(value, "Auto")) \
    {                                                        \
        shell.field = 0;                                     \
        return true;                                         \
    }                                                        \
    CHAR_SETTING(directive, field)
#define STRING_SETTING(directive, field)                         \
    if(is(name, directive))                                      \
    {                                                            \
        snprintf(shell.field, sizeof(shell.field), "%s", value); \
        return true;                                             \
    }

    STRING_SETTING("AutoExecPath", autoexec_path)
    STRING_SETTING("AutoExecParms", autoexec_parameters)
    STRING_SETTING("4StartPath", start_path)
    STRING_SETTING("ColorDir", color_dir)
    STRING_SETTING("DescriptionName", description_name)
    STRING_SETTING("LogName", log_name)
    STRING_SETTING("HistLogName", history_log_name)

    // BrightBG tells the display, as SETDOS /B does: bright backgrounds, or blinking text.
    if(is(name, "BrightBG"))
    {
        if(!shell_ini_bool(value, &b)) goto invalid;

        shell.bright_background = b;
        dos64_video_blink(b ? 0 : 1);
        return true;
    }

    BOOL_SETTING("LogErrors", error_log_on)
    BOOL_SETTING("LineInput", line_input)
    BOOL_SETTING("UpperCase", upper_case)
    NUMBER_SETTING("ScreenRows", rows, 0, 255)
    BOOL_SETTING("BatchEcho", batch_echo)
    BOOL_SETTING("NoClobber", no_clobber)
    BOOL_SETTING("CritFail", critical_fail)
    BOOL_SETTING("AppendToDir", append_to_directories)
    BOOL_SETTING("CompleteHidden", complete_hidden)
    BOOL_SETTING("Descriptions", descriptions)
    BOOL_SETTING("HistWrap", history_wrap)
    BOOL_SETTING("HistCopy", history_copy)
    BOOL_SETTING("HistMove", history_move)
    BOOL_SETTING("PauseOnError", pause_on_error)
    NUMBER_SETTING("EvalMax", eval_max, 0, 10)
    NUMBER_SETTING("EvalMin", eval_min, 0, 10)
    NUMBER_SETTING("HistMin", history_min, 0, 511)
    NUMBER_SETTING("History", history_bytes, 256, 65535)
    NUMBER_SETTING("DirHistory", directory_history_bytes, 256, 65535)
    NUMBER_SETTING("BeepFreq", beep_frequency, 0, 20000)
    NUMBER_SETTING("BeepLength", beep_length, 0, 1000)
    NUMBER_SETTING("CursorIns", cursor_insert, 0, 100)
    NUMBER_SETTING("CursorOver", cursor_overstrike, 0, 100)
    CHAR_SETTING("CommandSep", syntax.separator)
    CHAR_SETTING("EscapeChar", syntax.escape)
    CHAR_SETTING("ParameterChar", syntax.parameter)
    SEPARATOR_SETTING("DecimalChar", decimal_char)
    SEPARATOR_SETTING("ThousandsChar", thousands_char)

    if(is(name, "EditMode"))
    {
        if(is(value, "Overstrike"))
            shell.edit_mode = EDIT_OVERSTRIKE;
        else if(is(value, "Insert"))
            shell.edit_mode = EDIT_INSERT;
        else if(is(value, "InitOverstrike"))
            shell.edit_mode = EDIT_INIT_OVERSTRIKE;
        else if(is(value, "InitInsert"))
            shell.edit_mode = EDIT_INIT_INSERT;
        else
            goto invalid;

        return true;
    }

    if(is(name, "HistDups"))
    {
        if(is(value, "Off"))
            shell.history_duplicates = 'O';
        else if(is(value, "First"))
            shell.history_duplicates = 'F';
        else if(is(value, "Last"))
            shell.history_duplicates = 'L';
        else
            goto invalid;

        return true;
    }

    for(size_t i = 0; i < sizeof(ignored) / sizeof(ignored[0]); i++)
        if(is(name, ignored[i])) return true;

    // Colour and key directives DOS64 has not got yet are accepted too.
    if(strstr(name, "Colors") || strstr(name, "Key")) return true;

    ini_error(file, line, "Unknown directive", name);
    return false;

invalid:
    ini_error(file, line, "Invalid value", raw_value);
    return false;

#undef BOOL_SETTING
#undef NUMBER_SETTING
#undef CHAR_SETTING
#undef STRING_SETTING
}

static void read_ini_file(const char *path, ini_reading *r);

static bool directive(void *context, const char *section, const char *name, const char *value, unsigned line)
{
    ini_reading *r = context;

    // The global section is for every shell, [Primary] for the first, [Secondary] for the others.
    if(!dos64_stricmp(section, "Primary") && !r->primary) return true;
    if(!dos64_stricmp(section, "Secondary") && r->primary) return true;
    if(dos64_stricmp(section, "4DOS") && dos64_stricmp(section, "COMMAND") && dos64_stricmp(section, "Primary") &&
       dos64_stricmp(section, "Secondary"))
        return true;

    if(!dos64_stricmp(name, "Include"))
    {
        if(r->depth >= 8) return true;

        ini_reading inner = {value, r->primary, 0, r->depth + 1};

        read_ini_file(value, &inner);
        r->errors += inner.errors;
        return true;
    }

    if(!setting_apply(name, value, r->file, line)) r->errors++;

    return true;
}

static void read_ini_file(const char *path, ini_reading *r)
{
    int fd = dos64_open(path, DOS64_OPEN_READ, 0);

    if(fd < 0) return;

    long  size = dos64_seek(fd, 0, DOS64_SEEK_END);
    char *text = size > 0 ? malloc((size_t)size) : NULL;

    if(text && dos64_seek(fd, 0, DOS64_SEEK_SET) == 0 && dos64_read(fd, text, (size_t)size) == size)
    {
        size_t length = (size_t)size;

        text = text_to_utf8(text, &length);
        shell_ini_parse(text, length, directive, r);
    }

    free(text);
    dos64_close(fd);
}

void settings_defaults(void)
{
    shell.batch_echo              = true;
    shell.lfnfor                  = true;
    shell.edit_mode               = EDIT_OVERSTRIKE;
    shell.history_wrap            = true;
    shell.history_duplicates      = 'O';
    shell.history_bytes           = 1024;
    shell.directory_history_bytes = 256;
    shell.beep_frequency          = 440;
    shell.beep_length             = 2;
    shell.cursor_insert           = 100;
    shell.cursor_overstrike       = 10;
    shell.switch_char             = '/';
    shell.descriptions            = true;
    shell.pause_on_error          = true;
    shell.decimal_char            = 0;  // Auto: the country's.
    shell.thousands_char          = 0;
    snprintf(shell.description_name, sizeof(shell.description_name), "DESCRIPT.ION");
    snprintf(shell.log_name, sizeof(shell.log_name), "%c:\\COMLOG", shell.boot_drive ? shell.boot_drive : 'C');
    snprintf(shell.history_log_name, sizeof(shell.history_log_name), "%c:\\COMHLOG",
             shell.boot_drive ? shell.boot_drive : 'C');
}

bool settings_read(const char *path)
{
    char        found[PATH_BYTES];
    ini_reading r = {found, shell.permanent, 0, 0};

    if(path && *path)
        snprintf(found, sizeof(found), "%s", path);
    else
    {
        // Next to COMMAND.COM, then in the root of the boot drive.
        const char *comspec = env_get("COMSPEC", 7);
        const char *slash   = comspec ? strrchr(comspec, '\\') : NULL;

        found[0] = '\0';

        if(slash)
        {
            snprintf(found, sizeof(found), "%.*sCOMMAND.INI", (int)(slash - comspec + 1), comspec);

            if(dos64_get_attributes(found) < 0) found[0] = '\0';
        }

        if(!found[0]) snprintf(found, sizeof(found), "%c:\\COMMAND.INI", shell.boot_drive);
    }

    if(dos64_get_attributes(found) < 0) return false;

    // A secondary shell reads the same file quietly, unless it was given one of its own.
    quiet = !shell.permanent && !(path && *path);

    snprintf(shell.ini_name, sizeof(shell.ini_name), "%s", found);
    read_ini_file(found, &r);
    quiet = false;

    if(r.errors && shell.pause_on_error && !(!shell.permanent && !(path && *path)))
    {
        out_print("Press any key to continue...");
        dos64_console_read(0);
        out_print("\n");
    }

    return true;
}