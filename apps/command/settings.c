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
 * an error. The directives, with what each takes, its default and what it does, are lib/shell's table, which CONFIGURE
 * shows too.
 */

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <dos64.h>
#include <shell/directives.h>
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

static bool is(const char *name, const char *wanted) { return !dos64_stricmp(name, wanted); }

static void ini_error(const char *file, unsigned line, const char *what, const char *text)
{
    if(quiet) return;

    char shown[LISTED_BYTES];

    if(file)
        err_print("Error on line %u of %s: %s \"%.32s\"\n", line, listed_given_path(file, shown, sizeof(shown)), what,
                  text);
    else
        err_print("%s \"%.32s\"\n", what, text);
}

/// Where each directive's value goes: COMMAND.INI's directives themselves, with what they take, are lib/shell's.

static const struct
{
    const char *name;
    char       *field;
    size_t      size;
} string_fields[] = {
    {   "AutoExecPath",       shell.autoexec_path,       sizeof(shell.autoexec_path)},
    {  "AutoExecParms", shell.autoexec_parameters, sizeof(shell.autoexec_parameters)},
    {     "4StartPath",          shell.start_path,          sizeof(shell.start_path)},
    {       "ColorDir",           shell.color_dir,           sizeof(shell.color_dir)},
    {"DescriptionName",    shell.description_name,    sizeof(shell.description_name)},
    {        "LogName",            shell.log_name,            sizeof(shell.log_name)},
    {    "HistLogName",    shell.history_log_name,    sizeof(shell.history_log_name)},
};

static const struct
{
    const char *name;
    bool       *field;
} switch_fields[] = {
    {     "LogErrors",          &shell.error_log_on},
    {     "LineInput",            &shell.line_input},
    {     "UpperCase",            &shell.upper_case},
    {     "BatchEcho",            &shell.batch_echo},
    {     "NoClobber",            &shell.no_clobber},
    {      "CritFail",         &shell.critical_fail},
    {   "AppendToDir", &shell.append_to_directories},
    {"CompleteHidden",       &shell.complete_hidden},
    {  "Descriptions",          &shell.descriptions},
    {      "HistWrap",          &shell.history_wrap},
    {      "HistCopy",          &shell.history_copy},
    {      "HistMove",          &shell.history_move},
    {  "PauseOnError",        &shell.pause_on_error},
};

static const struct
{
    const char *name;
    unsigned   *field;
} number_fields[] = {
    {"ScreenRows",                    &shell.rows},
    {   "EvalMax",                &shell.eval_max},
    {   "EvalMin",                &shell.eval_min},
    {   "HistMin",             &shell.history_min},
    {   "History",           &shell.history_bytes},
    {"DirHistory", &shell.directory_history_bytes},
    {  "BeepFreq",          &shell.beep_frequency},
    {"BeepLength",             &shell.beep_length},
    { "CursorIns",           &shell.cursor_insert},
    {"CursorOver",       &shell.cursor_overstrike},
};

static const struct
{
    const char *name;
    char       *field;
} character_fields[] = {
    {   "CommandSep", &shell.syntax.separator},
    {   "EscapeChar",    &shell.syntax.escape},
    {"ParameterChar", &shell.syntax.parameter},
    {  "DecimalChar",     &shell.decimal_char},
    {"ThousandsChar",   &shell.thousands_char},
};

/** Puts the value of @p d, @p value as parsed into @p v, where COMMAND.COM keeps it. */
static void store(const shell_directive *d, const char *value, const shell_directive_value *v)
{
#define FIND(table)                                              \
    for(size_t i = 0; i < sizeof(table) / sizeof(table[0]); i++) \
        if(is(d->name, table[i].name))

    FIND(string_fields)
    {
        snprintf(string_fields[i].field, string_fields[i].size, "%s", value);
        return;
    }

    FIND(switch_fields)
    {
        *switch_fields[i].field = v->yes;
        return;
    }

    FIND(number_fields)
    {
        *number_fields[i].field = (unsigned)v->number;
        return;
    }

    FIND(character_fields)
    {
        *character_fields[i].field = v->c;
        return;
    }

#undef FIND

    // BrightBG tells the display, as SETDOS /B does: bright backgrounds, or blinking text.
    if(is(d->name, "BrightBG"))
    {
        shell.bright_background = v->yes;
        dos64_video_blink(v->yes ? 0 : 1);
    }
    else if(is(d->name, "EditMode"))
    {
        static const int modes[] = {EDIT_OVERSTRIKE, EDIT_INSERT, EDIT_INIT_OVERSTRIKE, EDIT_INIT_INSERT};

        shell.edit_mode = modes[v->choice];
    }
    else if(is(d->name, "HistDups"))
        shell.history_duplicates = "OFL"[v->choice];
}

/** Applies one directive; false after saying why it is not valid. */
bool setting_apply(const char *name, const char *raw_value, const char *file, unsigned line)
{
    const shell_directive *d = shell_directive_find(name);
    char                   value[LINE_MAX_BYTES];
    shell_directive_value  v;

    // Colour and key directives DOS64 has not got yet are accepted, as those for systems it is not.
    if(!d && (strstr(name, "Colors") || strstr(name, "Key"))) return true;

    if(!d)
    {
        ini_error(file, line, "Unknown directive", name);
        return false;
    }

    if(d->kind == SHELL_DIRECTIVE_IGNORED) return true;

    // Text keeps everything after the =; other values lose a comment after them.
    snprintf(value, sizeof(value), "%s", raw_value);

    if(d->kind != SHELL_DIRECTIVE_STRING) shell_ini_uncomment(value);

    if(!shell_directive_parse(d, value, &v))
    {
        ini_error(file, line, "Invalid value", raw_value);
        return false;
    }

    store(d, value, &v);
    return true;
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
    shell.lfnfor      = true;
    shell.switch_char = '/';

    // COMMAND.INI's directives' defaults, as lib/shell's table gives them; those that depend on the system after.
    for(size_t i = 0; i < shell_directive_count; i++)
        if(shell_directives[i].kind != SHELL_DIRECTIVE_IGNORED && shell_directives[i].default_value)
            setting_apply(shell_directives[i].name, shell_directives[i].default_value, NULL, 0);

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