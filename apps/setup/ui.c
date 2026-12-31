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
 * @brief SETUP's screens, as MS-DOS 6's Setup had them: a blue screen of text, a list to choose from, the settings
 * to check and change, and the progress of the installation.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include <tui/dos64.h>
#include <tui/tui.h>

#include "setup.h"

/// Where a screen's text starts, and how wide it is, as MS-DOS's Setup has them.
#define LEFT  10
#define WIDTH 58

/// The title, over its double line.
#define TITLE "DOS64 Setup"

/// F3, which leaves Setup, as in MS-DOS's.
#define KEY_F3 (TUI_KEY_F1 + 2)

/// What choose() returns for F3 and Esc.
#define CHOSE_EXIT -1
#define CHOSE_BACK -2

typedef struct
{
    setup_state *s;
    tui_screen   screen;
    uint8_t      normal, bright, selected, status, warning, dim;
    bool         restart;  ///< The computer restarts when Setup ends.
} ui;

static const char help_text[] =
    "Setup installs DOS64 on a hard disk, from the drive it runs from: DOS64's DVD or USB stick, or a disk DOS64 "
    "started from.\n\n"
    "It goes on the whole disk, which is erased and gets a new partition table, on free space of the disk, or on a "
    "partition, which is formatted or keeps its files, as an installation of DOS64 there is updated. A FAT drive "
    "gets an EFI System partition beside it, for the loader the firmware starts, unless its disk has one already; "
    "an exFAT drive must have one, as the firmware reads only FAT.\n\n"
    "DOS64 itself always goes; the demos, the SDK in \\DEV, the manuals in \\DOS64\\DOCS and DOS64's test programs are "
    "yours to choose. Setup then makes the firmware's boot entry for DOS64, first in its boot order unless you say "
    "otherwise.\n\n"
    "Keys: UP and DOWN ARROW choose, ENTER goes on, ESC goes back, F3 leaves Setup.";

// ----- Drawing

static void put_text(ui *u, int row, int column, const char *text, uint8_t attribute)
{ tui_text(&u->screen, row, column, (int)u->screen.columns - column, text, attribute, false); }

/**
 * The screen's frame, as MS-DOS's Setup draws it: the title over a double line as wide as it, and the keys on the
 * status line, with a line before its right part, where what Setup does is shown.
 */
static void frame(ui *u, const char *keys)
{
    int rows = (int)u->screen.rows, columns = (int)u->screen.columns;

    tui_fill(&u->screen, (tui_rect){0, 0, rows, columns}, ' ', u->normal);
    put_text(u, 0, 1, TITLE, u->normal);
    tui_fill(&u->screen, (tui_rect){1, 1, 1, (int)strlen(TITLE)}, 0xCD, u->normal);
    tui_fill(&u->screen, (tui_rect){rows - 1, 0, 1, columns}, ' ', u->status);
    put_text(u, rows - 1, 0, keys, u->status);
    tui_put(&u->screen, rows - 1, columns - 23, tui_line(&u->screen, 0xB3), u->status);
}

/** Writes @p text from @p row, wrapped at words; the row after it. A '\n' ends a line, two a paragraph. */
static int paragraph(ui *u, int row, const char *text, uint8_t attribute)
{
    int indent = 0;  ///< Of a point's lines after its first: under its text, as MS-DOS's Setup puts them.

    for(bool first = true; *text && row < (int)u->screen.rows - 2; first = false)
    {
        // A line that starts a point, "  \x07 ", sets the indent of its next lines.
        if(first || text[-1] == '\n')
        {
            int spaces = 0;

            while(text[spaces] == ' ') spaces++;

            indent = text[spaces] == '\x07' && text[spaces + 1] == ' ' ? spaces + 2 : 0;
        }

        bool continued = !first && text[-1] != '\n';
        int  width = WIDTH - (continued ? indent : 0), length = 0, end = 0;

        // As many words as fit.
        while(text[length] && text[length] != '\n' && length < width)
        {
            length++;

            if(text[length] == ' ' || text[length] == '\n' || !text[length]) end = length;
        }

        if(text[length] && text[length] != '\n' && end) length = end;

        char line[WIDTH + 1];

        memcpy(line, text, (size_t)length);
        line[length] = '\0';
        put_text(u, row++, LEFT + (continued ? indent : 0), line, attribute);
        text += length;

        while(*text == ' ') text++;

        if(*text == '\n') text++;
    }

    return row;
}

/** "1,234,567": @p value with its thousands marked, as MS-DOS writes sizes. */
static const char *thousands(uint64_t value)
{
    static char texts[4][32];
    static int  next;
    char       *out = texts[next++ % 4], digits[24];
    int         n = snprintf(digits, sizeof(digits), "%llu", (unsigned long long)value), at = 0;

    for(int i = 0; i < n; i++)
    {
        out[at++] = digits[i];

        if(i < n - 1 && (n - 1 - i) % 3 == 0) out[at++] = ',';
    }

    out[at] = '\0';
    return out;
}

static const char *megabytes(uint64_t bytes) { return thousands((bytes + 512 * 1024) >> 20); }

// ----- Keys

static int next_key(ui *u)
{
    tui_event e;

    for(;;)
    {
        tui_flush(&u->screen);

        if(tui_event_next(&u->screen, &e, true) && e.kind == TUI_EVENT_KEY) return e.key;
    }
}

static void help(ui *u)
{
    frame(u, "Press any key to go back");
    put_text(u, 3, LEFT, "Setup Help", u->normal);
    paragraph(u, 5, help_text, u->normal);
    next_key(u);
}

/** Asks whether to leave Setup; true to leave. */
static bool leave(ui *u)
{
    frame(u, "F3=Exit  ENTER=Continue");
    paragraph(u, 4,
              "DOS64 is not installed on your computer.\n\n"
              "  \x07 To install DOS64, press ENTER to go back to Setup.\n\n"
              "  \x07 To leave Setup without installing DOS64, press F3.",
              u->normal);

    for(;;)
    {
        int key = next_key(u);

        if(key == KEY_F3) return true;

        if(key == '\r' || key == 27) return false;
    }
}

/**
 * A list to choose from, drawn from @p row with @p redraw drawing the rest of the screen first: the index chosen with
 * ENTER, CHOSE_BACK for ESC when @p back, CHOSE_EXIT for F3. Items with @p enabled false cannot be chosen.
 */
static int choose(ui *u, void (*redraw)(ui *, void *), void *context, int row, const char *const *items,
                  const bool *enabled, int count, int selected, bool back)
{
    // In a frame, as MS-DOS's Setup lists its choices, with room for it above and below.
    int shown = (int)u->screen.rows - 3 - row, top = 0;

    if(shown > count) shown = count;

    if(shown < 1) shown = 1;

    for(;;)
    {
        if(selected < top) top = selected;

        if(selected >= top + shown) top = selected - shown + 1;

        redraw(u, context);
        tui_frame(&u->screen, (tui_rect){row - 1, LEFT - 1, shown + 2, WIDTH + 4}, u->normal, false, NULL, u->normal);

        for(int i = 0; i < shown && top + i < count; i++)
        {
            int     at        = top + i;
            uint8_t attribute = at == selected ? u->selected : enabled && !enabled[at] ? u->dim : u->normal;

            tui_fill(&u->screen, (tui_rect){row + i, LEFT, 1, WIDTH + 2}, ' ',
                     at == selected ? u->selected : u->normal);
            tui_text(&u->screen, row + i, LEFT + 1, WIDTH, items[at], attribute, false);
        }

        // Arrows on the frame when there is more above or below.
        if(top > 0) tui_put(&u->screen, row, LEFT + WIDTH + 2, 0x18, u->normal);

        if(top + shown < count) tui_put(&u->screen, row + shown - 1, LEFT + WIDTH + 2, 0x19, u->normal);

        int key = next_key(u), step = 0;

        switch(key)
        {
            case TUI_KEY_UP:
                step = -1;
                break;
            case TUI_KEY_DOWN:
                step = 1;
                break;
            case TUI_KEY_PAGE_UP:
                step = -shown;
                break;
            case TUI_KEY_PAGE_DOWN:
                step = shown;
                break;
            case TUI_KEY_HOME:
                step = -count;
                break;
            case TUI_KEY_END:
                step = count;
                break;
            case '\r':
                if(!enabled || enabled[selected]) return selected;

                break;
            case 27:
                if(back) return CHOSE_BACK;

                break;
            case TUI_KEY_F1:
                help(u);
                break;
            case KEY_F3:
                if(leave(u)) return CHOSE_EXIT;

                break;
        }

        if(step)
        {
            int to = selected + step;

            selected = to < 0 ? 0 : to >= count ? count - 1 : to;
        }
    }
}

// ----- The screens

typedef struct
{
    const char *title;
    const char *text;
} page;

static void draw_page(ui *u, void *context)
{
    const page *p = context;

    frame(u, "ENTER=Continue  ESC=Back  F1=Help  F3=Exit");

    int row = 3;

    if(p->title) put_text(u, row, LEFT, p->title, u->normal), row += 2;

    paragraph(u, row, p->text, u->normal);
}

/** The row below a page's text, which it draws again to count its rows. */
static int page_end(ui *u, const page *p) { return paragraph(u, 3 + (p->title ? 2 : 0), p->text, u->normal) + 2; }

static int welcome(ui *u)
{
    frame(u, "ENTER=Continue  F1=Help  F3=Exit");
    put_text(u, 3, LEFT, "Welcome to Setup.", u->normal);
    paragraph(u, 5,
              "Setup installs DOS64 on a hard disk of your computer, from this drive. It erases a disk, or uses its "
              "free space or one of its partitions, as you choose.\n\n"
              "  \x07 To install DOS64 now, press ENTER.\n\n"
              "  \x07 To learn more about Setup before installing DOS64, press F1.\n\n"
              "  \x07 To leave Setup without installing DOS64, press F3.",
              u->normal);

    for(;;)
    {
        int key = next_key(u);

        if(key == '\r') return 0;

        if(key == TUI_KEY_F1)
        {
            help(u);
            return welcome(u);
        }

        if(key == KEY_F3 && leave(u)) return CHOSE_EXIT;

        if(key == KEY_F3) return welcome(u);
    }
}

/** A disk's partition table, in words. */
static void describe_table(const setup_disk *d, char *out, size_t size)
{
    const char *scheme = d->table->corrupt                     ? "damaged table"
                         : d->table->scheme == PART_SCHEME_GPT ? "GPT"
                         : d->table->scheme == PART_SCHEME_MBR ? "MBR"
                                                               : "no partitions";

    if(d->table->scheme == PART_SCHEME_NONE || d->table->corrupt)
        snprintf(out, size, "%s", scheme);
    else
        snprintf(out, size, "%s, %u partition%s", scheme, d->table->count, d->table->count == 1 ? "" : "s");
}

/** What tells a disk apart: the one Setup runs from is marked so, the others are named by their model. */
static const char *disk_called(const setup_disk *d) { return d->source ? "(Setup's disk)" : d->model; }

/**
 * A disk, in a line: "Disk 1  QEMU HARDDISK  2,048 MB  no partitions". Its columns line up with the other disks':
 * the models' is as wide as the longest, as far as the line has room for it.
 */
static void describe_disk(const setup_state *s, int index, char *out, size_t size)
{
    const setup_disk *d = &s->disks[index];
    char              table[32];
    int               model_width = 0, table_width = 0;

    for(int i = 0; i < s->disk_count; i++)
    {
        int length = (int)strlen(disk_called(&s->disks[i]));

        describe_table(&s->disks[i], table, sizeof(table));

        if(length > model_width) model_width = length;

        if((int)strlen(table) > table_width) table_width = (int)strlen(table);
    }

    // "Disk 1  ", the model and two spaces, the size and two spaces, then the table.
    int room = WIDTH - 8 - 2 - 10 - 2 - table_width;

    if(model_width > room) model_width = room > 0 ? room : 0;

    describe_table(d, table, sizeof(table));
    snprintf(out, size, "Disk %-3d%-*.*s%s%7s MB  %s", index + 1, model_width, model_width, disk_called(d),
             model_width ? "  " : "", megabytes(d->info.sectors * d->info.sector_size), table);
}

static int choose_disk(ui *u)
{
    setup_state *s = u->s;
    char         texts[SETUP_MAX_DISKS][96];
    const char  *items[SETUP_MAX_DISKS];
    bool         enabled[SETUP_MAX_DISKS];
    page         p = {"Choose the disk", "Setup will install DOS64 on the disk you choose. Press UP or DOWN ARROW "
                                         "to choose it, then press ENTER."};

    for(int i = 0; i < s->disk_count; i++)
    {
        describe_disk(s, i, texts[i], sizeof(texts[i]));
        items[i] = texts[i];

        // The disk Setup runs from is shown, not offered.
        enabled[i] = !s->disks[i].source;
    }

    draw_page(u, &p);
    return choose(u, draw_page, &p, page_end(u, &p), items, enabled, s->disk_count, s->disk, true);
}

/** What a partition is, in a line. */
static void describe_partition(const setup_partition *p, uint32_t sector_size, char *out, size_t size)
{
    char what[96];

    if(p->letter && p->filesystem[0])
        snprintf(what, sizeof(what), "%c:, %s%s%s%s", p->letter, p->filesystem, p->label[0] ? ", \"" : "", p->label,
                 p->label[0] ? "\"" : "");
    else if(layout_is_esp(p->entry))
        snprintf(what, sizeof(what), "EFI System partition");
    else if(p->entry->type == PART_TYPE_GPT)
        snprintf(what, sizeof(what), "no drive letter");
    else
        snprintf(what, sizeof(what), "type %02Xh, no drive letter", p->entry->type);

    snprintf(out, size, "Partition %-3u %7s MB  %s%s", p->entry->number, megabytes(p->entry->sectors * sector_size),
             what, p->source ? "  (Setup runs from it)" : "");
}

/** Chooses where on the disk: erased, a free region, a partition. */
static int choose_where(ui *u)
{
    setup_state      *s = u->s;
    const setup_disk *d = &s->disks[s->disk];

    enum
    {
        MAX = 1 + LAYOUT_MAX_REGIONS + LAYOUT_MAX_PARTITIONS
    };

    static char   texts[MAX][100];
    const char   *items[MAX];
    bool          enabled[MAX];
    layout_choice choices[MAX];
    int           count = 0, selected = 0;

    // The whole disk; not the one Setup runs from.
    snprintf(texts[count], sizeof(texts[0]), "Erase the whole disk, %s MB%s",
             megabytes(d->info.sectors * d->info.sector_size),
             d->source         ? "  (Setup runs from it)"
             : d->table->count ? ", and every partition on it"
                               : "");
    enabled[count] = !d->source;
    choices[count] = (layout_choice){LAYOUT_ERASE, s->choice.scheme, 0, 0, s->choice.fs, 0};
    count++;

    for(uint32_t i = 0; i < s->region_count; i++)
    {
        choices[count] = (layout_choice){LAYOUT_FREE, s->choice.scheme, i, 0, s->choice.fs, 0};

        // Free space a new partition cannot go in, as when the MBR's four slots are taken, is shown, not offered.
        layout_choice chosen = s->choice;

        s->choice      = choices[count];
        enabled[count] = setup_target_sectors(s) > 0;
        s->choice      = chosen;

        snprintf(texts[count], sizeof(texts[0]), "Free space   %10s MB, from %s MB%s",
                 megabytes(s->regions[i].sectors * d->info.sector_size),
                 megabytes(s->regions[i].first * d->info.sector_size),
                 enabled[count] ? "" : "  (no room in the partition table)");
        count++;
    }

    for(uint32_t i = 0; i < s->partition_count; i++)
    {
        const setup_partition *p = &s->partitions[i];

        describe_partition(p, d->info.sector_size, texts[count], sizeof(texts[0]));
        enabled[count] = !p->source && !layout_is_esp(p->entry);
        choices[count] = (layout_choice){LAYOUT_PARTITION, s->choice.scheme, 0, p->entry->number, s->choice.fs, 0};
        count++;
    }

    for(int i = 0; i < count; i++)
    {
        items[i] = texts[i];

        if(choices[i].where == s->choice.where && choices[i].region == s->choice.region &&
           choices[i].partition == s->choice.partition)
            selected = i;
    }

    while(!enabled[selected] && selected + 1 < count) selected++;

    char title[96];

    snprintf(title, sizeof(title), "Choose where DOS64 goes on %s", setup_disk_name(s, s->disk));

    page p = {title,
              "Setup can erase the disk and give it a new partition table, or put DOS64 in its free space, or on one "
              "of its partitions. Press UP or DOWN ARROW to choose, then press ENTER."};

    draw_page(u, &p);

    int chosen = choose(u, draw_page, &p, page_end(u, &p), items, enabled, count, selected, true);

    if(chosen < 0) return chosen;

    layout_choice old = s->choice;

    s->choice         = choices[chosen];
    s->choice.sectors = 0;
    s->choice.keep    = false;

    if(s->choice.where != old.where || s->choice.region != old.region || s->choice.partition != old.partition)
        s->choice.fs = setup_default_fs(s, setup_target_sectors(s));

    return 0;
}

static const char *fs_name(layout_fs fs)
{ return fs == LAYOUT_FAT16 ? "FAT16" : fs == LAYOUT_FAT32 ? "FAT32" : "exFAT"; }

/** The file system the partition has, for keeping its files. */
static bool kept_fs(const setup_partition *p, layout_fs *fs)
{
    if(!p || !p->letter) return false;

    if(!dos64_stricmp(p->filesystem, "exFAT"))
        *fs = LAYOUT_EXFAT;
    else if(!dos64_stricmp(p->filesystem, "FAT32"))
        *fs = LAYOUT_FAT32;
    else if(!dos64_stricmp(p->filesystem, "FAT16") || !dos64_stricmp(p->filesystem, "FAT12"))
        *fs = LAYOUT_FAT16;
    else
        return false;

    return true;
}

/** Chooses one of @p count values, the current @p selected; the index, or negative to go back. */
static int pick(ui *u, const char *title, const char *text, const char *const *items, const bool *enabled, int count,
                int selected)
{
    page p = {title, text};

    draw_page(u, &p);

    int chosen = choose(u, draw_page, &p, page_end(u, &p), items, enabled, count, selected, true);

    return chosen == CHOSE_EXIT ? CHOSE_EXIT : chosen;
}

/** Types a number of megabytes; false when ESC goes back. */
static bool type_size(ui *u, uint64_t min, uint64_t max, uint64_t *mib)
{
    char text[24] = "";
    int  length   = *mib ? snprintf(text, sizeof(text), "%llu", (unsigned long long)*mib) : 0;
    char prompt[200];

    snprintf(prompt, sizeof(prompt),
             "Type the size of DOS64's partition in megabytes, from %s to %s, then press ENTER. Leave it empty for "
             "all the room there is.",
             thousands(min), thousands(max));

    for(;;)
    {
        page p = {"The size of the partition", prompt};

        draw_page(u, &p);

        int row = page_end(u, &p);

        put_text(u, row, LEFT + 2, "Size:", u->normal);
        tui_fill(&u->screen, (tui_rect){row, LEFT + 9, 1, 12}, ' ', u->selected);
        put_text(u, row, LEFT + 10, text, u->selected);
        tui_cursor(&u->screen, row, LEFT + 10 + (int)length, true);

        int key = next_key(u);

        tui_cursor(&u->screen, 0, 0, false);

        if(key >= '0' && key <= '9' && length < 9)
            text[length++] = (char)key, text[length] = '\0';
        else if(key == 8 && length)
            text[--length] = '\0';
        else if(key == 27)
            return false;
        else if(key == '\r')
        {
            uint64_t value = strtoull(text, NULL, 10);

            if(!value || (value >= min && value <= max))
            {
                *mib = value;
                return true;
            }
        }
    }
}

/** Chooses the components; CHOSE_EXIT to leave Setup, 0 when the list is correct or ESC goes back. */
static int choose_components(ui *u)
{
    setup_state *s   = u->s;
    install_set *set = &s->packages;
    static char  texts[INSTALL_MAX_COMPONENTS + 1][96];
    const char  *items[INSTALL_MAX_COMPONENTS + 1];
    bool         enabled[INSTALL_MAX_COMPONENTS + 1];
    int          selected = 0;

    for(;;)
    {
        for(int i = 0; i < set->count; i++)
        {
            const install_component *c = &set->components[i];

            snprintf(texts[i], sizeof(texts[i]), "[%c] %-28.28s %10s MB  %s", c->chosen ? 'X' : ' ', c->entry->title,
                     megabytes(c->bytes), c->required ? "(always)" : "");
            items[i]   = texts[i];
            enabled[i] = !c->required;
        }

        items[set->count]   = "The list is correct.";
        enabled[set->count] = true;

        int chosen = pick(u, "Choose the components",
                          "Press ENTER on a component to install it or leave it out, and on the last line when the "
                          "list is correct. A component that one chosen needs is installed with it, and one that needs "
                          "a component left out is left out too. The SDK is clang with its libraries in \\DEV, for "
                          "building programs on DOS64 itself.",
                          items, enabled, set->count + 1, selected);

        if(chosen == CHOSE_EXIT) return CHOSE_EXIT;

        if(chosen < 0 || chosen == set->count) return 0;

        install_choose(set, &set->components[chosen], !set->components[chosen].chosen);
        selected = chosen;
    }
}

enum
{
    SET_WHERE,
    SET_SCHEME,
    SET_FS,
    SET_SIZE,
    SET_FORMAT,
    SET_COMPONENTS,
    SET_BOOT,
    SET_CORRECT,
    SETTINGS
};

typedef struct
{
    char        texts[SETTINGS][100];
    const char *items[SETTINGS];
    int         kinds[SETTINGS];
    int         count;
} settings_list;

static void add_setting(settings_list *l, int kind, const char *label, const char *value)
{
    snprintf(l->texts[l->count], sizeof(l->texts[0]), "%-18s %s", label, value);
    l->items[l->count] = l->texts[l->count];
    l->kinds[l->count] = kind;
    l->count++;
}

static void list_settings(setup_state *s, settings_list *l)
{
    const setup_disk *d = &s->disks[s->disk];
    char              value[100], disk[100];

    l->count = 0;
    describe_disk(s, s->disk, disk, sizeof(disk));

    if(s->choice.where == LAYOUT_ERASE)
        snprintf(value, sizeof(value), "Disk %d, erased", s->disk + 1);
    else if(s->choice.where == LAYOUT_FREE)
        snprintf(value, sizeof(value), "Disk %d, free space of %s MB", s->disk + 1,
                 megabytes(s->regions[s->choice.region].sectors * d->info.sector_size));
    else
    {
        const setup_partition *p = setup_partition_numbered(s, s->choice.partition);

        if(p && p->letter)
            snprintf(value, sizeof(value), "Disk %d, partition %u (%c:)", s->disk + 1, s->choice.partition, p->letter);
        else
            snprintf(value, sizeof(value), "Disk %d, partition %u", s->disk + 1, s->choice.partition);
    }

    add_setting(l, SET_WHERE, "Install on:", value);

    if(s->choice.where == LAYOUT_ERASE)
        add_setting(l, SET_SCHEME, "Partition table:", s->choice.scheme == PART_SCHEME_MBR ? "MBR" : "GPT");

    if(s->choice.where == LAYOUT_PARTITION)
        add_setting(l, SET_FORMAT, "Format it:", s->choice.keep ? "No, its files stay" : "Yes, its files are lost");

    snprintf(value, sizeof(value), "%s%s", fs_name(s->choice.fs), s->choice.keep ? " (as it is)" : "");
    add_setting(l, SET_FS, "File system:", value);

    if(s->choice.where != LAYOUT_PARTITION)
    {
        if(s->choice.sectors)
            snprintf(value, sizeof(value), "%s MB", megabytes(s->choice.sectors * d->info.sector_size));
        else
            snprintf(value, sizeof(value), "All the room, %s MB",
                     megabytes(setup_target_sectors(s) * d->info.sector_size));

        add_setting(l, SET_SIZE, "Size:", value);
    }

    value[0] = '\0';

    for(int i = 0; i < s->packages.count; i++)
        if(s->packages.components[i].chosen)
            snprintf(value + strlen(value), sizeof(value) - strlen(value), "%s%s", value[0] ? ", " : "",
                     s->packages.components[i].entry->name);

    add_setting(l, SET_COMPONENTS, "Components:", value);
    add_setting(l, SET_BOOT, "Boot entry:",
                !s->boot_entry    ? "None"
                : s->make_default ? "First in the firmware's boot order"
                                  : "Last in the firmware's boot order");
    add_setting(l, SET_CORRECT, "The settings are correct.", "");
}

typedef struct
{
    settings_list *list;
    const char    *problem;
    int            row;  ///< Where the settings' list starts, below the text, which draw_settings() finds.
} settings_page;

static void draw_settings(ui *u, void *context)
{
    settings_page *p = context;
    setup_state   *s = u->s;
    char           disk[100], room[160];

    frame(u, "ENTER=Continue  ESC=Back  F1=Help  F3=Exit");

    int end = paragraph(u, 3,
                        "Setup will install DOS64 with the settings below. To change one, press UP or DOWN ARROW to "
                        "choose it, then press ENTER. When they are all correct, choose the last line and press ENTER.",
                        u->normal);

    describe_disk(s, s->disk, disk, sizeof(disk));
    put_text(u, end + 1, LEFT, disk, u->normal);
    p->row = end + 4;

    uint64_t sectors     = s->choice.where == LAYOUT_PARTITION ? setup_target_sectors(s)
                           : s->choice.sectors                 ? s->choice.sectors
                                                               : setup_target_sectors(s);
    uint32_t sector_size = s->disks[s->disk].info.sector_size;

    snprintf(room, sizeof(room), "DOS64 and the components chosen take %s MB of the partition's %s MB.",
             megabytes(install_needed(&s->packages, install_cluster_size(s->choice.fs, sector_size, sectors))),
             megabytes(sectors * sector_size));
    paragraph(u, p->row + p->list->count + 2, room, u->normal);

    if(p->problem) paragraph(u, p->row + p->list->count + 4, p->problem, u->warning);
}

/** Changes a setting; CHOSE_EXIT to leave Setup. */
static int change(ui *u, int kind)
{
    setup_state      *s = u->s;
    const setup_disk *d = &s->disks[s->disk];

    switch(kind)
    {
        case SET_WHERE:
        {
            int chosen = choose_where(u);

            return chosen == CHOSE_EXIT ? CHOSE_EXIT : 0;
        }
        case SET_SCHEME:
        {
            static const char *const items[] = {"GPT, as UEFI computers use", "MBR, as older systems read"};
            int chosen = pick(u, "The partition table", "Choose the erased disk's partition table.", items, NULL, 2,
                              s->choice.scheme == PART_SCHEME_MBR);

            if(chosen >= 0) s->choice.scheme = chosen ? PART_SCHEME_MBR : PART_SCHEME_GPT;

            return chosen == CHOSE_EXIT ? CHOSE_EXIT : 0;
        }
        case SET_FORMAT:
        {
            static const char *const items[] = {"Yes: format the partition, and lose its files",
                                                "No: keep its files, and write DOS64's over them"};
            layout_fs                fs;
            bool                     keepable =
                kept_fs(setup_partition_numbered(s, s->choice.partition), &fs) && setup_possible(s, fs, true);
            bool enabled[] = {true, keepable};
            int  chosen = pick(u, "Format the partition",
                               "A partition that keeps its files must hold FAT or exFAT, as an installation of DOS64 "
                               "that is updated does. An exFAT one keeps them only on a disk with an EFI System "
                               "partition: formatted, it gives its first 8 MB to a new one.",
                               items, enabled, 2, s->choice.keep);

            if(chosen >= 0)
            {
                s->choice.keep = chosen == 1;

                if(s->choice.keep) s->choice.fs = fs;
            }

            return chosen == CHOSE_EXIT ? CHOSE_EXIT : 0;
        }
        case SET_FS:
        {
            if(s->choice.keep) return 0;

            static const char *const items[] = {"FAT16, which MS-DOS reads, up to 2 GB",
                                                "FAT32, which Windows 95 OSR2 and later read",
                                                "exFAT, for large disks; needs an EFI System partition"};
            uint64_t                 sectors = s->choice.where == LAYOUT_PARTITION ? setup_target_sectors(s)
                                               : s->choice.sectors                 ? s->choice.sectors
                                                                                   : setup_target_sectors(s);
            bool                     enabled[3];

            for(int i = 0; i < 3; i++)
            {
                uint64_t min, max;

                layout_fs_limits((layout_fs)i, d->info.sector_size, &min, &max);
                // A new partition of FAT16 stops at 2 GB; one there is must fit, and exFAT there needs an EFI System
                // partition, or room for one.
                enabled[i] =
                    s->choice.where == LAYOUT_PARTITION ? setup_possible(s, (layout_fs)i, false) : sectors >= min;
            }

            int chosen = pick(u, "The file system", "Choose the file system of DOS64's drive.", items, enabled, 3,
                              (int)s->choice.fs);

            if(chosen >= 0) s->choice.fs = (layout_fs)chosen;

            return chosen == CHOSE_EXIT ? CHOSE_EXIT : 0;
        }
        case SET_SIZE:
        {
            uint64_t min, max, unit = 1024 * 1024 / d->info.sector_size;
            uint64_t room = setup_target_sectors(s), mib = s->choice.sectors / unit;

            layout_fs_limits(s->choice.fs, d->info.sector_size, &min, &max);

            if(max > room) max = room;

            // No size fits: the settings say why when they are checked.
            if(max < min) return 0;

            if(type_size(u, (min + unit - 1) / unit, max / unit, &mib)) s->choice.sectors = mib * unit;

            return 0;
        }
        case SET_COMPONENTS:
            return choose_components(u);
        case SET_BOOT:
        {
            static const char *const items[] = {"First in the firmware's boot order, started by default",
                                                "Last in the firmware's boot order",
                                                "None: start DOS64 from the firmware's boot menu yourself"};
            int chosen = pick(u, "The UEFI boot entry",
                              "Setup makes an entry in the firmware's boot order for DOS64. Without it, the firmware "
                              "still starts DOS64 from the disk when no other entry does.",
                              items, NULL, 3,
                              !s->boot_entry    ? 2
                              : s->make_default ? 0
                                                : 1);

            if(chosen >= 0)
            {
                s->boot_entry   = chosen != 2;
                s->make_default = chosen == 0;
            }

            return chosen == CHOSE_EXIT ? CHOSE_EXIT : 0;
        }
    }

    return 0;
}

/** The settings, until they are correct: 0, or CHOSE_BACK or CHOSE_EXIT. */
static int settings(ui *u)
{
    setup_state  *s = u->s;
    settings_list list;
    settings_page p        = {&list, NULL, 0};
    int           selected = 0;

    for(;;)
    {
        list_settings(s, &list);

        if(selected >= list.count) selected = list.count - 1;

        draw_settings(u, &p);

        int chosen = choose(u, draw_settings, &p, p.row, list.items, NULL, list.count, selected, true);

        if(chosen < 0) return chosen;

        selected  = chosen;
        p.problem = NULL;

        if(list.kinds[chosen] != SET_CORRECT)
        {
            if(change(u, list.kinds[chosen]) == CHOSE_EXIT) return CHOSE_EXIT;

            continue;
        }

        if(setup_plan(s)) return 0;

        p.problem = s->error;
    }
}

/** Asks before Setup writes: 1 to go on, 0 to go back, CHOSE_EXIT to leave. */
static int confirm(ui *u)
{
    setup_state *s = u->s;
    char         text[400];

    if(s->plan.erase)
        snprintf(text, sizeof(text), "All the files on %s, and its partitions, will be lost.",
                 setup_disk_name(s, s->disk));
    else if(s->choice.where == LAYOUT_PARTITION && !s->choice.keep)
        snprintf(text, sizeof(text), "All the files in partition %u of %s will be lost.%s", s->choice.partition,
                 setup_disk_name(s, s->disk),
                 s->plan.new_esp ? " Its first 8 MB become an EFI System partition, for the loader the firmware starts."
                                 : "");
    else if(s->choice.where == LAYOUT_PARTITION)
        snprintf(text, sizeof(text),
                 "DOS64's files will be written over those in partition %u of %s; its "
                 "other files stay.",
                 s->choice.partition, setup_disk_name(s, s->disk));
    else
        snprintf(text, sizeof(text), "Setup will make DOS64's partition in the free space of %s.",
                 setup_disk_name(s, s->disk));

    frame(u, "Y=Install  N=Go back  F3=Exit");
    put_text(u, 3, LEFT, s->plan.erase || !s->choice.keep ? "WARNING" : "Ready to install",
             s->plan.erase || !s->choice.keep ? u->warning : u->bright);

    int row = paragraph(u, 5, text, u->normal);

    paragraph(u, row + 1, "To install DOS64 now, press Y. To go back to the settings, press N.", u->normal);

    for(;;)
    {
        int key = next_key(u);

        if(key == 'y' || key == 'Y') return 1;

        if(key == 'n' || key == 'N' || key == 27) return 0;

        if(key == KEY_F3) return leave(u) ? CHOSE_EXIT : 0;
    }
}

typedef struct
{
    ui         *u;
    const char *step;     ///< NULL until the screen is drawn.
    int         board;    ///< The slide shown, -1 when none is yet.
    time_t      started;  ///< When the slides began, 0 before.
} progress_view;

/// The seconds each slide about DOS64 shows while Setup installs it.
#define SLIDE_SECONDS 12

/** What Setup tells about DOS64 while it installs it, as MS-DOS's Setup did: a slide after another, every few seconds.
 */
static const struct
{
    const char *title;
    const char *points[4];
    const char *text;
} slides[] = {
    {          "Welcome to a 64-bit DOS!",
     {"DOS64 runs on today's UEFI computers, in 64-bit long mode.",
     "MS-DOS's commands, CONFIG.SYS and AUTOEXEC.BAT are all there.",
     "Long file names work everywhere, on FAT, exFAT and CDs.", NULL},
     "DOS64 starts from a hard disk, a USB stick or a CD, as MS-DOS started from a floppy disk, and gives you its "
     "prompt in seconds."                                                                                             },
    {    "Run the DOS programs you know!",
     {"16-bit programs and games run in the VDM, DOS64's DOSBox Staging.",
     "Sound Blaster, AdLib and Gravis Ultrasound sound come with them.",
     "32-bit DPMI programs run on DOS64's own DPMI host.", NULL},
     "Type a program's name as you always did: DOS64 knows what kind of program it is and runs it the way it needs."  },
    {"A command line with 4DOS's powers!",
     {"COMMAND.COM has 4DOS's commands, aliases and variable functions.",
     ".BTM batch files run in memory, faster than .BAT files.",
     "A history of the lines you typed, and the completion of names.", NULL},
     "Type HELP and a command's name to learn what it does, or add /? to any command to see how it is used."          },
    {       "Install more with packages!",
     {"PKG installs, upgrades and removes DOS64's packages.",
     "FreeDOS's packages install too, from FreeDOS's repositories.",
     "Every package is signed, and checked before it is installed.", NULL},
     "PKG finds packages on the CD, on any drive and on the network. Type PKG /? to learn how to use it."             },
    {          "Write your own programs!",
     {"The SDK has clang and lld, which build 64-bit programs.", "C's and C++'s libraries, with DOS64's own functions.",
     "CMake builds bigger programs, on DOS64 itself.", NULL},
     "The samples in \\DEV\\SAMPLES show how a program for DOS64 is written, and the SDK's HELP topics tell the rest."},
    {          "Connect to your network!",
     {"DOS64 has its own TCP/IP, with DHCP and DNS.", "NET maps the shares of Windows and Samba to drive letters.",
     "FTP, TELNET and PING come with it.", NULL},
     "Your files on other computers are a drive letter away, as they were with the MS Network Client."                },
    {             "Keep your files safe!",
     {"BACKUP and RESTORE copy your files and bring them back.", "UNDELETE brings back files you deleted.",
     "SCANDISK and CHKDSK find and fix a disk's problems.", NULL},
     "DEFRAG puts the files of a disk together, so that DOS64 reads them faster."                                     },
};

/** Writes @p text from @p row, at @p column, wrapped within @p width columns; the row after it. */
static int wrap_at(ui *u, int row, int column, int width, const char *text, uint8_t attribute)
{
    while(*text && row < (int)u->screen.rows - 8)
    {
        int length = 0, end = 0;

        while(text[length] && length < width)
        {
            length++;

            if(text[length] == ' ' || !text[length]) end = length;
        }

        if(!end) end = length;

        tui_text(&u->screen, row++, column, end, text, attribute, false);
        text += end;

        while(*text == ' ') text++;
    }

    return row;
}

/** Shows slide @p n: its title, its points, each after a square, and what it says after them. */
static void show_slide(ui *u, int n)
{
    int column = 10, width = 62, row = 3;

    tui_fill(&u->screen, (tui_rect){3, 0, (int)u->screen.rows - 11, (int)u->screen.columns}, ' ', u->normal);
    put_text(u, row, column, slides[n].title, u->normal);
    row += 2;

    for(int i = 0; i < 4 && slides[n].points[i]; i++)
    {
        tui_put(&u->screen, row, column + 3, tui_line(&u->screen, 0xFE), u->normal);
        row = wrap_at(u, row, column + 5, width - 5, slides[n].points[i], u->normal);
    }

    wrap_at(u, row + 1, column, width, slides[n].text, u->normal);
}

static bool show_progress(void *context, const char *step, const char *path, uint64_t done, uint64_t total)
{
    progress_view   *v    = context;
    ui              *u    = v->u;
    const tui_theme *t    = u->screen.theme;
    int              rows = (int)u->screen.rows, columns = (int)u->screen.columns;
    int              width = 60, column = (columns - width) / 2, bar = rows - 7;
    unsigned         percent = total ? (unsigned)(done * 100 / total) : 0;
    char             line[FS_PATH_MAX + 64];

    if(!v->started) v->started = time(NULL);

    int slide = (int)((time(NULL) - v->started) / SLIDE_SECONDS % (sizeof(slides) / sizeof(slides[0])));

    // As MS-DOS's Setup: slides about DOS64 above, how much is complete over the framed bar, and what is being
    // written in the status bar.
    if(!v->step)
    {
        frame(u, "F3=Stop");
        v->board = -1;
    }

    v->step = step;

    if(slide != v->board)
    {
        show_slide(u, slide);
        v->board = slide;
    }

    snprintf(line, sizeof(line), "%u%% complete", percent);
    tui_fill(&u->screen, (tui_rect){bar - 1, column, 1, width}, ' ', u->normal);
    put_text(u, bar - 1, column + 1, line, u->normal);
    tui_frame(&u->screen, (tui_rect){bar, column, 4, width}, u->normal, false, NULL, u->normal);

    // Two rows of full blocks for what is done, and blank for the rest, as MS-DOS's Setup fills its bar.
    int filled = total ? (int)(done * (uint64_t)(width - 2) / total) : 0;

    for(int r = 1; r <= 2; r++)
        for(int i = 0; i < width - 2; i++)
            tui_put(&u->screen, bar + r, column + 1 + i, i < filled ? tui_line(&u->screen, 0xDB) : ' ',
                    i < filled ? t->progress_done : u->normal);

    // The file being written, by its name alone, or the step, at the status bar's right after a line, as MS-DOS's
    // Setup shows the file it reads there. Long file names and steps need more room than MS-DOS's 8.3 names: the
    // field takes the status bar from the end of its key, F3=Stop, and what still does not fit is cut at its end.
    int         status = columns > 23 + 12 ? 12 : columns - 23;
    const char *name   = path && strrchr(path, '\\') ? strrchr(path, '\\') + 1 : path;

    if(name && name[0])
        snprintf(line, sizeof(line), "Writing  %s", name);
    else
        snprintf(line, sizeof(line), "%s", step);

    tui_fill(&u->screen, (tui_rect){rows - 1, status, 1, columns - status}, ' ', u->status);
    tui_put(&u->screen, rows - 1, status, tui_line(&u->screen, 0xB3), u->status);
    tui_text(&u->screen, rows - 1, status + 1, columns - status - 1, line, u->status, false);
    tui_flush(&u->screen);

    // F3 asks to stop.
    tui_event e;

    while(tui_event_next(&u->screen, &e, false))
        if(e.kind == TUI_EVENT_KEY && e.key == KEY_F3)
        {
            frame(u, "F3=Stop  ENTER=Continue");
            paragraph(u, 4,
                      "Setup has not finished installing DOS64, and the disk does not start it yet.\n\n"
                      "  \x07 To go on installing DOS64, press ENTER.\n\n"
                      "  \x07 To stop Setup, press F3.",
                      u->normal);

            for(int key; (key = next_key(u)) != '\r';)
                if(key == KEY_F3) return false;

            v->step = NULL;
            return show_progress(context, step, path, done, total);
        }

    return true;
}

static int finished(ui *u, bool ok, bool stopped)
{
    setup_state *s            = u->s;
    bool         restart_only = s->plan.write_table;

    if(!ok)
    {
        frame(u, "ENTER=Exit");
        put_text(u, 3, LEFT, stopped ? "Setup was stopped." : "Setup could not install DOS64.", u->warning);

        int row =
            paragraph(u, 5, stopped ? "DOS64 is not installed: the disk does not start it." : s->error, u->normal);

        if(!stopped) paragraph(u, row + 1, "DOS64 is not installed: the disk does not start it.", u->normal);

        while(next_key(u) != '\r') {}

        return stopped ? SETUP_STOPPED : SETUP_ERROR;
    }

    frame(u, restart_only ? "ENTER=Restart" : "ENTER=Restart  F3=Exit");
    put_text(u, 3, LEFT, "DOS64 is now installed.", u->normal);

    char text[600];

    snprintf(
        text, sizeof(text),
        "Setup has installed DOS64 on %s.%s\n\n"
        "  \x07 Remove DOS64's DVD or USB stick, and any floppy disk, then press ENTER to restart the computer and "
        "start DOS64 from the disk. It first runs CONFIGURE, to set DOS64 up for this computer.%s",
        setup_disk_name(s, s->disk),
        !s->boot_entry_failed ? ""
        : s->loader_own
            ? " The firmware refused its boot entry: start DOS64 from the firmware's boot menu, choosing the file "
              "\\EFI\\DOS64\\BOOTX64.EFI, as the disk's \\EFI\\BOOT holds another system's loader."
            : " The firmware refused its boot entry: it starts DOS64 from the disk when no other boot entry does.",
        restart_only ? "\n\n  \x07 The drive letters follow the disk's new partition table when DOS64 starts again."
                     : "\n\n  \x07 To go back to DOS64 without restarting, press F3.");
    paragraph(u, 5, text, u->normal);

    for(;;)
    {
        int key = next_key(u);

        if(key == '\r')
        {
            u->restart = true;
            return SETUP_DONE;
        }

        if(key == KEY_F3 && !restart_only) return SETUP_DONE;
    }
}

int setup_ui(setup_state *s)
{
    static ui u;

    u.s = s;

    // Setup is used with the keyboard, as MS-DOS's was.
    tui_dos64_use_mouse(false);

    if(!tui_dos64_open(&u.screen, s->mono ? &tui_theme_mono : &tui_theme_dos))
    {
        printf("Setup needs a text screen\n");
        return SETUP_ERROR;
    }

    u.normal   = s->mono ? 0x07 : 0x17;
    u.bright   = s->mono ? 0x0F : 0x1F;
    u.selected = 0x70;
    u.status   = 0x70;
    u.warning  = s->mono ? 0x0F : 0x1E;
    u.dim      = s->mono ? 0x07 : 0x18;

    int result = SETUP_STOPPED;

    // The first disk Setup can install on, which SETUP made sure there is; the disk is asked for only when there are
    // several.
    int usable = 0;

    s->disk = -1;

    for(int i = 0; i < s->disk_count; i++)
        if(!s->disks[i].source)
        {
            if(s->disk < 0) s->disk = i;

            usable++;
        }

    enum
    {
        WELCOME,
        DISK,
        WHERE,
        SETTINGS_PAGE,
        CONFIRM,
        INSTALL
    } at = WELCOME;

    for(bool going = true; going;)
    {
        int chosen = 0;

        switch(at)
        {
            case WELCOME:
                chosen = welcome(&u);
                at     = DISK;
                break;
            case DISK:
                chosen = usable > 1 ? choose_disk(&u) : s->disk;

                if(chosen >= 0)
                {
                    s->disk = chosen;
                    setup_scan_disk(s);
                    at = WHERE;
                }
                else if(chosen == CHOSE_BACK)
                    at = WELCOME, chosen = 0;

                break;
            case WHERE:
                chosen = choose_where(&u);

                if(chosen == CHOSE_BACK)
                    at = usable > 1 ? DISK : WELCOME, chosen = 0;
                else
                    at = SETTINGS_PAGE;

                break;
            case SETTINGS_PAGE:
                chosen = settings(&u);

                if(chosen == CHOSE_BACK)
                    at = WHERE, chosen = 0;
                else
                    at = CONFIRM;

                break;
            case CONFIRM:
                chosen = confirm(&u);
                at     = chosen == 1 ? INSTALL : SETTINGS_PAGE;
                break;
            case INSTALL:
            {
                progress_view v = {&u, NULL, -1, 0};
                bool          stopped;
                bool          ok = setup_install(s, show_progress, &v, &stopped);

                result = finished(&u, ok, stopped);
                going  = false;
                break;
            }
        }

        if(chosen == CHOSE_EXIT) going = false;
    }

    tui_dos64_close(&u.screen);

    if(u.restart) dos64_reboot();

    return result;
}