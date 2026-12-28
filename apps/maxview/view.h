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
 * @brief MAXVIEW's desktop: its windows, each the drives or a folder, split into a tree and the folder or not.
 */

#ifndef MAXVIEW_VIEW_H
#define MAXVIEW_VIEW_H

#include "apps.h"
#include "event.h"
#include "grid.h"
#include "groups.h"
#include "items.h"
#include "tree.h"
#include "ui.h"

#include <sapphire/window.h>

#define VIEW_PATH 512

#define VIEW_MAX_WINDOWS 32  ///< The most windows the desktop keeps open at once.

#include "peicon.h"

/** A cached icon set loaded from a program's .icon section (D344). */
typedef struct
{
    char      path[VIEW_PATH];  ///< The program's full path; empty when the slot is free.
    pe_icon_set icons;          ///< The icons loaded from the file.
    bool      tried;            ///< Whether loading was already attempted (and failed).
} view_icon_cache_entry;

#define VIEW_ICON_CACHE 32  ///< How many program icons are cached.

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
    sap_rect    r;       ///< Its place on the desktop, as the host's window has it.
    sap_window *sw;      ///< The host's window, which draws the frame and tracks the drags (D253).
    int         group;   ///< The group this window shows in view's groups, or -1 for a folder or the drives.
    bool        split;
    tree      tree;
    int       tree_focus;  ///< The folder in the selection frame.
    int       tree_bar;    ///< The folder the right shows: the selection bar.
    int       tree_top, tree_left;
    int       tree_w;      ///< The tree's width as the split was dragged, or 0 for the usual one (D453).
    bool      bars_tree;   ///< The scroll bars the host shows drive the tree, not the contents (D253).
    contents  c;
} view_window;

/** What the Set Preferences dialog sets. */
typedef struct
{
    bool confirm_deletes, confirm_copies, confirm_overwrites;
    bool save_on_exit;
    bool sound;
    int  double_click;  ///< 1 slow to 5 fast.
} view_prefs;

typedef struct view view;  ///< The desktop, named so its own callbacks can take one.

struct view
{
    ui             *u;
    view_window     win[VIEW_MAX_WINDOWS];
    int             nwin;       ///< How many of win[] are open.
    int             zorder[VIEW_MAX_WINDOWS];  ///< The open windows' indices, bottom to top (D253).
    int             active;     ///< The window that has the selection frame.
    bool            tree_side;  ///< In a split active window, its tree has the frame.
    int             full;       ///< The window that fills the desktop, or -1.
    view_prefs      prefs;
    app_list *apps;  ///< The programs list, which gives applications and documents their icons; NULL for none.
    group_list groups;  ///< The program groups, each shown in a window of its own.
    /// Runs @p command in @p folder, COMMAND.COM itself when it is NULL, away from the graphics mode; waits for a key
    /// after it when @p wait.
    void (*run)(const char *folder, const char *command, bool wait);
    /// Saves MAXVIEW.INI, called after every change to the groups so none needs a save command, as Windows
    /// 3's Program Manager wrote its own (D402); main.c sets it. False when the write failed.
    bool (*save_settings)(view *v);
    view_icon_cache_entry icon_cache[VIEW_ICON_CACHE];  ///< Program icons loaded from .icon sections (D344).

    /* The desktop's own icons, under the windows (D402): Computer is number 0, and group g, when its window is closed,
     * number 1 + g (D452). */
    sap_window *desk_sw;        ///< The plain window under all the others that carries them.
    int         desk_selected;  ///< The icon selected, or -1.
    uint32_t    desk_shown;     ///< The icons drawn last, a bit each.

    bool split_pointer;  ///< The pointer is the two arrows, over the line between a window's panes (D453).

    /* What view_flush() has to draw (D449). */
    bool        desk_stale;               ///< The desktop's own icons.
    bool        stale[VIEW_MAX_WINDOWS];  ///< The windows, by index.
};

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
    int        tree_w;        ///< The tree's width, or 0 for the usual one (D453).
} view_state;

/** The desktop as ViewMAX starts: the top window split on the current drive's folder, the drives in the bottom one. */
void view_init(view *v, ui *u);

/** Opens the host's windows for the desktop's, once the saved state is loaded (D253): the host draws
 *  their frames, tracks their drags and sends their events; a window the state had whole is zoomed. */
void view_windows_open(view *v);

/** Opens the plain window under the others that carries the desktop's own icon, and fetches its
 *  resources; call after view_windows_open (D402). */
void view_desktop_open(view *v);

/** Appends a window per group of view's groups, cascaded after the windows there are; call after the
 *  settings are loaded and before view_windows_open, which opens the host's windows of all of them. */
void view_groups_open(view *v);

/** Carries out a host window event (moved, sized, topped, closed, scrolled) for one of the desktop's
 *  windows (D253). */
void view_window_event(view *v, const sap_event *e);

void view_draw(view *v);

/** Marks the window @p sw names, whose part @p r the host asks for (D446), to be drawn by view_flush(); all of them
 *  when it is not one of the desktop's own. */
void view_redraw_window(view *v, sap_window *sw, sap_rect r);

/** Whether view_flush() has something to draw. */
bool view_stale(const view *v);

/** Draws the windows marked since the last time, each once and the bottom one first, and those of the desktop's own
 *  that are over one it drew, as they share this program's surface (D449). */
void view_flush(view *v);

/** Handles a key or the mouse in the windows; false when it was not theirs. */
bool view_event(view *v, const event *e);

/** Carries out a View menu command. */
void view_command(view *v, int command);

/** Carries out a Groups menu command (New group, New shortcut, Rename group, Remove group, Remove
 *  shortcut): the dialogs, the group windows they open and close, and the save of MAXVIEW.INI every
 *  change makes at once through view's save_settings (D402). */
void view_group_command(view *v, int command);

/** Gives the pointer its arrow again: it left the windows, or something else takes the mouse (D453). */
void view_pointer_left(view *v);

/** Reads the open windows' folders again, as after something changed them. */
void view_refresh_all(view *v);

/** The items File's commands act on: those selected in the active window, else the one in its selection frame; none
 *  in the tree. */
int view_chosen(view *v, item **out, int max);

/** The folder the active window shows, or NULL when it shows the drives. */
const char *view_folder(view *v);

/** The topmost other window's folder, where Copy copies to, or NULL. */
const char *view_other_folder(view *v);

/** Shows @p folder in the active window, its item @p name in the selection frame and selected. */
void view_go_to(view *v, const char *folder, const char *name);

/** The windows' states, for Save preferences; how many were written, at most @p max. */
int view_save_state(const view *v, view_state *out, int max);

/** Shows what the windows' states say, growing or shrinking the list to @p count; a folder that cannot be
 *  read, as a drive with no diskette, gives the drives. No host windows exist yet when this is called. */
void view_load_state(view *v, const view_state *in, int count);

/** The icon set of an application or a document, as the programs list gives it. */
int view_icon_set(const view *v, const item *it);

#endif  // MAXVIEW_VIEW_H