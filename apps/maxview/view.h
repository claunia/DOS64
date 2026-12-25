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
 * @file view.h
 * @brief MAXVIEW's desktop: its two windows, each the drives or a folder, split into a tree and the folder or not.
 */

#ifndef MAXVIEW_VIEW_H
#define MAXVIEW_VIEW_H

#include "apps.h"
#include "grid.h"
#include "items.h"
#include "tree.h"
#include "ui.h"

#define VIEW_PATH 512

/** What a window, or the right of a split one, shows. */
typedef struct
{
    bool       drives;  ///< The drives' icons; a folder otherwise.
    char       path[VIEW_PATH];
    char       wildcard[64];  ///< UTF-8: the 12 characters Display by Wildcard takes, of up to four bytes each.
    item_list  items;
    int        focus;  ///< The item in the selection frame.
    int        top;    ///< The first row shown.
    bool       text;   ///< Shown as text, not icons.
    item_order order;
} contents;

typedef struct
{
    gfx_rect r;  ///< Its normal place.
    bool     split;
    tree     tree;
    int      tree_focus;  ///< The folder in the selection frame.
    int      tree_bar;    ///< The folder the right shows: the selection bar.
    int      tree_top, tree_left;
    contents c;
} view_window;

/** What the Set Preferences dialog sets. */
typedef struct
{
    bool confirm_deletes, confirm_copies, confirm_overwrites;
    bool save_on_exit;
    bool sound;
    int  double_click;  ///< 1 slow to 5 fast.
} view_prefs;

typedef struct
{
    ui             *u;
    const gfx_font *small;  ///< The 8x8 font, for icons' names.
    view_window     win[2];
    int             active;     ///< The window that has the selection frame.
    bool            tree_side;  ///< In a split active window, its tree has the frame.
    int             full;       ///< The window that fills the desktop, or -1.
    view_prefs      prefs;
    bool            dimmed;  ///< An accessory has the keyboard: the windows are drawn inactive.
    /// Draws what is over the windows in @p r before it is shown: the accessories. NULL for nothing.
    void (*overlay)(gfx_rect r);
    app_list *apps;  ///< The programs list, which gives applications and documents their icons; NULL for none.
    /// Runs @p command in @p folder, COMMAND.COM itself when it is NULL, away from the graphics mode; waits for a key
    /// after it when @p wait.
    void (*run)(const char *folder, const char *command, bool wait);
} view;

/** What Save preferences keeps of a window. */
typedef struct
{
    bool       drives;  ///< It shows the drives.
    bool       split;   ///< Its tree is shown.
    bool       text;    ///< As text.
    bool       full;    ///< It fills the desktop.
    item_order order;
    char       path[VIEW_PATH];
    char       wildcard[64];  ///< UTF-8: the 12 characters Display by Wildcard takes, of up to four bytes each.
} view_state;

/** The desktop as ViewMAX starts: the top window split on the current drive's folder, the drives in the bottom one. */
void view_init(view *v, ui *u, const gfx_font *small);

void view_draw(view *v);

/** Handles a key or the mouse in the windows; false when it was not theirs. */
bool view_event(view *v, const event *e);

/** Carries out a View menu command. */
void view_command(view *v, int command);

/** Dims the View menu's commands that do not apply now, and names Show or Hide tree. */
void view_menus(view *v, ui_menu *menu);

/** Reads both windows' folders again, as after something changed them. */
void view_refresh_all(view *v);

/** The items File's commands act on: those selected in the active window, else the one in its selection frame; none
 *  in the tree. */
int view_chosen(view *v, item **out, int max);

/** The folder the active window shows, or NULL when it shows the drives. */
const char *view_folder(view *v);

/** The other window's folder, where Copy copies to, or NULL. */
const char *view_other_folder(view *v);

/** Shows @p folder in the active window, its item @p name in the selection frame and selected. */
void view_go_to(view *v, const char *folder, const char *name);

/** The windows' states, for Save preferences. */
void view_save_state(const view *v, view_state out[2]);

/** Shows what the windows' states say; a folder that cannot be read, as a drive with no diskette, gives the drives. */
void view_load_state(view *v, const view_state in[2]);

/** The windows shown, their places on the screen; how many. */
int view_window_rects(const view *v, gfx_rect out[2]);

/** The icon set of an application or a document, as the programs list gives it. */
int view_icon_set(const view *v, const item *it);

#endif  // MAXVIEW_VIEW_H