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
 * @file view.c
 * @brief MAXVIEW's desktop: its two windows, each the drives or a folder, split into a tree and the folder or not.
 *
 * As ViewMAX's: the top window starts split, the current drive's tree on its left and its folder on the right, and the
 * bottom one shows the drives. Opening a drive or a folder shows it in the same window; closing goes up a level, and
 * from a drive's root back to the drives. Its icons are MAXVIEW's own drawings (D229).
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <dos64.h>
#include <sapphire/control.h>
#include <sapphire/draw.h>

#include "commands.h"
#include "event.h"
#include "fs.h"
#include "icons.h"
#include "ops.h"
#include "panes.h"
#include "password.h"
#include "peicon.h"
#include "view.h"

#define TREE_W    226  ///< The left of a split window.
#define TREE_STEP 24  ///< Pixels a level of the tree is indented.
#define LINE      ui_line_h  ///< A tree row's height: the system font's line height (D269).

/* ----- Sapphire drawing helpers (D402): the surface carries the sap_handle and sap_surface the sap_draw_*
 * bindings draw through, in the system theme's true colours (D269). */

/** The transparent colour, for text backgrounds that leave what is under them (sap_draw_text's transparent background). */
#define TRANS ((sap_colour){0, 0, 0, 0})

/** Links @p obj into its parent's child list, after @p prev (NULL for first). */
static void link_child(sap_object *parent, sap_object *obj, sap_object *prev)
{
    obj->next = NULL;

    if(prev)
        prev->next = obj;
    else
        parent->child = obj;

    parent->last = obj;
}

#define KEY_TAB       0x0F09
#define KEY_SHIFT_TAB 0x0F00
#define KEY_ENTER     0x1C0D
#define KEY_ESC       0x011B
#define KEY_SPACE     0x3920
#define KEY_UP        0x4800
#define KEY_DOWN      0x5000
#define KEY_LEFT      0x4B00
#define KEY_RIGHT     0x4D00
#define KEY_HOME      0x4700
#define KEY_END       0x4F00
#define KEY_PGUP      0x4900
#define KEY_PGDN      0x5100
#define KEY_CTRL_PGUP 0x8400
#define KEY_CTRL_PGDN 0x7600
#define KEY_F5        0x3F00
#define KEY_ALT_F4    0x6B00
#define KEY_ALT_F5    0x6C00
#define KEY_PLUS      0x4E2B
#define KEY_MINUS     0x4A2D

static void present(view *v, sap_rect r)
{
    if(v->u->present) v->u->present(r);
}

// ----- What windows show

static void load_contents(contents *c)
{
    // A folder that cannot be read shows only its New Folder.
    if(c->drives)
        fs_drives(&c->items);
    else
        fs_folder(c->path, c->wildcard, &c->items);

    items_sort(&c->items, c->order);

    if(c->focus >= c->items.count) c->focus = c->items.count ? c->items.count - 1 : 0;
}

/** Reads what the window shows again, and its tree. */
static void refresh(view_window *w)
{
    load_contents(&w->c);

    if(w->split && !w->c.drives)
    {
        char root[4] = {w->c.path[0], ':', '\\', '\0'};

        tree_load(&w->tree, root);
        w->tree_bar = tree_find(&w->tree, w->c.path);

        if(w->tree_bar < 0) w->tree_bar = 0;

        w->tree_focus = w->tree_bar;
    }
}

static void show_folder(view_window *w, const char *path)
{
    // A folder with a password asks for it before it is opened (D239).
    pw_folder(path);
    snprintf(w->c.path, sizeof(w->c.path), "%s", path);
    w->c.drives = false;
    w->c.focus  = 0;
    w->c.top    = 0;
    refresh(w);
}

static void show_drives(view_window *w)
{
    w->c.drives = true;
    w->c.focus  = 0;
    w->c.top    = 0;
    w->split    = false;
    load_contents(&w->c);
}

void view_init(view *v, ui *u)
{
    memset(v, 0, sizeof(*v));
    v->u     = u;
    v->full  = -1;
    v->prefs = (view_prefs){true, true, true, false, true, 3};

    /* The two windows fill the desktop below the menu bar, one over the other (D253). */
    sap_rect desk = sap_desktop_rect(u->g->h);

    if(desk.w <= 0 || desk.h <= 0)
        desk = (sap_rect){0, UI_MENU_HEIGHT, SCREEN_WIDTH, SCREEN_HEIGHT - UI_MENU_HEIGHT};

    int gap = 8;
    int h   = (desk.h - 3 * gap) / 2;

    v->win[0].r = (sap_rect){desk.x + gap, desk.y + gap, desk.w - 2 * gap, h};
    v->win[1].r = (sap_rect){desk.x + gap, desk.y + 2 * gap + h, desk.w - 2 * gap, h};

    for(int i = 0; i < 2; i++)
    {
        snprintf(v->win[i].c.wildcard, sizeof(v->win[i].c.wildcard), "*.*");
        v->win[i].tree.list = fs_subfolders;
        v->win[i].tree.show = fs_shown_folder;
    }

    char current[VIEW_PATH];

    fs_current(0, current, sizeof(current));
    v->win[0].split = true;
    show_folder(&v->win[0], current);
    show_drives(&v->win[1]);
}

// ----- Layout

static sap_rect window_rect(const view *v, int i)
{ return v->win[i].r; }

static bool visible(const view *v, int i) { (void)v; (void)i; return true; }

static grid contents_grid(sap_rect area, const contents *c);
static int  tree_width(const view_window *w);
static void close_level(view_window *w);

/** The title and the information line of window @p i, as its panes show them. */
static void title_info(view *v, int i, char *title, size_t title_size, char *info, size_t info_size)
{
    view_window *w = &v->win[i];
    contents    *c = &w->c;

    if(c->drives)
        snprintf(title, title_size, "Disk Drives:");
    else
    {
        // The folder as it is shown: names the code page does not spell by their aliases.
        char shown[VIEW_PATH], wildcard[sizeof(c->wildcard)];

        fs_shown_path(c->path, shown, sizeof(shown));
        fs_screen_text(c->wildcard, wildcard, sizeof(wildcard));
        snprintf(title, title_size, "%s%s%s", shown, shown[0] && shown[strlen(shown) - 1] == '\\' ? "" : "\\",
                 wildcard);
    }

    if(c->drives)
        info[0] = '\0';
    else
        items_info(&c->items, c->order, !w->split, info, info_size);
}

/** The content areas of window @p i's panes, in desktop coordinates: the tree's on the left of a split
 *  window, the contents' filling the rest. The host's window frame is around them (D253). */
static void pane_areas(view *v, int i, sap_rect *tree, sap_rect *contents)
{
    view_window *w = &v->win[i];
    sap_rect     area = w->r;

    /* Before the host's window is open, the whole place is content. */
    if(w->sw)
    {
        sap_rect c = sap_window_content(v->u->g->h, w->sw);
        area = (sap_rect){w->r.x + c.x, w->r.y + c.y, c.w, c.h};
    }

    if(w->split)
    {
        *tree     = (sap_rect){area.x, area.y, TREE_W, area.h};
        *contents = (sap_rect){area.x + TREE_W + 1, area.y, area.w - TREE_W - 1, area.h};
    }
    else
    {
        *tree     = (sap_rect){0, 0, 0, 0};
        *contents = area;
    }
}

/** Gives the host's window of @p i what its panes show: the title, the information line and the scroll
 *  bars of the focused pane. The host repaints only what changed (D253). */
static void sync_window(view *v, int i)
{
    view_window *w = &v->win[i];

    if(!w->sw) return;

    sap_handle *h = v->u->g->h;
    char        title[VIEW_PATH + 32], info[128];
    sap_rect    tree, contents;

    title_info(v, i, title, sizeof(title), info, sizeof(info));
    pane_areas(v, i, &tree, &contents);

    sap_window_set_title(h, w->sw, title);
    sap_window_set_info(h, w->sw, info);

    /* The scroll bars drive the focused pane (D253): the tree's when the window is split and its tree has
     *  the selection frame, the contents' otherwise. */
    w->bars_tree = panes_bars_tree(w->split, v->active == i, v->tree_side);

    if(w->bars_tree)
    {
        sap_window_set_vscroll(h, w->sw, (sap_scroll){w->tree.count, tree.h / LINE, w->tree_top});
        sap_window_set_hscroll(h, w->sw, (sap_scroll){tree_width(w), tree.w / 8, w->tree_left});
    }
    else
    {
        grid g = contents_grid(contents, &w->c);

        sap_window_set_vscroll(h, w->sw,
                               (sap_scroll){grid_total_rows(&g, w->c.items.count), g.rows, w->c.top});
        sap_window_set_hscroll(h, w->sw, (sap_scroll){0, 0, 0});
    }
}

static grid contents_grid(sap_rect area, const contents *c) { return grid_make(area, c->text); }

/** The longest line of the tree, in characters, for its horizontal scroll bar. */
static int tree_width(const view_window *w)
{
    int widest = 0;

    for(int i = 0; i < w->tree.count; i++)
    {
        int n = w->tree.nodes[i].depth * (TREE_STEP / 8) + 4 + (int)strlen(w->tree.nodes[i].shown);

        if(n > widest) widest = n;
    }

    return widest;
}

// ----- Icons, MAXVIEW's own drawings

static void join_path(char *out, size_t size, const char *path, const char *name);

/* ----- Program icons from .icon sections (D344). */

/** Finds the cache slot for @p path, loading the icons on first use.
 *  Returns the slot, or NULL when the file has no usable icons. */
static view_icon_cache_entry *icon_cache_find(view *v, const char *path)
{
    /* Looks for an existing slot. */
    for(int i = 0; i < VIEW_ICON_CACHE; i++)
        if(v->icon_cache[i].path[0] && strcmp(v->icon_cache[i].path, path) == 0)
            return v->icon_cache[i].icons.count > 0 ? &v->icon_cache[i] : NULL;

    /* Finds a free slot; recycles the first when full. */
    int slot = -1;
    for(int i = 0; i < VIEW_ICON_CACHE; i++)
        if(!v->icon_cache[i].path[0]) { slot = i; break; }
    if(slot < 0) slot = 0;

    view_icon_cache_entry *e = &v->icon_cache[slot];

    /* Frees any previous icons in the slot. */
    pe_icon_set_free(&e->icons);
    e->tried = true;
    snprintf(e->path, sizeof(e->path), "%s", path);

    /* Tries to load the icons from the file. */
    pe_icon_load(path, &e->icons);

    return e->icons.count > 0 ? e : NULL;
}

/** Draws a program's icon from its .icon section, or returns false when it has none (D344).
 *  Selects the best icon for the cell size: a PNG of the exact size, then an SVG,
 *  then the nearest PNG scaled. */
static bool draw_pe_icon(view *v, const item *it, int x, int y)
{
    /* Only for applications, and only when showing a folder (not the drives). */
    if(it->kind != ITEM_APPLICATION) return false;

    view_window *w = &v->win[v->active];
    if(w->c.drives) return false;

    /* Builds the full path. */
    char path[VIEW_PATH];
    join_path(path, sizeof(path), w->c.path, it->name);

    view_icon_cache_entry *e = icon_cache_find(v, path);
    if(!e) return false;

    surface *g  = v->u->g;
    sap_handle *sh = g->h;
    sap_surface *ss = g->screen;

    /* The icon cell's drawing area, matching the hand-drawn icons' size. */
    int icon_w = 28, icon_h = 22;

    /* Selects the best icon for this size (D344). */
    const pe_icon_entry *icon = pe_icon_select(&e->icons, icon_w, icon_h);
    if(!icon) return false;

    if(icon->kind == PE_ICON_KIND_SVG)
        sap_draw_svg(sh, ss, (const char *)icon->data, icon->size, x + 2, y + 1, icon_w, icon_h);
    else
        sap_draw_png(sh, ss, icon->data, icon->size, x + 2, y + 1, icon_w, icon_h);

    return true;
}

static void draw_item_icon(view *v, const item *it, int x, int y, bool inverted)
{
    surface *g   = v->u->g;
    sap_handle  *sh  = g->h;
    sap_surface *ss  = g->screen;
    sap_colour   ci = inverted ? SAP_WHITE : SAP_BLACK;
    sap_colour   cp = inverted ? SAP_BLACK : SAP_WHITE;

    switch(it->kind)
    {
        case ITEM_NEW_FOLDER:
        case ITEM_FOLDER:
            // A folder: its tab, then its body.
            sap_draw_fill(sh, ss, (sap_rect){x + 2, y + 4, 10, 4}, cp);
            sap_draw_frame(sh, ss, (sap_rect){x + 2, y + 4, 10, 4}, 1, ci);
            sap_draw_fill(sh, ss, (sap_rect){x + 2, y + 7, 28, 16}, cp);
            sap_draw_frame(sh, ss, (sap_rect){x + 2, y + 7, 28, 16}, 1, ci);
            break;
        case ITEM_APPLICATION:
            // A program's own icon from its .icon section, or MAXVIEW's drawing (D344).
            if(!draw_pe_icon(v, it, x, y))
                icons_draw(g, view_icon_set(v, it), false, x, y, inverted);
            break;
        case ITEM_DOCUMENT:
            icons_draw(g, view_icon_set(v, it), true, x, y, inverted);
            break;
        case ITEM_DRIVE:
            sap_draw_fill(sh, ss, (sap_rect){x + 2, y + 2, 28, 20}, cp);
            sap_draw_frame(sh, ss, (sap_rect){x + 2, y + 2, 28, 20}, 1, ci);
            sap_draw_text(sh, ss, NULL, x + 5, y + 4, it->name, 1, ci, TRANS);

            switch(it->drive_type)
            {
                case DRIVE_DISKETTE:  // Its slot and its latch.
                    sap_draw_hline(sh, ss, x + 8, y + 14, 16, ci);
                    sap_draw_fill(sh, ss, (sap_rect){x + 14, y + 15, 4, 4}, ci);
                    break;
                case DRIVE_CDROM:  // A disc.
                    sap_draw_circle(sh, ss, x + 20, y + 13, 6, ci);
                    sap_draw_disc(sh, ss, x + 20, y + 13, 1, ci);
                    break;
                case DRIVE_NETWORK:  // Two computers joined.
                    sap_draw_frame(sh, ss, (sap_rect){x + 8, y + 12, 6, 5}, 1, ci);
                    sap_draw_frame(sh, ss, (sap_rect){x + 20, y + 12, 6, 5}, 1, ci);
                    sap_draw_hline(sh, ss, x + 13, y + 14, 8, ci);
                    break;
                case DRIVE_RAM:  // A chip's legs.
                    sap_draw_fill(sh, ss, (sap_rect){x + 10, y + 11, 12, 7}, ci);
                    for(int i = 0; i < 4; i++) sap_draw_vline(sh, ss, x + 11 + i * 3, y + 18, 2, ci);
                    break;
                case DRIVE_HARD_DISK:  // Its light and its grille.
                    sap_draw_fill(sh, ss, (sap_rect){x + 6, y + 17, 3, 2}, ci);
                    for(int i = 0; i < 8; i++) sap_draw_vline(sh, ss, x + 14 + i * 2, y + 16, 3, ci);
                    break;
            }
            break;
    }
}

static const char *drive_label(drive_kind k)
{
    static const char *const labels[] = {"DISKETTE", "HARD DISK", "CD-ROM", "NETWORK", "RAM DISK"};

    return labels[k];
}

/** A name cut to @p chars characters, its end marked with ~ when cut. */
static size_t cut(const char *name, size_t chars, char *out)
{
    size_t n = strlen(name);

    if(n <= chars)
    {
        memcpy(out, name, n + 1);
        return n;
    }

    memcpy(out, name, chars - 1);
    out[chars - 1] = '~';
    out[chars]     = '\0';
    return chars;
}

static void format_date(uint32_t when, char *out, size_t size)
{
    static const char *const months[] = {"Jan", "Feb", "Mar", "Apr", "May", "Jun",
                                         "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"};
    int                      month    = (int)(when >> 21 & 0x0F);

    if(!when || month < 1 || month > 12)
    {
        snprintf(out, size, "%-15s", "");
        return;
    }

    snprintf(out, size, "%02u-%s-%02u %02u:%02u", when >> 16 & 0x1F, months[month - 1], (1980 + (when >> 25)) % 100,
             when >> 11 & 0x1F, when >> 5 & 0x3F);
}

static void draw_contents(view *v, sap_rect area, view_window *w, bool frame)
{
    contents *c    = &w->c;
    grid      g    = contents_grid(area, c);
    surface *gs = v->u->g;
    sap_handle  *sh = gs->h;
    sap_surface *ss = gs->screen;
    sap_colour   paper = v->u->theme.paper;
    sap_colour   black = SAP_BLACK;
    sap_colour   white = SAP_WHITE;

    sap_draw_fill(sh, ss, (sap_rect){area.x, area.y, area.w, area.h}, paper);
    sap_draw_clip(sh, ss, (sap_rect){area.x, area.y, area.w, area.h});

    for(int i = c->top * g.columns; i < c->items.count && i < (c->top + g.rows + 1) * g.columns; i++)
    {
        const item *it   = &c->items.items[i];
        sap_rect    cell = grid_cell(&g, i, c->top);
        char        label[ITEM_NAME];

        if(c->text)
        {
            // A line: name, size, date and time, and the attributes when the window is whole.
            char size[24], date[24], line[160];
            int  name_w = (cell.w / 8) - (w->split ? 31 : 37);

            if(name_w < 8) name_w = 8;

            cut(it->shown, (size_t)name_w, label);

            if(it->kind == ITEM_FOLDER || it->kind == ITEM_NEW_FOLDER || it->kind == ITEM_DRIVE)
                snprintf(size, sizeof(size), "%s", it->kind == ITEM_DRIVE ? drive_label(it->drive_type) : "");
            else
                items_thousands(it->size, size, sizeof(size));

            format_date(it->when, date, sizeof(date));

            int n = snprintf(line, sizeof(line), "%-*s %13s  %s", name_w, label, size,
                             it->kind == ITEM_DRIVE || it->kind == ITEM_NEW_FOLDER ? "" : date);

            if(!w->split && it->kind != ITEM_DRIVE && it->kind != ITEM_NEW_FOLDER && n > 0 &&
               (size_t)n < sizeof(line) - 8)
                snprintf(line + n, sizeof(line) - (size_t)n, "  %c%c%c", it->attributes & 0x20 ? 'a' : '-',
                         it->attributes & 0x10 ? 'd' : '-', it->attributes & 0x01 ? 'r' : '-');

            sap_draw_text(sh, ss, NULL, cell.x + 4, cell.y + (cell.h - ui_line_h) / 2, line, strlen(line), black, TRANS);

            if(it->selected) sap_draw_invert(sh, ss, (sap_rect){cell.x, cell.y, cell.w, cell.h});
        }
        else
        {
            int x = cell.x + (cell.w - 32) / 2, y = cell.y + 3;

            draw_item_icon(v, it, x, y, it->selected);

            const char *name = it->kind == ITEM_DRIVE ? drive_label(it->drive_type) : it->shown;
            size_t      n    = cut(name, (size_t)(cell.w / 8), label);
            int         label_w = 0;
            sap_draw_text_measure(sh, NULL, label, n, &label_w, NULL);
            int         lx   = cell.x + (cell.w - label_w) / 2;

            if(it->selected) sap_draw_fill(sh, ss, (sap_rect){lx - 1, y + 27, label_w + 2, 10}, black);

            sap_draw_text(sh, ss, NULL, lx, y + 28, label, n,
                          it->selected ? white : black, TRANS);
        }

        if(frame && i == c->focus)
        {
            sap_rect r = c->text ? cell : (sap_rect){cell.x + 2, cell.y + 1, cell.w - 4, cell.h - 2};

            for(int x = r.x; x < r.x + r.w; x += 2)
            {
                sap_draw_pixel(sh, ss, x, r.y, black);
                sap_draw_pixel(sh, ss, x, r.y + r.h - 1, black);
            }

            for(int y = r.y; y < r.y + r.h; y += 2)
            {
                sap_draw_pixel(sh, ss, r.x, y, black);
                sap_draw_pixel(sh, ss, r.x + r.w - 1, y, black);
            }
        }
    }

    sap_draw_unclip(sh, ss);
}

/** Whether node @p i has a later sibling: its parent's vertical line goes on under it. */
static bool sibling_after(const tree *t, int i, int depth)
{
    for(int k = i + 1; k < t->count; k++)
    {
        if(t->nodes[k].depth < depth) return false;
        if(t->nodes[k].depth == depth) return true;
    }

    return false;
}

static void draw_tree(view *v, sap_rect area, view_window *w, bool frame)
{
    surface *g    = v->u->g;
    sap_handle  *sh   = g->h;
    sap_surface *ss   = g->screen;
    sap_colour   paper = v->u->theme.paper;
    sap_colour   black = SAP_BLACK;
    sap_colour   white = SAP_WHITE;
    int          rows = area.h / LINE;

    sap_draw_fill(sh, ss, (sap_rect){area.x, area.y, area.w, area.h}, paper);
    sap_draw_clip(sh, ss, (sap_rect){area.x, area.y, area.w, area.h});

    for(int i = w->tree_top; i < w->tree.count && i < w->tree_top + rows + 1; i++)
    {
        const tree_node *n = &w->tree.nodes[i];
        int              y = area.y + (i - w->tree_top) * LINE, x0 = area.x + 4 - w->tree_left * 8;
        int              x = x0 + n->depth * TREE_STEP;

        // The lines that join each folder to its parent's.
        for(int d = 1; d <= n->depth; d++)
        {
            int lx = x0 + (d - 1) * TREE_STEP + 12;

            if(d == n->depth)
            {
                sap_draw_vline(sh, ss, lx, y, sibling_after(&w->tree, i, d) ? LINE : LINE / 2, black);
                sap_draw_hline(sh, ss, lx, y + LINE / 2, TREE_STEP - 12 + 24, black);
            }
            else if(sibling_after(&w->tree, i, d))
                sap_draw_vline(sh, ss, lx, y, LINE, black);
        }

        char marker[4] = "   ";

        if(n->has_children) snprintf(marker, sizeof(marker), "[%c]", n->open ? '-' : '+');

        sap_draw_text(sh, ss, NULL, x, y, marker, 3, black,
                      n->has_children ? white : TRANS);

        int      tx   = x + 24 + (n->depth ? 12 : 0);
        int      name_w = 0;
        sap_draw_text_measure(sh, NULL, n->shown, strlen(n->shown), &name_w, NULL);
        sap_rect text = {tx - 1, y, name_w + 2, LINE};

        sap_draw_fill(sh, ss, (sap_rect){text.x, text.y, text.w, text.h}, white);
        sap_draw_text(sh, ss, NULL, tx, y, n->shown, strlen(n->shown), black, TRANS);

        // The selection bar on the folder the right shows, the frame where the keys are.
        if(i == w->tree_bar) sap_draw_invert(sh, ss, (sap_rect){area.x, y, area.w, LINE});

        if(frame && i == w->tree_focus)
        {
            sap_colour dot = i == w->tree_bar ? white : black;

            for(int k = 0; k < area.w; k += 2)
            {
                sap_draw_pixel(sh, ss, area.x + k, y, dot);
                sap_draw_pixel(sh, ss, area.x + k, y + LINE - 1, dot);
            }
        }
    }

    sap_draw_unclip(sh, ss);
}

static void draw_window(view *v, int i)
{
    view_window *w = &v->win[i];
    sap_handle  *h = v->u->g->h;
    sap_rect     tree, contents;

    if(!w->sw) return;

    /* The host draws the desktop and the frame; the program draws only the panes' contents, clipped to
     * the window's content area (D253). */
    pane_areas(v, i, &tree, &contents);

    sap_draw_set_window(h, w->sw);

    bool active = v->active == i;

    if(w->split)
    {
        draw_tree(v, tree, w, active && v->tree_side);
        sap_draw_vline(h, v->u->g->screen, contents.x - 1, contents.y, contents.h, v->u->theme.shadow);
    }

    draw_contents(v, contents, w, active && (!w->split || !v->tree_side));

    sap_rect c = sap_window_content(h, w->sw);
    sap_draw_flush(h, (sap_rect){w->r.x + c.x, w->r.y + c.y, c.w, c.h});
    sap_draw_clear_window(h);
}

void view_draw(view *v)
{
    /* The host draws the desktop's pattern and the windows' frames; this draws the panes' contents and
     * syncs what the frames show (D253). Both windows share this program's surface, so the lower one is
     * drawn first: where they overlap, what shows must be the top one's content (D253). */
    int order[2] = {1 - v->ztop, v->ztop};

    for(int k = 0; k < 2; k++)
    {
        int i = order[k];

        if(visible(v, i) && v->win[i].sw)
        {
            sync_window(v, i);
            draw_window(v, i);
        }
    }
}

/** The desktop's window that is @p sw, or -1. */
static int window_index(const view *v, const sap_window *sw)
{
    for(int i = 0; i < 2; i++)
        if(v->win[i].sw == sw) return i;

    return -1;
}

void view_windows_open(view *v)
{
    sap_handle *h = v->u->g->h;

    /* The bottom window first: new windows go on top, and the top window is the active one (D253). */
    for(int i = 1; i >= 0; i--)
    {
        view_window *w = &v->win[i];

        w->sw = sap_window_create(h, window_rect(v, i), "");

        if(!w->sw) continue;

        sap_window_show(h, w->sw, true);
        sync_window(v, i);
    }

    /* The last window created is the top one (D253). */
    v->ztop = v->win[0].sw ? 0 : 1;

    /* A window the saved state had whole fills the desktop (D253). */
    if(v->full >= 0 && v->win[v->full].sw)
    {
        sap_window_zoom(h, v->win[v->full].sw);
        v->win[v->full].r = sap_desktop_rect(h);
    }

    view_draw(v);
}

void view_window_event(view *v, const sap_event *e)
{
    int i = window_index(v, e->window);

    if(i < 0) return;

    view_window *w = &v->win[i];

    switch(e->kind)
    {
        case SAP_EVENT_MOVED:
            w->r = e->rect;
            view_draw(v);
            break;

        case SAP_EVENT_SIZED:
            w->r = e->rect;

            /* Whether the window fills the desktop now, for Save preferences (D253). */
            v->full = panes_full_after(sap_desktop_rect(v->u->g->h), e->rect, v->full, i);

            view_draw(v);
            break;

        case SAP_EVENT_TOPPED:
            /* The topped window takes the selection frame, as a press in it does (D253). */
            v->active    = i;
            v->tree_side = false;
            v->ztop      = i;
            view_draw(v);
            break;

        case SAP_EVENT_CLOSED:
            /* The close box and Alt+F4 go up a level, as ViewMAX's did (D253). */
            close_level(w);
            view_draw(v);
            break;

        case SAP_EVENT_SCROLLED:
        {
            /* The host moved the bar itself and names the part and the new first line in the rectangle
             * (D253); the pane the bars drive is the one the last sync gave them. */
            int part  = e->rect.x;
            int first = e->rect.y;

            if(w->bars_tree)
            {
                if(panes_part_vertical(part))
                    w->tree_top = first;
                else
                    w->tree_left = first;
            }
            else if(panes_part_vertical(part))
                w->c.top = first;

            view_draw(v);
            break;
        }

        default:
            break;
    }
}

// ----- Acting on items

static void deselect(contents *c)
{
    for(int i = 0; i < c->items.count; i++) c->items.items[i].selected = false;
}

static void join_path(char *out, size_t size, const char *path, const char *name)
{
    size_t n = strlen(path);

    snprintf(out, size, "%s%s%s", path, n && path[n - 1] == '\\' ? "" : "\\", name);
}

/** The New Folder dialog, and the folder made. */
static void new_folder(view *v, view_window *w)
{
    static sap_object root, field_obj, btn_cancel, btn_ok;
    static sap_field  name;

    memset(&name, 0, sizeof(name));
    name.max = 28;

    memset(&root, 0, sizeof(root));
    root.kind = SAP_OBJ_BOX;
    root.text = "New Folder";
    root.w    = 300;
    root.h    = 44;

    sap_object *prev = NULL;

    memset(&field_obj, 0, sizeof(field_obj));
    field_obj.kind  = SAP_OBJ_FIELD;
    field_obj.flags = SAP_OBJ_FLAG_SELECTABLE;
    field_obj.x = 16; field_obj.y = 12; field_obj.w = 260; field_obj.h = 20;
    field_obj.text  = "Name:";
    field_obj.value = (uintptr_t)&name;
    link_child(&root, &field_obj, prev); prev = &field_obj;

    memset(&btn_cancel, 0, sizeof(btn_cancel));
    btn_cancel.kind  = SAP_OBJ_BUTTON;
    btn_cancel.flags = SAP_OBJ_FLAG_SELECTABLE | SAP_OBJ_FLAG_EXIT;
    btn_cancel.text  = "&Cancel";
    btn_cancel.w = 70; btn_cancel.h = 20;
    btn_cancel.x = 300 - 70 - 70 - 16; btn_cancel.y = 44 - 28;
    btn_cancel.value = 0;
    link_child(&root, &btn_cancel, prev); prev = &btn_cancel;

    memset(&btn_ok, 0, sizeof(btn_ok));
    btn_ok.kind  = SAP_OBJ_BUTTON;
    btn_ok.flags = SAP_OBJ_FLAG_SELECTABLE | SAP_OBJ_FLAG_DEFAULT | SAP_OBJ_FLAG_EXIT;
    btn_ok.text  = "&OK";
    btn_ok.w = 60; btn_ok.h = 20;
    btn_ok.x = 300 - 60 - 8; btn_ok.y = 44 - 28;
    btn_ok.value = 1;
    link_child(&root, &btn_ok, prev);

    if(sap_dialog_run(v->u->g->h, &root) != 1 || !name.length) return;

    char path[VIEW_PATH + ITEM_NAME], typed[ITEM_NAME];

    // The name typed is in the code page; DOS64 takes names in UTF-8.
    fs_typed_text(name.text, typed, sizeof(typed));
    join_path(path, sizeof(path), w->c.path, typed);

    if(dos64_mkdir(path) < 0)
        sap_dialog_alert(v->u->g->h, SAP_ICON_STOP, "The folder cannot be made: a file or\nfolder of that name may be there.", "&OK",
                 0);

    refresh(w);
}

/** Opens the item in the selection frame of window @p i's contents. */
static void open_item(view *v, int i)
{
    view_window *w = &v->win[i];

    if(w->c.focus >= w->c.items.count) return;

    item *it = &w->c.items.items[w->c.focus];
    char  path[VIEW_PATH + ITEM_NAME];

    switch(it->kind)
    {
        case ITEM_DRIVE:
            snprintf(path, sizeof(path), "%c:\\", 'A' + it->drive - 1);
            show_folder(w, path);
            break;
        case ITEM_FOLDER:
            join_path(path, sizeof(path), w->c.path, it->name);
            show_folder(w, path);
            break;
        case ITEM_NEW_FOLDER:
            new_folder(v, w);
            break;
        default:
            ops_run_item(v, it);
            break;
    }
}

/** Goes up a level: from a drive's root to the drives, in a whole window. */
static void close_level(view_window *w)
{
    if(w->c.drives) return;

    char  *slash = strrchr(w->c.path, '\\');
    size_t n     = strlen(w->c.path);

    if(n <= 3)
    {
        show_drives(w);
        return;
    }

    char up[VIEW_PATH];

    snprintf(up, sizeof(up), "%.*s", (int)(slash - w->c.path), w->c.path);

    // "C:" back to "C:\".
    if(strlen(up) == 2) strcat(up, "\\");

    show_folder(w, up);
}

// ----- Keys and the mouse

/** Moves the selection frame of the contents to @p to, scrolled into view. */
static void move_focus(view *v, int i, int to)
{
    view_window *w = &v->win[i];
    sap_rect     tree, contents;

    pane_areas(v, i, &tree, &contents);

    grid g = contents_grid(contents, &w->c);

    if(to < 0) to = 0;
    if(to >= w->c.items.count) to = w->c.items.count - 1;
    if(to < 0) return;

    w->c.focus = to;
    w->c.top   = grid_scroll_to(&g, w->c.top, to);
}

static void move_tree(view *v, int i, int to)
{
    view_window *w = &v->win[i];
    sap_rect     tree, contents;

    pane_areas(v, i, &tree, &contents);

    int rows = tree.h / LINE;

    if(rows < 1) rows = 1;

    if(to < 0) to = 0;
    if(to >= w->tree.count) to = w->tree.count - 1;

    w->tree_focus = to;

    if(to < w->tree_top) w->tree_top = to;
    if(to >= w->tree_top + rows) w->tree_top = to - rows + 1;
}

/** Shows the folder of tree node @p node in the window's right. */
static void tree_choose(view_window *w, int node)
{
    char path[VIEW_PATH];

    tree_path(&w->tree, node, path, sizeof(path));
    pw_folder(path);
    snprintf(w->c.path, sizeof(w->c.path), "%s", path);
    w->c.focus  = 0;
    w->c.top    = 0;
    w->tree_bar = node;
    load_contents(&w->c);
}

static bool tree_key(view *v, view_window *w, const event *e)
{
    sap_rect tree, contents;
    int      rows;
    bool     alt = e->shift & INPUT_ALT;

    pane_areas(v, v->active, &tree, &contents);

    rows = tree.h / LINE;
    if(rows < 1) rows = 1;

    switch(e->key)
    {
        case KEY_UP:
            move_tree(v, v->active, w->tree_focus - 1);
            return true;
        case KEY_DOWN:
            move_tree(v, v->active, w->tree_focus + 1);
            return true;
        case KEY_PGUP:
            move_tree(v, v->active, w->tree_focus - rows);
            return true;
        case KEY_PGDN:
            move_tree(v, v->active, w->tree_focus + rows);
            return true;
        case KEY_HOME:
            move_tree(v, v->active, 0);
            return true;
        case KEY_END:
            move_tree(v, v->active, w->tree.count - 1);
            return true;
        case KEY_LEFT:
        case KEY_CTRL_PGDN:
            if(w->tree_left) w->tree_left--;
            return true;
        case KEY_RIGHT:
        case KEY_CTRL_PGUP:
            w->tree_left++;
            return true;
        case KEY_ENTER:
        case KEY_SPACE:
            tree_choose(w, w->tree_focus);
            return true;
    }

    // + and - show and hide a level, with Alt all of them.
    char c = (char)(e->key & 0xFF);

    if(c == '+' || e->key == KEY_PLUS || (alt && (e->key >> 8) == 0x0D))
    {
        tree_open(&w->tree, w->tree_focus, alt);
        return true;
    }

    if(c == '-' || e->key == KEY_MINUS || (alt && (e->key >> 8) == 0x0C))
    {
        tree_close(&w->tree, w->tree_focus);

        if(w->tree_bar > w->tree_focus) w->tree_bar = tree_find(&w->tree, w->c.path);
        if(w->tree_bar < 0)
        {
            w->tree_bar = w->tree_focus;
            tree_choose(w, w->tree_focus);
        }
        return true;
    }

    return false;
}

static bool contents_key(view *v, view_window *w, const event *e)
{
    sap_rect tree, contents;

    pane_areas(v, v->active, &tree, &contents);

    grid g = contents_grid(contents, &w->c);
    int  f = w->c.focus;

    switch(e->key)
    {
        case KEY_LEFT:
            move_focus(v, v->active, f - 1);
            return true;
        case KEY_RIGHT:
            move_focus(v, v->active, f + 1);
            return true;
        case KEY_UP:
            move_focus(v, v->active, f - g.columns);
            return true;
        case KEY_DOWN:
            move_focus(v, v->active, f + g.columns);
            return true;
        case KEY_PGUP:
            move_focus(v, v->active, f - g.columns * g.rows);
            return true;
        case KEY_PGDN:
            move_focus(v, v->active, f + g.columns * g.rows);
            return true;
        case KEY_HOME:
            move_focus(v, v->active, 0);
            return true;
        case KEY_END:
            move_focus(v, v->active, w->c.items.count - 1);
            return true;
        case KEY_SPACE:
            if(f < w->c.items.count) w->c.items.items[f].selected = !w->c.items.items[f].selected;
            return true;
        case KEY_ESC:
            // Nothing selected any more.
            for(int i = 0; i < w->c.items.count; i++) w->c.items.items[i].selected = false;
            return true;
        case KEY_ENTER:
            open_item(v, v->active);
            return true;
    }

    return false;
}

/** Moves the frame to the next window or half, as Tab does, or the previous one. */
static void next_place(view *v, int step)
{
    // The places in turn: the top window's tree and contents, the bottom's.
    int places[4][2], n = 0, at = 0;

    for(int i = 0; i < 2; i++)
    {
        if(!visible(v, i)) continue;

        if(v->win[i].split)
        {
            if(v->active == i && v->tree_side) at = n;
            places[n][0]   = i;
            places[n++][1] = 1;
        }

        if(v->active == i && !(v->win[i].split && v->tree_side)) at = n;
        places[n][0]   = i;
        places[n++][1] = 0;
    }

    at           = (at + step + n) % n;
    v->active    = places[at][0];
    v->tree_side = places[at][1];

    /* The host draws the top window's frame as the active one, so the window the keys go to is topped (D253). */
    if(v->win[v->active].sw) sap_window_top(v->u->g->h, v->win[v->active].sw);
}

/** Zooms window @p i to the whole desktop or back to its own size; the host sends SAP_EVENT_SIZED with the
 *  new rectangle (D253). */
static void resize(view *v, int i)
{
    v->full = v->full == i ? -1 : i;

    if(v->win[i].sw) sap_window_zoom(v->u->g->h, v->win[i].sw);
}

void view_draw(view *v);

/** A rubber rectangle from @p x0, @p y0 while the button is down: the items it touches are selected. */
static void rubber(view *v, view_window *w, sap_rect area, int x0, int y0, bool add)
{
    surface *g    = v->u->g;
    sap_handle  *sh   = g->h;
    sap_surface *ss   = g->screen;
    sap_rect     r    = {x0, y0, 1, 1};
    grid         gr   = contents_grid(area, &w->c);

    /* Its outline is inverted, and inverted again to take it away. The host resets the drawing clip at
     * every wait, so the window's is set again after each event (D253). */
    for(bool down = true; down;)
    {
        event e;

        event_next(v->u->g->h, &e, 1000);

        if(e.kind != EVENT_MOVE && e.kind != EVENT_RELEASE) continue;

        sap_draw_set_window(sh, w->sw);
        sap_draw_clip(sh, ss, (sap_rect){area.x, area.y, area.w, area.h});
        sap_draw_invert(sh, ss, (sap_rect){r.x, r.y, r.w, 1});
        sap_draw_invert(sh, ss, (sap_rect){r.x, r.y + r.h - 1, r.w, 1});
        sap_draw_invert(sh, ss, (sap_rect){r.x, r.y + 1, 1, r.h - 2});
        sap_draw_invert(sh, ss, (sap_rect){r.x + r.w - 1, r.y + 1, 1, r.h - 2});

        int x1 = e.x, y1 = e.y;

        r    = (sap_rect){x0 < x1 ? x0 : x1, y0 < y1 ? y0 : y1, abs(x1 - x0) + 1, abs(y1 - y0) + 1};
        down = e.kind != EVENT_RELEASE;

        if(down)
        {
            sap_draw_invert(sh, ss, (sap_rect){r.x, r.y, r.w, 1});
            sap_draw_invert(sh, ss, (sap_rect){r.x, r.y + r.h - 1, r.w, 1});
            sap_draw_invert(sh, ss, (sap_rect){r.x, r.y + 1, 1, r.h - 2});
            sap_draw_invert(sh, ss, (sap_rect){r.x + r.w - 1, r.y + 1, 1, r.h - 2});
        }

        sap_draw_unclip(sh, ss);
        present(v, area);
    }

    sap_draw_clear_window(sh);

    if(!add) deselect(&w->c);

    for(int i = 0; i < w->c.items.count; i++)
        if(sap_rect_intersect(grid_cell(&gr, i, w->c.top), r).w > 0) w->c.items.items[i].selected = true;
}

/// The mouse pointers: a hand while icons are dragged, as ViewMAX's, and the arrow. Screen masks, then cursor masks.
static const uint16_t hand_pointer[32]  = {0xF3FF, 0xE1FF, 0xE1FF, 0xE1FF, 0xE1FF, 0xE049, 0xE000, 0x8000,
                                           0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x8001, 0xC003, 0xE007,
                                           0x0C00, 0x1200, 0x1200, 0x1200, 0x1200, 0x13B6, 0x1249, 0x7249,
                                           0x9249, 0x9001, 0x9001, 0x8001, 0x4002, 0x2004, 0x1008, 0x0FF0};
static const uint16_t arrow_pointer[32] = {0x3FFF, 0x1FFF, 0x0FFF, 0x07FF, 0x03FF, 0x01FF, 0x00FF, 0x007F,
                                           0x003F, 0x001F, 0x01FF, 0x10FF, 0x30FF, 0xF87F, 0xF87F, 0xFC3F,
                                           0x0000, 0x4000, 0x6000, 0x7000, 0x7800, 0x7C00, 0x7E00, 0x7F00,
                                           0x7F80, 0x7C00, 0x6C00, 0x4600, 0x0600, 0x0300, 0x0300, 0x0000};

/** Where icons dropped at @p x, @p y are copied: a folder or drive icon there, else the folder of the window there. */
static bool drop_target(view *v, int x, int y, char *out, size_t size)
{
    for(int i = 0; i < 2; i++)
    {
        if(!visible(v, i) || !sap_rect_contains(window_rect(v, i), x, y)) continue;

        view_window *w = &v->win[i];
        sap_rect     tree, contents;

        pane_areas(v, i, &tree, &contents);

        if(w->split && sap_rect_contains(tree, x, y))
        {
            int node = w->tree_top + (y - tree.y) / LINE;

            if(node >= w->tree.count) return false;

            tree_path(&w->tree, node, out, size);
            return true;
        }

        grid g  = contents_grid(contents, &w->c);
        int  at = grid_at(&g, w->c.top, w->c.items.count, x, y);

        if(at >= 0 && w->c.items.items[at].kind == ITEM_FOLDER)
        {
            join_path(out, size, w->c.path, w->c.items.items[at].name);
            return true;
        }

        if(at >= 0 && w->c.items.items[at].kind == ITEM_DRIVE)
        {
            fs_current(w->c.items.items[at].drive, out, size);
            return true;
        }

        if(w->c.drives) return false;

        snprintf(out, size, "%s", w->c.path);
        return true;
    }

    return false;
}

/**
 * After a press on an icon: when the pointer moves away with the button down, the icons are dragged, the pointer a
 * hand, and copied where they are dropped. False when the button came up first: a click.
 */
static bool drag(view *v, int x0, int y0)
{
    for(;;)
    {
        event e;

        event_next(v->u->g->h, &e, 1000);

        if(e.kind == EVENT_RELEASE) return false;

        if(e.kind != EVENT_MOVE || (abs(e.x - x0) < 4 && abs(e.y - y0) < 4)) continue;

        break;
    }

    dos64_mouse_graphics_cursor(8, 0, hand_pointer);

    event e;

    do event_next(v->u->g->h, &e, 1000);
    while(e.kind != EVENT_RELEASE);

    dos64_mouse_graphics_cursor(0, 0, arrow_pointer);

    char target[VIEW_PATH];

    // Dropped back on the folder they are in, they stay.
    if(drop_target(v, e.x, e.y, target, sizeof(target)) && view_folder(v) && strcmp(target, view_folder(v)))
        ops_copy_to(v, target);

    return true;
}

/** A press in the contents of window @p i: select, Shift adds, a double click opens, empty space a rubber rectangle. */
static void press_contents(view *v, int i, sap_rect area, const event *e)
{
    view_window *w  = &v->win[i];
    grid         g  = contents_grid(area, &w->c);
    int          at = grid_at(&g, w->c.top, w->c.items.count, e->x, e->y);

    v->active    = i;
    v->tree_side = false;

    if(at < 0)
    {
        rubber(v, w, area, e->x, e->y, e->shift & INPUT_SHIFT);
        return;
    }

    w->c.focus = at;

    if(e->kind == EVENT_DOUBLE)
    {
        deselect(&w->c);
        open_item(v, i);
        return;
    }

    if(e->shift & INPUT_SHIFT)
        w->c.items.items[at].selected = !w->c.items.items[at].selected;
    else if(!w->c.items.items[at].selected)
    {
        deselect(&w->c);
        w->c.items.items[at].selected = true;
    }

    // Held and moved, the selected icons are dragged; let go at once, the click chooses the one icon.
    view_draw(v);

    if(w->c.items.items[at].kind != ITEM_NEW_FOLDER && drag(v, e->x, e->y)) return;

    if(!(e->shift & INPUT_SHIFT))
    {
        deselect(&w->c);
        w->c.items.items[at].selected = true;
    }
}

static void press_tree(view *v, int i, sap_rect area, const event *e)
{
    view_window *w    = &v->win[i];
    int          node = w->tree_top + (e->y - area.y) / LINE;

    v->active    = i;
    v->tree_side = true;

    if(node >= w->tree.count) return;

    w->tree_focus = node;

    // The [+] or [-]: a click a level, a double click all of them.
    int marker = area.x + 4 - w->tree_left * 8 + w->tree.nodes[node].depth * TREE_STEP;

    if(e->x >= marker && e->x < marker + 24 && w->tree.nodes[node].has_children)
    {
        if(w->tree.nodes[node].open && e->kind != EVENT_DOUBLE)
            tree_close(&w->tree, node);
        else
            tree_open(&w->tree, node, e->kind == EVENT_DOUBLE);

        int bar = tree_find(&w->tree, w->c.path);

        w->tree_bar = bar >= 0 ? bar : node;
        return;
    }

    if(e->kind == EVENT_DOUBLE || e->kind == EVENT_PRESS) tree_choose(w, node);
}

/** A press in a window's contents. The host's window manager has already taken the frame's parts — close
 *  and size boxes, title and scroll bars — and names the window the press is for (D253). */
static bool press(view *v, const event *e)
{
    int i = -1;

    /* The host names the window; without one (the desktop, or an old host), hit-tests the windows' places. */
    if(e->window)
        for(int k = 0; k < 2; k++)
            if(v->win[k].sw == e->window) i = k;

    if(i < 0)
        for(int k = 0; k < 2; k++)
            if(visible(v, k) && sap_rect_contains(window_rect(v, k), e->x, e->y)) { i = k; break; }

    if(i < 0) return false;

    view_window *w = &v->win[i];
    sap_rect     tree, contents;

    pane_areas(v, i, &tree, &contents);

    if(w->split && sap_rect_contains(tree, e->x, e->y))
        press_tree(v, i, tree, e);
    else if(sap_rect_contains(contents, e->x, e->y))
        press_contents(v, i, contents, e);
    else
        v->active = i;  /* The divider between the panes: the window takes the frame, nothing else. */

    return true;
}

bool view_event(view *v, const event *e)
{
    view_window *w = &v->win[v->active];

    if(e->kind == EVENT_PRESS || e->kind == EVENT_DOUBLE)
    {
        if(!press(v, e)) return false;

        view_draw(v);
        return true;
    }

    if(e->kind != EVENT_KEY) return false;

    bool done = true;

    if(e->key == KEY_TAB && !(e->shift & INPUT_SHIFT))
        next_place(v, 1);
    else if(e->key == KEY_SHIFT_TAB || (e->key == KEY_TAB && (e->shift & INPUT_SHIFT)))
        next_place(v, -1);
    else if(e->key == KEY_F5)
        refresh(w);
    /* Alt+F4 and Alt+F5 are the host's: they close and zoom the top window and arrive as SAP_EVENT_CLOSED
     * and SAP_EVENT_SIZED (D253). */
    else if(w->split && v->tree_side)
        done = tree_key(v, w, e);
    else
        done = contents_key(v, w, e);

    if(done) view_draw(v);

    return done;
}

static void wildcards(view *v, view_window *w)
{
    static sap_object root, field_obj, btn_cancel, btn_ok;
    static sap_field  field;
    static char       shown[80];

    // The wildcard is kept in UTF-8, as the names it is matched with, and typed and shown in the code page.
    fs_screen_text(w->c.wildcard, shown, sizeof(shown));

    memset(&field, 0, sizeof(field));
    field.max = 12;
    snprintf(field.text, sizeof(field.text), "%s", shown);
    field.length = (int)strlen(field.text);
    field.cursor = field.length;
    memcpy(shown, field.text, sizeof(shown));

    memset(&root, 0, sizeof(root));
    root.kind = SAP_OBJ_BOX;
    root.text = "Display by Wildcard";
    root.w    = 260;
    root.h    = 44;

    sap_object *prev = NULL;

    memset(&field_obj, 0, sizeof(field_obj));
    field_obj.kind  = SAP_OBJ_FIELD;
    field_obj.flags = SAP_OBJ_FLAG_SELECTABLE;
    field_obj.x = 16; field_obj.y = 12; field_obj.w = 220; field_obj.h = 20;
    field_obj.text  = "&Wildcards:";
    field_obj.value = (uintptr_t)&field;
    link_child(&root, &field_obj, prev); prev = &field_obj;

    memset(&btn_cancel, 0, sizeof(btn_cancel));
    btn_cancel.kind  = SAP_OBJ_BUTTON;
    btn_cancel.flags = SAP_OBJ_FLAG_SELECTABLE | SAP_OBJ_FLAG_EXIT;
    btn_cancel.text  = "&Cancel";
    btn_cancel.w = 70; btn_cancel.h = 20;
    btn_cancel.x = 260 - 70 - 70 - 16; btn_cancel.y = 44 - 28;
    btn_cancel.value = 0;
    link_child(&root, &btn_cancel, prev); prev = &btn_cancel;

    memset(&btn_ok, 0, sizeof(btn_ok));
    btn_ok.kind  = SAP_OBJ_BUTTON;
    btn_ok.flags = SAP_OBJ_FLAG_SELECTABLE | SAP_OBJ_FLAG_DEFAULT | SAP_OBJ_FLAG_EXIT;
    btn_ok.text  = "&OK";
    btn_ok.w = 60; btn_ok.h = 20;
    btn_ok.x = 260 - 60 - 8; btn_ok.y = 44 - 28;
    btn_ok.value = 1;
    link_child(&root, &btn_ok, prev);

    if(sap_dialog_run(v->u->g->h, &root) != 1) return;

    char typed[sizeof(w->c.wildcard)];

    fs_field_name(field.length ? field.text : "*.*", shown, w->c.wildcard, typed, sizeof(typed));
    snprintf(w->c.wildcard, sizeof(w->c.wildcard), "%s", typed);
    load_contents(&w->c);
}

void view_command(view *v, int command)
{
    view_window *w = &v->win[v->active];

    switch(command)
    {
        case CMD_CLOSE:
            close_level(w);
            break;
        case CMD_RESIZE:
            resize(v, v->active);
            break;
        case CMD_REFRESH:
            refresh(w);
            break;
        case CMD_TREE:
            if(w->split)
            {
                w->split     = false;
                v->tree_side = false;
            }
            else if(!w->c.drives)
            {
                w->split = true;
                refresh(w);
            }
            break;
        case CMD_TEXT:
        case CMD_ICONS:
            w->c.text = command == CMD_TEXT;
            w->c.top  = 0;
            break;
        case CMD_NAME:
        case CMD_TYPE:
        case CMD_SIZE:
        case CMD_DATE:
            w->c.order = (item_order)(command - CMD_NAME);
            items_sort(&w->c.items, w->c.order);
            break;
        case CMD_WILDCARDS:
            wildcards(v, w);
            break;
    }

    view_draw(v);
}

void view_refresh_all(view *v)
{
    for(int i = 0; i < 2; i++) refresh(&v->win[i]);
}

int view_chosen(view *v, item **out, int max)
{
    view_window *w = &v->win[v->active];
    int          n = 0;

    if(w->split && v->tree_side) return 0;

    for(int i = 0; i < w->c.items.count && n < max; i++)
        if(w->c.items.items[i].selected && w->c.items.items[i].kind != ITEM_NEW_FOLDER) out[n++] = &w->c.items.items[i];

    if(!n && w->c.focus < w->c.items.count && w->c.items.items[w->c.focus].kind != ITEM_NEW_FOLDER && max)
        out[n++] = &w->c.items.items[w->c.focus];

    return n;
}

const char *view_folder(view *v) { return v->win[v->active].c.drives ? NULL : v->win[v->active].c.path; }

const char *view_other_folder(view *v)
{
    view_window *w = &v->win[1 - v->active];

    return w->c.drives ? NULL : w->c.path;
}

void view_go_to(view *v, const char *folder, const char *name)
{
    view_window *w = &v->win[v->active];

    show_folder(w, folder);
    deselect(&w->c);

    for(int i = 0; i < w->c.items.count; i++)
        if(!strcmp(w->c.items.items[i].name, name))
        {
            w->c.items.items[i].selected = true;
            move_focus(v, v->active, i);
        }

    v->tree_side = false;
}

int view_icon_set(const view *v, const item *it)
{
    if(!v->apps) return ICONS_GENERIC;

    const app *a =
        it->kind == ITEM_DOCUMENT ? apps_for_document(v->apps, it->name) : apps_find(v->apps, it->name, true);

    if(!a) return ICONS_GENERIC;

    int set = it->kind == ITEM_DOCUMENT ? a->doc_icon : a->app_icon;

    return set == APPS_GENERIC ? ICONS_GENERIC : set;
}

void view_save_state(const view *v, view_state out[2])
{
    for(int i = 0; i < 2; i++)
    {
        const view_window *w = &v->win[i];

        out[i] = (view_state){
            .drives = w->c.drives, .split = w->split, .text = w->c.text, .full = v->full == i, .order = w->c.order};
        snprintf(out[i].path, sizeof(out[i].path), "%s", w->c.path);
        snprintf(out[i].wildcard, sizeof(out[i].wildcard), "%s", w->c.wildcard);
    }
}

void view_load_state(view *v, const view_state in[2])
{
    v->full = -1;

    for(int i = 0; i < 2; i++)
    {
        view_window *w = &v->win[i];

        w->c.text  = in[i].text;
        w->c.order = in[i].order;

        if(in[i].wildcard[0]) snprintf(w->c.wildcard, sizeof(w->c.wildcard), "%s", in[i].wildcard);

        if(in[i].full) v->full = i;

        item_list probe = {0};
        bool      there = !in[i].drives && in[i].path[0] && fs_folder(in[i].path, "*.*", &probe);

        items_free(&probe);

        if(there)
        {
            w->split = in[i].split;
            show_folder(w, in[i].path);
        }
        else
            show_drives(w);
    }

    if(v->full >= 0) v->active = v->full;
}