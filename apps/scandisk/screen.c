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
 * @file screen.c
 * @brief SCANDISK's screens: the areas being checked, the surface scan and the results, as MS-DOS ScanDisk showed them.
 *
 * The checking screen lists the areas, ticking each as it is done and pointing at the one being checked, with Pause,
 * More Info and Exit, and how much is done along the bottom. The surface scan draws a map of the clusters, each
 * block yellow once read, used, partly used, unused or bad. Bright backgrounds replace blinking while ScanDisk runs,
 * as its colours need them.
 *
 * Each problem that can be repaired is shown as it is found, with Fix It, More Info and Don't Fix, unless /AUTOFIX;
 * before the first repair ScanDisk offers to keep undo information on another drive.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <tui/dos64.h>

#include "scandisk.h"

#define AREAS        (FS_AREA_COUNT + 1)  ///< The checks, then the surface scan.
#define SURFACE_AREA FS_AREA_COUNT
#define GRID_ROWS    14
#define GRID_COLUMNS 40

/** ScanDisk's colours, or those of a monochrome screen. */
typedef struct
{
    uint8_t background, title, text, mark, item;
    uint8_t button, button_hotkey, button_focused, shadow;
    uint8_t bar_done, bar_rest, percent;
    uint8_t unused, partly, used, bad;  ///< The map's blocks before they are read; read ones swap in a yellow ground.
    uint8_t read_unused, read_partly, read_used;
} palette;

static const palette colour = {0x1F, 0x1B, 0x1B, 0x1F, 0x17, 0x70, 0x7F, 0x7F, 0x10, 0x1E,
                               0x1E, 0x1B, 0x30, 0x3B, 0x30, 0x4F, 0xE6, 0xE7, 0xE0};
static const palette mono   = {0x07, 0x0F, 0x07, 0x0F, 0x07, 0x70, 0x70, 0x0F, 0x00, 0x0F,
                               0x07, 0x0F, 0x07, 0x07, 0x07, 0x70, 0x70, 0x70, 0x70};

/// The columns ScanDisk's screen spans, and the rows of its buttons, as MS-DOS 6.22's ScanDisk lays it out.
#define MARGIN         5
#define BUTTONS_ROW(s) ((int)(s)->rows - 5)

typedef struct
{
    const char *label;
    int         column;
} button;

typedef struct
{
    tui_screen          screen;
    const palette      *p;
    scan_job           *job;
    const scan_options *options;
    int                 state[AREAS];  ///< 0 to come, 1 being checked, 2 done, 3 skipped.
    int                 area;          ///< The area being checked.
    unsigned            percent;
    button              buttons[3];
    int                 count, focus;
    bool                paused, exit;
} ui;

// ----- Drawing

static void put_text(ui *u, int row, int column, const char *text, uint8_t attribute)
{ tui_text(&u->screen, row, column, (int)u->screen.columns, text, attribute, false); }

/** A shadow's colours on the cell at @p row, @p column: black on its background. */
static uint8_t shadow_on(const ui *u, int row, int column)
{
    const tui_screen *s = &u->screen;

    if(row < 0 || column < 0 || row >= (int)s->rows || column >= (int)s->columns) return u->p->shadow;

    uint8_t under = (uint8_t)(s->cells[(size_t)row * s->columns + (size_t)column] >> 8);

    // A shadow cast before is itself black on that background.
    return (uint8_t)(under & 0xF0);
}

static void draw_buttons(ui *u, int row)
{
    tui_screen *s = &u->screen;

    for(int i = 0; i < u->count; i++)
    {
        const button *b       = &u->buttons[i];
        bool          focused = i == u->focus;
        int           width   = tui_label_width(b->label) + 4;
        uint8_t       face    = focused ? u->p->button_focused : u->p->button;

        // The focused button points at itself with triangles; the others have angle brackets.
        tui_put(s, row, b->column, focused ? 0x11 : '<', face);
        tui_put(s, row, b->column + 1, ' ', face);
        tui_label(s, row, b->column + 2, b->label, face, focused ? face : u->p->button_hotkey);
        tui_put(s, row, b->column + width - 2, ' ', face);
        tui_put(s, row, b->column + width - 1, focused ? 0x10 : '>', face);

        // The button's shadow: black half blocks to its right and below, on what is there.
        tui_put(s, row, b->column + width, tui_line(s, 0xDC), shadow_on(u, row, b->column + width));

        for(int c = 1; c <= width; c++)
            tui_put(s, row + 1, b->column + c, tui_line(s, 0xDF), shadow_on(u, row + 1, b->column + c));
    }
}

static void draw_progress(ui *u)
{
    tui_screen *s   = &u->screen;
    int         row = (int)s->rows - 2, start = 20, width = (int)s->columns - MARGIN - start;
    char        text[32];

    tui_fill(s, (tui_rect){row - 1, 0, 2, (int)s->columns}, ' ', u->p->background);

    for(int c = MARGIN; c < (int)s->columns - MARGIN; c++) tui_put(s, row - 1, c, tui_line(s, 0xC4), u->p->text);

    snprintf(text, sizeof(text), "%3u%% complete", u->percent);
    put_text(u, row, MARGIN, text, u->p->percent);

    // Full blocks for what is done, and a light shade for the rest, yellow on blue.
    int done = (int)(u->percent * (unsigned)width / 100);

    for(int c = 0; c < width; c++)
        tui_put(s, row, start + c, tui_line(s, c < done ? 0xDB : 0xB0), c < done ? u->p->bar_done : u->p->bar_rest);
}

static void draw_main(ui *u)
{
    tui_screen *s = &u->screen;
    char        line[80];

    tui_fill(s, (tui_rect){0, 0, (int)s->rows, (int)s->columns}, ' ', u->p->background);
    put_text(u, 2, MARGIN, "DOS64 ScanDisk", u->p->title);

    for(int c = MARGIN; c < (int)s->columns - MARGIN; c++) tui_put(s, 3, c, tui_line(s, 0xC4), u->p->text);

    snprintf(line, sizeof(line), "ScanDisk is now checking the following areas of drive %c:", u->job->letter);
    put_text(u, 5, MARGIN, line, u->p->text);

    // The areas in grey, each after its mark: done, being checked, or nothing yet.
    for(int i = 0; i < AREAS; i++)
    {
        static const uint8_t marks[] = {' ', 0xAF, 0xFB, ' '};

        tui_put(s, 7 + i, MARGIN + 2, tui_line(s, marks[u->state[i]]), u->p->mark);
        put_text(u, 7 + i, MARGIN + 8, i < FS_AREA_COUNT ? area_names[i] : "Surface scan",
                 u->state[i] == 3 ? (uint8_t)((u->p->background & 0xF0) | 0x08) : u->p->item);
    }

    draw_buttons(u, BUTTONS_ROW(s));
    draw_progress(u);
}

// ----- Events while checking

static const char *const area_help[AREAS] = {
    "ScanDisk checks that the boot sector describes the volume:\nits size, its layout, the media descriptor, and "
    "on FAT32\nthe backup boot sector and FSInfo.",
    "ScanDisk checks that the copies of the file allocation\ntable agree, and that their entries point inside the "
    "volume.",
    "ScanDisk checks every directory entry: names, long names,\n\".\" and \"..\", dates, attributes, and exFAT's "
    "entry sets.",
    "ScanDisk follows the clusters of every file and directory:\ncross-linked files, invalid clusters, and sizes "
    "that do\nnot match what files hold.",
    "ScanDisk looks for lost clusters, in use but in no file,\nand compares exFAT's allocation bitmap with what is "
    "in use.",
    "ScanDisk reads every cluster of the volume, to find the\nones that cannot be read."};

static void more_info(ui *u)
{
    tui_message(&u->screen, "More Info", area_help[u->area], "OK", false);
    draw_main(u);
}

/** The button at @p column of the buttons' row, or -1. */
static int button_at(const ui *u, int column)
{
    for(int i = 0; i < u->count; i++)
        if(column >= u->buttons[i].column && column < u->buttons[i].column + tui_label_width(u->buttons[i].label) + 4)
            return i;

    return -1;
}

/** What a key does to the buttons: the button it presses, or -1. */
static int key_button(ui *u, const tui_event *e)
{
    switch(e->key)
    {
        case '\t':
        case TUI_KEY_RIGHT:
            u->focus = (u->focus + 1) % u->count;
            return -1;
        case TUI_KEY_BACKTAB:
        case TUI_KEY_LEFT:
            u->focus = (u->focus + u->count - 1) % u->count;
            return -1;
        case '\r':
        case ' ':
            return u->focus;
        case 27:
            u->exit = true;
            return -1;
        default:
            // A button's letter.
            for(int i = 0; i < u->count && e->key < 0x100; i++)
                if(tui_label_hotkey(u->buttons[i].label) ==
                   (char)(e->key >= 'a' && e->key <= 'z' ? e->key - 32 : e->key))
                    return i;

            return -1;
    }
}

/**
 * Acts on @p e: moves between the buttons, pauses, shows help, or asks to stop. The buttons are on row @p row; a press
 * of the mouse on one gives it the focus, and letting go on it presses it.
 */
static void act(ui *u, const tui_event *e, int row)
{
    int pressed = -1;

    if(e->kind == TUI_EVENT_KEY)
        pressed = key_button(u, e);
    else if(e->kind == TUI_EVENT_MOUSE && e->row == row && button_at(u, e->column) >= 0)
    {
        int at = button_at(u, e->column);

        if(e->pressed & TUI_MOUSE_LEFT) u->focus = at;
        if((e->released & TUI_MOUSE_LEFT) && at == u->focus) pressed = at;
    }

    if(pressed < 0) return;

    const char *label = u->buttons[pressed].label;

    u->focus = pressed;

    if(!strcmp(label, "&Pause") || !strcmp(label, "&Resume"))
    {
        u->paused           = !u->paused;
        u->buttons[0].label = u->paused ? "&Resume" : "&Pause";
    }
    else if(!strcmp(label, "&More Info"))
        more_info(u);
    else
        u->exit = true;
}

/** Looks at the keyboard, and waits there while paused. False once the user chose Exit. */
static bool poll(ui *u, int row)
{
    tui_event e;

    while(!u->exit && tui_event_next(&u->screen, &e, u->paused))
    {
        act(u, &e, row);
        draw_buttons(u, row);
        tui_flush(&u->screen);
    }

    return !u->exit;
}

/** The share of the check each area takes, in percent: the directories are most of it. */
static const unsigned area_weight[FS_AREA_COUNT] = {2, 8, 70, 5, 15};

/** fs_check's problems, kept with the job. */
static void on_problem(void *context, fs_check_area area, const char *path, const char *text)
{ job_problem(((ui *)context)->job, area, path, text); }

/** Breaks the lines of @p text longer than @p width at a blank or a backslash, into @p out. */
static void wrap(const char *text, char *out, size_t size, int width)
{
    size_t n = 0;

    while(*text && n + 2 < size)
    {
        size_t length = strcspn(text, "\n");

        while((int)length > width)
        {
            int cut = width;

            while(cut > width / 2 && text[cut - 1] != ' ' && text[cut - 1] != '\\') cut--;

            if(cut <= width / 2) cut = width;

            for(int i = 0; i < cut && n + 2 < size; i++) out[n++] = text[i];

            out[n++] = '\n';
            text += cut;
            length -= (size_t)cut;

            while(*text == ' ')
            {
                text++;
                length--;
            }
        }

        for(size_t i = 0; i < length && n + 2 < size; i++) out[n++] = text[i];

        text += length;

        if(*text == '\n') out[n++] = *text++;
    }

    out[n] = '\0';
}

/** Before the first repair: whether to keep undo information, and on which drive. */
static void ask_undo(ui *u)
{
    scan_job *job = u->job;
    char      letters[3], buttons[64] = "", text[300];
    int       count = undo_drives(job, letters, 3);

    job->undo_asked = true;

    if(!count)
    {
        snprintf(text, sizeof(text),
                 "ScanDisk cannot keep undo information for drive %c:,\n"
                 "there is no other drive it can write it to.",
                 job->letter);
        tui_message(&u->screen, "ScanDisk Undo", text, "OK", false);
        return;
    }

    for(int i = 0; i < count; i++)
    {
        size_t n = strlen(buttons);

        snprintf(buttons + n, sizeof(buttons) - n, "Drive &%c:|", letters[i]);
    }

    strcat(buttons, "&Skip Undo");
    snprintf(text, sizeof(text),
             "Do you want to save undo information, so that you can\n"
             "undo the repairs ScanDisk makes to drive %c:?\n\n"
             "It goes in %s, in the root of the drive you choose.\n"
             "SCANDISK /UNDO writes back what the repairs changed.",
             job->letter, UNDO_NAME);

    int choice = tui_message(&u->screen, "ScanDisk Undo", text, buttons, false);

    if(choice >= 0 && choice < count && !undo_open(job, letters[choice]))
    {
        snprintf(text, sizeof(text),
                 "ScanDisk could not create %c:\\%s.\n"
                 "It will go on without undo information.",
                 letters[choice], UNDO_NAME);
        tui_message(&u->screen, "ScanDisk Undo", text, "OK", true);
    }
}

/** A problem that can be repaired: Fix It, the other fix when there is one, More Info, Don't Fix. */
static fs_fix_choice fix_dialog(ui *u, fs_check_area area, const char *path, const char *problem, const char *fix,
                                const char *other)
{
    char what[400], text[900], wrapped[1000];

    job_describe(u->job, path, problem, what, sizeof(what));

    if(other)
        snprintf(text, sizeof(text), "ScanDisk found a problem on drive %c:\n\n%s.\n\nFix It: %s.\nOther Fix: %s.",
                 u->job->letter, what, fix, other);
    else
        snprintf(text, sizeof(text), "ScanDisk found a problem on drive %c:\n\n%s.\n\nFix It: %s.", u->job->letter,
                 what, fix);

    wrap(text, wrapped, sizeof(wrapped), 64);

    for(;;)
    {
        int choice =
            tui_message(&u->screen, "Problem Found", wrapped,
                        other ? "&Fix It|&Other Fix|&More Info|&Don't Fix" : "&Fix It|&More Info|&Don't Fix", false);

        if(choice == 0) return FS_FIX_REPAIR;

        if(other && choice == 1) return FS_FIX_OTHER;

        if(choice != (other ? 2 : 1)) return FS_FIX_SKIP;

        tui_message(&u->screen, "More Info", area_help[area], "OK", false);
    }
}

static fs_fix_choice on_fix(void *context, fs_check_area area, const char *path, const char *problem, const char *fix,
                            const char *other)
{
    ui       *u      = context;
    scan_job *job    = u->job;
    int       answer = custom_answer(job, area, problem, fix, other);

    if(answer < 0)
        answer = u->options->autofix ? job_autofix(job, area, other) : fix_dialog(u, area, path, problem, fix, other);

    fs_fix_choice choice = (fs_fix_choice)answer;

    // /AUTOFIX keeps no undo information, as MS-DOS ScanDisk's did not, nor /CUSTOM unless Undo=Prompt.
    if(choice != FS_FIX_SKIP && !job->undo_asked && undo_wanted(job)) ask_undo(u);

    job_fixed(job, choice);
    return choice;
}

static bool on_progress(void *context, fs_check_area area, uint64_t done, uint64_t total)
{
    ui *u = context;

    if((int)area != u->area)
    {
        for(int i = 0; i < (int)area; i++) u->state[i] = 2;

        u->area        = (int)area;
        u->state[area] = 1;
        draw_main(u);
    }

    unsigned base = 0;

    for(int i = 0; i < (int)area; i++) base += area_weight[i];

    u->percent = base + (unsigned)(total ? area_weight[area] * (done > total ? total : done) / total : 0);
    draw_progress(u);

    return poll(u, BUTTONS_ROW(&u->screen));
}

// ----- The surface scan

typedef struct
{
    uint32_t first, count;  ///< The clusters of the block.
    uint32_t used, bad;
    bool     read;
} block;

static void map_cell(ui *u, int row, int column, const block *b)
{
    const palette *p = u->p;
    uint8_t        character, attribute;

    if(b->bad)
    {
        character = 'B';
        attribute = p->bad;
    }
    else if(!b->used)
    {
        character = tui_line(&u->screen, 0xB1);
        attribute = b->read ? p->read_unused : p->unused;
    }
    else if(b->used == b->count)
    {
        character = 0x07;
        attribute = b->read ? p->read_used : p->used;
    }
    else
    {
        character = tui_line(&u->screen, 0xB1);
        attribute = b->read ? p->read_partly : p->partly;
    }

    tui_put(&u->screen, row, column, character, attribute);
}

static void surface_panel(ui *u, tui_rect box, const surface_state *state, uint32_t per_block)
{
    int     column = box.column + 45, row = box.row + 2;
    uint8_t text = u->screen.theme->dialog;
    char    line[48], number[24];

    snprintf(line, sizeof(line), "Drive %c:", u->job->letter);
    put_text(u, row, column, line, text);
    snprintf(line, sizeof(line), "%10s clusters", grouped(state->surface.clusters, number, sizeof(number)));
    put_text(u, row + 2, column, line, text);
    snprintf(line, sizeof(line), "%10s examined", grouped(state->examined, number, sizeof(number)));
    put_text(u, row + 3, column, line, text);
    snprintf(line, sizeof(line), "%10s found bad", grouped(state->bad_found, number, sizeof(number)));
    put_text(u, row + 4, column, line, text);

    block legend[] = {
        {0, 1, 0, 0, false},
        {0, 2, 1, 0, false},
        {0, 1, 1, 0, false},
        {0, 1, 0, 1, false}
    };
    static const char *const names[] = {"unused clusters", "some used clusters", "used clusters", "some bad clusters"};

    map_cell(u, row + 6, column, &legend[0]);
    snprintf(line, sizeof(line), " = %s clusters", grouped(per_block, number, sizeof(number)));
    put_text(u, row + 6, column + 1, line, text);

    for(int i = 0; i < 4; i++)
    {
        map_cell(u, row + 8 + i, column, &legend[i]);
        put_text(u, row + 8 + i, column + 2, names[i], text);
    }
}

/** Scans the surface, with its map: 0 done, 3 when the user chose Exit. */
static int surface_scan(ui *u)
{
    surface_state state = {0};

    if(fs_surface_open(&u->job->device, &state.surface) != FS_OK) return 0;

    tui_screen *s        = &u->screen;
    uint32_t    clusters = state.surface.clusters;
    uint32_t    cells    = GRID_ROWS * GRID_COLUMNS;
    uint32_t    per      = (clusters + cells - 1) / cells;
    uint32_t    count    = (clusters + per - 1) / per;
    block      *blocks   = calloc(count, sizeof(block));

    if(!blocks)
    {
        fs_surface_close(&u->job->device, &state.surface);
        return 0;
    }

    for(uint32_t i = 0; i < count; i++)
    {
        blocks[i].first = 2 + i * per;
        blocks[i].count = i + 1 < count ? per : clusters - i * per;

        for(uint32_t c = 0; c < blocks[i].count; c++)
        {
            blocks[i].used += fs_surface_bit(state.surface.used, blocks[i].first + c);
            blocks[i].bad += fs_surface_bit(state.surface.bad, blocks[i].first + c);
        }
    }

    // The window: the map, a line, the panel on the right, the buttons under them.
    tui_rect box    = {3, ((int)s->columns - 66) / 2, 18, 66};
    uint8_t  dialog = s->theme->dialog;

    u->state[SURFACE_AREA] = 1;
    u->area                = SURFACE_AREA;
    u->percent             = 0;
    draw_main(u);
    tui_fill(s, box, ' ', dialog);
    tui_frame(s, box, dialog, false, "Surface Scan", s->theme->dialog_hotkey);
    tui_shadow(s, box);

    int split = box.column + 43, bottom = box.row + box.rows - 3;

    for(int r = box.row + 1; r < bottom; r++) tui_put(s, r, split, tui_line(s, 0xB3), dialog);

    tui_put(s, box.row, split, tui_line(s, 0xC2), dialog);
    tui_put(s, bottom, box.column, tui_line(s, 0xC3), dialog);

    for(int c = box.column + 1; c < box.column + box.columns - 1; c++) tui_put(s, bottom, c, tui_line(s, 0xC4), dialog);

    tui_put(s, bottom, split, tui_line(s, 0xC1), dialog);
    tui_put(s, bottom, box.column + box.columns - 1, tui_line(s, 0xB4), dialog);

    for(uint32_t i = 0; i < count; i++)
        map_cell(u, box.row + 1 + (int)(i / GRID_COLUMNS), box.column + 2 + (int)(i % GRID_COLUMNS), &blocks[i]);

    // More Info and Exit, under the window.
    u->buttons[0] = (button){"&More Info", box.column + 22};
    u->buttons[1] = (button){"E&xit", box.column + 38};
    u->count      = 2;
    u->focus      = 0;

    int result = 0;

    for(uint32_t i = 0; i < count && !result; i++)
    {
        surface_panel(u, box, &state, per);
        draw_buttons(u, bottom + 1);
        u->percent = (unsigned)((uint64_t)i * 100 / count);
        draw_progress(u);

        if(!poll(u, bottom + 1))
        {
            result = 3;
            break;
        }

        blocks[i].bad += surface_read(u->job, &state, blocks[i].first, blocks[i].count);
        blocks[i].read = true;
        map_cell(u, box.row + 1 + (int)(i / GRID_COLUMNS), box.column + 2 + (int)(i % GRID_COLUMNS), &blocks[i]);
    }

    surface_panel(u, box, &state, per);
    u->percent = 100;
    draw_progress(u);
    tui_flush(s);

    u->state[SURFACE_AREA] = 2;
    surface_done(u->job, &state, !result);

    // What files had in the clusters that cannot be read is moved, and they are marked bad.
    if(!result && state.bad_found)
    {
        fs_check_callbacks callbacks = {.problem = on_problem, .fix = on_fix, .context = u};

        job_mark_unreadable(u->job, &callbacks);
    }

    free(blocks);
    fs_surface_close(&u->job->device, &state.surface);
    return result;
}

// ----- The results

static void view_log(ui *u)
{
    unsigned count;
    char   **lines = log_lines(u->job, &count);

    if(!lines) return;

    tui_control controls[3] = {0};

    controls[0]            = (tui_control){.kind = TUI_LIST, .column = 1, .width = 70, .height = 14};
    controls[0].items      = (const char *const *)lines;
    controls[0].count      = count;
    controls[1]            = (tui_control){.kind = TUI_BUTTON, .row = 15, .column = 22, .label = "OK", .id = 1};
    controls[1].is_default = controls[1].is_cancel = true;
    controls[2] = (tui_control){.kind = TUI_BUTTON, .row = 15, .column = 36, .label = "&Save Log", .id = 2};

    tui_dialog dialog = {
        .title = "ScanDisk Log", .row = -1, .column = -1, .rows = 19, .columns = 74, .controls = controls, .count = 3};

    if(tui_dialog_run(&u->screen, &dialog) == 2)
    {
        char path[32], text[96];
        bool saved = log_save(u->job, path, sizeof(path), false);

        snprintf(text, sizeof(text), saved ? "ScanDisk saved the log as %s." : "ScanDisk could not write %s.", path);
        tui_message(&u->screen, "ScanDisk", text, "OK", !saved);
    }

    log_free(lines, count);
}

int screen_scan(scan_job *job, const scan_options *options)
{
    ui u = {.job = job, .options = options, .p = options->mono ? &mono : &colour, .area = -1};

    if(!tui_dos64_open(&u.screen, options->mono ? &tui_theme_mono : &tui_theme_dos)) return 2;

    // ScanDisk's colours want bright backgrounds rather than blinking.
    dos64_video_blink(0);

    u.buttons[0] = (button){"&Pause", MARGIN};
    u.buttons[1] = (button){"&More Info", MARGIN + 12};
    u.buttons[2] = (button){"E&xit", MARGIN + 28};
    u.count      = 3;
    draw_main(&u);

    // Repairs need the volume to themselves; it is checked only when it cannot have it.
    if(!options->check_only && !job_lock(job))
    {
        char text[200];

        snprintf(text, sizeof(text),
                 "Drive %c: is in use, or cannot be written.\n"
                 "ScanDisk will check it, but it cannot fix what it finds.",
                 job->letter);
        tui_message(&u.screen, "ScanDisk", text, "OK", false);
    }

    fs_check_callbacks callbacks = {.problem = on_problem, .progress = on_progress, .fix = on_fix, .context = &u};
    fs_status          status    = job_check(job, &callbacks);
    int                result    = 0;
    const char        *failure   = NULL;

    if(status == FS_END || job->quit)
        result = 3;
    else if(status == FS_NOT_FS)
        failure = "has no FAT or exFAT file system";
    else if(status != FS_OK)
        failure = status == FS_NO_MEMORY ? "has a FAT too large for the memory there is" : "cannot be read";

    if(failure)
    {
        char text[120];

        snprintf(text, sizeof(text), "Drive %c: %s.", job->letter, failure);
        tui_message(&u.screen, "ScanDisk", text, "OK", true);
        result = 2;
    }

    if(!result)
    {
        for(int i = 0; i < FS_AREA_COUNT; i++) u.state[i] = 2;

        u.percent = 100;
        draw_main(&u);

        // The surface scan: with /SURFACE at once; otherwise asked for, unless /CHECKONLY. /CUSTOM's Surface
        // says Never, Always, or to ask.
        char custom = options->custom ? options->ini.surface : 'P';
        bool scan   = options->surface || custom == 'A';

        if(!scan && !options->check_only && custom == 'P')
            scan = tui_message(&u.screen, "ScanDisk",
                               "ScanDisk will now check the disk surface for physical problems.\n"
                               "Do you want to perform a surface scan now?",
                               "&Yes|&No", false) == 0;

        if(scan)
            result = surface_scan(&u);
        else
            u.state[SURFACE_AREA] = 3;
    }

    // The volume is the system's again, and the log can be saved on it.
    job_unlock(job);
    undo_close(job);

    if(!result)
    {
        fs_check_report *r    = &job->report;
        uint64_t         left = r->errors > r->fixed ? r->errors - r->fixed : 0;
        char             text[400];
        size_t           n;

        u.count   = 0;
        u.percent = 100;
        draw_main(&u);

        if(!r->errors)
            n = (size_t)snprintf(text, sizeof(text), "ScanDisk did not find any problems on drive %c:.", job->letter);
        else if(!left)
            n = (size_t)snprintf(text, sizeof(text), "ScanDisk found and fixed %llu problem%s on drive %c:.",
                                 (unsigned long long)r->errors, r->errors == 1 ? "" : "s", job->letter);
        else
            n = (size_t)snprintf(text, sizeof(text),
                                 "ScanDisk found %llu problem%s on drive %c:,\nand fixed %llu of them.\n"
                                 "The log lists them.",
                                 (unsigned long long)r->errors, r->errors == 1 ? "" : "s", job->letter,
                                 (unsigned long long)r->fixed);

        if(job->undo_path[0] && n < sizeof(text))
            snprintf(text + n, sizeof(text) - n,
                     job->undo_failed ? "\n\nThe undo information in %s is not complete."
                                      : "\n\nSCANDISK /UNDO undoes the repairs, with %s.",
                     job->undo_path);

        // /CUSTOM's DriveSummary: always, never, or when there were problems.
        char each = options->custom ? options->ini.drive_summary : 'O';

        if(each == 'O' || (each == 'A' && r->errors))
            while(tui_message(&u.screen, "ScanDisk", text, "&View Log|E&xit", left != 0) == 0) view_log(&u);

        result = left ? 1 : 0;
    }

    dos64_video_blink(1);
    tui_dos64_close(&u.screen);
    return result;
}

void screen_use_mouse(bool enabled) { tui_dos64_use_mouse(enabled); }

bool screen_ask(const char *title, const char *text, const char *buttons, bool mono)
{
    tui_screen screen;

    if(!tui_dos64_open(&screen, mono ? &tui_theme_mono : &tui_theme_dos)) return false;

    tui_fill(&screen, (tui_rect){0, 0, (int)screen.rows, (int)screen.columns}, ' ', mono ? 0x07 : 0x1F);

    char wrapped[1000];

    wrap(text, wrapped, sizeof(wrapped), 64);

    bool first = tui_message(&screen, title, wrapped, buttons, false) == 0;

    tui_dos64_close(&screen);
    return first;
}