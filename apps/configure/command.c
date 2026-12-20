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
 * @file command.c
 * @brief CONFIGURE's COMMAND.COM category: the prompt, PROMPT in AUTOEXEC.BAT, typed with its $ codes and previewed
 * as COMMAND.COM shows it, through lib/shell's own expansion of the codes; and every COMMAND.INI directive, from the
 * table COMMAND.COM applies them with.
 *
 * The preview takes the computer's present directory, date and time, and its country's date form, and draws ANSI.SYS's
 * colours ($E[...m) as the screen would when ANSI.SYS is chosen, in the Screen category; other escape sequences are
 * left out, as the console does. Variables are shown as typed: they are
 * expanded only when COMMAND.COM shows the prompt.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <dos64/dos64.h>
#include <shell/directives.h>
#include <shell/prompt.h>
#include <tui/tui.h>

#include "configure.h"

#define ADD_CODE   100
#define CHANGE     101
#define DIRECTIVES 64

static struct
{
    char prompt[128], was_prompt[128];  ///< "" for COMMAND.COM's own.
    int  code;                          ///< The code chosen in the list.

    // COMMAND.INI's directives, but those DOS64 leaves: each with its value, "" for its default when that depends on
    // the system, and the section that gives it, NULL for none.
    const shell_directive *directives[DIRECTIVES];
    char                   values[DIRECTIVES][128], was[DIRECTIVES][128];
    const char            *sections[DIRECTIVES];
    char                   labels[DIRECTIVES][80];
    char                  *items[DIRECTIVES];
    unsigned               count;
    int                    selected;
} c;

/// Every code PROMPT takes, as its /? lists them.
static const char *const codes[] = {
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

/** The line of AUTOEXEC.BAT that is SET PROMPT=, or -1. */
static long set_prompt(const config_text *text)
{
    for(size_t i = 0; i < text->count; i++)
    {
        const char *line = text->lines[i];

        while(*line == ' ' || *line == '\t' || *line == '@') line++;

        if(!dos64_strnicmp(line, "SET", 3) && (line[3] == ' ' || line[3] == '\t'))
        {
            line += 4;

            while(*line == ' ' || *line == '\t') line++;

            if(!dos64_strnicmp(line, "PROMPT", 6) && line[6] == '=') return (long)i;
        }
    }

    return -1;
}

/// COMMAND.INI.

static void label(unsigned i)
{
    const shell_directive *d     = c.directives[i];
    const char            *shown = c.values[i][0] ? c.values[i] : d->default_value ? "" : "(its own)";

    snprintf(c.labels[i], sizeof(c.labels[0]), "%c %s = %s", c.sections[i] ? '*' : ' ', d->name, shown);
    c.items[i] = c.labels[i];
}

static void read_directives(void)
{
    // The global section: [COMMAND], 4DOS's [4DOS], or the lines before any section.
    static const char *const sections[] = {"COMMAND", "4DOS", ""};

    for(size_t k = 0; k < shell_directive_count && c.count < DIRECTIVES; k++)
    {
        const shell_directive *d = &shell_directives[k];
        unsigned               i = c.count;

        if(d->kind == SHELL_DIRECTIVE_IGNORED) continue;

        c.directives[c.count++] = d;
        c.sections[i]           = NULL;

        for(size_t s = 0; s < 3 && !c.sections[i]; s++)
            if(config_ini_value(configure_original(FILE_COMMAND), sections[s], d->name, c.values[i],
                                sizeof(c.values[0])))
                c.sections[i] = sections[s];

        if(!c.sections[i]) snprintf(c.values[i], sizeof(c.values[0]), "%s", d->default_value ? d->default_value : "");

        strcpy(c.was[i], c.values[i]);
        label(i);
    }
}

/** Whether a typed value is one the directive @p context takes, saying why not. */
static bool valid_directive(const void *context, const char *value, char *why, size_t size)
{
    const shell_directive *d = context;
    shell_directive_value  v;

    if(shell_directive_parse(d, value, &v)) return true;

    if(d->kind == SHELL_DIRECTIVE_NUMBER)
        snprintf(why, size, "%s takes a number from %ld to %ld.", d->name, d->low, d->high);
    else if(d->kind == SHELL_DIRECTIVE_SEPARATOR)
        snprintf(why, size, "%s takes a character, or Auto for the country's.", d->name);
    else
        snprintf(why, size, "%s takes a character, or its code, but | < > , = or a blank.", d->name);

    return false;
}

static void change(unsigned i)
{
    static configure_choice choices[8];
    const shell_directive  *d = c.directives[i];

    for(unsigned k = 0; k < d->choice_count && k < 8; k++)
        choices[k] = (configure_choice){d->choices[k].value, d->choices[k].help};

    if(configure_setting_dialog(d->name, d->help, d->default_value, choices, d->choice_count, c.values[i],
                                sizeof(c.values[0]), valid_directive, d))
        label(i);
}

static int directives_page(bool first)
{
    for(;;)
    {
        tui_control controls[24];
        unsigned    n        = 0;
        int         explains = configure_explain(
            controls, &n, 1,
            "COMMAND.COM's settings, in COMMAND.INI's global section, which every shell reads as it starts: those "
            "COMMAND.INI gives are marked *, the others are at their defaults. Change shows what one does. 4DOS's "
            "4DOS.INI takes the same directives.");
        int top    = 1 + explains + 1;
        int height = 16 - top;

        controls[n++] = (tui_control){.kind = TUI_LABEL, .row = top, .column = 2, .label = "&Directives:"};
        unsigned list = n;
        controls[n++] = (tui_control){.kind     = TUI_LIST,
                                      .row      = top + 1,
                                      .column   = 2,
                                      .width    = 70,
                                      .height   = height,
                                      .items    = (const char *const *)c.items,
                                      .count    = c.count,
                                      .selected = c.selected,
                                      .top      = c.selected > height - 3 ? c.selected - (height - 3) : 0};
        controls[n++] =
            (tui_control){.kind = TUI_BUTTON, .row = top + height + 2, .column = 50, .label = "&Change", .id = CHANGE};
        n = configure_buttons(controls, n, top + height + 2, first, "&Next");

        int r = configure_run("COMMAND.INI", controls, n, top + height + 5, (int)list);

        c.selected = controls[list].selected;

        if(r != CHANGE) return r;

        change((unsigned)c.selected);
    }
}

/** COMMAND.INI's lines for the directives that changed, where they were or in [COMMAND]; none for a default. */
static void apply_directives(void)
{
    config_text *ini = configure_text(FILE_COMMAND);

    for(unsigned i = 0; i < c.count; i++)
    {
        const shell_directive *d = c.directives[i];

        if(!strcmp(c.values[i], c.was[i])) continue;

        if(d->default_value ? !dos64_stricmp(c.values[i], d->default_value) : !c.values[i][0])
        {
            if(c.sections[i]) config_ini_remove(ini, c.sections[i], d->name);
        }
        else
            config_ini_set(ini, c.sections[i] ? c.sections[i] : "COMMAND", d->name, c.values[i]);
    }
}

static void read(void)
{
    const config_text *autoexec = configure_original(FILE_AUTOEXEC);
    long               line     = config_find_command(autoexec, "PROMPT");
    const char        *text     = NULL;

    // PROMPT text, or SET PROMPT=text: what follows.
    if(line >= 0)
    {
        text = autoexec->lines[line];

        while(*text == ' ' || *text == '\t' || *text == '@') text++;

        text += 6;

        if(*text == ' ' || *text == '\t') text++;
    }
    else if((line = set_prompt(autoexec)) >= 0)
        text = strchr(autoexec->lines[line], '=') + 1;

    if(text) snprintf(c.prompt, sizeof(c.prompt), "%s", text);

    strcpy(c.was_prompt, c.prompt);
    read_directives();
}

/// The preview.

static bool other_directory(void *context, int drive, char *out, size_t size)
{
    (void)context;

    if(dos64_getcwd(drive + 1, out, size) < 0) snprintf(out, size, "%c:\\", 'A' + drive);

    return true;
}

/** The short date in the country's form, as COMMAND.COM's $d shows it. */
static void short_date(const dos64_time *t, char *out, size_t size)
{
    dos64_country_info info;
    char               separator = '-';
    unsigned           form      = DOS64_DATE_MDY;

    if(dos64_syscall(DOS64_SYS_NLS_COUNTRY_INFO, 0, 0, (uint64_t)&info, 0, 0, 0) >= 0)
    {
        form = info.info.date_format;

        if(info.info.date_separator[0]) separator = info.info.date_separator[0];
    }

    if(form == DOS64_DATE_YMD)
        snprintf(out, size, "%02u%c%02u%c%02u", t->year % 100, separator, t->month, separator, t->day);
    else if(form == DOS64_DATE_DMY)
        snprintf(out, size, "%2u%c%02u%c%02u", t->day, separator, t->month, separator, t->year % 100);
    else
        snprintf(out, size, "%2u%c%02u%c%02u", t->month, separator, t->day, separator, t->year % 100);
}

/** The colours ANSI.SYS's SGR parameters @p parameters give, from @p attribute. */
static uint8_t sgr(const char *parameters, size_t length, uint8_t attribute)
{
    // ANSI's colour numbers are BGR; the screen's are RGB.
    static const uint8_t screen[] = {0, 4, 2, 6, 1, 5, 3, 7};
    const char          *p = parameters, *end = parameters + length;

    if(!length) return 0x07;

    while(p < end)
    {
        unsigned n = 0;

        while(p < end && *p >= '0' && *p <= '9') n = n * 10 + (unsigned)(*p++ - '0');

        if(n == 0)
            attribute = 0x07;
        else if(n == 1)
            attribute |= 0x08;
        else if(n == 5)
            attribute |= 0x80;
        else if(n == 7)
            attribute = (uint8_t)((attribute & 0x88) | (attribute & 0x07) << 4 | (attribute & 0x70) >> 4);
        else if(n >= 30 && n <= 37)
            attribute = (uint8_t)((attribute & 0xF8) | screen[n - 30]);
        else if(n >= 40 && n <= 47)
            attribute = (uint8_t)((attribute & 0x8F) | screen[n - 40] << 4);

        if(p < end) p++;
    }

    return attribute;
}

/** The day of the week, from 0 for Sunday, by Sakamoto's method. */
static unsigned weekday(unsigned year, unsigned month, unsigned day)
{
    static const unsigned offsets[] = {0, 3, 2, 5, 0, 3, 5, 1, 4, 6, 2, 4};

    if(month < 1 || month > 12) return 0;

    if(month < 3) year--;

    return (year + year / 4 - year / 100 + year / 400 + offsets[month - 1] + day) % 7;
}

/** Draws the prompt the field @p context holds, as it is typed. */
static void paint_preview(tui_screen *screen, int row, int column, int width, int height, void *context)
{
    const char *field = context;
    char        directory[260], date[16], shown[512], prompt[sizeof(c.prompt)];
    dos64_time  t       = {0};
    unsigned    version = 0;
    int         drive   = (int)dos64_get_drive();
    const char *typed   = field[0] ? field : drive < 2 ? "$n$g" : "$p$g";
    size_t      n       = 0;

    // Back quotes only keep variables for later.
    for(const char *p = typed; *p && n + 1 < sizeof(prompt); p++)
        if(*p != '`') prompt[n++] = *p;

    prompt[n] = 0;
    dos64_get_time(&t);
    dos64_version(&version);
    other_directory(NULL, drive, directory, sizeof(directory));
    short_date(&t, date, sizeof(date));

    shell_prompt_values v      = {.drive        = drive,
                                  .directory    = directory,
                                  .short_date   = date,
                                  .year         = t.year,
                                  .month        = t.month,
                                  .day          = t.day,
                                  .weekday      = weekday(t.year, t.month, t.day),
                                  .hour         = t.hour,
                                  .minute       = t.minute,
                                  .second       = t.second,
                                  .user         = getenv("LOGINNAME"),
                                  .version      = version,
                                  .directory_of = other_directory};
    size_t              length = shell_prompt_format(prompt, &v, shown, sizeof(shown));

    // The screen's own colours, light grey on black; the prompt then as COMMAND.COM writes it. Without ANSI.SYS, the
    // console takes escape sequences out but sets no colour.
    tui_fill(screen, (tui_rect){row, column, height, width}, ' ', 0x07);

    uint8_t attribute = 0x07;
    bool    ansi      = configure_ansi();
    int     r = 0, x = 0;

    for(size_t i = 0; i < length && r < height; i++)
    {
        char ch = shown[i];

        if(ch == '\x1B' && i + 1 < length && shown[i + 1] == '[')
        {
            size_t start = i + 2, end = start;

            while(end < length && !(shown[end] >= '@' && shown[end] <= '~')) end++;

            if(ansi && end < length && shown[end] == 'm') attribute = sgr(shown + start, end - start, attribute);

            i = end;
        }
        else if(ch == '\n')
        {
            r++;
            x = 0;
        }
        else if(ch == '\r')
            x = 0;
        else if(ch == '\b')
            x = x ? x - 1 : 0;
        else if(x < width)
            tui_put(screen, row + r, column + x++, (uint8_t)ch, attribute);
    }

    // Where the cursor waits for the command.
    if(r < height && x < width) tui_put(screen, row + r, column + x, '_', attribute);

    if(!ansi && strstr(shown, "\x1B["))
        tui_text(screen, row + height - 1, column, width, "Colours need ANSI.SYS, in the Screen category.", 0x0E, true);
}

/// The page.

static int prompt_page(bool first)
{
    char edited[sizeof(c.prompt)];

    snprintf(edited, sizeof(edited), "%s", c.prompt);

    for(int focus = -1;;)
    {
        tui_control controls[24];
        unsigned    n = 0;
        int explains  = configure_explain(controls, &n, 1,
                                          "The prompt COMMAND.COM shows before each command: text and the $ codes "
                                          "below. Empty is its own, the drive and directory then >. PROMPT in "
                                          "AUTOEXEC.BAT sets it.");
        int top       = 1 + explains + 1;

        controls[n++]  = (tui_control){.kind = TUI_LABEL, .row = top, .column = 2, .label = "&Prompt:"};
        unsigned field = n;
        controls[n++]  = (tui_control){
            .kind = TUI_FIELD, .row = top, .column = 12, .width = 58, .text = edited, .size = sizeof(edited)};
        controls[n++] = (tui_control){.kind = TUI_LABEL, .row = top + 2, .column = 2, .label = "Preview:"};

        // The preview reads the field as it is typed.
        controls[n++] = (tui_control){.kind    = TUI_CANVAS,
                                      .row     = top + 2,
                                      .column  = 12,
                                      .width   = 58,
                                      .height  = 3,
                                      .paint   = paint_preview,
                                      .context = edited};
        controls[n++] = (tui_control){.kind = TUI_LABEL, .row = top + 6, .column = 2, .label = "&Codes:"};
        unsigned list = n;
        controls[n++] = (tui_control){.kind     = TUI_LIST,
                                      .row      = top + 6,
                                      .column   = 12,
                                      .width    = 44,
                                      .height   = 5,
                                      .items    = codes,
                                      .count    = sizeof(codes) / sizeof(codes[0]),
                                      .selected = c.code,
                                      .top      = c.code > 2 ? c.code - 2 : 0};
        controls[n++] =
            (tui_control){.kind = TUI_BUTTON, .row = top + 7, .column = 58, .label = "&Add code", .id = ADD_CODE};
        n = configure_buttons(controls, n, top + 12, first, "&Next");

        int r = configure_run("Prompt", controls, n, top + 15, focus < 0 ? (int)field : focus);

        c.code = controls[list].selected;

        if(r == CONFIGURE_CANCEL) return r;

        if(r == ADD_CODE)
        {
            // The code, its letter and, for $X, the drive.
            const char *code   = codes[c.code];
            size_t      length = strcspn(code, " "), used = strlen(edited);

            if(used + length < sizeof(edited))
                snprintf(edited + used, sizeof(edited) - used, "%.*s", (int)length, code);

            focus = (int)field;
            continue;
        }

        snprintf(c.prompt, sizeof(c.prompt), "%s", edited);
        return r;
    }
}

/** PROMPT in AUTOEXEC.BAT, in the place of the line that set it; SET PROMPT= goes. */
static void apply(void)
{
    apply_directives();

    if(!strcmp(c.prompt, c.was_prompt)) return;

    config_text *autoexec = configure_text(FILE_AUTOEXEC);
    long         line     = set_prompt(autoexec);
    char         text[160];

    snprintf(text, sizeof(text), "PROMPT %s", c.prompt);

    // SET PROMPT= gives its place to PROMPT, when no PROMPT line has one.
    if(line >= 0 && c.prompt[0] && config_find_command(autoexec, "PROMPT") < 0)
        config_text_replace(autoexec, (size_t)line, text);

    while((line = set_prompt(autoexec)) >= 0) config_text_remove(autoexec, (size_t)line, (size_t)line + 1);

    if(!c.prompt[0])
        config_remove_command(autoexec, "PROMPT");
    else
        config_set_command(autoexec, "PROMPT", text);
}

static const configure_page pages[] = {
    {     "Prompt",     prompt_page, NULL},
    {"COMMAND.INI", directives_page, NULL},
};

const configure_subject configure_command = {"COMMAND.COM", read, apply, pages, sizeof(pages) / sizeof(pages[0])};