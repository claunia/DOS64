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
 * @file ui.c
 * @brief DEFRAG's screen: the drive's map of blocks, the status and the legend, the menus, and Speed Disk's tools,
 * the statistics, the fragmentation report and the walk through the map.
 *
 * The map is redrawn from the model a few times a second while DEFRAG works, and the blocks being read or written
 * show 'r' and 'W' as the sectors pass through the drive, which defrag.c tells.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <shell/encoding.h>
#include <shell/listing.h>
#include <tui/dos64.h>

#include "defrag.h"

// Exit codes, as MS-DOS DEFRAG's.
#define EXIT_DONE     0
#define EXIT_INTERNAL 1
#define EXIT_FULL     2
#define EXIT_STOPPED  3
#define EXIT_GENERAL  4
#define EXIT_READ     5
#define EXIT_WRITE    6
#define EXIT_MEMORY   8

#define REDRAW_MS 250  ///< How often the map is redrawn from the model while DEFRAG works.
#define FLUSH_MS  30   ///< How often the screen shows the reads and writes.

enum
{
    COMMAND_BEGIN = 1,
    COMMAND_DRIVE,
    COMMAND_LEGEND,
    COMMAND_ABOUT,
    COMMAND_EXIT,
    COMMAND_STATISTICS,
    COMMAND_REPORT,
    COMMAND_WALK,
    COMMAND_METHOD,
    COMMAND_SORT,
    COMMAND_FIRST,
    COMMAND_UNMOVABLE,
    COMMAND_OTHER,
};

static const tui_menu_item optimize_items[] = {
    {"&Begin Optimization", "Alt+B",  COMMAND_BEGIN,                  0},
    {          "&Drive...",    NULL,  COMMAND_DRIVE,                  0},
    {                   "",    NULL,              0, TUI_ITEM_SEPARATOR},
    {     "Map &Legend...",    NULL, COMMAND_LEGEND,                  0},
    {   "&About DEFRAG...",    NULL,  COMMAND_ABOUT,                  0},
    {                   "",    NULL,              0, TUI_ITEM_SEPARATOR},
    {              "E&xit", "Alt+X",   COMMAND_EXIT,                  0},
};

static const tui_menu_item information_items[] = {
    {     "Disk &Statistics...", NULL, COMMAND_STATISTICS, 0},
    {"&Fragmentation Report...", NULL,     COMMAND_REPORT, 0},
    {               "&Walk Map", NULL,       COMMAND_WALK, 0},
};

static const tui_menu_item options_items[] = {
    { "Optimization &Method...", NULL,    COMMAND_METHOD, 0},
    {           "File &Sort...", NULL,      COMMAND_SORT, 0},
    {"Files to Place &First...", NULL,     COMMAND_FIRST, 0},
    {     "&Unmovable Files...", NULL, COMMAND_UNMOVABLE, 0},
    {       "&Other Options...", NULL,     COMMAND_OTHER, 0},
};

static tui_menu menus[] = {
    {   "&Optimize",    optimize_items,       sizeof(optimize_items) / sizeof(optimize_items[0])},
    {"&Information", information_items, sizeof(information_items) / sizeof(information_items[0])},
    {    "O&ptions",     options_items,         sizeof(options_items) / sizeof(options_items[0])},
};

static tui_menu_bar bar = {menus, 3, 0};

static const char *const method_names[] = {
    "Full Optimization",     "Full, Directories First", "Full, File Reorder",
    "Unfragment Files Only", "Unfragment Free Space",   "Directories Only",
};

/** The look of the map's cells. */
typedef struct
{
    uint8_t free, used, unmovable, bad, reading, writing, cursor;
} map_colours;

// As MS-DOS 6.22's Defrag: a used block is code page 437's inverse bullet, white with a hole of the screen's blue, an
// unused one a white checkerboard on the blue, and the letters white.
static const map_colours colour = {0x9F, 0x9F, 0x9F, 0x9F, 0x9F, 0x9F, 0x70};
static const map_colours mono   = {0x07, 0x0F, 0x0F, 0x70, 0x70, 0x70, 0x70};

typedef struct
{
    tui_screen         screen;
    defrag_settings   *s;
    defrag_job         job;
    const map_colours *colours;
    uint8_t           *movable;
    uint32_t           per_block, blocks, map_rows, map_columns;
    const char        *activity;
    uint64_t           done, total;
    uint32_t           cluster;  ///< The last one read or written.
    uint32_t           object;   ///< The object being placed, or UINT32_MAX.
    int64_t            started, finished, last_map, last_flush;
    bool               running;
    int64_t            walk;          ///< The walk's block, or -1.
    char               outcome[240];  ///< What the last run came to, which DEFRAG prints when it ran at once.
} ui;

/**
 * The name of the volume's file or directory @p path ("\DIR\NAME"), or its whole path with @p whole, as DIR lists it
 * (each name the code page does not spell by its 8.3 alias), in the code page's bytes that the screen's cells take.
 */
static const char *shown_name(const ui *u, const char *path, bool whole, char *out, size_t size)
{
    char full[300], listed[1040];

    snprintf(full, sizeof(full), "%c:%s", u->job.letter, path);
    shell_list_path(full, listed, sizeof(listed));

    const char *name = listed + 2, *slash = strrchr(name, '\\');

    if(!whole && slash) name = slash + 1;

    // An 8.3 name read from the disk in the code page's bytes is shown as it is.
    if(shell_is_utf8(name, strlen(name)))
        shell_screen_text(name, shell_listing_codepage(), out, size);
    else
        snprintf(out, size, "%s", name);

    return out;
}

static int64_t now_ms(void) { return dos64_ticks(); }

/**
 * DEFRAG's colours, as MS-DOS 6.22's Defrag has them: bright blue with bright backgrounds, white boxes with yellow
 * titles, bright cyan dialogs, and the status line red on white.
 */
static const tui_theme *defrag_theme(void)
{
    static tui_theme t;

    t                      = tui_theme_dos;
    t.desktop              = 0x9F;
    t.menu_bar             = 0xF0;
    t.menu_hotkey          = 0xF4;
    t.menu_disabled        = 0xF8;
    t.menu_selected        = 0x0F;
    t.menu_selected_hotkey = 0x0F;
    t.dialog               = 0xB0;
    t.dialog_hotkey        = 0xB4;
    t.dialog_title         = 0xB1;
    t.button               = 0x70;
    t.button_hotkey        = 0x74;
    t.button_focused       = 0x71;
    t.list                 = 0xB0;
    t.list_selected        = 0x0F;
    t.progress             = 0x9F;
    t.progress_done        = 0x9F;
    t.status               = 0xF4;
    t.status_hotkey        = 0xF0;
    t.heading              = 0x9E;
    return &t;
}

/** Closes the screen, blinking text back on as DOS64 has it. */
static void close_screen(tui_screen *screen, bool mono)
{
    if(!mono) dos64_video_blink(1);

    tui_dos64_close(screen);
}

/**
 * The status line from its first column, a word after '&' in the keys' colour, and after a line at its right,
 * DEFRAG's name, as MS-DOS's Defrag shows its own.
 */
static void status_line(tui_screen *screen, const char *text)
{
    int  row = (int)screen->rows - 1, column = (int)screen->columns - 19, at = 0;
    bool key = false;

    tui_fill(screen, (tui_rect){row, 0, 1, (int)screen->columns}, ' ', screen->theme->status);

    for(const char *p = text; *p && at < column; p++)
    {
        if(*p == '&')
        {
            key = true;
            continue;
        }

        if(*p == ' ') key = false;

        tui_put(screen, row, at++, (uint8_t)*p, key ? screen->theme->status_hotkey : screen->theme->status);
    }

    tui_put(screen, (int)screen->rows - 1, column, tui_line(screen, 0xB3), (uint8_t)(screen->theme->status & 0xF0));
    tui_text(screen, (int)screen->rows - 1, column + 2, 17, "DOS64 Defrag", screen->theme->status, true);
}

// ----- The map

static void layout(ui *u)
{
    u->map_columns = u->screen.columns - 4;
    u->map_rows    = u->screen.rows - 9;
    u->per_block   = u->job.open ? map_per_block(&u->job.v, u->map_columns * u->map_rows) : 1;
    u->blocks      = u->job.open ? (uint32_t)((u->job.v.clusters + u->per_block - 1) / u->per_block) : 0;
}

static void block_look(const ui *u, block_kind kind, uint8_t *character, uint8_t *attribute)
{
    switch(kind)
    {
        case BLOCK_USED:
            *character = 0x08;
            *attribute = u->colours->used;
            break;
        case BLOCK_UNMOVABLE:
            *character = 'X';
            *attribute = u->colours->unmovable;
            break;
        case BLOCK_BAD:
            *character = 'B';
            *attribute = u->colours->bad;
            break;
        default:
            *character = 0xB1;
            *attribute = u->colours->free;
            break;
    }
}

static void draw_block(ui *u, uint32_t block, char mark)
{
    if(block >= u->blocks) return;

    uint8_t character, attribute;
    int     row = 2 + (int)(block / u->map_columns), column = 2 + (int)(block % u->map_columns);

    block_look(u, map_block(&u->job.v, u->movable, block, u->per_block), &character, &attribute);

    if(mark)
    {
        character = (uint8_t)mark;
        attribute = mark == 'W' ? u->colours->writing : u->colours->reading;
    }

    if((int64_t)block == u->walk) attribute = u->colours->cursor;

    tui_put(&u->screen, row, column, tui_line(&u->screen, character), attribute);
}

static void draw_map(ui *u)
{
    tui_fill(&u->screen, (tui_rect){1, 0, (int)u->map_rows + 1, (int)u->screen.columns}, ' ', u->screen.theme->desktop);

    if(!u->job.open || !u->movable) return;

    for(uint32_t b = 0; b < u->blocks; b++) draw_block(u, b, 0);

    u->last_map = now_ms();
}

// ----- The status and the legend

static void put_text(ui *u, int row, int column, int width, const char *text)
{ tui_text(&u->screen, row, column, width, text, u->screen.theme->desktop, true); }

/** @p text in the middle of @p width columns from @p column. */
static void put_centred(ui *u, int row, int column, int width, const char *text)
{
    int length = (int)strlen(text), at = length < width ? (width - length) / 2 : 0;

    put_text(u, row, column, width, "");
    put_text(u, row, column + at, width - at, text);
}

static void elapsed(const ui *u, char *out, size_t size)
{
    int64_t ms = ((u->running || !u->finished) ? now_ms() : u->finished) - u->started;
    int64_t s  = u->started ? ms / 1000 : 0;

    snprintf(out, size, "Elapsed Time: %02lld:%02lld:%02lld", (long long)(s / 3600), (long long)(s / 60 % 60),
             (long long)(s % 60));
}

static void draw_status(ui *u)
{
    const tui_theme *t   = u->screen.theme;
    int              top = (int)u->screen.rows - 7, width = (int)u->screen.columns / 2 - 2;
    tui_rect         box = {top, 3, 6, width};
    char             line[96];

    // As MS-DOS's Defrag: a box on the screen's blue, its title yellow, the cluster and how much is done, the bar,
    // the time and what is done.
    tui_fill(&u->screen, box, ' ', t->desktop);
    tui_frame(&u->screen, box, t->desktop, false, "Status", t->heading);

    unsigned percent = u->total ? (unsigned)(u->done * 100 / u->total) : (u->finished ? 100 : 0);

    snprintf(line, sizeof(line), "Cluster %lu", (unsigned long)u->cluster);
    put_text(u, top + 1, 5, width - 10, u->cluster ? line : "");
    snprintf(line, sizeof(line), "%3u%%", percent);
    put_text(u, top + 1, width - 3, 4, line);
    tui_gauge(&u->screen, top + 2, 5, width - 4, u->total ? u->done : (u->finished ? 1 : 0), u->total ? u->total : 1,
              NULL, t->progress, t->progress_done);
    elapsed(u, line, sizeof(line));
    put_centred(u, top + 3, 4, width - 2, line);
    put_centred(u, top + 4, 4, width - 2, u->activity ? u->activity : method_names[u->s->optimize.method]);
}

static void legend_item(ui *u, int row, int column, block_kind kind, char mark, const char *text)
{
    uint8_t character, attribute;

    block_look(u, kind, &character, &attribute);

    if(mark)
    {
        character = (uint8_t)mark;
        attribute = mark == 'W' ? u->colours->writing : u->colours->reading;
    }

    tui_put(&u->screen, row, column, tui_line(&u->screen, character), attribute);
    put_text(u, row, column + 1, 13, text);
}

static void draw_legend(ui *u)
{
    const tui_theme *t   = u->screen.theme;
    int              top = (int)u->screen.rows - 7, half = (int)u->screen.columns / 2 + 2;
    int              width = (int)u->screen.columns - half - 1;
    tui_rect         box   = {top, half, 6, width};
    char             line[96];

    tui_fill(&u->screen, box, ' ', t->desktop);
    tui_frame(&u->screen, box, t->desktop, false, "Legend", t->heading);
    legend_item(u, top + 1, half + 2, BLOCK_USED, 0, " - Used");
    legend_item(u, top + 1, half + 19, BLOCK_FREE, 0, " - Unused");
    legend_item(u, top + 2, half + 2, BLOCK_FREE, 'r', " - Reading");
    legend_item(u, top + 2, half + 19, BLOCK_FREE, 'W', " - Writing");
    legend_item(u, top + 3, half + 2, BLOCK_BAD, 0, " - Bad");
    legend_item(u, top + 3, half + 19, BLOCK_UNMOVABLE, 0, " - Unmovable");

    snprintf(line, sizeof(line), "Drive %c:  1 block = %lu clusters", u->job.open ? u->job.letter : '?',
             (unsigned long)(u->job.open ? u->per_block : 0));
    put_text(u, top + 4, half + 2, width - 3, line);
}

static void draw(ui *u, const char *status)
{
    tui_menu_bar_draw(&u->screen, &bar, -1, false);
    tui_text(&u->screen, 0, (int)u->screen.columns - 11, 7, "F1=Help", u->screen.theme->menu_bar, false);
    tui_text(&u->screen, 1, 0, (int)u->screen.columns, "", u->screen.theme->desktop, true);
    draw_map(u);
    tui_fill(&u->screen, (tui_rect){(int)u->screen.rows - 7, 0, 6, (int)u->screen.columns}, ' ',
             u->screen.theme->desktop);
    draw_status(u);
    draw_legend(u);
    status_line(&u->screen, status);
}

static void refresh(ui *u, bool force)
{
    int64_t t = now_ms();

    if(force || t - u->last_map >= REDRAW_MS) draw_map(u);

    draw_status(u);

    if(force || t - u->last_flush >= FLUSH_MS)
    {
        tui_flush(&u->screen);
        u->last_flush = t;
    }
}

/** defrag.c's word of each read and write: the block shows it while it lasts. */
static void on_io(void *context, uint64_t sector, uint32_t count, bool write, bool done)
{
    ui     *u = context;
    volume *v = &u->job.v;

    (void)count;

    if(!u->running || sector < v->data_start) return;

    uint32_t cluster = (uint32_t)((sector - v->data_start) / v->cluster_sectors + 2);
    uint32_t block   = map_block_of(v, cluster, u->per_block);

    if(block == UINT32_MAX) return;

    if(!done) u->cluster = cluster;

    draw_block(u, block, done ? 0 : write ? 'W' : 'r');
    refresh(u, false);
}

// ----- Working

static const char *status_text(move_status status)
{
    switch(status)
    {
        case MOVE_READ:
            return "A sector could not be read.";
        case MOVE_WRITE:
            return "A sector could not be written.";
        case MOVE_VERIFY:
            return "What was written read back otherwise: the disk may be failing.";
        case MOVE_NO_MEMORY:
            return "There is not enough memory.";
        default:
            return "Something went wrong.";
    }
}

static int status_code(move_status status)
{
    switch(status)
    {
        case MOVE_READ:
            return EXIT_READ;
        case MOVE_WRITE:
        case MOVE_VERIFY:
            return EXIT_WRITE;
        case MOVE_NO_MEMORY:
            return EXIT_MEMORY;
        default:
            return EXIT_GENERAL;
    }
}

/** Whether to go on: Esc asks whether to stop. */
static bool keep_going(ui *u)
{
    tui_event e;

    while(tui_event_next(&u->screen, &e, false))
        if(e.kind == TUI_EVENT_KEY && e.key == 27)
        {
            char text[160];

            snprintf(text, sizeof(text),
                     "Stop optimizing drive %c:?\n\nWhat is done stays done, and the drive is whole.", u->job.letter);

            if(tui_message(&u->screen, "Stop", text, "&Stop|&Continue", false) == 0) return false;

            refresh(u, true);
        }

    return true;
}

static bool on_progress(void *context, const volume *v, uint32_t object, uint64_t done, uint64_t total)
{
    ui *u = context;

    (void)v;
    u->object = object;
    u->done   = done;
    u->total  = total;
    refresh(u, false);
    return keep_going(u);
}

static bool on_wipe(void *context, uint64_t done, uint64_t total)
{
    ui *u = context;

    u->done  = done;
    u->total = total;
    refresh(u, false);
    return keep_going(u);
}

/** Points the job's device and volume at the job where it now lies, and its reads and writes at the screen. */
static void attach(ui *u)
{
    u->job.io             = on_io;
    u->job.io_context     = u;
    u->job.device.context = &u->job;
    u->job.v.device       = &u->job.device;
}

static void analyze(ui *u)
{
    free(u->movable);
    u->movable = u->job.open ? map_movable(&u->job.v, &u->s->optimize) : NULL;
    layout(u);
}

/** Sorts, optimizes and clears, as the settings say; the exit code. */
static int run(ui *u)
{
    defrag_settings *s = u->s;
    char             text[240];
    int              code = EXIT_DONE;

    settings_patterns(s);
    draw(u, "Locking the drive...");
    tui_flush(&u->screen);

    if(!job_lock(&u->job))
    {
        snprintf(text, sizeof(text),
                 "Drive %c: cannot be locked for DEFRAG.\n\nClose the files open on it, and leave SUBST, JOIN and\n"
                 "the programs that use it, then try again.",
                 u->job.letter);
        snprintf(u->outcome, sizeof(u->outcome), "%s", text);

        if(!s->at_once) tui_message(&u->screen, "DEFRAG", text, "OK", true);

        if(!u->job.open)
        {
            const char *why;

            job_open(&u->job, u->job.drive, &why);
            attach(u);
        }

        analyze(u);
        return EXIT_GENERAL;
    }

    analyze(u);
    u->running  = true;
    u->started  = now_ms();
    u->finished = 0;
    u->cluster  = 0;
    u->object   = UINT32_MAX;
    draw(u, "Esc=Stop");

    bool        stopped = false, full = false;
    move_status error = MOVE_OK;

    // The directories sorted first: then they move with the rest.
    if(s->sort.key != SORT_NONE)
    {
        u->activity = "Sorting directories";
        u->done     = 0;
        u->total    = 0;

        for(uint32_t i = 0; i < u->job.v.object_count; i++)
            u->total += u->job.v.objects[i].kind == OBJECT_DIRECTORY || u->job.v.objects[i].kind == OBJECT_ROOT;

        for(uint32_t i = 0; i < u->job.v.object_count && error == MOVE_OK && !stopped; i++)
        {
            object_kind kind = u->job.v.objects[i].kind;

            if(kind != OBJECT_DIRECTORY && kind != OBJECT_ROOT) continue;

            u->object = i;

            if(sort_directory(&u->job.v, i, &s->sort, &error) == SORT_FAILED) break;

            u->done++;
            refresh(u, false);
            stopped = !keep_going(u);
        }
    }

    if(error == MOVE_OK && !stopped)
    {
        optimize_result result;

        s->optimize.progress = on_progress;
        s->optimize.context  = u;
        u->activity          = method_names[s->optimize.method];
        u->done = u->total = 0;

        if(!optimize(&u->job.v, &s->optimize, &result))
        {
            stopped = result.stopped;
            full    = result.full;
            error   = result.error;
        }
    }

    if(error == MOVE_OK && !stopped && !full && s->wipe)
    {
        u->activity = "Clearing unused space";
        u->object   = UINT32_MAX;
        u->done = u->total = 0;

        if(!wipe_free(&u->job.v, on_wipe, u))
        {
            stopped = !keep_going(u);
            error   = stopped ? MOVE_OK : MOVE_WRITE;
            stopped = true;
        }
    }

    u->running  = false;
    u->finished = now_ms();
    u->activity = NULL;
    job_unlock(&u->job);
    analyze(u);
    draw(u, "");
    tui_flush(&u->screen);

    if(error != MOVE_OK)
    {
        snprintf(text, sizeof(text),
                 "DEFRAG stopped before it finished drive %c:\n\n%s\nThe drive is whole: what was done stays done.",
                 u->job.letter, status_text(error));
        code = status_code(error);
    }
    else if(full)
    {
        snprintf(text, sizeof(text),
                 "Drive %c: has too little free space for DEFRAG to\nfinish: what was done stays done.\n\n"
                 "Delete files you do not need, and try again.",
                 u->job.letter);
        code = EXIT_FULL;
    }
    else if(stopped)
    {
        snprintf(text, sizeof(text), "DEFRAG was stopped before it finished drive %c:\nWhat was done stays done.",
                 u->job.letter);
        code = EXIT_STOPPED;
    }

    if(code == EXIT_DONE) snprintf(text, sizeof(text), "Drive %c: is optimized.", u->job.letter);

    snprintf(u->outcome, sizeof(u->outcome), "%s", text);

    if(code != EXIT_DONE && !s->at_once) tui_message(&u->screen, "DEFRAG", text, "OK", error != MOVE_OK);

    return code;
}

// ----- Choosing

static bool choose_drive(ui *u)
{
    static char              labels[26][40];
    const char              *items[26];
    int                      numbers[26];
    unsigned                 count   = 0;
    static const char *const kinds[] = {"", "Floppy disk", "Fixed disk", "CD-ROM", "RAM disk", "Network"};

    for(int drive = 1; drive <= 26; drive++)
    {
        dos64_disk_info info;

        if(dos64_ioctl(drive, DOS64_IOCTL_DISK_INFO, (uint64_t)&info) < 0 || info.kind == DOS64_DRIVE_CDROM ||
           info.kind == DOS64_DRIVE_NETWORK || !info.media_present)
            continue;

        snprintf(labels[count], sizeof(labels[count]), "%c:  %s", 'A' + drive - 1,
                 info.kind < sizeof(kinds) / sizeof(kinds[0]) ? kinds[info.kind] : "");
        items[count]     = labels[count];
        numbers[count++] = drive;
    }

    if(!count)
    {
        tui_message(&u->screen, "DEFRAG", "There is no drive DEFRAG can optimize.", "OK", true);
        return false;
    }

    tui_control controls[] = {
        {.kind = TUI_LABEL, .row = 1, .column = 2, .label = "Choose the drive to optimize:"},
        {.kind = TUI_LIST, .row = 2, .column = 2, .width = 30, .height = 8, .items = items, .count = count},
        {.kind = TUI_BUTTON, .row = 11, .column = 3, .width = 10, .label = "OK", .id = 1, .is_default = true},
        {.kind = TUI_BUTTON, .row = 11, .column = 19, .width = 10, .label = "Cancel", .id = 2, .is_cancel = true},
    };
    tui_dialog dialog = {"Select Drive", -1, -1, 14, 36, controls, 4, 1, false};

    for(int i = 0; i < (int)count; i++)
        if(u->job.open && numbers[i] == u->job.drive) controls[1].selected = i;

    while(tui_dialog_run(&u->screen, &dialog) == 1)
    {
        defrag_job  job;
        const char *why;

        if(job_open(&job, numbers[controls[1].selected], &why))
        {
            job_close(&u->job);
            u->job = job;
            attach(u);
            analyze(u);
            return true;
        }

        tui_message(&u->screen, "DEFRAG", why, "OK", true);
    }

    return false;
}

static void choose_method(ui *u)
{
    tui_control controls[10];
    unsigned    n = 0;

    for(int i = 0; i < 6; i++)
        controls[n++] = (tui_control){.kind    = TUI_RADIO,
                                      .row     = 1 + i,
                                      .column  = 2,
                                      .label   = method_names[i],
                                      .group   = 1,
                                      .checked = (int)u->s->optimize.method == i};

    controls[n++] = (tui_control){
        .kind = TUI_BUTTON, .row = 8, .column = 6, .width = 10, .label = "OK", .id = 1, .is_default = true};
    controls[n++] = (tui_control){
        .kind = TUI_BUTTON, .row = 8, .column = 22, .width = 10, .label = "Cancel", .id = 2, .is_cancel = true};

    tui_dialog dialog = {"Optimization Method", -1, -1, 11, 40, controls, n, 0, false};

    for(int i = 0; i < 6; i++)
        if(controls[i].checked) dialog.focus = i;

    if(tui_dialog_run(&u->screen, &dialog) != 1) return;

    for(int i = 0; i < 6; i++)
        if(controls[i].checked) u->s->optimize.method = (optimize_method)i;
}

static void choose_sort(ui *u)
{
    static const char *const keys[] = {"&Unsorted", "&Name", "&Extension", "&Date and time", "&Size"};
    tui_control              controls[10];
    unsigned                 n = 0;

    for(int i = 0; i < 5; i++)
        controls[n++] = (tui_control){.kind    = TUI_RADIO,
                                      .row     = 2 + i,
                                      .column  = 2,
                                      .label   = keys[i],
                                      .group   = 1,
                                      .checked = (int)u->s->sort.key == i};

    controls[n++] = (tui_control){.kind    = TUI_RADIO,
                                  .row     = 2,
                                  .column  = 24,
                                  .label   = "&Ascending",
                                  .group   = 2,
                                  .checked = !u->s->sort.descending};
    controls[n++] = (tui_control){.kind    = TUI_RADIO,
                                  .row     = 3,
                                  .column  = 24,
                                  .label   = "Desc&ending",
                                  .group   = 2,
                                  .checked = u->s->sort.descending};
    controls[n++] = (tui_control){.kind = TUI_LABEL, .row = 1, .column = 2, .label = "Sort by:"};
    controls[n++] = (tui_control){
        .kind = TUI_BUTTON, .row = 8, .column = 7, .width = 10, .label = "OK", .id = 1, .is_default = true};
    controls[n++] = (tui_control){
        .kind = TUI_BUTTON, .row = 8, .column = 23, .width = 10, .label = "Cancel", .id = 2, .is_cancel = true};

    tui_dialog dialog = {"File Sort", -1, -1, 11, 42, controls, n, (int)u->s->sort.key, false};

    if(tui_dialog_run(&u->screen, &dialog) != 1) return;

    for(int i = 0; i < 5; i++)
        if(controls[i].checked) u->s->sort.key = (sort_key)i;

    u->s->sort.descending = controls[6].checked;
}

static void choose_patterns(ui *u, bool first)
{
    char        text[PATTERNS_TEXT];
    const char *what =
        first ? "Files placed before the others, such as *.EXE *.COM:" : "Files never moved, such as *.SWP IMAGE.DAT:";

    snprintf(text, sizeof(text), "%s", first ? u->s->first_text : u->s->unmovable_text);

    tui_control controls[] = {
        {.kind = TUI_LABEL, .row = 1, .column = 2, .label = what},
        {.kind = TUI_FIELD, .row = 2, .column = 2, .width = 54, .text = text, .size = sizeof(text)},
        {.kind = TUI_BUTTON, .row = 4, .column = 15, .width = 10, .label = "OK", .id = 1, .is_default = true},
        {.kind = TUI_BUTTON, .row = 4, .column = 33, .width = 10, .label = "Cancel", .id = 2, .is_cancel = true},
    };
    tui_dialog dialog = {first ? "Files to Place First" : "Unmovable Files", -1, -1, 7, 60, controls, 4, 1, false};

    if(tui_dialog_run(&u->screen, &dialog) != 1) return;

    snprintf(first ? u->s->first_text : u->s->unmovable_text, PATTERNS_TEXT, "%s", text);
    settings_patterns(u->s);
    analyze(u);
}

static void choose_other(ui *u)
{
    tui_control controls[] = {
        {.kind    = TUI_CHECK,
         .row     = 1,
         .column  = 2,
         .label   = "&Read after write, to check it",
         .checked = u->s->optimize.verify},
        {.kind = TUI_CHECK, .row = 2, .column = 2, .label = "&Clear unused space when done", .checked = u->s->wipe},
        {.kind    = TUI_CHECK,
         .row     = 3,
         .column  = 2,
         .label   = "Move &hidden and system files",
         .checked = u->s->optimize.move_hidden},
        {.kind = TUI_BUTTON, .row = 5, .column = 7, .width = 10, .label = "OK", .id = 1, .is_default = true},
        {.kind = TUI_BUTTON, .row = 5, .column = 23, .width = 10, .label = "Cancel", .id = 2, .is_cancel = true},
    };
    tui_dialog dialog = {"Other Options", -1, -1, 8, 42, controls, 5, 0, false};

    if(tui_dialog_run(&u->screen, &dialog) != 1) return;

    u->s->optimize.verify      = controls[0].checked;
    u->s->wipe                 = controls[1].checked;
    u->s->optimize.move_hidden = controls[2].checked;
    settings_patterns(u->s);
    analyze(u);
}

// ----- Information

/** A box of @p text, lines separated by '\n', aligned to the left as tables want, with OK. */
static void text_box(ui *u, const char *title, const char *text)
{
    enum
    {
        LINES = 20
    };

    static char lines[LINES][80];
    tui_control controls[LINES + 1];
    unsigned    n = 0, width = (unsigned)strlen(title) + 8;

    for(const char *p = text; *p && n < LINES; n++)
    {
        size_t length = strcspn(p, "\n");

        snprintf(lines[n], sizeof(lines[n]), "%.*s", (int)length, p);

        if(length + 6 > width) width = (unsigned)length + 6;

        controls[n] = (tui_control){.kind = TUI_LABEL, .row = 1 + (int)n, .column = 2, .label = lines[n]};
        p += length + (p[length] == '\n');
    }

    if(width > u->screen.columns - 4) width = u->screen.columns - 4;

    controls[n] = (tui_control){.kind       = TUI_BUTTON,
                                .row        = 2 + (int)n,
                                .column     = (int)width / 2 - 6,
                                .width      = 8,
                                .label      = "OK",
                                .id         = 1,
                                .is_default = true,
                                .is_cancel  = true};

    tui_dialog dialog = {title, -1, -1, (int)n + 6, (int)width, controls, n + 1, (int)n, false};

    tui_dialog_run(&u->screen, &dialog);
}

static void statistics(ui *u)
{
    volume_stats st;
    char         text[700];
    volume      *v = &u->job.v;
    unsigned     unfragmented;

    if(!u->job.open) return;

    volume_stats_of(v, &st);
    map_recommend(v, u->movable, &unfragmented);

    uint64_t bytes = (uint64_t)v->clusters * v->cluster_bytes;

    snprintf(text, sizeof(text),
             "Drive %c:, %s\n\n"
             "Size              %10llu KB\n"
             "Used              %10llu KB  (%lu clusters)\n"
             "Free              %10llu KB  (%lu clusters)\n"
             "Cluster size      %10lu bytes\n\n"
             "Files             %10lu\n"
             "Directories       %10lu\n"
             "In pieces         %10lu  (%llu pieces)\n"
             "Not fragmented    %9u%%\n\n"
             "Runs of free space %9lu\n"
             "Largest run       %10llu KB",
             u->job.letter,
             v->type == VOLUME_EXFAT ? "exFAT"
             : v->type == 32         ? "FAT32"
             : v->type == 16         ? "FAT16"
                                     : "FAT12",
             (unsigned long long)(bytes / 1024), (unsigned long long)((uint64_t)st.used * v->cluster_bytes / 1024),
             (unsigned long)st.used, (unsigned long long)((uint64_t)st.free * v->cluster_bytes / 1024),
             (unsigned long)st.free, (unsigned long)v->cluster_bytes, (unsigned long)st.files,
             (unsigned long)st.directories, (unsigned long)st.fragmented, (unsigned long long)st.fragments,
             unfragmented, (unsigned long)st.free_runs,
             (unsigned long long)((uint64_t)st.largest_free * v->cluster_bytes / 1024));
    text_box(u, "Disk Statistics", text);
}

/** The files and directories with clusters in a block, as the walk lists them. */
static void block_files(ui *u, uint32_t block)
{
    enum
    {
        SHOWN = 64
    };

    static char lines[SHOWN][100];
    const char *items[SHOWN];
    unsigned    count = 0;
    volume     *v     = &u->job.v;
    uint64_t    first = 2 + (uint64_t)block * u->per_block, end = first + u->per_block;

    if(end > (uint64_t)v->clusters + 2) end = (uint64_t)v->clusters + 2;

    for(uint64_t c = first; c < end && count < SHOWN; c++)
    {
        uint32_t owner = v->owner[c];
        bool     seen  = false;

        if(owner == CLUSTER_FREE) continue;

        if(owner == CLUSTER_BAD)
        {
            snprintf(lines[count], sizeof(lines[count]), "Bad cluster %llu", (unsigned long long)c);
            items[count] = lines[count];
            count++;
            continue;
        }

        for(uint64_t d = first; d < c && !seen; d++) seen = v->owner[d] == owner;

        if(seen) continue;

        const object *o = &v->objects[owner - 1];

        char name[300];

        snprintf(lines[count], sizeof(lines[count]), "%s%s  %u%% unfragmented",
                 shown_name(u, o->path, true, name, sizeof(name)), u->movable[owner - 1] ? "" : " (unmovable)",
                 map_unfragmented(o));
        items[count] = lines[count];
        count++;
    }

    if(!count)
    {
        items[0] = "No files: the clusters are free.";
        count    = 1;
    }

    char title[64];

    snprintf(title, sizeof(title), "Clusters %llu to %llu", (unsigned long long)first, (unsigned long long)end - 1);

    tui_control controls[] = {
        {.kind = TUI_LIST, .row = 1, .column = 2, .width = 66, .height = 12, .items = items, .count = count},
        {.kind       = TUI_BUTTON,
         .row        = 14,
         .column     = 30,
         .width      = 10,
         .label      = "OK",
         .id         = 1,
         .is_default = true,
         .is_cancel  = true},
    };
    tui_dialog dialog = {title, -1, -1, 17, 72, controls, 2, 0, false};

    tui_dialog_run(&u->screen, &dialog);
}

static void walk_map(ui *u)
{
    if(!u->job.open || !u->blocks) return;

    u->walk = 0;

    for(;;)
    {
        char status[120];

        uint64_t first = 2 + (uint64_t)u->walk * u->per_block, last = first + u->per_block - 1;

        if(last > u->job.v.clusters + 1) last = u->job.v.clusters + 1;

        snprintf(status, sizeof(status), "Clusters %llu-%llu  Arrows=Move  Enter=Files in the block  Esc=Done",
                 (unsigned long long)first, (unsigned long long)last);
        draw(u, status);

        tui_event e;

        if(!tui_event_next(&u->screen, &e, true)) continue;

        int64_t to = u->walk, columns = u->map_columns;

        if(e.kind == TUI_EVENT_MOUSE && e.pressed && e.row >= 2 && e.row < 2 + (int)u->map_rows && e.column >= 2 &&
           e.column <= (int)columns + 1)
        {
            to = (int64_t)(e.row - 2) * columns + e.column - 2;

            if(to < u->blocks)
            {
                u->walk = to;

                if(e.double_click) block_files(u, (uint32_t)to);
            }

            continue;
        }

        if(e.kind != TUI_EVENT_KEY) continue;

        switch(e.key)
        {
            case 27:
                u->walk = -1;
                return;
            case 13:
                block_files(u, (uint32_t)u->walk);
                continue;
            case TUI_KEY_LEFT:
                to--;
                break;
            case TUI_KEY_RIGHT:
                to++;
                break;
            case TUI_KEY_UP:
                to -= columns;
                break;
            case TUI_KEY_DOWN:
                to += columns;
                break;
            case TUI_KEY_PAGE_UP:
                to -= columns * 8;
                break;
            case TUI_KEY_PAGE_DOWN:
                to += columns * 8;
                break;
            case TUI_KEY_HOME:
                to = 0;
                break;
            case TUI_KEY_END:
                to = u->blocks - 1;
                break;
            default:
                break;
        }

        if(to >= 0 && to < u->blocks) u->walk = to;
    }
}

/** The fragmentation report: the directories as a tree, and the files of the one chosen. */
typedef struct
{
    ui       *u;
    uint32_t *files;
    unsigned  count;
    char      cell[64];
} report_view;

static const tui_column report_columns[] = {
    {        "File",  0, false},
    {"Unfragmented", 13,  true},
    {      "Pieces",  8,  true},
    {    "Clusters", 10,  true},
};

static const char *report_cell(void *context, unsigned row, unsigned column)
{
    report_view  *r = context;
    const object *o = &r->u->job.v.objects[r->files[row]];

    switch(column)
    {
        case 0:
            return shown_name(r->u, o->path, false, r->cell, sizeof(r->cell));
        case 1:
            snprintf(r->cell, sizeof(r->cell), "%u%%", map_unfragmented(o));
            break;
        case 2:
            snprintf(r->cell, sizeof(r->cell), "%lu", (unsigned long)o->fragments);
            break;
        default:
            snprintf(r->cell, sizeof(r->cell), "%lu", (unsigned long)o->count);
            break;
    }

    return r->cell;
}

static void fragmentation_report(ui *u)
{
    volume *v = &u->job.v;

    if(!u->job.open) return;

    tui_tree_node *nodes       = calloc(v->object_count, sizeof(tui_tree_node));
    uint32_t      *directories = calloc(v->object_count, sizeof(uint32_t));
    uint32_t      *files       = calloc(v->object_count ? v->object_count : 1, sizeof(uint32_t));
    char         **labels      = calloc(v->object_count, sizeof(char *));
    unsigned       count       = 0;

    if(!nodes || !directories || !files || !labels) goto done;

    for(uint32_t i = 0; i < v->object_count; i++)
    {
        const object *o = &v->objects[i];

        if(o->kind != OBJECT_ROOT && o->kind != OBJECT_DIRECTORY) continue;

        unsigned depth = 0;

        for(const char *p = o->path + 1; o->kind != OBJECT_ROOT && *p; p++) depth += *p == '\\';

        if(o->kind != OBJECT_ROOT) depth++;

        char shown_label[300];

        if(o->kind == OBJECT_ROOT)
            snprintf(shown_label, sizeof(shown_label), "%c:\\", u->job.letter);
        else
            shown_name(u, o->path, false, shown_label, sizeof(shown_label));

        labels[count] = strdup(shown_label);

        if(!labels[count]) break;

        nodes[count]         = (tui_tree_node){labels[count], (uint8_t)(depth > 255 ? 255 : depth), true};
        directories[count++] = i;
    }

    tui_tree    tree    = {nodes, count, 0, 0};
    report_view view    = {u, files, 0, ""};
    tui_table   table   = {report_columns, 4, 0, report_cell, &view, true, -1, 0};
    bool        on_tree = true;
    int         shown   = -1;
    int         rows = (int)u->screen.rows, columns = (int)u->screen.columns;
    tui_rect    left = {2, 1, rows - 4, 28}, right = {2, 31, rows - 4, columns - 32};

    for(;;)
    {
        if(tree.selected != shown)
        {
            shown      = tree.selected;
            view.count = 0;

            for(uint32_t i = 0; i < v->object_count; i++)
                if(v->objects[i].parent == directories[shown] && i != directories[shown] &&
                   v->objects[i].kind == OBJECT_FILE)
                    files[view.count++] = i;

            table.rows = view.count;
            table.top  = 0;
        }

        tui_fill(&u->screen, (tui_rect){1, 0, rows - 2, columns}, ' ', u->screen.theme->dialog);
        tui_frame(&u->screen, (tui_rect){1, 0, rows - 2, 30}, u->screen.theme->dialog, on_tree, "Directories",
                  u->screen.theme->dialog_title);
        tui_frame(&u->screen, (tui_rect){1, 30, rows - 2, columns - 30}, u->screen.theme->dialog, !on_tree, "Files",
                  u->screen.theme->dialog_title);
        tui_tree_draw(&u->screen, left, &tree, on_tree);
        tui_table_draw(&u->screen, right, &table, !on_tree);
        status_line(&u->screen, "Tab=Directories or files  Arrows=Move  Esc=Done");

        tui_event e;

        if(!tui_event_next(&u->screen, &e, true)) continue;

        if(e.kind == TUI_EVENT_KEY && e.key == 27) break;

        if(e.kind == TUI_EVENT_KEY && (e.key == '\t' || e.key == TUI_KEY_BACKTAB))
        {
            on_tree = !on_tree;
            continue;
        }

        if(e.kind == TUI_EVENT_MOUSE && e.pressed) on_tree = e.column < 30;

        if(!tui_tree_event(&tree, left, &e, on_tree)) tui_table_event(&table, right, &e, !on_tree);
    }

done:
    for(unsigned i = 0; labels && i < count; i++) free(labels[i]);

    free(labels);
    free(nodes);
    free(directories);
    free(files);
}

static void legend(ui *u)
{
    text_box(u, "Map Legend",
             "Each block of the map stands for the clusters the legend\n"
             "gives, and shows the most telling of them:\n\n"
             "  Used       A file's or directory's data.\n"
             "  Unused     Free space.\n"
             "  Reading    Data being read, to move it.\n"
             "  Writing    Data being written in its new place.\n"
             "  Bad        A cluster marked bad, never used.\n"
             "  Unmovable  Data that stays where it is: hidden and\n"
             "             system files without /H, files named as\n"
             "             unmovable, MIRROR's files, and exFAT's\n"
             "             allocation bitmap and up-case table.");
}

static void about(ui *u)
{
    tui_message(&u->screen, "About DEFRAG",
                "DEFRAG, DOS64's disk defragmenter\n\n"
                "MS-DOS DEFRAG's methods and Norton Speed Disk's:\n"
                "directories first, file reorder, free space, the\n"
                "files to place first and the unmovable ones, the\n"
                "statistics, the fragmentation report and the walk.\n\n"
                "For FAT12, FAT16, FAT32 and exFAT.",
                "OK", false);
}

/** The recommendation after the drive is read: true to optimize with it. */
static bool recommend(ui *u)
{
    unsigned       unfragmented;
    recommendation r = map_recommend(&u->job.v, u->movable, &unfragmented);
    char           text[300];

    snprintf(text, sizeof(text), "%u%% of drive %c:'s data is in files not in pieces.\n\n%s", unfragmented,
             u->job.letter,
             r == RECOMMEND_NONE         ? "No optimization is necessary."
             : r == RECOMMEND_UNFRAGMENT ? "Recommended: Unfragment Files Only."
                                         : "Recommended: Full Optimization.");

    if(r == RECOMMEND_NONE)
    {
        tui_message(&u->screen, "Recommendation", text, "OK", false);
        return false;
    }

    if(tui_message(&u->screen, "Recommendation", text, "&Optimize|&Configure", false) != 0) return false;

    u->s->optimize.method = r == RECOMMEND_UNFRAGMENT ? METHOD_UNFRAGMENT_FILES : METHOD_FULL;
    return true;
}

/** After a run that ended with @p code: false to end DEFRAG. */
static bool finished(ui *u, int code)
{
    char text[160];

    snprintf(text, sizeof(text), code == EXIT_DONE ? "Drive %c: is optimized." : "Drive %c: is not fully optimized.",
             u->job.letter);

    switch(tui_message(&u->screen, "Finished Condensing", text, "&Another Drive|&Configure|E&xit", false))
    {
        case 0:
            return !choose_drive(u) || !recommend(u) || finished(u, run(u));
        case 1:
            return true;
        default:
            return false;
    }
}

int defrag_ui(defrag_settings *settings)
{
    static ui u;
    int       code = EXIT_DONE;

    u.s       = settings;
    u.colours = settings->mono ? &mono : &colour;
    u.walk    = -1;
    u.object  = UINT32_MAX;
    tui_dos64_use_mouse(!settings->no_mouse);

    if(!tui_dos64_open(&u.screen, settings->mono ? &tui_theme_mono : defrag_theme()))
    {
        printf("The screen cannot be used.\n");
        return EXIT_INTERNAL;
    }

    // Bright backgrounds rather than blinking text, for DEFRAG's bright blue.
    if(!settings->mono) dos64_video_blink(0);

    layout(&u);
    draw(&u, "Reading drive information...");
    tui_flush(&u.screen);

    if(settings->drive)
    {
        const char *why;

        if(!job_open(&u.job, settings->drive, &why))
        {
            close_screen(&u.screen, settings->mono);
            printf("%s\n", why);
            return EXIT_GENERAL;
        }

        attach(&u);
        analyze(&u);
    }
    else
    {
        draw(&u, "Choose the drive to optimize.");

        if(!choose_drive(&u))
        {
            close_screen(&u.screen, settings->mono);
            return EXIT_DONE;
        }
    }

    draw(&u, "");

    if(settings->at_once)
    {
        code = run(&u);
        job_close(&u.job);
        close_screen(&u.screen, settings->mono);
        printf("%s\n", u.outcome);

        if(code == EXIT_DONE && settings->reboot) dos64_reboot();

        return code;
    }

    bool going = true;

    if(recommend(&u))
    {
        code  = run(&u);
        going = finished(&u, code);
    }

    while(going)
    {
        tui_event e;
        int       command = 0;

        draw(&u, "Press &Alt or &F10 to activate menu");

        if(!tui_event_next(&u.screen, &e, true)) continue;

        if(tui_menu_opens(&bar, &e))
            command = tui_menu_run(&u.screen, &bar, &e);
        else if(e.kind == TUI_EVENT_KEY)
        {
            if(e.key == 27 || (e.key == 'X' && (e.modifiers & TUI_MOD_ALT)))
                command = COMMAND_EXIT;
            else if(e.key == 'B' && (e.modifiers & TUI_MOD_ALT))
                command = COMMAND_BEGIN;
            else if(e.key == TUI_KEY_F1)
                command = COMMAND_LEGEND;
        }

        switch(command)
        {
            case COMMAND_BEGIN:
                code  = run(&u);
                going = finished(&u, code);
                break;
            case COMMAND_DRIVE:
                choose_drive(&u);
                break;
            case COMMAND_LEGEND:
                legend(&u);
                break;
            case COMMAND_ABOUT:
                about(&u);
                break;
            case COMMAND_EXIT:
                going = false;
                break;
            case COMMAND_STATISTICS:
                statistics(&u);
                break;
            case COMMAND_REPORT:
                fragmentation_report(&u);
                break;
            case COMMAND_WALK:
                walk_map(&u);
                break;
            case COMMAND_METHOD:
                choose_method(&u);
                break;
            case COMMAND_SORT:
                choose_sort(&u);
                break;
            case COMMAND_FIRST:
                choose_patterns(&u, true);
                break;
            case COMMAND_UNMOVABLE:
                choose_patterns(&u, false);
                break;
            case COMMAND_OTHER:
                choose_other(&u);
                break;
            default:
                break;
        }
    }

    job_close(&u.job);
    free(u.movable);
    close_screen(&u.screen, settings->mono);

    if(code == EXIT_DONE && settings->reboot) dos64_reboot();

    return code;
}