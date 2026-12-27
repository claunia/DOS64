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
 * @file dialog.c
 * @brief CPANEL's tabbed category dialogs (D409).
 *
 * sap_dialog_run() is modal and returns a button's value, so a tab is another run of the dialog: the
 * framework saves the current controls through the category's sync function, rebuilds the flat tree for
 * the new tab and runs it again. OK syncs every tab before applying; Cancel and Escape change nothing.
 */

#include "cpanel.h"

#include <string.h>

void cpanel_set_object(sap_object *obj, int kind, int x, int y, int w, int h, const char *text, uintptr_t value,
                       int flags)
{
    memset(obj, 0, sizeof(*obj));
    obj->kind  = kind;
    obj->flags = flags;
    obj->x     = x;
    obj->y     = y;
    obj->w     = w;
    obj->h     = h;
    obj->text  = text;
    obj->value = value;
}

/** Links the flat objects after the root as its children, in their array order. */
void cpanel_link_children(sap_object *objects, int count)
{
    sap_object *root = &objects[0];

    root->child = count > 1 ? &objects[1] : NULL;
    root->last  = count > 1 ? &objects[count - 1] : NULL;

    for(int i = 1; i < count; i++)
    {
        objects[i].next  = i + 1 < count ? &objects[i + 1] : NULL;
        objects[i].child = NULL;
        objects[i].last  = NULL;
    }
}

/** Builds one tab's tree. Returns the number of objects, or -1 when the category does not fit. */
static int build_tree(sap_handle *h, const cpanel_category *cat, int tab, sap_object *objects, int *body_start,
                      int *body_count)
{
    int count = 0;

    memset(objects, 0, sizeof(sap_object) * CP_MAX_OBJECTS);
    cpanel_set_object(&objects[count++], SAP_OBJ_BOX, 0, 0, CP_FRAME_W(cat), CP_FRAME_H(cat), CP_STR(cat->name_id), 0,
                      0);

    if(cat->tab_count < 1 || cat->tab_count > 16 || cat->tab_rows < 0 || cat->tab_rows > 4 ||
       CP_TAB_ROWS(cat) > cat->tab_count)
        return -1;

    if(cat->tab_count > 1)
    {
        int rows    = CP_TAB_ROWS(cat);
        int per_row = (cat->tab_count + rows - 1) / rows;
        int width   = (cat->w - 16) / per_row;

        for(int i = 0; i < cat->tab_count; i++)
        {
            if(count >= CP_MAX_OBJECTS - 3) return -1;

            int row = i / per_row;
            int col = i % per_row;
            /* Tabs, drawn as such (D438): each but the last of its row is a pixel wider, so that it shares
             * its right line with the next one, and the open one is checked, and disabled so that it is
             * not chosen again. */
            bool last = col == per_row - 1 || i == cat->tab_count - 1;

            cpanel_set_object(&objects[count++], SAP_OBJ_BUTTON, col * width, row * 22, width + (last ? 0 : 1), 20,
                              CP_STR(cat->tab_ids[i]), CP_TAB_BASE + i,
                              SAP_OBJ_FLAG_SELECTABLE | SAP_OBJ_FLAG_EXIT | SAP_OBJ_FLAG_TAB);

            if(i == tab) objects[count - 1].state = SAP_OBJ_STATE_DISABLED | SAP_OBJ_STATE_CHECKED;
        }
    }

    *body_start = count;
    *body_count = cat->build(h, cat, tab, &objects[count], CP_MAX_OBJECTS - count - 3);

    if(*body_count < 0 || count + *body_count + 3 > CP_MAX_OBJECTS) return -1;

    count += *body_count;

    /* The button row keeps 8 pixels of paper between its borders and the dialog's bottom and right ones
     *  (D426, D437): the children draw at the content's origin + 8 across and + 4 down and the frame's
     *  bezel takes 3 pixels on those edges, so in the box, which is CP_FRAME_W() by CP_FRAME_H(), a row
     *  at h - 36 ending at w - 16 stays 8 pixels clear of both. The buttons sit at the bottom right as
     *  ViewMAX 2 puts them (D433): the help first, a bare ? half as wide as the others, then Cancel, then
     *  OK, each of the standard size. */
    int y     = cat->h - 14 - CP_BUTTON_H;
    int right = cat->w - 16;
    int ok_x  = right - CP_BUTTON_W;
    int can_x = ok_x - CP_BUTTON_GAP - CP_BUTTON_W;

    cpanel_set_object(&objects[count++], SAP_OBJ_BUTTON, can_x - CP_BUTTON_GAP - CP_BUTTON_W / 2, y, CP_BUTTON_W / 2,
                      CP_BUTTON_H, CP_STR(CP_STR_BTN_HELP), CP_BTN_HELP,
                      SAP_OBJ_FLAG_SELECTABLE | SAP_OBJ_FLAG_EXIT | SAP_OBJ_FLAG_HELP);
    cpanel_set_object(&objects[count++], SAP_OBJ_BUTTON, can_x, y, CP_BUTTON_W, CP_BUTTON_H, CP_STR(CP_STR_BTN_CANCEL),
                      CP_BTN_CANCEL, SAP_OBJ_FLAG_SELECTABLE | SAP_OBJ_FLAG_EXIT);
    cpanel_set_object(&objects[count++], SAP_OBJ_BUTTON, ok_x, y, CP_BUTTON_W, CP_BUTTON_H, CP_STR(CP_STR_BTN_OK),
                      CP_BTN_OK, SAP_OBJ_FLAG_SELECTABLE | SAP_OBJ_FLAG_DEFAULT | SAP_OBJ_FLAG_EXIT);

    cpanel_link_children(objects, count);
    return count;
}

void cpanel_run_category(sap_handle *h, const cpanel_category *cat)
{
    if(!cat->build)
    {
        sap_dialog_alert(h, SAP_ICON_NOTE, CP_STR(CP_STR_NOT_THERE_YET), CP_STR(CP_STR_BTN_OK), 0);
        return;
    }

    sap_object objects[CP_MAX_OBJECTS];
    int        tab = 0;

    if(cat->open) cat->open(h, cat);

    for(;;)
    {
        int body_start = 0, body_count = 0;

        if(build_tree(h, cat, tab, objects, &body_start, &body_count) < 0)
        {
            sap_dialog_alert(h, SAP_ICON_STOP, CP_STR(CP_STR_DIALOG_TOO_LARGE), CP_STR(CP_STR_BTN_OK), 0);
            return;
        }

        int command = sap_dialog_run(h, &objects[0]);

        if(command == CP_BTN_CANCEL || command == -1) return;

        /* The host edits checks, radios and lists in the tree. Save them before any rebuild or apply. */
        if(cat->sync) cat->sync(h, cat, tab, &objects[body_start], body_count);

        if(command >= CP_TAB_BASE && command < CP_TAB_BASE + cat->tab_count)
        {
            tab = command - CP_TAB_BASE;
            continue;
        }

        if(command == CP_BTN_HELP)
        {
            const char *help = cat->help_id == CP_STR_NONE ? CP_STR(CP_STR_NO_HELP) : CP_STR(cat->help_id);
            sap_dialog_alert(h, SAP_ICON_READ, help, CP_STR(CP_STR_BTN_OK), 0);
            continue;
        }

        if(command == CP_BTN_OK)
        {
            int applied = cat->apply ? cat->apply(h, cat) : 0;

            if(applied == 0) return;

            if(applied < 0) sap_dialog_alert(h, SAP_ICON_STOP, CP_STR(CP_STR_APPLY_FAILED), CP_STR(CP_STR_BTN_OK), 0);

            continue;
        }

        if(cat->command) cat->command(h, cat, tab, command);
    }
}