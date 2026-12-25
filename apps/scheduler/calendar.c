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
 * @file calendar.c
 * @brief SCHEDULER's calendar: a month with a mark on the days that have events, the Scheduled Events list, and the
 *        windows that add, change and delete events and set the options.
 *
 * The calendar moves a day with Left and Right, a week with Up and Down, a month with PgUp and PgDn and a year with
 * Ctrl+Left and Ctrl+Right; Tab goes between it and the list. Add, Edit, Delete, Options and Exit are buttons, pressed
 * with their letters, with or without Alt, or the mouse. The events added or changed go to SCHEDULER.INI only on Exit,
 * when the Close window's check box says so.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <dos64.h>
#include <ioctl.h>
#include <shell/encoding.h>
#include <shell/listing.h>
#include <tui/dos64.h>

#include "calendar.h"
#include "schedule.h"

#define BROWSE_MAX 512
#define PATH_SIZE  260

/** The day mark: a diamond, which every font has. */
#define MARK 0x04

enum
{
    ACTION_ADD,
    ACTION_EDIT,
    ACTION_DELETE,
    ACTION_OPTIONS,
    ACTION_EXIT,
    ACTIONS
};

static const char *const action_labels[ACTIONS]  = {"&Add", "&Edit", "&Delete", "&Options", "E&xit"};
static const int         action_columns[ACTIONS] = {6, 19, 33, 49, 65};

static const char *const months[12]  = {"January", "February", "March",     "April",   "May",      "June",
                                        "July",    "August",   "September", "October", "November", "December"};
static const char *const weekdays[7] = {"Sunday", "Monday", "Tuesday", "Wednesday", "Thursday", "Friday", "Saturday"};

static const tui_column event_columns[] = {
    {     "Date",  9, false},
    {     "Time",  8, false},
    {"Frequency", 22, false},
    {  "Command",  0, false},
};

static struct
{
    tui_screen  screen;
    schedule    plan;
    sched_date  today, selected;
    int         listed[SCHED_MAX], count;
    tui_table   table;
    bool        list_focused, changed;
    const char *command;
    char        cell[SCHED_COMMAND];
} c;

// ----- Layout

static const tui_rect month_box = {2, 2, 11, 32}, day_box = {2, 36, 11, 42}, events_box = {13, 2, 8, 76};
static const tui_rect events_rect = {14, 3, 6, 74};

#define BUTTONS_ROW 22

/** The calendar's cell of day @p day of the month shown: its row and column. */
static void day_cell(int day, int *row, int *column)
{
    int first = sched_weekday((sched_date){c.selected.year, c.selected.month, 1});
    int at    = first + day - 1;

    *row    = month_box.row + 3 + at / 7;
    *column = month_box.column + 2 + at % 7 * 4;
}

static int month_length(sched_date d)
{
    sched_date next = sched_add_months((sched_date){d.year, d.month, 1}, 1);

    if(next.month == d.month) return 31;  // December 2099, the last month.

    return (int)(sched_day_number(next) - sched_day_number((sched_date){d.year, d.month, 1}));
}

// ----- Drawing

static const char *event_cell(void *context, unsigned row, unsigned column)
{
    (void)context;

    const sched_event *e = &c.plan.events[c.listed[row]];

    switch(column)
    {
        case 0:
            sched_format_date(e->date, c.cell);
            break;
        case 1:
            sched_format_time(e->hour, e->minute, c.cell);
            break;
        case 2:
            snprintf(c.cell, sizeof(c.cell), "%s", sched_frequency_name(e->frequency));
            break;
        default:
            snprintf(c.cell, sizeof(c.cell), "%s", e->command);
            break;
    }

    return c.cell;
}

/** The events the list shows for the selected day, keeping the selection on the same event when it can. */
static void relist(void)
{
    int chosen = c.table.selected >= 0 && c.table.selected < c.count ? c.listed[c.table.selected] : -1;

    c.count          = sched_listed(&c.plan, c.selected, c.listed);
    c.table.rows     = (unsigned)c.count;
    c.table.selected = c.count ? 0 : -1;
    c.table.top      = 0;

    for(int i = 0; i < c.count; i++)
        if(c.listed[i] == chosen) c.table.selected = i;

    if(c.table.selected >= events_rect.rows - 1) c.table.top = c.table.selected - (events_rect.rows - 2);
}

static void draw_month(void)
{
    tui_screen      *s = &c.screen;
    const tui_theme *t = s->theme;
    char             title[32];

    snprintf(title, sizeof(title), " %s %d ", months[c.selected.month - 1], c.selected.year);
    tui_fill(s, month_box, ' ', t->dialog);
    tui_frame(s, month_box, t->dialog, false, title, t->dialog_title);

    for(int w = 0; w < 7; w++)
    {
        char head[3] = {weekdays[w][0], weekdays[w][1], 0};

        tui_text(s, month_box.row + 2, month_box.column + 3 + w * 4, 2, head, t->dialog_hotkey, false);
    }

    int days = month_length(c.selected);

    for(int day = 1; day <= days; day++)
    {
        sched_date d = {c.selected.year, c.selected.month, day};
        int        row, column;
        char       text[5];

        day_cell(day, &row, &column);

        bool    is_selected = day == c.selected.day;
        bool    is_today    = sched_day_number(d) == sched_day_number(c.today);
        uint8_t attribute   = is_selected ? (c.list_focused ? t->field : t->list_selected) : t->dialog;

        snprintf(text, sizeof(text), "%3d", day);
        tui_text(s, row, column, 3, text, is_today && !is_selected ? t->dialog_title : attribute, false);
        tui_put(s, row, column + 3, sched_day_has_events(&c.plan, d) ? MARK : ' ', attribute);
    }
}

static void draw_day(void)
{
    tui_screen      *s = &c.screen;
    const tui_theme *t = s->theme;
    char             text[64], today[9];
    int              row = day_box.row + 1, column = day_box.column + 2, width = day_box.columns - 4;

    tui_fill(s, day_box, ' ', t->dialog);
    tui_frame(s, day_box, t->dialog, false, " Selected Day ", t->dialog_title);

    snprintf(text, sizeof(text), "%s, %s %d, %d", weekdays[sched_weekday(c.selected)], months[c.selected.month - 1],
             c.selected.day, c.selected.year);
    tui_text(s, row++, column, width, text, t->dialog, false);

    sched_format_date(c.today, today);
    snprintf(text, sizeof(text), "Today is %s.", today);
    tui_text(s, row++, column, width, text, t->dialog, false);
    row++;

    static const char *const keys[] = {
        "Left, Right       A day",  "Up, Down          A week", "PgUp, PgDn        A month",
        "Ctrl+Left, Right  A year", "Home              Today",  "Tab               The events",
    };

    for(unsigned i = 0; i < sizeof(keys) / sizeof(keys[0]); i++)
        tui_text(s, row++, column, width, keys[i], t->dialog, false);
}

static void draw(void)
{
    tui_screen       *s       = &c.screen;
    const tui_theme  *t       = s->theme;
    static const char title[] = "SCHEDULER";

    tui_fill(s, (tui_rect){0, 0, 1, (int)s->columns}, ' ', t->menu_bar);
    tui_text(s, 0, ((int)s->columns - (int)sizeof(title) + 1) / 2, (int)sizeof(title) - 1, title, t->menu_bar, false);
    tui_fill(s, (tui_rect){1, 0, (int)s->rows - 2, (int)s->columns}, ' ', t->dialog);

    draw_month();
    draw_day();

    tui_frame(s, events_box, t->dialog, false, " Scheduled Events ", t->dialog_title);
    tui_table_draw(s, events_rect, &c.table, c.list_focused);

    if(!c.count)
    {
        static const char *const none[] = {"No event on this day.", "No event in this month.", "No event."};

        tui_text(s, events_rect.row + 2, events_rect.column + 2, events_rect.columns - 4, none[c.plan.list], t->dialog,
                 false);
    }

    for(int i = 0; i < ACTIONS; i++)
    {
        int column = action_columns[i], width = tui_label_width(action_labels[i]);

        tui_put(s, BUTTONS_ROW, column, '<', t->button);
        tui_put(s, BUTTONS_ROW, column + 1, ' ', t->button);
        tui_label(s, BUTTONS_ROW, column + 2, action_labels[i], t->button, t->button_hotkey);
        tui_put(s, BUTTONS_ROW, column + 2 + width, ' ', t->button);
        tui_put(s, BUTTONS_ROW, column + 3 + width, '>', t->button);
    }

    tui_status(&c.screen, c.list_focused ? "Ins=Add  Enter=Edit  Del=Delete  Tab=Calendar  Esc=Exit"
                                         : "Ins=Add  Enter=Add  Tab=Events  Esc=Exit");
}

// ----- Browse

static char *browse_items[BROWSE_MAX];
static char  browse_bytes[BROWSE_MAX][48];  ///< The items in the code page's bytes, which the screen's cells take.
static char *browse_shown[BROWSE_MAX];
static int   browse_count;

static void browse_free(void)
{
    for(int i = 0; i < browse_count; i++) free(browse_items[i]);

    browse_count = 0;
}

static void browse_add(const char *text)
{
    if(browse_count < BROWSE_MAX && (browse_items[browse_count] = strdup(text)) != NULL) browse_count++;
}

static int by_name(const void *a, const void *b) { return dos64_stricmp(*(char *const *)a, *(char *const *)b); }

static bool is_program(const char *name)
{
    const char *dot = strrchr(name, '.');

    return dot && (!dos64_stricmp(dot, ".EXE") || !dos64_stricmp(dot, ".COM") || !dos64_stricmp(dot, ".BAT") ||
                   !dos64_stricmp(dot, ".BTM"));
}

/** The programs of @p directory, then its subdirectories in brackets, then the drives as [-X-]; by their short names.
 */
static void browse_list(const char *directory)
{
    char            pattern[PATH_SIZE + 8];
    dos64_find_data found;
    int             files;

    browse_free();
    snprintf(pattern, sizeof(pattern), "%s%s*.*", directory, directory[strlen(directory) - 1] == '\\' ? "" : "\\");

    int64_t search = dos64_find_first(pattern, DOS64_ATTR_DIRECTORY, &found);

    for(bool more = search >= 0; more; more = dos64_find_next(search, &found) >= 0)
    {
        const char *name = found.short_name[0] ? found.short_name : found.name;

        if(!(found.info.attributes & DOS64_ATTR_DIRECTORY) && is_program(name)) browse_add(name);
    }

    if(search >= 0) dos64_find_close(search);

    files = browse_count;
    qsort(browse_items, (size_t)files, sizeof(char *), by_name);

    for(bool more = (search = dos64_find_first(pattern, DOS64_ATTR_DIRECTORY, &found)) >= 0; more;
        more      = dos64_find_next(search, &found) >= 0)
    {
        const char *name = found.short_name[0] ? found.short_name : found.name;
        char        shown[PATH_SIZE];

        if(!(found.info.attributes & DOS64_ATTR_DIRECTORY) || !strcmp(found.name, ".")) continue;

        snprintf(shown, sizeof(shown), "[%s]", name);
        browse_add(shown);
    }

    if(search >= 0) dos64_find_close(search);

    qsort(browse_items + files, (size_t)(browse_count - files), sizeof(char *), by_name);

    for(int d = 1; d <= 26; d++)
    {
        dos64_disk_info info;
        char            drive[8];

        if(dos64_ioctl(d, DOS64_IOCTL_DISK_INFO, (uint64_t)&info) < 0) continue;

        snprintf(drive, sizeof(drive), "[-%c-]", 'A' + d - 1);
        browse_add(drive);
    }
}

/** The Browse window: the programs of a directory to choose from, with its directories and the drives; true with the
 *  path of the program chosen in @p out. */
static bool browse(char *out, size_t size)
{
    char directory[PATH_SIZE], shown[64];
    bool chosen = false;

    if(dos64_truename(".", directory, sizeof(directory)) < 0) snprintf(directory, sizeof(directory), "C:\\");

    for(;;)
    {
        browse_list(directory);

        // The directory as DIR lists it, each name the code page does not spell by its alias, as its items are, and
        // all in the code page's bytes, as the screen's cells take them.
        const nls_codepage *codepage = shell_listing_codepage();
        char                listed[PATH_SIZE * 4], bytes[PATH_SIZE * 4];
        size_t              length =
            shell_screen_text(shell_list_path(directory, listed, sizeof(listed)), codepage, bytes, sizeof(bytes));

        snprintf(shown, sizeof(shown), "%s", length > 44 ? bytes + length - 44 : bytes);

        for(int i = 0; i < browse_count; i++)
        {
            shell_screen_text(browse_items[i], codepage, browse_bytes[i], sizeof(browse_bytes[i]));
            browse_shown[i] = browse_bytes[i];
        }

        tui_control controls[] = {
            {.kind = TUI_LABEL, .row = 1, .column = 2, .label = shown},
            {.kind   = TUI_LIST,
             .row    = 3,
             .column = 2,
             .width  = 44,
             .height = 12,
             .items  = (const char *const *)browse_shown,
             .count  = (unsigned)browse_count},
            {.kind = TUI_BUTTON, .row = 16, .column = 10, .label = "OK", .id = 1, .is_default = true},
            {.kind = TUI_BUTTON, .row = 16, .column = 26, .label = "Cancel", .id = 0, .is_cancel = true},
        };
        tui_dialog dialog = {.title    = "Browse",
                             .row      = -1,
                             .column   = -1,
                             .rows     = 19,
                             .columns  = 50,
                             .controls = controls,
                             .count    = sizeof(controls) / sizeof(controls[0]),
                             .focus    = 1};

        if(tui_dialog_run(&c.screen, &dialog) != 1 || !browse_count) break;

        const char *item = browse_items[controls[1].selected];
        char        path[PATH_SIZE * 2];

        if(item[0] == '[' && item[1] == '-')
        {
            snprintf(directory, sizeof(directory), "%c:\\", item[2]);
            continue;
        }

        if(item[0] == '[')
        {
            snprintf(path, sizeof(path), "%s%s%.*s", directory, directory[strlen(directory) - 1] == '\\' ? "" : "\\",
                     (int)strlen(item) - 2, item + 1);

            if(dos64_truename(path, directory, sizeof(directory)) < 0) break;

            continue;
        }

        snprintf(path, sizeof(path), "%s%s%s", directory, directory[strlen(directory) - 1] == '\\' ? "" : "\\", item);
        snprintf(out, size, "%s", path);
        chosen = true;
        break;
    }

    browse_free();
    return chosen;
}

// ----- The windows

static const char *const frequency_labels[SCHED_FREQUENCIES] = {
    "&One Time Only",          "Dai&ly",   "&Workdays Only", "Wee&kly", "Monthly, Fixed D&ay",
    "Monthly, Fixed W&eekday", "&Biweekly"};

/** The Schedule or Edit an Event window, on @p e; false when it was cancelled. */
static bool event_window(sched_event *e)
{
    char date[16], time[16], command[SCHED_COMMAND];
    int  frequency = e->frequency;
    bool wake      = e->wake;

    sched_format_date(e->date, date);
    sched_format_time(e->hour, e->minute, time);
    snprintf(command, sizeof(command), "%s", e->command);

    for(int focus = 1;;)
    {
        tui_control controls[] = {
            {.kind = TUI_LABEL, .row = 1, .column = 2, .label = "&Date:"},
            {.kind = TUI_FIELD, .row = 1, .column = 9, .width = 11, .text = date, .size = sizeof(date)},
            {.kind = TUI_LABEL, .row = 1, .column = 26, .label = "&Time:"},
            {.kind = TUI_FIELD, .row = 1, .column = 33, .width = 10, .text = time, .size = sizeof(time)},
            {.kind = TUI_LABEL, .row = 3, .column = 2, .label = "Frequency"},
            {.kind = TUI_RADIO, .row = 4, .column = 4, .label = frequency_labels[0], .group = 1},
            {.kind = TUI_RADIO, .row = 5, .column = 4, .label = frequency_labels[1], .group = 1},
            {.kind = TUI_RADIO, .row = 6, .column = 4, .label = frequency_labels[2], .group = 1},
            {.kind = TUI_RADIO, .row = 7, .column = 4, .label = frequency_labels[3], .group = 1},
            {.kind = TUI_RADIO, .row = 4, .column = 28, .label = frequency_labels[4], .group = 1},
            {.kind = TUI_RADIO, .row = 5, .column = 28, .label = frequency_labels[5], .group = 1},
            {.kind = TUI_RADIO, .row = 6, .column = 28, .label = frequency_labels[6], .group = 1},
            {.kind = TUI_LABEL, .row = 9, .column = 2, .label = "&Command:"},
            {.kind = TUI_FIELD, .row = 10, .column = 2, .width = 56, .text = command, .size = sizeof(command)},
            {.kind = TUI_CHECK, .row = 12, .column = 2, .label = "Wake the computer for this ta&sk", .checked = wake},
            {.kind = TUI_BUTTON, .row = 14, .column = 8, .label = "OK", .id = 1, .is_default = true},
            {.kind = TUI_BUTTON, .row = 14, .column = 22, .label = "Cancel", .id = 0, .is_cancel = true},
            {.kind = TUI_BUTTON, .row = 14, .column = 40, .label = "B&rowse...", .id = 2},
        };

        enum
        {
            FIRST_RADIO = 5,
            WAKE        = 14
        };

        controls[FIRST_RADIO + frequency].checked = true;

        tui_dialog dialog = {.title    = "Schedule or Edit an Event",
                             .row      = -1,
                             .column   = -1,
                             .rows     = 17,
                             .columns  = 62,
                             .controls = controls,
                             .count    = sizeof(controls) / sizeof(controls[0]),
                             .focus    = focus};

        int pressed = tui_dialog_run(&c.screen, &dialog);

        for(int f = 0; f < SCHED_FREQUENCIES; f++)
            if(controls[FIRST_RADIO + f].checked) frequency = f;

        wake = controls[WAKE].checked;

        focus = dialog.focus;

        if(pressed == 2)
        {
            char path[SCHED_COMMAND];

            if(browse(path, sizeof(path))) snprintf(command, sizeof(command), "%s", path);

            focus = 13;
            continue;
        }

        if(pressed != 1) return false;

        sched_event changed = *e;
        const char *text    = command;

        while(*text == ' ') text++;

        if(!sched_parse_date(date, &changed.date))
        {
            tui_message(&c.screen, "Schedule", "Type the date as mm/dd/yy, from 1980 to 2099.", "OK", true);
            focus = 1;
            continue;
        }

        if(!sched_parse_time(time, &changed.hour, &changed.minute))
        {
            tui_message(&c.screen, "Schedule", "Type the time as hh:mm, in 24 hours or with a or p after it.", "OK",
                        true);
            focus = 3;
            continue;
        }

        if(!*text)
        {
            tui_message(&c.screen, "Schedule", "Type the command the event runs.", "OK", true);
            focus = 13;
            continue;
        }

        changed.frequency = frequency;
        changed.wake      = wake;
        snprintf(changed.command, sizeof(changed.command), "%s", text);
        *e = changed;
        return true;
    }
}

static void options_window(void)
{
    tui_control controls[14];
    unsigned    n = 0;

    static const char *const days[7]  = {"&Sunday",   "&Monday", "&Tuesday", "&Wednesday",
                                         "T&hursday", "&Friday", "S&aturday"};
    static const char *const lists[3] = {"&Day", "Mo&nth", "A&ll"};

    controls[n++] = (tui_control){.kind = TUI_LABEL, .row = 1, .column = 2, .label = "Workdays"};

    for(int d = 0; d < 7; d++)
        controls[n++] = (tui_control){
            .kind = TUI_CHECK, .row = 2 + d, .column = 2, .label = days[d], .checked = (c.plan.workdays >> d) & 1};

    controls[n++] = (tui_control){.kind = TUI_LABEL, .row = 1, .column = 22, .label = "The list shows the events of"};

    for(int l = 0; l < 3; l++)
        controls[n++] = (tui_control){
            .kind = TUI_RADIO, .row = 2 + l, .column = 22, .label = lists[l], .group = 1, .checked = c.plan.list == l};

    controls[n++] =
        (tui_control){.kind = TUI_BUTTON, .row = 10, .column = 10, .label = "OK", .id = 1, .is_default = true};
    controls[n++] =
        (tui_control){.kind = TUI_BUTTON, .row = 10, .column = 26, .label = "Cancel", .id = 0, .is_cancel = true};

    tui_dialog dialog = {.title    = "Options",
                         .row      = -1,
                         .column   = -1,
                         .rows     = 13,
                         .columns  = 54,
                         .controls = controls,
                         .count    = n,
                         .focus    = 1};

    if(tui_dialog_run(&c.screen, &dialog) != 1) return;

    unsigned workdays = 0;
    int      list     = c.plan.list;

    for(int d = 0; d < 7; d++)
        if(controls[1 + d].checked) workdays |= 1u << d;

    for(int l = 0; l < 3; l++)
        if(controls[9 + l].checked) list = l;

    if(workdays != c.plan.workdays || list != c.plan.list) c.changed = true;

    c.plan.workdays = workdays;
    c.plan.list     = list;
    relist();
}

// ----- The actions

/** The time the events added start with: the next whole hour. */
static void next_hour(int *hour)
{
    dos64_time t = {0};

    dos64_get_time(&t);
    *hour = (t.hour + 1) % 24;
}

static void add(void)
{
    sched_event e = {.date = c.selected, .frequency = SCHED_ONCE};

    if(c.plan.count >= SCHED_MAX)
    {
        tui_message(&c.screen, "Schedule", "The schedule is full: it holds 64 events.", "OK", true);
        return;
    }

    next_hour(&e.hour);
    snprintf(e.command, sizeof(e.command), "%s", c.command ? c.command : "");

    if(!event_window(&e)) return;

    sched_add(&c.plan, &e);
    c.changed        = true;
    c.table.selected = -1;
    relist();

    for(int i = 0; i < c.count; i++)
        if(c.listed[i] == c.plan.count - 1) c.table.selected = i;
}

static int chosen_event(void)
{
    if(c.table.selected < 0 || c.table.selected >= c.count)
    {
        tui_message(&c.screen, "Schedule", "Choose an event in the Scheduled Events list first.", "OK", false);
        return -1;
    }

    return c.listed[c.table.selected];
}

static void edit(void)
{
    int index = chosen_event();

    if(index < 0) return;

    sched_event e = c.plan.events[index];

    if(!event_window(&e)) return;

    c.plan.events[index] = e;
    c.changed            = true;
    relist();
}

static void delete(void)
{
    int index = chosen_event();

    if(index < 0) return;

    int at = c.table.selected;

    sched_remove(&c.plan, index);
    c.changed = true;
    relist();

    if(c.count) c.table.selected = at < c.count ? at : c.count - 1;
}

static void read_plan(const char *path)
{
    sched_defaults(&c.plan);

    FILE *f = fopen(path, "rb");

    if(!f) return;

    static char text[32768];
    size_t      length = fread(text, 1, sizeof(text), f);

    fclose(f);
    sched_read(text, length, &c.plan);
}

static bool save_plan(const char *path)
{
    static char text[32768];
    size_t      length = sched_write(&c.plan, text, sizeof(text));
    FILE       *f      = length ? fopen(path, "wb") : NULL;
    bool        ok     = f && fwrite(text, 1, length, f) == length;

    if(f && fclose(f) != 0) ok = false;

    if(!ok) tui_message(&c.screen, "Schedule", "SCHEDULER.INI cannot be written.", "OK", true);

    return ok;
}

/**
 * The Close window: whether to save the changes. 1 when they were saved, 0 when they were left, -1 to go back to the
 * calendar.
 */
static int close_window(const char *path)
{
    if(!c.changed) return 0;

    tui_control controls[] = {
        {.kind = TUI_CHECK, .row = 1, .column = 3, .label = "&Save the changes in the schedule", .checked = true},
        {.kind = TUI_BUTTON, .row = 3, .column = 8, .label = "OK", .id = 1, .is_default = true},
        {.kind = TUI_BUTTON, .row = 3, .column = 22, .label = "Cancel", .id = 0, .is_cancel = true},
    };
    tui_dialog dialog = {.title    = "Close",
                         .row      = -1,
                         .column   = -1,
                         .rows     = 6,
                         .columns  = 42,
                         .controls = controls,
                         .count    = sizeof(controls) / sizeof(controls[0]),
                         .focus    = 0};

    if(tui_dialog_run(&c.screen, &dialog) != 1) return -1;

    if(!controls[0].checked) return 0;

    return save_plan(path) ? 1 : -1;
}

static void select_day(sched_date d)
{
    c.selected = d;
    relist();
}

/** The action whose button is at @p column of the buttons' row, or -1. */
static int action_at(int column)
{
    for(int i = 0; i < ACTIONS; i++)
        if(column >= action_columns[i] && column < action_columns[i] + tui_label_width(action_labels[i]) + 4) return i;

    return -1;
}

/** The day of the month shown at @p row and @p column, or 0. */
static int day_at(int row, int column)
{
    for(int day = 1; day <= month_length(c.selected); day++)
    {
        int r, col;

        day_cell(day, &r, &col);

        if(row == r && column >= col && column < col + 4) return day;
    }

    return 0;
}

/** The calendar's keys; true when it took the key. */
static bool calendar_key(const tui_event *e)
{
    bool ctrl = e->modifiers & TUI_MOD_CTRL;

    switch(e->key)
    {
        case TUI_KEY_LEFT:
            select_day(ctrl ? sched_add_months(c.selected, -12) : sched_add_days(c.selected, -1));
            return true;
        case TUI_KEY_RIGHT:
            select_day(ctrl ? sched_add_months(c.selected, 12) : sched_add_days(c.selected, 1));
            return true;
        case TUI_KEY_UP:
            select_day(sched_add_days(c.selected, -7));
            return true;
        case TUI_KEY_DOWN:
            select_day(sched_add_days(c.selected, 7));
            return true;
        case TUI_KEY_PAGE_UP:
            select_day(sched_add_months(c.selected, -1));
            return true;
        case TUI_KEY_PAGE_DOWN:
            select_day(sched_add_months(c.selected, 1));
            return true;
        case TUI_KEY_HOME:
            select_day(c.today);
            return true;
        default:
            return false;
    }
}

/** What a key that is no button's letter does on the main screen: an action, or -1 after moving. */
static int key_action(const tui_event *e, uint16_t key)
{
    if(key == '\t' || key == TUI_KEY_BACKTAB)
        c.list_focused = !c.list_focused;
    else if(key == 27)
        return ACTION_EXIT;
    else if(key == TUI_KEY_INSERT)
        return ACTION_ADD;
    else if(key == '\r')
        return c.list_focused && c.count ? ACTION_EDIT : ACTION_ADD;
    else if(key == TUI_KEY_DELETE && c.list_focused)
        return ACTION_DELETE;
    else if(c.list_focused)
        tui_table_event(&c.table, events_rect, e, true);
    else
        calendar_key(e);

    return -1;
}

/** Carries out @p action; on Exit, @p result becomes 1 when the changes were saved, -1 when they were left. */
static void run_action(int action, const char *ini_path, int *result)
{
    switch(action)
    {
        case ACTION_ADD:
            add();
            break;
        case ACTION_EDIT:
            edit();
            break;
        case ACTION_DELETE:
            delete();
            break;
        case ACTION_OPTIONS:
            options_window();
            break;
        case ACTION_EXIT:
        {
            int closed = close_window(ini_path);

            if(closed >= 0) *result = closed ? 1 : -1;

            break;
        }
        default:
            break;
    }
}

int calendar_run(const char *ini_path, const char *command)
{
    dos64_time now = {0};

    dos64_get_time(&now);
    c.today = (sched_date){now.year, now.month, now.day};

    if(!sched_valid_date(c.today)) c.today = (sched_date){1980, 1, 1};

    c.selected = c.today;
    c.command  = command;
    c.changed  = false;
    c.table    = (tui_table){.columns      = event_columns,
                             .column_count = sizeof(event_columns) / sizeof(event_columns[0]),
                             .cell         = event_cell,
                             .headings     = true,
                             .selected     = -1};

    if(!tui_dos64_open(&c.screen, NULL)) return -1;

    read_plan(ini_path);
    relist();

    int result = 0;

    for(;;)
    {
        tui_event e;
        int       action = -1;

        draw();

        if(!tui_event_next(&c.screen, &e, true)) continue;

        if(e.kind == TUI_EVENT_MOUSE)
        {
            if(e.pressed & TUI_MOUSE_LEFT && e.row == BUTTONS_ROW)
                action = action_at(e.column);
            else if(e.pressed & TUI_MOUSE_LEFT && day_at(e.row, e.column))
            {
                c.list_focused = false;
                select_day((sched_date){c.selected.year, c.selected.month, day_at(e.row, e.column)});

                if(e.double_click) action = ACTION_ADD;
            }
            else if(tui_table_event(&c.table, events_rect, &e, c.list_focused))
            {
                c.list_focused = true;

                if(e.double_click && c.count) action = ACTION_EDIT;
            }
        }
        else if(e.kind == TUI_EVENT_KEY)
        {
            uint16_t key = e.key >= 'a' && e.key <= 'z' ? (uint16_t)(e.key - 'a' + 'A') : e.key;

            for(int i = 0; i < ACTIONS; i++)
                if(key == (uint16_t)tui_label_hotkey(action_labels[i])) action = i;

            if(action < 0) action = key_action(&e, key);
        }

        run_action(action, ini_path, &result);

        if(result) break;
    }

    tui_dos64_close(&c.screen);
    return result > 0 ? 1 : 0;
}