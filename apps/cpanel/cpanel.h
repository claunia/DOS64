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
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program. If not, see <https://www.gnu.org/licenses/>.
 */
/**
 * @file cpanel.h
 * @brief CPANEL.APP's shared declarations: categories and the tabbed dialog framework (D409).
 */

#ifndef CPANEL_H
#define CPANEL_H

#include <stdbool.h>
#include <stdint.h>

#include <sapphire/control.h>
#include <sapphire/draw.h>
#include <sapphire/resource.h>
#include <sapphire/sapphire.h>
#include <sapphire/theme.h>
#include <sapphire/window.h>

#include "strings.h"

#ifdef __cplusplus
extern "C"
{
#endif

/* The dialog framework's button commands (D409). */
#define CP_BTN_OK     1
#define CP_BTN_CANCEL 2
#define CP_BTN_HELP   3
#define CP_TAB_BASE   100  /* tab buttons answer CP_TAB_BASE + the tab's index */
#define CP_CMD_BASE   1000 /* a category's own buttons answer from here */

    /* The buttons of a category's own modal dialog (VDM's change dialog, COMMAND.COM's directive dialog), answered to
     * its own sap_dialog_run loop. */
    enum
    {
        CP_DLG_OK = 1,
        CP_DLG_CANCEL,
        CP_DLG_DEFAULT,
        CP_DLG_WHAT
    };

#define CP_MAX_OBJECTS      256
#define CP_TAB_ROWS(cat)    ((cat)->tab_rows > 0 ? (cat)->tab_rows : 1)
#define CP_BODY_Y(cat)      ((cat)->tab_count > 1 ? CP_TAB_ROWS(cat) * 22 + 4 : 0)
#define CP_BODY_BOTTOM(cat) ((cat)->h - 40)

    /* Every push button's size (D437): Sapphire's standard one, and CP_BUTTON_FIT(n) for a label of n
     * characters, which is wider when the label needs the room: Sapphire's dialog font is 8 pixels a
     * character, and a label keeps SAP_BUTTON_PAD pixels on each side. Buttons of a row are CP_BUTTON_GAP
     * apart. */
#define CP_BUTTON_W      SAP_BUTTON_MIN_W
#define CP_BUTTON_H      SAP_BUTTON_MIN_H
#define CP_BUTTON_GAP    SAP_BUTTON_GAP
#define CP_BUTTON_FIT(n) ((n) * 8 + 2 * SAP_BUTTON_PAD > CP_BUTTON_W ? (n) * 8 + 2 * SAP_BUTTON_PAD : CP_BUTTON_W)

    /* A category's dialog box: its layout's w and h, and the room the frame's bezel takes on the right and
     * bottom edges, so that the button row, ending at w - 16 and h - 14, keeps 8 pixels of paper before
     * them (D437). */
#define CP_FRAME_W(cat) ((cat)->w + 3)
#define CP_FRAME_H(cat) ((cat)->h + 1)

    /** The categories in the main window's grid, in their display order. */
    enum
    {
        CP_CATEGORY_REGIONAL,
        CP_CATEGORY_TIME,
        CP_CATEGORY_SCREEN,
        CP_CATEGORY_SYSTEM,
        CP_CATEGORY_MOUSE,
        CP_CATEGORY_ENERGY,
        CP_CATEGORY_LOADER,
        CP_CATEGORY_HARDWARE,
        CP_CATEGORY_NETWORK,
        CP_CATEGORY_SERIAL,
        CP_CATEGORY_DISKS,
        CP_CATEGORY_VDM,
        CP_CATEGORY_COMMAND,
        CP_CATEGORY_STARTUP,
        CP_CATEGORY_THEME,
        CP_CATEGORY_DISPLAY,
        CP_CATEGORY_COUNT
    };

    typedef struct cpanel_category cpanel_category;

    /** A category of the control panel: one icon in the main window, one tabbed dialog (D409).
     *  All texts are string ids of STRINGTABLE 1, resolved with CP_STR() when the trees are built. */
    struct cpanel_category
    {
        int        name_id;   /* the category's name: icon label and dialog title */
        int        icon_res;  /* SAPP_DATA resource of the category's SVG icon, 0 for none yet */
        int        tab_count; /* the dialog's tabs; 1 shows no tab row */
        int        tab_rows;  /* rows of tab buttons, 0 for one; the body starts below them */
        const int *tab_ids;   /* the tabs' name string ids, or NULL for one tab */
        int        w, h;      /* the dialog's content area, in Sapphire pixels */
        int        help_id;   /* the Help button's text, or CP_STR_NONE */
        void      *ctx;       /* the category's state, kept across tabs */
        /* Fills objs[0..] with the tab's controls and returns their number, or -1 when they do not fit. */
        int (*build)(sap_handle *h, const cpanel_category *cat, int tab, sap_object *objs, int cap);
        /* Copies the host-edited control states into ctx before a tab is left or the dialog is rebuilt. */
        void (*sync)(sap_handle *h, const cpanel_category *cat, int tab, const sap_object *objs, int count);
        /* OK was pressed: writes the category's settings. Returns 0 on success, a positive value when the
         * category has already reported the failure, or a negative value for the framework's generic alert. */
        int (*apply)(sap_handle *h, const cpanel_category *cat);
        /* Reads the category's settings into its state, called each time the dialog opens. */
        void (*open)(sap_handle *h, const cpanel_category *cat);
        /* A category button was chosen; the framework rebuilds the current tab afterwards. */
        void (*command)(sap_handle *h, const cpanel_category *cat, int tab, int command);
    };

    extern const cpanel_category cpanel_categories[CP_CATEGORY_COUNT];

    /** Initializes one flat dialog object; the framework links the siblings. */
    void cpanel_set_object(sap_object *obj, int kind, int x, int y, int w, int h, const char *text, uintptr_t value,
                           int flags);

    /** Links the flat objects after the root as its children, in their array order, for a category's own modal
     *  dialog. */
    void cpanel_link_children(sap_object *objects, int count);

    /** Runs a category's tabbed dialog until OK, Cancel or Escape. */
    void cpanel_run_category(sap_handle *h, const cpanel_category *cat);

#ifdef __cplusplus
}
#endif

#endif