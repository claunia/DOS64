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
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the GNU
 * General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program. If not, see <https://www.gnu.org/licenses/>.
 */
/**
 * @file res.h
 * @brief MAXVIEW's resource helpers: finding a loaded dialog's controls by their value (D344).
 *
 * MAXVIEW's dialogs are maxview.srs's DIALOG resources, loaded with sap_resource_dialog() into trees of
 * sap_object's. The host never reads a check box's, radio button's or text's value, so the script gives
 * the controls this program patches distinctive values, and they are found by them — not by their position
 * in the script, which would break silently when the script is edited. maxview_menu_tests checks the values
 * stay unique within each dialog.
 */

#ifndef MAXVIEW_RES_H
#define MAXVIEW_RES_H

#include <stdbool.h>
#include <stdint.h>

#include <sapphire/sapphire.h>
#include <sapphire/control.h>

/** The values of the preferences dialog's check boxes, as maxview.srs's DIALOG 100 gives them. */
enum
{
    MV_PREF_CONFIRM_DELETES    = 101,
    MV_PREF_CONFIRM_OVERWRITES = 102,
    MV_PREF_CONFIRM_COPIES     = 103,
    MV_PREF_SAVE_ON_EXIT       = 104,
    MV_PREF_SOUND              = 105,
    MV_PREF_CLICK_MENUS        = 106,

    /** The preferences dialog's radios are valued MV_PREF_SPEED_BASE + the double-click speed (1 to 5)
     *  they stand for, so their values never collide with the buttons' 0 and 1. */
    MV_PREF_SPEED_BASE = 110,
};

/** The deepest object under @p root (not @p root itself) whose value is @p value, or NULL. */
sap_object *mv_find(sap_object *root, uintptr_t value);

/** The deepest object under @p root (not @p root itself) of kind @p kind (SAP_OBJ_*), or NULL. */
sap_object *mv_find_kind(sap_object *root, int kind);

/** The deepest object under @p root (not @p root itself) whose text is @p label, or NULL. Labels are
 *  stable in maxview.srs, so a field or a text can be found by its label when its value is taken (a
 *  FIELD's value is its maximum length until the program patches in its sap_field). */
sap_object *mv_find_label(sap_object *root, const char *label);

/** Whether the object under @p root with value @p value exists and is checked. */
bool mv_checked(sap_object *root, uintptr_t value);

/** The Sound effects preference: MAXVIEW beeps when it refuses something. Kept here, where every part of MAXVIEW
 *  reaches it, and set from the preferences as they are read and changed. */
extern bool mv_sound;

/** A stop alert, MAXVIEW's refusal of something: a beep first when the preferences have sound, then the alert, as
 *  sap_dialog_alert() runs it. */
int mv_stop_alert(sap_handle *h, const char *text, const char *buttons, int default_button);

#endif  // MAXVIEW_RES_H
