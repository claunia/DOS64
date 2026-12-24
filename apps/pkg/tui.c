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
 * @file tui.c
 * @brief PKG's screens, PKG without a command: the packages by group, searched as one types, marked to install,
 * upgrade or remove, then done together with their progress; and the repositories to add and remove.
 *
 * What PKG says while it works goes to a log, which is shown when it is done, and its progress to a bar, through
 * pkg_out_hook and pkg_progress_hook: the packages are installed and removed by the code of PKG's commands.
 */

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <dos64.h>
#include <tui/dos64.h>
#include <tui/tui.h>

#include "pkg.h"

#define MAX_GROUPS   64
#define GROUPS_WIDTH 15  ///< The groups' frame: room for "Development", and the rest for the packages' table.
#define INFO_ROWS    7
#define LOG_MAX      (64 * 1024)
#define LOG_LINES    512

enum
{
    MARK_NONE,
    MARK_INSTALL,
    MARK_UPGRADE,
    MARK_REMOVE
};

enum
{
    COMMAND_UPDATE = 1,
    COMMAND_EXIT,
    COMMAND_MARK,
    COMMAND_APPLY,
    COMMAND_CLEAR,
    COMMAND_UNSIGNED,
    COMMAND_REPOSITORIES,
    COMMAND_INFO,
    COMMAND_ABOUT
};

/** The groups that are not a package's own. */
enum
{
    GROUP_ALL,
    GROUP_INSTALLED,
    GROUP_UPGRADES,
    GROUP_MARKED,
    GROUP_FIRST_NAMED
};

typedef struct
{
    char              name[PKG_NAME_MAX];
    const pkg_record *record;  ///< When installed.
    const offer      *offer;   ///< The newest a repository has, when one has it.
    int               mark;
} item;

typedef struct
{
    pkg_state *s;
    tui_screen screen;

    item     *items;
    unsigned  item_count;
    unsigned *shown;  ///< The items the group and the search let through, as indexes of items.
    unsigned  shown_count;

    char        groups[MAX_GROUPS][64];
    const char *group_labels[MAX_GROUPS];
    unsigned    group_count;

    tui_table group_table, package_table;
    bool      on_groups;
    char      search[48];
    char      cell[160];

    char  *log;  ///< What PKG said while it worked.
    size_t log_used;

    // While PKG works: a window with what it does and its bar.
    tui_dialog *working;
    char        working_text[96];
} ui;

static ui *active;

// The name's and the versions' columns are as wide as what they hold needs, and the title takes the rest.
static tui_column package_columns[] = {
    {         "",  1, false},
    {     "Name", 10, false},
    {"Installed", 10, false},
    {"Available", 10, false},
    {     "Size",  7,  true},
    {    "Title",  0, false}
};

// ----- Packages

static const char *title_of(const item *it) { return it->offer ? it->offer->entry->title : it->record->manifest.title; }

static const char *group_of(const item *it) { return it->offer ? it->offer->entry->group : it->record->manifest.group; }

static const char *description_of(const item *it)
{ return it->offer ? it->offer->entry->description : it->record->manifest.description; }

static bool upgradable(const item *it)
{ return it->record && it->offer && pkg_version_compare(it->offer->entry->version, it->record->manifest.version) > 0; }

static int by_name(const void *a, const void *b)
{ return pkg_name_compare(((const item *)a)->name, ((const item *)b)->name); }

static item *find_item(ui *u, const char *name)
{
    for(unsigned i = 0; i < u->item_count; i++)
        if(!pkg_name_compare(u->items[i].name, name)) return &u->items[i];

    return NULL;
}

/** The packages installed and those the repositories offer, each once, by name. */
static void build_items(ui *u)
{
    pkg_state *s = u->s;

    free(u->items);
    free(u->shown);
    u->items       = calloc(s->db.count + s->offer_count + 1, sizeof(item));
    u->shown       = calloc(s->db.count + s->offer_count + 1, sizeof(unsigned));
    u->item_count  = 0;
    u->shown_count = 0;

    if(!u->items || !u->shown) return;

    for(uint32_t i = 0; i < s->db.count; i++)
    {
        item *it = &u->items[u->item_count++];

        snprintf(it->name, sizeof(it->name), "%s", s->db.records[i].manifest.name);
        it->record = &s->db.records[i];
        it->offer  = pkg_find_offer(s, it->name);
    }

    for(uint32_t i = 0; i < s->offer_count; i++)
    {
        const char *name = s->offers[i].entry->name;

        if(find_item(u, name)) continue;

        item *it = &u->items[u->item_count++];

        snprintf(it->name, sizeof(it->name), "%s", name);
        it->offer = pkg_find_offer(s, name);
    }

    qsort(u->items, u->item_count, sizeof(item), by_name);

    // The columns fit what they hold, the same whatever group is shown, as far as they leave the title some room: a
    // name takes 8 characters at least, and its heading 4; a version its heading's 9.
    int name = 8, version = 9;

    for(unsigned i = 0; i < u->item_count; i++)
    {
        const item *it = &u->items[i];
        int         n  = (int)strlen(it->name);

        if(n > name) name = n;

        if(it->record && (n = (int)strlen(it->record->manifest.version)) > version) version = n;

        if(it->offer && (n = (int)strlen(it->offer->entry->version)) > version) version = n;
    }

    package_columns[1].width = name < 16 ? name : 16;
    package_columns[2].width = package_columns[3].width = version < 12 ? version : 12;
}

static void build_groups(ui *u)
{
    static const char *const fixed[] = {"All", "Installed", "Upgrades", "Marked"};

    u->group_count = 0;

    for(unsigned i = 0; i < GROUP_FIRST_NAMED; i++) snprintf(u->groups[u->group_count++], 64, "%s", fixed[i]);

    for(unsigned i = 0; i < u->item_count && u->group_count < MAX_GROUPS; i++)
    {
        const char *group = group_of(&u->items[i]);
        bool        there = !group[0];

        for(unsigned g = GROUP_FIRST_NAMED; g < u->group_count && !there; g++)
            there = !dos64_stricmp(u->groups[g], group);

        if(!there) snprintf(u->groups[u->group_count++], 64, "%s", group);
    }

    for(unsigned g = 0; g < u->group_count; g++) u->group_labels[g] = u->groups[g];

    if(u->group_table.selected >= (int)u->group_count) u->group_table.selected = 0;

    u->group_table.rows = u->group_count;
}

/** Whether @p text has @p what, letters in either case. */
static bool contains(const char *text, const char *what)
{
    size_t length = strlen(what);

    for(; *text; text++)
        if(!dos64_strnicmp(text, what, length)) return true;

    return !length;
}

/** The items of the group chosen that the search finds, in name, title or description. */
static void filter(ui *u)
{
    int group = u->group_table.selected;

    u->shown_count = 0;

    if(!u->shown) return;

    for(unsigned i = 0; i < u->item_count; i++)
    {
        const item *it = &u->items[i];
        bool        in = group == GROUP_ALL            ? true
                         : group == GROUP_INSTALLED    ? it->record != NULL
                         : group == GROUP_UPGRADES     ? upgradable(it)
                         : group == GROUP_MARKED       ? it->mark != MARK_NONE
                         : group < (int)u->group_count ? !dos64_stricmp(group_of(it), u->groups[group])
                                                       : true;

        if(in && (contains(it->name, u->search) || contains(title_of(it), u->search) ||
                  contains(description_of(it), u->search)))
            u->shown[u->shown_count++] = i;
    }

    u->package_table.rows = u->shown_count;

    if(u->package_table.selected >= (int)u->shown_count) u->package_table.selected = (int)u->shown_count - 1;

    if(u->package_table.selected < 0 && u->shown_count) u->package_table.selected = 0;

    if(u->package_table.top > u->package_table.selected) u->package_table.top = 0;
}

static item *selected_item(ui *u)
{
    int row = u->package_table.selected;

    return row >= 0 && row < (int)u->shown_count ? &u->items[u->shown[row]] : NULL;
}

/** "12 MB", "340 KB", or "?" when the index does not give the size. */
static void size_text(const item *it, char *out, size_t size)
{
    if(!it->offer || it->offer->entry->crc_only)
        snprintf(out, size, it->offer ? "?" : "");
    else if(it->offer->entry->size >= 10u * 1024 * 1024)
        snprintf(out, size, "%llu MB", (unsigned long long)((it->offer->entry->size + 512 * 1024) >> 20));
    else
        snprintf(out, size, "%llu KB", (unsigned long long)((it->offer->entry->size + 1023) >> 10));
}

// ----- Drawing

static const tui_column group_columns[] = {
    {"", 0, false}
};

static const char *group_cell(void *context, unsigned row, unsigned column)
{
    (void)column;
    return ((ui *)context)->group_labels[row];
}

static const char *package_cell(void *context, unsigned row, unsigned column)
{
    ui         *u  = context;
    const item *it = &u->items[u->shown[row]];

    switch(column)
    {
        case 0:
            return it->mark == MARK_INSTALL ? "+" : it->mark == MARK_UPGRADE ? "^" : it->mark == MARK_REMOVE ? "-" : "";
        case 1:
            return it->name;
        case 2:
            return it->record ? it->record->manifest.version : "";
        case 3:
            return it->offer ? it->offer->entry->version : "";
        case 4:
            size_text(it, u->cell, sizeof(u->cell));
            return u->cell;
        default:
            return title_of(it);
    }
}

static tui_rect groups_rect(const ui *u)
{ return (tui_rect){3, 1, (int)u->screen.rows - 5 - INFO_ROWS - 2, GROUPS_WIDTH - 2}; }

static tui_rect packages_rect(const ui *u)
{
    return (tui_rect){3, GROUPS_WIDTH + 1, (int)u->screen.rows - 5 - INFO_ROWS - 2,
                      (int)u->screen.columns - GROUPS_WIDTH - 2};
}

/** Writes @p text wrapped in @p width columns from @p row; the row after it, at most @p last. */
static int wrap(ui *u, int row, int last, int column, int width, const char *text, uint8_t attribute)
{
    while(*text && row <= last)
    {
        int length = (int)strlen(text), end = length <= width ? length : 0;

        for(int i = 0; i < width && i < length && !end; i++);

        if(!end)
        {
            end = width;

            for(int i = width; i > 0; i--)
                if(text[i] == ' ')
                {
                    end = i;
                    break;
                }
        }

        tui_text(&u->screen, row++, column, width, "", attribute, true);
        tui_text(&u->screen, row - 1, column, end, text, attribute, false);
        text += end;

        while(*text == ' ') text++;
    }

    return row;
}

/** What the selected package is: its versions, where from, its size, group, licenses, needs and description. */
static void draw_info(ui *u)
{
    const tui_theme *t   = u->screen.theme;
    int              top = (int)u->screen.rows - 2 - INFO_ROWS - 1, width = (int)u->screen.columns - 4;
    tui_rect         box = {top, 0, INFO_ROWS + 2, (int)u->screen.columns};
    const item      *it  = selected_item(u);
    char             line[512];

    tui_fill(&u->screen, box, ' ', t->dialog);
    tui_frame(&u->screen, box, t->dialog, false, it ? it->name : "Package", t->dialog_title);

    if(!it)
    {
        tui_text(&u->screen, top + 1, 2, width, "No package is shown: change the group or the search.", t->dialog,
                 false);
        return;
    }

    char size[24], needs[256] = "";

    size_text(it, size, sizeof(size));

    const pkg_dependency *depends = it->offer ? it->offer->entry->depends : it->record->manifest.depends;
    uint32_t              count   = it->offer ? it->offer->entry->depend_count : it->record->manifest.depend_count;

    for(uint32_t i = 0; i < count; i++)
        snprintf(needs + strlen(needs), sizeof(needs) - strlen(needs), "%s%s%s%s", i ? ", " : "", depends[i].name,
                 depends[i].relation == PKG_ANY ? "" : " ", depends[i].relation == PKG_ANY ? "" : depends[i].version);

    snprintf(line, sizeof(line), "%s%s%s%s%s%s%s", title_of(it), it->record ? "   Installed: " : "",
             it->record ? it->record->manifest.version : "", it->offer ? "   Available: " : "",
             it->offer ? it->offer->entry->version : "", it->offer ? " from " : "",
             it->offer ? it->offer->from->name : "");
    tui_text(&u->screen, top + 1, 2, width, line, t->dialog, false);

    bool freedos = it->offer ? it->offer->entry->kind == PKG_KIND_FREEDOS : it->record->kind == PKG_KIND_FREEDOS;

    snprintf(line, sizeof(line), "%s%s%s   Group: %s   Needs: %s", freedos ? "FreeDOS's" : "DOS64's",
             size[0] ? ", " : "", size, group_of(it)[0] ? group_of(it) : "none", needs[0] ? needs : "nothing");
    tui_text(&u->screen, top + 2, 2, width, line, t->dialog, false);

    const char *licenses = it->offer ? it->offer->entry->licenses : it->record->manifest.licenses;

    snprintf(line, sizeof(line), "Licenses: %s", licenses[0] ? licenses : "not given");
    tui_text(&u->screen, top + 3, 2, width, line, t->dialog, false);
    wrap(u, top + 4, top + INFO_ROWS, 2, width, description_of(it), t->dialog);
}

static void draw(ui *u, const tui_menu_bar *bar)
{
    const tui_theme *t       = u->screen.theme;
    int              columns = (int)u->screen.columns;
    tui_rect         groups = groups_rect(u), packages = packages_rect(u);
    char             line[96];
    unsigned         marked = 0;

    for(unsigned i = 0; i < u->item_count; i++) marked += u->items[i].mark != MARK_NONE;

    tui_fill(&u->screen, (tui_rect){1, 0, (int)u->screen.rows - 2, columns}, ' ', t->desktop);
    tui_menu_bar_draw(&u->screen, bar, -1, false);
    tui_text(&u->screen, 0, columns - 15, 14, "DOS64 Packages", t->menu_bar, false);

    // The search, which typing changes.
    snprintf(line, sizeof(line), "Search: %s_", u->search);
    tui_text(&u->screen, 1, 1, columns - 2, line, t->desktop, true);
    snprintf(line, sizeof(line), "%u of %u packages, %u marked", u->shown_count, u->item_count, marked);
    tui_text(&u->screen, 1, columns - 1 - (int)strlen(line), (int)strlen(line), line, t->desktop, false);

    tui_frame(&u->screen, (tui_rect){groups.row - 1, 0, groups.rows + 2, GROUPS_WIDTH}, t->dialog, u->on_groups,
              "Groups", t->dialog_title);
    tui_table_draw(&u->screen, groups, &u->group_table, u->on_groups);
    tui_frame(&u->screen, (tui_rect){packages.row - 1, GROUPS_WIDTH, packages.rows + 2, columns - GROUPS_WIDTH},
              t->dialog, !u->on_groups, "Packages", t->dialog_title);
    tui_table_draw(&u->screen, packages, &u->package_table, !u->on_groups);
    draw_info(u);
    tui_status(&u->screen, "Space=Mark  Enter=Info  F9=Apply  F5=Update  Tab=Switch  Alt=Menu  Esc=Exit");
}

// ----- While PKG works

static void log_add(ui *u, const char *text)
{
    size_t length = strlen(text);

    if(!u->log || u->log_used + length + 1 > LOG_MAX) return;

    memcpy(u->log + u->log_used, text, length + 1);
    u->log_used += length;
}

static void show_working(ui *u)
{
    if(!u->working) return;

    u->working->controls[0].label = u->working_text;
    tui_dialog_draw(&u->screen, u->working);
    tui_flush(&u->screen);
}

static void out_hook(const char *text)
{
    ui *u = active;

    // A line that ends one written over, as "Installing X: done" does after its progress, starts afresh.
    while(*text == '\r') text++;

    log_add(u, text);

    // The last line said, as what is being done.
    const char *start = text;

    while(*start == '\n') start++;

    size_t length = strcspn(start, "\n");

    if(length)
    {
        snprintf(u->working_text, sizeof(u->working_text), "%.*s", (int)length, start);
        show_working(u);
    }
}

static void progress_hook(const char *what, uint64_t done, uint64_t total)
{
    ui *u = active;

    if(!u->working) return;

    snprintf(u->working_text, sizeof(u->working_text), "%s", what);
    u->working->controls[1].value   = done;
    u->working->controls[1].maximum = total ? total : 1;
    show_working(u);
}

/** Shows the window of PKG's work, titled @p title, until end_work(). */
static uint16_t *begin_work(ui *u, tui_dialog *dialog, tui_control controls[2], const char *title)
{
    controls[0] = (tui_control){.kind = TUI_LABEL, .row = 1, .column = 2, .width = 56, .label = ""};
    controls[1] = (tui_control){.kind = TUI_PROGRESS, .row = 3, .column = 2, .width = 56, .maximum = 1};
    *dialog     = (tui_dialog){.title    = title,
                               .row      = -1,
                               .column   = -1,
                               .rows     = 6,
                               .columns  = 62,
                               .controls = controls,
                               .count    = 2,
                               .focus    = -1};

    u->working         = dialog;
    u->working_text[0] = '\0';
    u->log_used        = 0;

    if(u->log) u->log[0] = '\0';

    uint16_t *saved = tui_dialog_show(&u->screen, dialog);

    tui_flush(&u->screen);
    return saved;
}

static void end_work(ui *u, uint16_t *saved)
{
    tui_dialog_hide(&u->screen, u->working, saved);
    u->working = NULL;
}

/** Shows the log in a window to read, titled @p title, when PKG said anything. */
static void show_log(ui *u, const char *title)
{
    static const char *lines[LOG_LINES];
    unsigned           count = 0;
    char              *copy  = u->log && u->log_used ? strdup(u->log) : NULL;

    if(!copy) return;

    for(char *line = strtok(copy, "\n"); line && count < LOG_LINES; line = strtok(NULL, "\n"))
    {
        // A line written over by a carriage return shows its last part.
        char *last = strrchr(line, '\r');

        lines[count++] = last ? last + 1 : line;
    }

    tui_control controls[2];

    controls[0]            = (tui_control){.kind = TUI_LIST, .row = 0, .column = 1, .width = 70, .height = 14};
    controls[0].items      = lines;
    controls[0].count      = count;
    controls[1]            = (tui_control){.kind = TUI_BUTTON, .row = 15, .column = 32, .label = "OK", .id = 1};
    controls[1].is_default = controls[1].is_cancel = true;

    tui_dialog dialog = {.title    = title,
                         .row      = -1,
                         .column   = -1,
                         .rows     = 18,
                         .columns  = 74,
                         .controls = controls,
                         .count    = 2,
                         .focus    = 1};

    tui_dialog_run(&u->screen, &dialog);
    free(copy);
}

/** Reads the repositories and the records again, with what it says logged, and the packages from them. */
static void reload(ui *u, bool refresh)
{
    tui_dialog  dialog;
    tui_control controls[2];
    uint16_t   *saved = begin_work(u, &dialog, controls, refresh ? "Updating" : "Reading the repositories");

    snprintf(u->working_text, sizeof(u->working_text), "Reading the repositories' indexes...");
    show_working(u);
    pkg_reload(u->s, refresh);
    end_work(u, saved);
    build_items(u);
    build_groups(u);
    filter(u);
}

// ----- Marking and applying

static void mark(ui *u, item *it)
{
    if(!it) return;

    if(!it->record)
        it->mark = it->mark == MARK_INSTALL ? MARK_NONE : MARK_INSTALL;
    else if(upgradable(it))
        it->mark = it->mark == MARK_NONE ? MARK_UPGRADE : it->mark == MARK_UPGRADE ? MARK_REMOVE : MARK_NONE;
    else
        it->mark = it->mark == MARK_REMOVE ? MARK_NONE : MARK_REMOVE;

    // DOS64 itself is upgraded, never removed.
    if(it->mark == MARK_REMOVE && !pkg_name_compare(it->name, PKG_SYSTEM))
    {
        it->mark = MARK_NONE;
        tui_message(&u->screen, "DOS64", "DOS64 itself can be upgraded, but not removed.", "OK", false);
    }
}

static void apply(ui *u)
{
    const char **install  = calloc(u->item_count + 1, sizeof(char *));
    char       **remove   = calloc(u->item_count + 1, sizeof(char *));
    unsigned     installs = 0, removes = 0;
    char         text[1024] = "";

    for(unsigned i = 0; install && remove && i < u->item_count; i++)
    {
        item *it = &u->items[i];

        if(it->mark == MARK_INSTALL || it->mark == MARK_UPGRADE) install[installs++] = it->name;

        if(it->mark == MARK_REMOVE) remove[removes++] = it->name;
    }

    if(!installs && !removes)
    {
        tui_message(&u->screen, "Apply", "No package is marked: Space marks the selected one.", "OK", false);
        free(install);
        free(remove);
        return;
    }

    if(installs) strcat(text, "Install or upgrade:");

    for(unsigned i = 0; i < installs && strlen(text) < 400; i++) snprintf(text + strlen(text), 64, " %s", install[i]);

    if(removes) snprintf(text + strlen(text), sizeof(text) - strlen(text), "%sRemove:", installs ? "\n" : "");

    for(unsigned i = 0; i < removes && strlen(text) < 800; i++) snprintf(text + strlen(text), 64, " %s", remove[i]);

    strcat(text, "\nThe packages they need are installed with them.");

    if(tui_message(&u->screen, "Apply", text, "&Apply|Cancel", false) != 0)
    {
        free(install);
        free(remove);
        return;
    }

    tui_dialog  dialog;
    tui_control controls[2];
    uint16_t   *saved  = begin_work(u, &dialog, controls, "Applying");
    int         result = PKG_EXIT_DONE;

    // Removed first, so that what is installed after has the room, as PKG's commands do one after the other.
    u->s->yes = true;

    if(removes) result = pkg_remove_names(remove, (int)removes);

    if(installs && result == PKG_EXIT_DONE) result = pkg_install_names(install, installs);

    u->s->yes = false;
    end_work(u, saved);
    free(install);
    free(remove);
    show_log(u, result == PKG_EXIT_DONE ? "Done" : "Not all done");

    // What is installed now, the marks gone.
    reload(u, false);
}

// ----- Repositories

static void add_repository(ui *u)
{
    char        name[PKG_NAME_MAX] = "", location[PKG_PATH_MAX] = "";
    tui_control controls[] = {
        {.kind = TUI_LABEL, .row = 1, .column = 2, .label = "&Name:"},
        {.kind = TUI_FIELD, .row = 1, .column = 13, .width = 20, .text = name, .size = sizeof(name)},
        {.kind = TUI_LABEL, .row = 3, .column = 2, .label = "&Location:"},
        {.kind = TUI_FIELD, .row = 3, .column = 13, .width = 54, .text = location, .size = sizeof(location)},
        {.kind   = TUI_LABEL,
         .row    = 5,
         .column = 2,
         .label  = "A directory, an http:// or https:// address, or FreeDOS's FDNPKG.CFG"},
        {.kind = TUI_CHECK, .row = 7, .column = 2, .label = "&Debug packages, installed with PKG INSTALL /DEBUG"},
        {.kind = TUI_BUTTON, .row = 9, .column = 22, .label = "OK", .id = 1, .is_default = true},
        {.kind = TUI_BUTTON, .row = 9, .column = 36, .label = "Cancel", .id = 2, .is_cancel = true},
    };
    tui_dialog dialog = {.title    = "Add a Repository",
                         .row      = -1,
                         .column   = -1,
                         .rows     = 12,
                         .columns  = 72,
                         .controls = controls,
                         .count    = 8,
                         .focus    = 1};

    if(tui_dialog_run(&u->screen, &dialog) != 1) return;

    bool debug = controls[5].checked;

    u->log_used = 0;

    if(u->log) u->log[0] = '\0';

    if(!pkg_add_repository(name, location, debug)) show_log(u, "Not added");
}

static void repositories(ui *u)
{
    for(int selected = 0;;)
    {
        static char        texts[MAX_REPOSITORIES][PKG_NAME_MAX + PKG_PATH_MAX + 24];
        static const char *items[MAX_REPOSITORIES];
        pkg_state         *s = u->s;

        for(int i = 0; i < s->repository_count; i++)
        {
            const repository *r = &s->repositories[i];

            snprintf(texts[i], sizeof(texts[i]), "%-14s %-9s %-5s %s", r->name,
                     !r->loaded    ? "unusable"
                     : r->verified ? "signed"
                                   : "unsigned",
                     r->debug ? "debug" : "", r->location);
            items[i] = texts[i];
        }

        tui_control controls[] = {
            {.kind     = TUI_LIST,
             .row      = 0,
             .column   = 1,
             .width    = 70,
             .height   = 12,
             .items    = items,
             .count    = (unsigned)s->repository_count,
             .selected = selected},
            {.kind = TUI_BUTTON, .row = 13, .column = 14, .label = "&Add...", .id = 1},
            {.kind = TUI_BUTTON, .row = 13, .column = 30, .label = "&Remove", .id = 2},
            {.kind       = TUI_BUTTON,
             .row        = 13,
             .column     = 46,
             .label      = "Close",
             .id         = 3,
             .is_default = true,
             .is_cancel  = true},
        };
        tui_dialog dialog = {.title    = "Repositories",
                             .row      = -1,
                             .column   = -1,
                             .rows     = 16,
                             .columns  = 74,
                             .controls = controls,
                             .count    = 4,
                             .focus    = 0};
        int        chosen = tui_dialog_run(&u->screen, &dialog);

        selected = controls[0].selected;

        if(chosen == 1)
            add_repository(u);
        else if(chosen == 2 && selected >= 0 && selected < s->repository_count)
        {
            char question[96];

            snprintf(question, sizeof(question), "Take the repository %s out of the list?",
                     s->repositories[selected].name);

            if(tui_message(&u->screen, "Remove", question, "&Remove|Cancel", false) == 0)
            {
                u->log_used = 0;

                if(u->log) u->log[0] = '\0';

                if(!pkg_remove_repository(s->repositories[selected].name)) show_log(u, "Not removed");
            }
        }
        else
            break;

        // The list as PKG.INI has it now, with the indexes read again.
        reload(u, false);
    }
}

// ----- The screen

static void show_info(ui *u)
{
    item *it = selected_item(u);
    char  text[1400];

    if(!it) return;

    snprintf(text, sizeof(text), "%s\n\n%.1100s", title_of(it), description_of(it));
    tui_message(&u->screen, it->name, text, "OK", false);
}

static int command_of(ui *u, const tui_menu_bar *bar, const tui_event *e)
{
    if(tui_menu_opens(bar, e)) return tui_menu_run(&u->screen, bar, e);

    if(e->kind != TUI_EVENT_KEY) return 0;

    switch(e->key)
    {
        case TUI_KEY_F1 + 4:
            return COMMAND_UPDATE;
        case TUI_KEY_F1 + 8:
            return COMMAND_APPLY;
        case ' ':
            return COMMAND_MARK;
        case '\r':
            return COMMAND_INFO;
        case 'X':
            return e->modifiers & TUI_MOD_ALT ? COMMAND_EXIT : 0;
        default:
            return 0;
    }
}

int pkg_tui(pkg_state *s)
{
    static ui u;

    tui_menu_item file_items[] = {
        {"&Update the repositories",    "F5",       COMMAND_UPDATE,                  0},
        {        "&Repositories...",    NULL, COMMAND_REPOSITORIES,                  0},
        {                        "",    NULL,                    0, TUI_ITEM_SEPARATOR},
        {                   "E&xit", "Alt+X",         COMMAND_EXIT,                  0},
    };
    tui_menu_item package_items[] = {
        {           "&Mark or unmark", "Space",     COMMAND_MARK,                  0},
        {              "&Information", "Enter",     COMMAND_INFO,                  0},
        {          "&Apply the marks",    "F9",    COMMAND_APPLY,                  0},
        {          "&Clear the marks",    NULL,    COMMAND_CLEAR,                  0},
        {                          "",    NULL,                0, TUI_ITEM_SEPARATOR},
        {"Use &unsigned repositories",    NULL, COMMAND_UNSIGNED,                  0},
    };
    tui_menu_item help_items[] = {
        {"&About PKG...", NULL, COMMAND_ABOUT, 0}
    };
    tui_menu menus[] = {
        {    "&File",    file_items, 4},
        {"&Packages", package_items, 6},
        {    "&Help",    help_items, 1}
    };
    tui_menu_bar bar = {menus, 3, 0};

    u.s   = s;
    u.log = malloc(LOG_MAX);

    if(u.log) u.log[0] = '\0';

    u.group_table   = (tui_table){group_columns, 1, 0, group_cell, &u, false, 0, 0, 0};
    u.package_table = (tui_table){package_columns, 6, 0, package_cell, &u, true, 0, 0, 0};
    active          = &u;

    if(!tui_dos64_open(&u.screen, &tui_theme_dos))
    {
        pkg_out("The screen cannot be used: PKG /? tells its commands\n");
        return PKG_EXIT_ERROR;
    }

    pkg_out_hook      = out_hook;
    pkg_progress_hook = progress_hook;
    reload(&u, false);

    // What reading the repositories said, as a repository not used.
    if(u.log_used) show_log(&u, "Repositories");

    for(bool going = u.items && u.shown; going;)
    {
        filter(&u);
        package_items[5].flags = s->allow_unsigned ? TUI_ITEM_CHECKED : 0;
        draw(&u, &bar);
        tui_flush(&u.screen);

        tui_event e;

        if(!tui_event_next(&u.screen, &e, true)) continue;

        tui_rect groups = groups_rect(&u), packages = packages_rect(&u);
        int      command = command_of(&u, &bar, &e);

        switch(command)
        {
            case COMMAND_EXIT:
                going = false;
                break;
            case COMMAND_UPDATE:
                reload(&u, true);

                if(u.log_used) show_log(&u, "Updated");

                break;
            case COMMAND_MARK:
                if(!u.on_groups) mark(&u, selected_item(&u));

                break;
            case COMMAND_INFO:
                if(!u.on_groups) show_info(&u);

                break;
            case COMMAND_APPLY:
                apply(&u);
                break;
            case COMMAND_CLEAR:
                for(unsigned i = 0; i < u.item_count; i++) u.items[i].mark = MARK_NONE;

                break;
            case COMMAND_UNSIGNED:
                s->allow_unsigned = !s->allow_unsigned;
                reload(&u, false);

                if(u.log_used) show_log(&u, "Repositories");

                break;
            case COMMAND_REPOSITORIES:
                repositories(&u);
                break;
            case COMMAND_ABOUT:
                tui_message(&u.screen, "About PKG",
                            "PKG installs, upgrades and removes DOS64's packages\nand FreeDOS's, from repositories on "
                            "any drive or the network.\n\nPKG /? tells its commands.",
                            "OK", false);
                break;
            default:
                if(e.kind == TUI_EVENT_KEY && (e.key == '\t' || e.key == TUI_KEY_BACKTAB))
                    u.on_groups = !u.on_groups;
                else if(e.kind == TUI_EVENT_KEY && e.key == 27)
                {
                    // Esc clears the search, and leaves when there is none.
                    if(u.search[0])
                        u.search[0] = '\0';
                    else
                        going = false;
                }
                else if(e.kind == TUI_EVENT_KEY && e.key == 8)
                {
                    size_t length = strlen(u.search);

                    if(length) u.search[length - 1] = '\0';
                }
                else if(e.kind == TUI_EVENT_KEY && e.key >= 0x21 && e.key < 0x7F && !(e.modifiers & TUI_MOD_ALT) &&
                        strlen(u.search) + 1 < sizeof(u.search))
                {
                    // Typing searches the names, titles and descriptions.
                    size_t length = strlen(u.search);

                    u.search[length]         = (char)e.key;
                    u.search[length + 1]     = '\0';
                    u.package_table.selected = 0;
                    u.package_table.top      = 0;
                }
                else if(e.kind == TUI_EVENT_MOUSE && e.pressed && e.column < GROUPS_WIDTH)
                {
                    u.on_groups = true;
                    tui_table_event(&u.group_table, groups, &e, true);
                }
                else if(e.kind == TUI_EVENT_MOUSE && e.pressed)
                {
                    u.on_groups = false;
                    tui_table_event(&u.package_table, packages, &e, true);
                }
                else if(u.on_groups)
                {
                    int was = u.group_table.selected;

                    tui_table_event(&u.group_table, groups, &e, true);

                    if(u.group_table.selected != was) u.package_table.selected = 0, u.package_table.top = 0;
                }
                else
                    tui_table_event(&u.package_table, packages, &e, true);

                break;
        }
    }

    pkg_out_hook      = NULL;
    pkg_progress_hook = NULL;
    tui_dos64_close(&u.screen);
    free(u.items);
    free(u.shown);
    free(u.log);
    return PKG_EXIT_DONE;
}