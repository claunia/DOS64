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
 * @file directives.c
 * @brief COMMAND.INI's directives: what each takes, its default and what it does, for COMMAND.COM and CONFIGURE.
 */

#include <stdlib.h>
#include <string.h>

#include <shell/directives.h>
#include <shell/ini.h>

// clang-format off: the tables are laid out by hand.

static const shell_directive_choice appendtodir_choices[] = {
    {"Yes",
     "A \\ follows each directory Tab completes."},
    {"No",
     "Directories are completed without a \\, but at the start of a line (the default)."},
};

static const shell_directive_choice batchecho_choices[] = {
    {"Yes",
     "Batch files show each command before running it, until ECHO OFF (the default)."},
    {"No",
     "Batch files run without showing their commands, until ECHO ON."},
};

static const shell_directive_choice brightbg_choices[] = {
    {"Yes",
     "Bright background colours, with no blinking text."},
    {"No",
     "Blinking text, with the eight dark background colours alone."},
};

static const shell_directive_choice completehidden_choices[] = {
    {"Yes",
     "Tab completes hidden and system files too."},
    {"No",
     "Tab passes hidden and system files over (the default)."},
};

static const shell_directive_choice critfail_choices[] = {
    {"Yes",
     "Disk errors fail at once, as if Fail had been chosen."},
    {"No",
     "Disk errors ask Abort, Retry, Fail (the default)."},
};

static const shell_directive_choice descriptions_choices[] = {
    {"Yes",
     "COPY, MOVE, REN and DEL take a file's description with it (the default)."},
    {"No",
     "Descriptions stay where they are, and may go stale."},
};

static const shell_directive_choice editmode_choices[] = {
    {"Overstrike",
     "Each line starts in overstrike: what is typed replaces what is under the cursor (the default)."},
    {"Insert",
     "Each line starts in insert: what is typed goes in before what is under the cursor."},
    {"InitOverstrike",
     "The first line starts in overstrike, and each one after it in the mode the line before ended in."},
    {"InitInsert",
     "The first line starts in insert, and each one after it in the mode the line before ended in."},
};

static const shell_directive_choice histcopy_choices[] = {
    {"Yes",
     "A line called back and run is copied to the history's end."},
    {"No",
     "The line stays where it was in the history (the default)."},
};

static const shell_directive_choice histdups_choices[] = {
    {"Off",
     "Every line is kept, repeated ones too (the default)."},
    {"First",
     "A repeated line is not kept again: the older one stays where it is."},
    {"Last",
     "A repeated line moves to the end: the newer one is kept."},
};

static const shell_directive_choice histmove_choices[] = {
    {"Yes",
     "A line called back and run moves to the history's end."},
    {"No",
     "The line stays where it was in the history (the default)."},
};

static const shell_directive_choice histwrap_choices[] = {
    {"Yes",
     "Up past the oldest line goes to the newest, and Down back round (the default)."},
    {"No",
     "Up and Down stop at the history's ends."},
};

static const shell_directive_choice lineinput_choices[] = {
    {"Yes",
     "Lines are read with DOS's keys, F1 to F6, without the line editor."},
    {"No",
     "COMMAND.COM's line editor, with history and completion (the default)."},
};

static const shell_directive_choice logerrors_choices[] = {
    {"Yes",
     "LOG records error messages as well as the commands."},
    {"No",
     "LOG records the commands alone (the default)."},
};

static const shell_directive_choice noclobber_choices[] = {
    {"Yes",
     "> never replaces a file, and >> never creates one."},
    {"No",
     "> replaces files and >> creates them, as in DOS (the default)."},
};

static const shell_directive_choice pauseonerror_choices[] = {
    {"Yes",
     "COMMAND.COM waits for a key after COMMAND.INI's errors (the default)."},
    {"No",
     "Errors are shown, and start-up goes on at once."},
};

static const shell_directive_choice uppercase_choices[] = {
    {"Yes",
     "File names are shown in upper case, as in DOS."},
    {"No",
     "File names are shown as they were written (the default)."},
};

// Sorted by name: shell_directive_find() looks them up in halves.
const shell_directive shell_directives[] = {
    {"4StartPath", SHELL_DIRECTIVE_STRING, 0, 0, NULL, 0, NULL,
     "The directory COMSTART.BAT and COMEXIT.BAT are looked for in, which every shell runs when it starts "
     "and ends. Without it, COMMAND.COM's own directory."},
    {"AddFile", SHELL_DIRECTIVE_IGNORED, 0, 0, NULL, 0, NULL, NULL},
    {"Alias", SHELL_DIRECTIVE_IGNORED, 0, 0, NULL, 0, NULL, NULL},
    {"AliasExpand", SHELL_DIRECTIVE_IGNORED, 0, 0, NULL, 0, NULL, NULL},
    {"AmPm", SHELL_DIRECTIVE_IGNORED, 0, 0, NULL, 0, NULL, NULL},
    {"ANSI", SHELL_DIRECTIVE_IGNORED, 0, 0, NULL, 0, NULL, NULL},
    {"AppendToDir", SHELL_DIRECTIVE_BOOL, 0, 0, appendtodir_choices, 2, "No",
     "Puts a \\ after the directories Tab completes, as Tab always does at the start of a line, so that "
     "the next name can be typed at once."},
    {"AutoExecParms", SHELL_DIRECTIVE_STRING, 0, 0, NULL, 0, "",
     "The parameters the first shell gives AUTOEXEC.BAT, as %1 and on."},
    {"AutoExecPath", SHELL_DIRECTIVE_STRING, 0, 0, NULL, 0, NULL,
     "The batch file the first shell runs instead of AUTOEXEC.BAT. Without it, AUTOEXEC.BAT in the root "
     "of the boot drive."},
    {"Backspace", SHELL_DIRECTIVE_IGNORED, 0, 0, NULL, 0, NULL, NULL},
    {"BatchEcho", SHELL_DIRECTIVE_BOOL, 0, 0, batchecho_choices, 2, "Yes",
     "Whether batch files echo their commands from the start, as ECHO ON does; ECHO OFF in the file turns "
     "it off either way."},
    {"BeepFreq", SHELL_DIRECTIVE_NUMBER, 0, 20000, NULL, 0, "440",
     "The tone BEEP sounds, in hertz, from 0 to 20000; 0 is silence."},
    {"BeepLength", SHELL_DIRECTIVE_NUMBER, 0, 1000, NULL, 0, "2",
     "How long BEEP sounds, in system clock ticks of about 55 ms, from 0 to 1000."},
    {"BeginLine", SHELL_DIRECTIVE_IGNORED, 0, 0, NULL, 0, NULL, NULL},
    {"BrightBG", SHELL_DIRECTIVE_BOOL, 0, 0, brightbg_choices, 2, NULL,
     "Shows bright backgrounds, Yes, or blinking text, No, as SETDOS /B1 and /B0 do. Without it, the "
     "display is left as it is."},
    {"CDDWinColors", SHELL_DIRECTIVE_IGNORED, 0, 0, NULL, 0, NULL, NULL},
    {"CDDWinHeight", SHELL_DIRECTIVE_IGNORED, 0, 0, NULL, 0, NULL, NULL},
    {"CDDWinLeft", SHELL_DIRECTIVE_IGNORED, 0, 0, NULL, 0, NULL, NULL},
    {"CDDWinTop", SHELL_DIRECTIVE_IGNORED, 0, 0, NULL, 0, NULL, NULL},
    {"CDDWinWidth", SHELL_DIRECTIVE_IGNORED, 0, 0, NULL, 0, NULL, NULL},
    {"ClearKeyMap", SHELL_DIRECTIVE_IGNORED, 0, 0, NULL, 0, NULL, NULL},
    {"ColorDir", SHELL_DIRECTIVE_STRING, 0, 0, NULL, 0, "",
     "The colours DIR gives files by their extensions and attributes, when the COLORDIR variable is not "
     "set, as \"EXE COM: bright red; DIRS: bright blue\". See COLORS in HELP."},
    {"CommandEscape", SHELL_DIRECTIVE_IGNORED, 0, 0, NULL, 0, NULL, NULL},
    {"CommandSep", SHELL_DIRECTIVE_CHAR, 0, 0, NULL, 0, "^",
     "The character that separates commands on one line, as in DIR ^ CD \\. It cannot be | < > , = or a "
     "blank."},
    {"CompleteHidden", SHELL_DIRECTIVE_BOOL, 0, 0, completehidden_choices, 2, "No",
     "Whether Tab completes the names of hidden and system files too."},
    {"CopyPrompt", SHELL_DIRECTIVE_IGNORED, 0, 0, NULL, 0, NULL, NULL},
    {"CritFail", SHELL_DIRECTIVE_BOOL, 0, 0, critfail_choices, 2, "No",
     "Fails disk errors at once, as if Fail were chosen, instead of asking Abort, Retry, Fail; COMMAND /F "
     "does the same."},
    {"CursorIns", SHELL_DIRECTIVE_NUMBER, 0, 100, NULL, 0, "100",
     "The cursor's height while typing inserts, as a percentage of the character cell, from 0 to 100."},
    {"CursorOver", SHELL_DIRECTIVE_NUMBER, 0, 100, NULL, 0, "10",
     "The cursor's height while typing overstrikes, as a percentage of the character cell, from 0 to 100."},
    {"Debug", SHELL_DIRECTIVE_IGNORED, 0, 0, NULL, 0, NULL, NULL},
    {"DecimalChar", SHELL_DIRECTIVE_SEPARATOR, 0, 0, NULL, 0, "Auto",
     "The decimal separator @EVAL and the numbers COMMAND.COM shows use: a character, or Auto for the "
     "country's."},
    {"Del", SHELL_DIRECTIVE_IGNORED, 0, 0, NULL, 0, NULL, NULL},
    {"DelHistory", SHELL_DIRECTIVE_IGNORED, 0, 0, NULL, 0, NULL, NULL},
    {"DelToBeginning", SHELL_DIRECTIVE_IGNORED, 0, 0, NULL, 0, NULL, NULL},
    {"DelToEnd", SHELL_DIRECTIVE_IGNORED, 0, 0, NULL, 0, NULL, NULL},
    {"DelWordLeft", SHELL_DIRECTIVE_IGNORED, 0, 0, NULL, 0, NULL, NULL},
    {"DelWordRight", SHELL_DIRECTIVE_IGNORED, 0, 0, NULL, 0, NULL, NULL},
    {"DescriptionMax", SHELL_DIRECTIVE_IGNORED, 0, 0, NULL, 0, NULL, NULL},
    {"DescriptionName", SHELL_DIRECTIVE_STRING, 0, 0, NULL, 0, "DESCRIPT.ION",
     "The hidden file in each directory that keeps its files' descriptions, which DESCRIBE writes and DIR "
     "shows."},
    {"Descriptions", SHELL_DIRECTIVE_BOOL, 0, 0, descriptions_choices, 2, "Yes",
     "Whether COPY, MOVE, REN and DEL keep a file's description with it, in DESCRIPT.ION."},
    {"DirHistory", SHELL_DIRECTIVE_NUMBER, 256, 65535, NULL, 0, "256",
     "The size of the history of directories CD and the like went to, which Ctrl+PgUp shows, in bytes "
     "from 256 to 65535."},
    {"DirWinOpen", SHELL_DIRECTIVE_IGNORED, 0, 0, NULL, 0, NULL, NULL},
    {"DiskReset", SHELL_DIRECTIVE_IGNORED, 0, 0, NULL, 0, NULL, NULL},
    {"Down", SHELL_DIRECTIVE_IGNORED, 0, 0, NULL, 0, NULL, NULL},
    {"DVCleanup", SHELL_DIRECTIVE_IGNORED, 0, 0, NULL, 0, NULL, NULL},
    {"EditMode", SHELL_DIRECTIVE_CHOICE, 0, 0, editmode_choices, 4, "Overstrike",
     "The mode the line editor starts each command line in; Ins switches between them."},
    {"EndHistory", SHELL_DIRECTIVE_IGNORED, 0, 0, NULL, 0, NULL, NULL},
    {"EndLine", SHELL_DIRECTIVE_IGNORED, 0, 0, NULL, 0, NULL, NULL},
    {"EnvFree", SHELL_DIRECTIVE_IGNORED, 0, 0, NULL, 0, NULL, NULL},
    {"Environment", SHELL_DIRECTIVE_IGNORED, 0, 0, NULL, 0, NULL, NULL},
    {"EraseLine", SHELL_DIRECTIVE_IGNORED, 0, 0, NULL, 0, NULL, NULL},
    {"EscapeChar", SHELL_DIRECTIVE_CHAR, 0, 0, NULL, 0, "24",
     "The character that makes the next one plain, as Ctrl+X does before a > meant literally; given as a "
     "character or its code, 24 for Ctrl+X. It cannot be | < > , = or a blank."},
    {"EvalMax", SHELL_DIRECTIVE_NUMBER, 0, 10, NULL, 0, "10",
     "The most decimals @EVAL shows, from 0 to 10."},
    {"EvalMin", SHELL_DIRECTIVE_NUMBER, 0, 10, NULL, 0, "0",
     "The fewest decimals @EVAL shows, from 0 to 10, padding with zeros."},
    {"ExecLine", SHELL_DIRECTIVE_IGNORED, 0, 0, NULL, 0, NULL, NULL},
    {"FileCompletion", SHELL_DIRECTIVE_IGNORED, 0, 0, NULL, 0, NULL, NULL},
    {"FullINT2E", SHELL_DIRECTIVE_IGNORED, 0, 0, NULL, 0, NULL, NULL},
    {"Function", SHELL_DIRECTIVE_IGNORED, 0, 0, NULL, 0, NULL, NULL},
    {"FuzzyCD", SHELL_DIRECTIVE_IGNORED, 0, 0, NULL, 0, NULL, NULL},
    {"Help", SHELL_DIRECTIVE_IGNORED, 0, 0, NULL, 0, NULL, NULL},
    {"HelpOptions", SHELL_DIRECTIVE_IGNORED, 0, 0, NULL, 0, NULL, NULL},
    {"HelpPath", SHELL_DIRECTIVE_IGNORED, 0, 0, NULL, 0, NULL, NULL},
    {"HistCopy", SHELL_DIRECTIVE_BOOL, 0, 0, histcopy_choices, 2, "No",
     "Whether a line called back from the history and run is copied to its end too."},
    {"HistDups", SHELL_DIRECTIVE_CHOICE, 0, 0, histdups_choices, 3, "Off",
     "Whether the command history keeps a line typed again."},
    {"HistLogName", SHELL_DIRECTIVE_STRING, 0, 0, NULL, 0, NULL,
     "The file LOG /H writes the command history to. Without it, COMHLOG in the root of the boot drive."},
    {"HistMin", SHELL_DIRECTIVE_NUMBER, 0, 511, NULL, 0, "0",
     "The shortest line the history keeps, from 0 to 511 characters; shorter ones are not kept."},
    {"HistMove", SHELL_DIRECTIVE_BOOL, 0, 0, histmove_choices, 2, "No",
     "Whether a line called back from the history and run moves to its end."},
    {"History", SHELL_DIRECTIVE_NUMBER, 256, 65535, NULL, 0, "1024",
     "The size of the command history, which Up and Down go through, in bytes from 256 to 65535."},
    {"HistWinOpen", SHELL_DIRECTIVE_IGNORED, 0, 0, NULL, 0, NULL, NULL},
    {"HistWrap", SHELL_DIRECTIVE_BOOL, 0, 0, histwrap_choices, 2, "Yes",
     "Whether Up and Down go round the history, from its end to its start and back."},
    {"Inherit", SHELL_DIRECTIVE_IGNORED, 0, 0, NULL, 0, NULL, NULL},
    {"INIQuery", SHELL_DIRECTIVE_IGNORED, 0, 0, NULL, 0, NULL, NULL},
    {"InputColors", SHELL_DIRECTIVE_IGNORED, 0, 0, NULL, 0, NULL, NULL},
    {"Ins", SHELL_DIRECTIVE_IGNORED, 0, 0, NULL, 0, NULL, NULL},
    {"InstallPath", SHELL_DIRECTIVE_IGNORED, 0, 0, NULL, 0, NULL, NULL},
    {"Left", SHELL_DIRECTIVE_IGNORED, 0, 0, NULL, 0, NULL, NULL},
    {"LFNToggle", SHELL_DIRECTIVE_IGNORED, 0, 0, NULL, 0, NULL, NULL},
    {"LineInput", SHELL_DIRECTIVE_BOOL, 0, 0, lineinput_choices, 2, "No",
     "Reads command lines with DOS's editing keys, F1 to F6, instead of COMMAND.COM's line editor."},
    {"LineToEnd", SHELL_DIRECTIVE_IGNORED, 0, 0, NULL, 0, NULL, NULL},
    {"ListboxBarColors", SHELL_DIRECTIVE_IGNORED, 0, 0, NULL, 0, NULL, NULL},
    {"ListColors", SHELL_DIRECTIVE_IGNORED, 0, 0, NULL, 0, NULL, NULL},
    {"ListExit", SHELL_DIRECTIVE_IGNORED, 0, 0, NULL, 0, NULL, NULL},
    {"ListFind", SHELL_DIRECTIVE_IGNORED, 0, 0, NULL, 0, NULL, NULL},
    {"ListFindReverse", SHELL_DIRECTIVE_IGNORED, 0, 0, NULL, 0, NULL, NULL},
    {"ListHex", SHELL_DIRECTIVE_IGNORED, 0, 0, NULL, 0, NULL, NULL},
    {"ListHighBit", SHELL_DIRECTIVE_IGNORED, 0, 0, NULL, 0, NULL, NULL},
    {"ListInfo", SHELL_DIRECTIVE_IGNORED, 0, 0, NULL, 0, NULL, NULL},
    {"ListNext", SHELL_DIRECTIVE_IGNORED, 0, 0, NULL, 0, NULL, NULL},
    {"ListPrevious", SHELL_DIRECTIVE_IGNORED, 0, 0, NULL, 0, NULL, NULL},
    {"ListPrint", SHELL_DIRECTIVE_IGNORED, 0, 0, NULL, 0, NULL, NULL},
    {"ListStatBarColors", SHELL_DIRECTIVE_IGNORED, 0, 0, NULL, 0, NULL, NULL},
    {"ListWrap", SHELL_DIRECTIVE_IGNORED, 0, 0, NULL, 0, NULL, NULL},
    {"LocalAliases", SHELL_DIRECTIVE_IGNORED, 0, 0, NULL, 0, NULL, NULL},
    {"LocalDirHistory", SHELL_DIRECTIVE_IGNORED, 0, 0, NULL, 0, NULL, NULL},
    {"LocalFunctions", SHELL_DIRECTIVE_IGNORED, 0, 0, NULL, 0, NULL, NULL},
    {"LocalHistory", SHELL_DIRECTIVE_IGNORED, 0, 0, NULL, 0, NULL, NULL},
    {"LogErrors", SHELL_DIRECTIVE_BOOL, 0, 0, logerrors_choices, 2, "No",
     "Whether LOG records error messages too, besides the commands."},
    {"LogName", SHELL_DIRECTIVE_STRING, 0, 0, NULL, 0, NULL,
     "The file LOG writes the commands to. Without it, COMLOG in the root of the boot drive."},
    {"MessageServer", SHELL_DIRECTIVE_IGNORED, 0, 0, NULL, 0, NULL, NULL},
    {"Mouse", SHELL_DIRECTIVE_IGNORED, 0, 0, NULL, 0, NULL, NULL},
    {"NetwareNames", SHELL_DIRECTIVE_IGNORED, 0, 0, NULL, 0, NULL, NULL},
    {"NextFile", SHELL_DIRECTIVE_IGNORED, 0, 0, NULL, 0, NULL, NULL},
    {"NextHistory", SHELL_DIRECTIVE_IGNORED, 0, 0, NULL, 0, NULL, NULL},
    {"NextINIFile", SHELL_DIRECTIVE_IGNORED, 0, 0, NULL, 0, NULL, NULL},
    {"NoClobber", SHELL_DIRECTIVE_BOOL, 0, 0, noclobber_choices, 2, "No",
     "Keeps redirection from losing files: > does not replace a file that exists, and >> does not create "
     "one."},
    {"NormalEditKey", SHELL_DIRECTIVE_IGNORED, 0, 0, NULL, 0, NULL, NULL},
    {"NormalKey", SHELL_DIRECTIVE_IGNORED, 0, 0, NULL, 0, NULL, NULL},
    {"NormalListKey", SHELL_DIRECTIVE_IGNORED, 0, 0, NULL, 0, NULL, NULL},
    {"NormalPopupKey", SHELL_DIRECTIVE_IGNORED, 0, 0, NULL, 0, NULL, NULL},
    {"OutputBIOS", SHELL_DIRECTIVE_IGNORED, 0, 0, NULL, 0, NULL, NULL},
    {"ParameterChar", SHELL_DIRECTIVE_CHAR, 0, 0, NULL, 0, "&",
     "The character of %n& and %&, the parameters from the nth on. It cannot be | < > , = or a blank."},
    {"PauseOnError", SHELL_DIRECTIVE_BOOL, 0, 0, pauseonerror_choices, 2, "Yes",
     "Waits for a key after the errors COMMAND.INI has, so that they can be read."},
    {"PopFile", SHELL_DIRECTIVE_IGNORED, 0, 0, NULL, 0, NULL, NULL},
    {"PopupWinBegin", SHELL_DIRECTIVE_IGNORED, 0, 0, NULL, 0, NULL, NULL},
    {"PopupWinColors", SHELL_DIRECTIVE_IGNORED, 0, 0, NULL, 0, NULL, NULL},
    {"PopupWinDel", SHELL_DIRECTIVE_IGNORED, 0, 0, NULL, 0, NULL, NULL},
    {"PopupWinEdit", SHELL_DIRECTIVE_IGNORED, 0, 0, NULL, 0, NULL, NULL},
    {"PopupWinEnd", SHELL_DIRECTIVE_IGNORED, 0, 0, NULL, 0, NULL, NULL},
    {"PopupWinExec", SHELL_DIRECTIVE_IGNORED, 0, 0, NULL, 0, NULL, NULL},
    {"PopupWinHeight", SHELL_DIRECTIVE_IGNORED, 0, 0, NULL, 0, NULL, NULL},
    {"PopupWinLeft", SHELL_DIRECTIVE_IGNORED, 0, 0, NULL, 0, NULL, NULL},
    {"PopupWinTop", SHELL_DIRECTIVE_IGNORED, 0, 0, NULL, 0, NULL, NULL},
    {"PopupWinWidth", SHELL_DIRECTIVE_IGNORED, 0, 0, NULL, 0, NULL, NULL},
    {"PrevFile", SHELL_DIRECTIVE_IGNORED, 0, 0, NULL, 0, NULL, NULL},
    {"PrevHistory", SHELL_DIRECTIVE_IGNORED, 0, 0, NULL, 0, NULL, NULL},
    {"Printer", SHELL_DIRECTIVE_IGNORED, 0, 0, NULL, 0, NULL, NULL},
    {"RepeatFile", SHELL_DIRECTIVE_IGNORED, 0, 0, NULL, 0, NULL, NULL},
    {"REXXPath", SHELL_DIRECTIVE_IGNORED, 0, 0, NULL, 0, NULL, NULL},
    {"Right", SHELL_DIRECTIVE_IGNORED, 0, 0, NULL, 0, NULL, NULL},
    {"SaveHistory", SHELL_DIRECTIVE_IGNORED, 0, 0, NULL, 0, NULL, NULL},
    {"ScreenColumns", SHELL_DIRECTIVE_IGNORED, 0, 0, NULL, 0, NULL, NULL},
    {"ScreenRows", SHELL_DIRECTIVE_NUMBER, 0, 255, NULL, 0, "0",
     "The rows DIR /P, TYPE /P and the like count before they pause, from 0 to 255; 0 is the screen's own."},
    {"SDFlush", SHELL_DIRECTIVE_IGNORED, 0, 0, NULL, 0, NULL, NULL},
    {"SelectColors", SHELL_DIRECTIVE_IGNORED, 0, 0, NULL, 0, NULL, NULL},
    {"SelectStatBarColors", SHELL_DIRECTIVE_IGNORED, 0, 0, NULL, 0, NULL, NULL},
    {"StackSize", SHELL_DIRECTIVE_IGNORED, 0, 0, NULL, 0, NULL, NULL},
    {"StdColors", SHELL_DIRECTIVE_IGNORED, 0, 0, NULL, 0, NULL, NULL},
    {"Swapping", SHELL_DIRECTIVE_IGNORED, 0, 0, NULL, 0, NULL, NULL},
    {"SwapReopen", SHELL_DIRECTIVE_IGNORED, 0, 0, NULL, 0, NULL, NULL},
    {"TabStops", SHELL_DIRECTIVE_IGNORED, 0, 0, NULL, 0, NULL, NULL},
    {"ThousandsChar", SHELL_DIRECTIVE_SEPARATOR, 0, 0, NULL, 0, "Auto",
     "The thousands separator DIR and the numbers COMMAND.COM shows use: a character, or Auto for the "
     "country's."},
    {"TreePath", SHELL_DIRECTIVE_IGNORED, 0, 0, NULL, 0, NULL, NULL},
    {"UMBAlias", SHELL_DIRECTIVE_IGNORED, 0, 0, NULL, 0, NULL, NULL},
    {"UMBDirHistory", SHELL_DIRECTIVE_IGNORED, 0, 0, NULL, 0, NULL, NULL},
    {"UMBEnvironment", SHELL_DIRECTIVE_IGNORED, 0, 0, NULL, 0, NULL, NULL},
    {"UMBFunction", SHELL_DIRECTIVE_IGNORED, 0, 0, NULL, 0, NULL, NULL},
    {"UMBHistory", SHELL_DIRECTIVE_IGNORED, 0, 0, NULL, 0, NULL, NULL},
    {"UMBLoad", SHELL_DIRECTIVE_IGNORED, 0, 0, NULL, 0, NULL, NULL},
    {"UniqueSwapName", SHELL_DIRECTIVE_IGNORED, 0, 0, NULL, 0, NULL, NULL},
    {"Up", SHELL_DIRECTIVE_IGNORED, 0, 0, NULL, 0, NULL, NULL},
    {"UpperCase", SHELL_DIRECTIVE_BOOL, 0, 0, uppercase_choices, 2, "No",
     "Shows file names in upper case, as DOS did, rather than as they were written."},
    {"Win95LFN", SHELL_DIRECTIVE_IGNORED, 0, 0, NULL, 0, NULL, NULL},
    {"Win95SFNSearch", SHELL_DIRECTIVE_IGNORED, 0, 0, NULL, 0, NULL, NULL},
    {"WordLeft", SHELL_DIRECTIVE_IGNORED, 0, 0, NULL, 0, NULL, NULL},
    {"WordRight", SHELL_DIRECTIVE_IGNORED, 0, 0, NULL, 0, NULL, NULL},
};

// clang-format on

const size_t shell_directive_count = sizeof(shell_directives) / sizeof(shell_directives[0]);

const shell_directive *shell_directive_find(const char *name)
{
    size_t low = 0, high = shell_directive_count;

    while(low < high)
    {
        size_t middle = (low + high) / 2;
        int    order  = 0;

        for(const char *a = shell_directives[middle].name, *b = name;; a++, b++)
        {
            int x = (unsigned char)*a, y = (unsigned char)*b;

            x = x >= 'A' && x <= 'Z' ? x + 32 : x;
            y = y >= 'A' && y <= 'Z' ? y + 32 : y;

            if(x != y || !x)
            {
                order = x - y;
                break;
            }
        }

        if(!order) return &shell_directives[middle];

        if(order < 0)
            low = middle + 1;
        else
            high = middle;
    }

    return NULL;
}

bool shell_directive_parse(const shell_directive *directive, const char *value, shell_directive_value *out)
{
    char *end;

    switch(directive->kind)
    {
        case SHELL_DIRECTIVE_BOOL:
            return shell_ini_bool(value, &out->yes);
        case SHELL_DIRECTIVE_NUMBER:
            out->number = strtol(value, &end, 10);
            return end != value && !*end && out->number >= directive->low && out->number <= directive->high;
        case SHELL_DIRECTIVE_SEPARATOR:
            if(!shell_ini_same(value, "Auto")) break;

            out->c = 0;
            return true;
        case SHELL_DIRECTIVE_CHOICE:
            for(unsigned i = 0; i < directive->choice_count; i++)
                if(shell_ini_same(value, directive->choices[i].value))
                {
                    out->choice = i;
                    return true;
                }

            return false;
        case SHELL_DIRECTIVE_STRING:
        case SHELL_DIRECTIVE_IGNORED:
            return true;
        default:
            break;
    }

    // Characters, and separators that are not Auto.
    return shell_ini_char(value, &out->c) && !strchr("|<> \t,=", out->c);
}