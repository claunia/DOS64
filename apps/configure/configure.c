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
 * @file configure.c
 * @brief CONFIGURE.EXE: a wizard, as DR-DOS's SETUP, that sets DOS64's configuration, and its frame.
 *
 * The frame reads the files the subjects edit, takes each subject's settings from them, and runs the wizard's pages,
 * in any order Back and Next take, skipping those that do not apply. Its last page puts every choice into fresh copies
 * of the files and lists the lines each one gains and loses; Write writes the files that change, each one's old copy
 * kept as its .BAK, every other line as it was (edit.c).
 */

#include <ctype.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <dos64/dos64.h>
#include <efiboot/efiboot.h>
#include <tui/dos64.h>
#include <tui/tui.h>
#include <wificfg/wificfg.h>

#include "configure.h"

struct configure configure;

/** The subjects, in the order their pages come. */
static const configure_subject *const subjects[] = {
    &configure_country, &configure_time,     &configure_screen,          &configure_system,
    &configure_loader,  &configure_hardware, &configure_network_subject, &configure_serial,
    &configure_disks,   &configure_vdm,      &configure_command,         &configure_startup,
    &configure_sapphire};

#define SUBJECTS   (sizeof(subjects) / sizeof(subjects[0]))
#define MAX_PAGES  256
#define MAX_CHANGE 512

static void usage(void)
{
    printf("Sets DOS64's configuration, as a wizard asking for each setting on a page of\n"
           "its own. Back and Next go to any page, and what was chosen is kept; the last\n"
           "page lists every change before anything is written. The files changed keep\n"
           "their other lines, and their old copies as .BAK.\n\n"
           "CONFIGURE [/MONO]\n\n"
           "  /MONO  Uses no colours.\n");
}

void *configure_read_file(const char *path, size_t *size)
{
    FILE *f = fopen(path, "rb");

    *size = 0;

    if(!f) return NULL;

    fseek(f, 0, SEEK_END);

    long  length = ftell(f);
    void *data   = length > 0 ? malloc((size_t)length) : NULL;

    fseek(f, 0, SEEK_SET);

    if(data && fread(data, 1, (size_t)length, f) != (size_t)length)
    {
        free(data);
        data = NULL;
    }

    fclose(f);
    *size = data ? (size_t)length : 0;
    return data;
}

unsigned configure_buttons(tui_control *controls, unsigned at, int row, bool first, const char *next)
{
    controls[at++] = (tui_control){
        .kind = TUI_BUTTON, .row = row, .column = 4, .label = "&Back", .id = CONFIGURE_BACK, .disabled = first};
    controls[at++] = (tui_control){
        .kind = TUI_BUTTON, .row = row, .column = 18, .label = next, .id = CONFIGURE_NEXT, .is_default = true};
    controls[at++] = (tui_control){
        .kind = TUI_BUTTON, .row = row, .column = 34, .label = "Cancel", .id = CONFIGURE_CANCEL, .is_cancel = true};
    return at;
}

int configure_run(const char *title, tui_control *controls, unsigned count, int rows, int focus)
{
    // Ctrl+End goes to the changes from any page, and Ctrl+Home to the index; End and Home too, except while a field
    // has the focus: there they move its cursor, as in MS-DOS's programs.
    static const tui_dialog_key keys[] = {
        { TUI_KEY_END, CONFIGURE_SUMMARY, TUI_MOD_CTRL},
        {TUI_KEY_HOME,   CONFIGURE_INDEX, TUI_MOD_CTRL},
        { TUI_KEY_END, CONFIGURE_SUMMARY,            0},
        {TUI_KEY_HOME,   CONFIGURE_INDEX,            0}
    };
    tui_dialog dialog = {.title     = title,
                         .keys      = keys,
                         .key_count = 4,
                         .row       = -1,
                         .column    = -1,
                         .rows      = rows,
                         .columns   = 76,
                         .controls  = controls,
                         .count     = count,
                         .focus     = focus};
    int        r      = tui_dialog_run(&configure.screen, &dialog);

    return r < 0 ? CONFIGURE_CANCEL : r;
}

#define EXPLAIN_LINES 12
#define EXPLAIN_WIDTH 70

int configure_explain(tui_control *controls, unsigned *at, int row, const char *explanation)
{
    // The lines stay valid while the page shows: each page shows one explanation at a time.
    static char lines[EXPLAIN_LINES][EXPLAIN_WIDTH + 1];
    int         used = 0;

    while(explanation && *explanation && used < EXPLAIN_LINES)
    {
        size_t length = strlen(explanation), cut = length;

        if(length > EXPLAIN_WIDTH)
        {
            cut = EXPLAIN_WIDTH;

            while(cut && explanation[cut] != ' ') cut--;

            if(!cut) cut = EXPLAIN_WIDTH;
        }

        memcpy(lines[used], explanation, cut);
        lines[used][cut]  = 0;
        controls[(*at)++] = (tui_control){.kind = TUI_LABEL, .row = row + used, .column = 2, .label = lines[used]};
        used++;
        explanation += cut;

        while(*explanation == ' ') explanation++;
    }

    return used;
}

int configure_list_page(const char *title, const char *explanation, const char *text, char *const *items,
                        unsigned count, int *selected, bool first)
{
    tui_control controls[EXPLAIN_LINES + 8];
    unsigned    n        = 0;
    int         explains = configure_explain(controls, &n, 1, explanation);
    int         top      = 1 + explains + (explains ? 1 : 0);
    // The dialog and its shadow fit between the screen's title and status lines.
    int         height   = 16 - top;

    if(height < 4) height = 4;

    int rows = top + height + 5;

    controls[n++] = (tui_control){.kind = TUI_LABEL, .row = top, .column = 2, .label = text};
    unsigned list = n;
    controls[n++] = (tui_control){.kind     = TUI_LIST,
                                  .row      = top + 2,
                                  .column   = 2,
                                  .width    = 70,
                                  .height   = height,
                                  .items    = (const char *const *)items,
                                  .count    = count,
                                  .selected = *selected,
                                  // The chosen item in view, as the list does not scroll to it itself.
                                  .top      = *selected > height - 3 ? *selected - (height - 3) : 0};
    n             = configure_buttons(controls, n, rows - 3, first, "&Next");

    int r = configure_run(title, controls, n, rows, (int)list);

    *selected = controls[list].selected;
    return r;
}

int configure_choice_page(const char *title, const char *explanation, const char *text, const char *const *choices,
                          unsigned count, unsigned *chosen, bool first)
{
    tui_control controls[EXPLAIN_LINES + 24];
    unsigned    n        = 0;
    int         explains = configure_explain(controls, &n, 1, explanation);
    int         top      = 1 + explains + (explains ? 1 : 0);

    if(count > 16) count = 16;

    int rows = top + (int)count + 8;

    controls[n++]   = (tui_control){.kind = TUI_LABEL, .row = top, .column = 2, .label = text};
    unsigned radios = n;

    for(unsigned i = 0; i < count; i++)
        controls[n++] = (tui_control){.kind    = TUI_RADIO,
                                      .row     = top + 2 + (int)i,
                                      .column  = 4,
                                      .label   = choices[i],
                                      .checked = i == *chosen,
                                      .group   = 1};

    n = configure_buttons(controls, n, rows - 3, first, "&Next");

    int r = configure_run(title, controls, n, rows, (int)(radios + *chosen));

    if(r != CONFIGURE_CANCEL)
        for(unsigned i = 0; i < count; i++)
            if(controls[radios + i].checked) *chosen = i;

    return r;
}

int configure_field_page(const char *title, const char *explanation, const char *text, char *value, size_t size,
                         bool (*valid)(const char *value, char *why, size_t why_size), bool first)
{
    char edited[300];

    snprintf(edited, sizeof(edited), "%s", value);

    for(;;)
    {
        tui_control controls[EXPLAIN_LINES + 8];
        unsigned    n        = 0;
        int         explains = configure_explain(controls, &n, 1, explanation);
        int         top      = 1 + explains + (explains ? 1 : 0);
        int         rows     = top + 9;

        controls[n++]  = (tui_control){.kind = TUI_LABEL, .row = top, .column = 2, .label = text};
        unsigned field = n;
        controls[n++]  = (tui_control){.kind       = TUI_FIELD,
                                       .row        = top + 2,
                                       .column     = 4,
                                       .width      = 60,
                                       .text       = edited,
                                       .size       = size < sizeof(edited) ? size : sizeof(edited),
                                       .select_all = true};
        n              = configure_buttons(controls, n, rows - 3, first, "&Next");

        int  r = configure_run(title, controls, n, rows, (int)field);
        char why[160];

        if(r == CONFIGURE_CANCEL) return r;

        // Back, Ctrl+Home and Ctrl+End keep a value only when it is right; Next stays until it is.
        if(!valid || valid(edited, why, sizeof(why)))
        {
            snprintf(value, size, "%s", edited);
            return r;
        }

        if(r != CONFIGURE_NEXT) return r;

        tui_message(&configure.screen, title, why, "OK", true);
    }
}

int configure_fields_page(const char *title, const char *explanation, const char *const *labels, char **values,
                          size_t size, unsigned count, bool (*valid)(char **values, char *why, size_t why_size),
                          bool secret, bool first)
{
    char  edited[6][80];
    char *pointers[6];

    if(count > 6) count = 6;

    if(size > sizeof(edited[0])) size = sizeof(edited[0]);

    for(unsigned i = 0; i < count; i++)
    {
        snprintf(edited[i], size, "%s", values[i]);
        pointers[i] = edited[i];
    }

    for(;;)
    {
        tui_control controls[EXPLAIN_LINES + 20];
        unsigned    n           = 0;
        int         explains    = configure_explain(controls, &n, 1, explanation);
        int         top         = 1 + explains + (explains ? 1 : 0);
        // A line between fields, unless there are too many for the screen.
        int         step        = count > 4 ? 1 : 2;
        int         rows        = top + step * (int)count + 5;
        unsigned    first_field = 0;

        // Each field after its label, which gives it the focus when its letter is marked with &.
        for(unsigned i = 0; i < count; i++)
        {
            controls[n++] =
                (tui_control){.kind = TUI_LABEL, .row = top + step * (int)i, .column = 2, .label = labels[i]};

            if(!i) first_field = n;

            controls[n++] = (tui_control){.kind       = TUI_FIELD,
                                          .row        = top + step * (int)i,
                                          .column     = 30,
                                          .width      = 38,
                                          .text       = edited[i],
                                          .size       = size,
                                          .secret     = secret,
                                          .select_all = !i};
        }

        n = configure_buttons(controls, n, rows - 3, first, "&Next");

        int  r = configure_run(title, controls, n, rows, (int)first_field);
        char why[160];

        if(r == CONFIGURE_CANCEL) return r;

        if(!valid || valid(pointers, why, sizeof(why)))
        {
            for(unsigned i = 0; i < count; i++) snprintf(values[i], size, "%s", edited[i]);

            return r;
        }

        if(r != CONFIGURE_NEXT) return r;

        tui_message(&configure.screen, title, why, "OK", true);
    }
}

int configure_check_page(const char *title, const char *explanation, const char *text, const char *const *labels,
                         bool *checked, unsigned count, bool first)
{
    tui_control controls[EXPLAIN_LINES + 24];
    unsigned    n        = 0;
    int         explains = configure_explain(controls, &n, 1, explanation);
    int         top      = 1 + explains + (explains ? 1 : 0);

    if(count > 16) count = 16;

    int rows = top + (int)count + 8;

    controls[n++]  = (tui_control){.kind = TUI_LABEL, .row = top, .column = 2, .label = text};
    unsigned boxes = n;

    for(unsigned i = 0; i < count; i++)
        controls[n++] = (tui_control){
            .kind = TUI_CHECK, .row = top + 2 + (int)i, .column = 4, .label = labels[i], .checked = checked[i]};

    n = configure_buttons(controls, n, rows - 3, first, "&Next");

    int r = configure_run(title, controls, n, rows, (int)boxes);

    if(r != CONFIGURE_CANCEL)
        for(unsigned i = 0; i < count; i++) checked[i] = controls[boxes + i].checked;

    return r;
}

int configure_check_list_page(const char *title, const char *explanation, const char *text, char *const *items,
                              bool *checks, unsigned count, bool first)
{
    tui_control controls[EXPLAIN_LINES + 8];
    unsigned    n        = 0;
    int         explains = configure_explain(controls, &n, 1, explanation);
    int         top      = 1 + explains + (explains ? 1 : 0);
    int         height   = 16 - top;

    if(height < 4) height = 4;

    int rows = top + height + 5;

    controls[n++] = (tui_control){.kind = TUI_LABEL, .row = top, .column = 2, .label = text};
    unsigned list = n;
    controls[n++] = (tui_control){.kind   = TUI_LIST,
                                  .row    = top + 2,
                                  .column = 2,
                                  .width  = 70,
                                  .height = height,
                                  .items  = (const char *const *)items,
                                  .count  = count,
                                  .checks = checks};
    n             = configure_buttons(controls, n, rows - 3, first, "&Next");

    return configure_run(title, controls, n, rows, (int)list);
}

/// The dialog of a setting of many.

#define HELP_LINES 80

/**
 * Splits @p text into lines of at most @p width columns, in @p lines: their number. The lines of a paragraph, as
 * DOSBox breaks them at 80 columns, are joined first; blank lines and those that start with a blank, as a list's, stay.
 */
static unsigned wrap(const char *text, unsigned width, char lines[][72], unsigned max)
{
    char    *joined = strdup(text ? text : "");
    unsigned count  = 0;

    if(!joined) return 0;

    for(char *p = joined; *p; p++)
        if(*p == '\n' && p > joined && p[-1] != '\n' && p[1] && p[1] != '\n' && p[1] != ' ') *p = ' ';

    for(const char *t = joined; *t && count < max;)
    {
        size_t length = strcspn(t, "\n"), cut = length;

        if(cut > width)
        {
            cut = width;

            while(cut && t[cut] != ' ') cut--;

            if(!cut) cut = width;
        }

        snprintf(lines[count++], 72, "%.*s", (int)cut, t);
        t += cut;

        if(*t == ' ' || *t == '\n') t++;
    }

    free(joined);
    return count;
}

/** What the dialog's explanation of a choice draws: the choices, and the list of them. */
typedef struct
{
    const configure_choice *choices;
    const tui_control      *list;
} choice_view;

/** Draws what the choice the list has highlighted does, as it moves. */
static void paint_choice(tui_screen *screen, int row, int column, int width, int height, void *context)
{
    const choice_view *view = context;
    const tui_theme   *t    = screen->theme;
    char               lines[8][72];
    unsigned           count =
        wrap(view->choices[view->list->selected].help, (unsigned)width, lines, height < 8 ? (unsigned)height : 8);

    tui_fill(screen, (tui_rect){row, column, height, width}, ' ', t->dialog);

    for(unsigned l = 0; l < count; l++) tui_text(screen, row + (int)l, column, width, lines[l], t->dialog, true);
}

bool configure_setting_dialog(const char *title, const char *help, const char *default_value,
                              const configure_choice *choices, unsigned count, char *value, size_t size,
                              bool (*valid)(const void *context, const char *value, char *why, size_t why_size),
                              const void *context)
{
    static char  help_lines[HELP_LINES][72];
    static char *help_items[HELP_LINES], *choice_items[256];
    unsigned     lines  = wrap(help && *help ? help : "No help is given.", 66, help_lines, HELP_LINES);
    int          chosen = 0;
    char         typed[256], default_text[160];

    if(count > 256) count = 256;

    for(unsigned l = 0; l < lines; l++) help_items[l] = help_lines[l];

    for(unsigned k = 0; k < count; k++)
    {
        choice_items[k] = (char *)choices[k].value;

        if(!dos64_stricmp(choices[k].value, value)) chosen = (int)k;
    }

    snprintf(typed, sizeof(typed), "%s", value);
    snprintf(default_text, sizeof(default_text), "Default: %s",
             default_value ? (*default_value ? default_value : "nothing") : "as the text says");

    for(;;)
    {
        tui_control controls[] = {
            {.kind     = TUI_LIST,
             .row      = 1,
             .column   = 2,
             .width    = 70,
             .height   = 7,
             .items    = (const char *const *)help_items,
             .count    = lines,
             .selected = -1},
            {.kind = TUI_LABEL, .row = 8, .column = 2, .label = default_text},
            {.kind = TUI_LABEL, .row = 10, .column = 2, .label = "&Value:"},
            count ? (tui_control){.kind     = TUI_LIST,
             .row      = 10,
             .column   = 12,
             .width    = 40,
             .height   = 5,
             .items    = (const char *const *)choice_items,
             .count    = count,
             .selected = chosen,
             .top      = chosen > 2 ? chosen - 2 : 0}
                  : (tui_control){.kind       = TUI_FIELD,
             .row        = 10,
             .column     = 12,
             .width      = 58,
             .text       = typed,
             .size       = size < sizeof(typed) ? size : sizeof(typed),
             .select_all = true},
            {.kind = TUI_CANVAS, .row = 15, .column = 4, .width = 68, .height = 3},
            {.kind = TUI_BUTTON, .row = 19, .column = 4, .label = "OK", .id = 1, .is_default = true},
            {.kind = TUI_BUTTON, .row = 19, .column = 16, .label = "&Default", .id = 2},
            {.kind = TUI_BUTTON, .row = 19, .column = 32, .label = "Cancel", .id = 0, .is_cancel = true},
        };
        choice_view view = {choices, &controls[3]};

        // The choice's explanation, under the list, follows the highlight.
        if(count)
        {
            controls[4].paint   = paint_choice;
            controls[4].context = &view;
        }

        tui_dialog dialog = {.title    = title,
                             .row      = -1,
                             .column   = -1,
                             .rows     = 22,
                             .columns  = 76,
                             .controls = controls,
                             .count    = sizeof(controls) / sizeof(controls[0]),
                             .focus    = 3};
        int        r      = tui_dialog_run(&configure.screen, &dialog);
        char       why[160];

        if(r == 2)
        {
            snprintf(value, size, "%s", default_value ? default_value : "");
            return true;
        }

        if(r != 1) return false;

        if(count)
        {
            snprintf(value, size, "%s", choices[controls[3].selected].value);
            return true;
        }

        if(!valid || valid(context, typed, why, sizeof(why)))
        {
            snprintf(value, size, "%s", typed);
            return true;
        }

        tui_message(&configure.screen, title, why, "OK", true);
    }
}

/// The summary: every change, file by file.

static struct
{
    char    *items[MAX_CHANGE];
    unsigned count;
    bool     overflow;
    bool     changed[FILE_COUNT];
} changes;

static void add_change(const char *text)
{
    if(changes.count == MAX_CHANGE)
    {
        changes.overflow = true;
        return;
    }

    changes.items[changes.count++] = strdup(text);
}

static void add_line(void *context, char kind, const char *line)
{
    char            text[WIFICFG_LINE + 8], masked[WIFICFG_LINE];
    wificfg_network network;
    size_t          length = wificfg_content(line, strlen(line));

    *(bool *)context = true;

    // NET.CFG's Wi-Fi passphrases are not shown: a star for each character.
    if(wificfg_keyword(line, length, "Network") && !wificfg_parse_network(line, length, &network) &&
       network.passphrase_length)
    {
        memset(network.passphrase, '*', network.passphrase_length);
        wificfg_format_network(&network, masked, sizeof(masked));
        line = masked;
    }

    snprintf(text, sizeof(text), "  %c %s", kind, line);
    memset(&network, 0, sizeof(network));
    add_change(text);
}

/** Whether @p line is ECHO OFF, with its @ or without, in any case and with any blanks. */
static bool echo_off_line(const char *line, bool *at)
{
    while(*line == ' ' || *line == '\t') line++;

    *at = *line == '@';
    line += *at;

    while(*line == ' ' || *line == '\t') line++;

    if(dos64_strnicmp(line, "ECHO", 4)) return false;

    line += 4;

    if(*line != ' ' && *line != '\t') return false;

    while(*line == ' ' || *line == '\t') line++;

    if(dos64_strnicmp(line, "OFF", 3)) return false;

    for(line += 3; *line == ' ' || *line == '\t'; line++) {}

    return !*line;
}

/**
 * AUTOEXEC.BAT starts with @ECHO OFF, so that its commands are not shown as DOS64 starts, when CONFIGURE changes it:
 * a first ECHO OFF without its @ shows itself, and is replaced.
 */
static void echo_off(configure_file *file)
{
    bool at;

    if(!file->text.count || config_text_equal(&file->original, &file->text)) return;

    if(echo_off_line(file->text.lines[0], &at))
    {
        if(!at) config_text_replace(&file->text, 0, "@ECHO OFF");

        return;
    }

    config_text_insert(&file->text, 0, "@ECHO OFF");
}

/** The files as the choices make them, and the lines each one gains and loses. */
static void make_changes(void)
{
    for(unsigned i = 0; i < changes.count; i++) free(changes.items[i]);

    changes.count    = 0;
    changes.overflow = false;

    for(int f = 0; f < FILE_COUNT; f++)
    {
        config_text_free(&configure.files[f].text);
        config_text_copy(&configure.files[f].text, &configure.files[f].original);
    }

    for(size_t s = 0; s < SUBJECTS; s++) subjects[s]->apply();

    echo_off(&configure.files[FILE_AUTOEXEC]);

    // What subjects do themselves comes first, as it is done first.
    bool acting = false;

    for(size_t s = 0; s < SUBJECTS; s++)
    {
        const char *action = subjects[s]->action ? subjects[s]->action() : NULL;
        char        line[200];

        if(!action) continue;

        if(!acting) add_change("Done at once:");

        acting = true;
        snprintf(line, sizeof(line), "  * %s", action);
        add_change(line);
    }

    for(int f = 0; f < FILE_COUNT; f++)
    {
        configure_file *file = &configure.files[f];
        char            heading[340];
        unsigned        at = changes.count;

        changes.changed[f] = false;
        snprintf(heading, sizeof(heading), "%s%s%s:", file->path, file->loader ? ", where the loader is" : "",
                 file->exists ? "" : " (a new file)");
        add_change(heading);
        config_text_diff(&file->original, &file->text, add_line, &changes.changed[f]);

        // A file that does not change is not listed.
        if(!changes.changed[f])
        {
            free(changes.items[at]);
            changes.count = at;
        }
    }

    if(!changes.count) add_change("Nothing changes: the configuration is as chosen already.");

    if(changes.overflow) add_change("... and more.");
}

/** The last page: every change, and Write. */
static int summary_page(bool first)
{
    tui_control controls[8];
    unsigned    n    = 0;
    int         rows = 22;

    make_changes();

    // VDM.INI is read by each DOS program the VDM starts; the other files wait for the next start.
    bool vdm = changes.changed[FILE_VDM], others = false;

    for(int f = 0; f < FILE_COUNT; f++)
        if(f != FILE_VDM && changes.changed[f]) others = true;

    const char *when = others && vdm ? "They work from the next start; VDM.INI's from the next DOS program."
                       : others      ? "They work from the next start."
                       : vdm         ? "They work from the next DOS program."
                                     : "";

    controls[n++] = (tui_control){.kind   = TUI_LABEL,
                                  .row    = 1,
                                  .column = 2,
                                  .label  = "These changes will be made; + is a line added, - a line taken out:"};
    unsigned list = n;
    controls[n++] = (tui_control){.kind   = TUI_LIST,
                                  .row    = 3,
                                  .column = 2,
                                  .width  = 70,
                                  .height = rows - 9,
                                  .items  = (const char *const *)changes.items,
                                  .count  = changes.count};
    controls[n++] = (tui_control){.kind = TUI_LABEL, .row = rows - 5, .column = 2, .label = when};
    n             = configure_buttons(controls, n, rows - 3, first, "&Write");

    // The list has the focus, to be read with the arrows and Page Down at once; Enter still writes.
    return configure_run("Changes", controls, n, rows, (int)list);
}

/// The index: the categories, to go to one at once.

static struct
{
    const configure_page *pages;
    const char *const    *categories;
    int                   count;
} wizard;

/** Whether page @p p is shown now. */
static bool shown(int p) { return !wizard.pages[p].applies || wizard.pages[p].applies(); }

/** The first page: the categories, each going to its first page shown, and the changes. */
static int index_page(bool first)
{
    char *items[MAX_PAGES];
    int   targets[MAX_PAGES], count = 0, selected = 0;

    (void)first;

    for(int p = 1; p < wizard.count; p++)
    {
        if(!shown(p) || (count && wizard.categories[targets[count - 1]] == wizard.categories[p])) continue;

        targets[count] = p;
        items[count++] = (char *)wizard.categories[p];
    }

    int r = configure_list_page("Categories",
                                "CONFIGURE asks for DOS64's settings on pages in these categories, each showing "
                                "what is set now and explaining what it does. Choose a category to go to it at "
                                "once; Next and Back then go on through the others. On any page, Ctrl+Home comes "
                                "back here, and Ctrl+End goes to the last page, which lists every change before "
                                "anything is written. Home and End do the same, except while a field to type in has "
                                "the cursor: there they move it.",
                                "The categories:", items, (unsigned)count, &selected, true);

    if(r != CONFIGURE_NEXT) return r;

    configure.go_to = targets[selected];
    return CONFIGURE_GOTO;
}

/** Writes a file's new text, the old file kept as its backup: false when it cannot. */
static bool write_file(const configure_file *file)
{
    size_t length;
    char  *data = config_text_write(&file->text, &length);

    if(!data) return false;

    // Where the loader is, as LOADER.INI: the old one is kept beside it, as the DOS files' are.
    if(file->loader)
    {
        size_t old_length;
        char  *old = file->exists ? config_text_write(&file->original, &old_length) : NULL;
        bool   ok  = (!old || efiboot_write_file(file->backup, (const uint8_t *)old, old_length)) &&
                     efiboot_write_file(file->path, (const uint8_t *)data, length);

        free(old);
        free(data);
        return ok;
    }

    if(file->exists)
    {
        dos64_delete(file->backup);
        dos64_rename(file->path, file->backup);
    }

    FILE *f  = fopen(file->path, "wb");
    bool  ok = f && fwrite(data, 1, length, f) == length;

    if(f && fclose(f)) ok = false;

    free(data);
    return ok;
}

/** Reads a file into its original text; one that is not there is an empty text. */
static void read_file(configure_file_id id, const char *name, const char *path, const char *backup)
{
    configure_file *file = &configure.files[id];
    size_t          size;
    void           *data = configure_read_file(path, &size);

    file->name   = name;
    file->exists = data != NULL || dos64_get_info(path, &(dos64_file_info){0}) >= 0;
    snprintf(file->path, sizeof(file->path), "%s", path);
    snprintf(file->backup, sizeof(file->backup), "%s", backup);

    if(!config_text_read(&file->original, data ? data : "", size)) config_text_read(&file->original, "", 0);

    config_text_copy(&file->text, &file->original);
    free(data);
}

static void locate(const char *program)
{
    const char *slash = strrchr(program, '\\');
    char        path[300], backup[300];

    if(slash)
        snprintf(configure.directory, sizeof(configure.directory), "%.*s", (int)(slash - program), program);
    else
        snprintf(configure.directory, sizeof(configure.directory), "C:\\DOS64");

    // The files are on the drive DOS64 started from, COMMAND.COM's.
    const char *comspec = getenv("COMSPEC");

    configure.boot =
        comspec && isalpha((unsigned char)comspec[0]) && comspec[1] == ':' ? comspec[0] : configure.directory[0];

    snprintf(path, sizeof(path), "%c:\\CONFIG.SYS", configure.boot);
    snprintf(backup, sizeof(backup), "%c:\\CONFIG.BAK", configure.boot);
    read_file(FILE_CONFIG, "CONFIG.SYS", path, backup);
    snprintf(path, sizeof(path), "%c:\\AUTOEXEC.BAT", configure.boot);
    snprintf(backup, sizeof(backup), "%c:\\AUTOEXEC.BAK", configure.boot);
    read_file(FILE_AUTOEXEC, "AUTOEXEC.BAT", path, backup);
    snprintf(path, sizeof(path), "%s\\UNDELETE.INI", configure.directory);
    snprintf(backup, sizeof(backup), "%s\\UNDELETE.BAK", configure.directory);
    read_file(FILE_UNDELETE, "UNDELETE.INI", path, backup);
    snprintf(path, sizeof(path), "%s\\NET.CFG", configure.directory);
    snprintf(backup, sizeof(backup), "%s\\NET.BAK", configure.directory);
    read_file(FILE_NETCFG, "NET.CFG", path, backup);
    snprintf(path, sizeof(path), "%s\\VDM\\VDM.INI", configure.directory);
    snprintf(backup, sizeof(backup), "%s\\VDM\\VDM.BAK", configure.directory);
    read_file(FILE_VDM, "VDM.INI", path, backup);
    snprintf(path, sizeof(path), "%s\\SAPPHIRE.INI", configure.directory);
    snprintf(backup, sizeof(backup), "%s\\SAPPHIRE.BAK", configure.directory);
    read_file(FILE_SAPPHIRE, "SAPPHIRE.INI", path, backup);

    // COMMAND.INI where COMMAND.COM looks for it: beside it, in COMSPEC's directory, then in the boot drive's root.
    const char *shell = comspec ? strrchr(comspec, '\\') : NULL;

    snprintf(path, sizeof(path), "%c:\\COMMAND.INI", configure.boot);
    snprintf(backup, sizeof(backup), "%c:\\COMMAND.BAK", configure.boot);

    if(shell)
    {
        char beside[300];

        snprintf(beside, sizeof(beside), "%.*sCOMMAND.INI", (int)(shell - comspec + 1), comspec);

        if(dos64_get_info(beside, &(dos64_file_info){0}) >= 0)
        {
            snprintf(path, sizeof(path), "%s", beside);
            snprintf(backup, sizeof(backup), "%.*sCOMMAND.BAK", (int)(shell - comspec + 1), comspec);
        }
    }

    read_file(FILE_COMMAND, "COMMAND.INI", path, backup);

    // LOADER.INI is on the volume the firmware started the loader from, the EFI System partition usually (D262).
    configure_file *loader = &configure.files[FILE_LOADER];
    size_t          size;
    uint8_t        *data = efiboot_read_file("\\EFI\\DOS64\\LOADER.INI", &size);

    loader->name   = "LOADER.INI";
    loader->loader = true;
    loader->exists = data != NULL;
    snprintf(loader->path, sizeof(loader->path), "\\EFI\\DOS64\\LOADER.INI");
    snprintf(loader->backup, sizeof(loader->backup), "\\EFI\\DOS64\\LOADER.BAK");

    if(!config_text_read(&loader->original, data ? (const char *)data : "", size))
        config_text_read(&loader->original, "", 0);

    config_text_copy(&loader->text, &loader->original);
    free(data);
}

/// The first start of a DOS64 SETUP installed: C:\1STBOOT is there, and AUTOEXEC.BAT runs CONFIGURE while it is.

static struct
{
    bool on;       ///< C:\1STBOOT is there.
    bool line;     ///< AUTOEXEC.BAT has the line that runs CONFIGURE, taken out of its text.
    bool written;  ///< AUTOEXEC.BAT was written with the changes, without the line.
    char marker[16];
} first_boot;

/** At the first start, takes the line that runs CONFIGURE out of AUTOEXEC.BAT's text, as if it had never been there. */
static void first_boot_read(void)
{
    configure_file *autoexec = &configure.files[FILE_AUTOEXEC];

    snprintf(first_boot.marker, sizeof(first_boot.marker), "%c:\\%s", configure.boot, CONFIG_FIRST_BOOT);
    first_boot.on = dos64_get_info(first_boot.marker, &(dos64_file_info){0}) >= 0;

    if(!first_boot.on) return;

    first_boot.line = config_remove_first_boot(&autoexec->original, "CONFIGURE");
    config_text_free(&autoexec->text);
    config_text_copy(&autoexec->text, &autoexec->original);
}

/**
 * Once CONFIGURE is left, with the changes written or not, the first start is over: AUTOEXEC.BAT loses the line that
 * ran it, every other line kept, and the marker goes, so that CONFIGURE runs again only when the user starts it.
 */
static void first_boot_done(void)
{
    if(!first_boot.on) return;

    configure_file *autoexec = &configure.files[FILE_AUTOEXEC];

    if(first_boot.line && !first_boot.written)
    {
        size_t length;
        char  *data = config_text_write(&autoexec->original, &length);
        FILE  *f    = data ? fopen(autoexec->path, "wb") : NULL;
        bool   ok   = f && fwrite(data, 1, length, f) == length;

        if(f && fclose(f)) ok = false;

        free(data);

        if(!ok)
        {
            printf("CONFIGURE: %s cannot be written; CONFIGURE runs again at the next start\n", autoexec->path);
            return;
        }
    }

    dos64_delete(first_boot.marker);
}

int main(int argc, char **argv)
{
    bool mono = false;

    for(int i = 1; i < argc; i++)
    {
        if(!strcmp(argv[i], "/?"))
        {
            usage();
            return 0;
        }

        if(!dos64_stricmp(argv[i], "/MONO"))
            mono = true;
        else
        {
            printf("CONFIGURE: invalid switch - %s\n", argv[i]);
            return 1;
        }
    }

    locate(dos64_get_pib()->program);
    first_boot_read();

    // The index, every subject's pages, category by category, then the summary.
    static configure_page pages[MAX_PAGES];
    static const char    *categories[MAX_PAGES];
    int                   count = 0;

    categories[count] = "Index";
    pages[count++]    = (configure_page){"Categories", index_page, NULL};

    for(size_t s = 0; s < SUBJECTS; s++)
    {
        subjects[s]->read();

        for(unsigned p = 0; p < subjects[s]->page_count && count < MAX_PAGES - 1; p++)
        {
            categories[count] = subjects[s]->name;
            pages[count++]    = subjects[s]->pages[p];
        }
    }

    categories[count] = "Review";
    pages[count++]    = (configure_page){"Changes", summary_page, NULL};
    wizard.pages      = pages;
    wizard.categories = categories;
    wizard.count      = count;

    if(!tui_dos64_open(&configure.screen, mono ? &tui_theme_mono : &tui_theme_dos))
    {
        printf("CONFIGURE: the screen cannot be used\n");
        return 1;
    }

    int page = 0, result = 1, direction = 1;

    while(page >= 0 && page < count)
    {
        // A page that does not apply now is passed over, the way the user was going.
        if(pages[page].applies && !pages[page].applies())
        {
            page += direction;
            continue;
        }

        // The first page shown has no Back.
        bool first = true;

        for(int p = 0; p < page; p++)
            if(!pages[p].applies || pages[p].applies()) first = false;

        // The category, and where the page is among its pages that apply.
        int place = 0, of = 0;

        for(int p = 0; p < count; p++)
            if(categories[p] == categories[page] && (!pages[p].applies || pages[p].applies()))
            {
                of++;

                if(p <= page) place = of;
            }

        char status[80], heading[100];

        snprintf(status, sizeof(status), "Ctrl+Home=Index  Ctrl+End=Changes  Esc=Cancel  %s", pages[page].title);

        if(of > 1)
            snprintf(heading, sizeof(heading), " DOS64 Configuration: %s, page %d of %d", categories[page], place, of);
        else
            snprintf(heading, sizeof(heading), " DOS64 Configuration: %s", categories[page]);

        tui_fill(&configure.screen, (tui_rect){0, 0, (int)configure.screen.rows, (int)configure.screen.columns}, ' ',
                 configure.screen.theme->desktop);
        tui_text(&configure.screen, 0, 0, (int)configure.screen.columns, heading, configure.screen.theme->menu_bar,
                 true);
        tui_status(&configure.screen, status);
        tui_cursor(&configure.screen, 0, 0, false);

        int r = pages[page].show(first);

        // Cancel with changes chosen asks first, as leaving drops them.
        if(r == CONFIGURE_CANCEL)
        {
            make_changes();

            bool pending = changes.count && strncmp(changes.items[0], "Nothing changes", 15) != 0;

            if(!pending ||
               tui_message(&configure.screen, "CONFIGURE", "Leave CONFIGURE without writing the changes you chose?",
                           "&Yes|&No", false) == 0)
                break;

            continue;
        }

        if(r == CONFIGURE_SUMMARY || r == CONFIGURE_GOTO || r == CONFIGURE_INDEX)
        {
            // The summary, the index, or the page the index chose; Ctrl+End and Ctrl+Home stay on their pages.
            page      = r == CONFIGURE_GOTO ? configure.go_to : r == CONFIGURE_INDEX ? 0 : count - 1;
            direction = 1;
            continue;
        }
        else
            direction = r == CONFIGURE_BACK ? -1 : 1;

        page += direction;

        if(page < 0) page = 0;
    }

    tui_dos64_close(&configure.screen);

    if(page != count)
    {
        printf("CONFIGURE: nothing was changed\n");
        first_boot_done();
        return 1;
    }

    bool ok = true, any = false;

    // The subjects' own actions first: when one fails, no file is written, as the files may count on it.
    for(size_t s = 0; s < SUBJECTS && ok; s++)
    {
        char why[200];

        if(!subjects[s]->action || !subjects[s]->action()) continue;

        any = true;

        if(!subjects[s]->act(why, sizeof(why)))
        {
            printf("CONFIGURE: %s\nCONFIGURE: nothing was written\n", why);
            ok = false;
        }
        else
            printf("CONFIGURE: %s\n", subjects[s]->action());
    }

    bool vdm = false, others = false;  // Whether VDM.INI, and any other file, are written.

    for(int f = 0; f < FILE_COUNT && ok; f++)
        if(changes.changed[f])
        {
            any = true;

            if(f == FILE_VDM)
                vdm = true;
            else
                others = true;

            if(write_file(&configure.files[f]))
            {
                printf("CONFIGURE: %s written\n", configure.files[f].path);
                first_boot.written = first_boot.written || f == FILE_AUTOEXEC;
            }
            else
            {
                printf("CONFIGURE: %s cannot be written\n", configure.files[f].path);
                ok = false;
            }
        }

    if(!any)
        printf("CONFIGURE: nothing changes\n");
    else if(ok)
    {
        // VDM.INI is read by each DOS program the VDM starts; the rest wait for the next start.
        if(others || !vdm) printf("CONFIGURE: the settings take effect when DOS64 starts again\n");

        if(vdm) printf("CONFIGURE: the VDM's settings take effect from the next DOS program\n");
    }

    first_boot_done();
    result = ok ? 0 : 1;
    return result;
}