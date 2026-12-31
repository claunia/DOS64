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
 * @file res.c
 * @brief MAXVIEW's resource helpers: finding a loaded dialog's controls by their value (D344).
 */

#include <string.h>

#include <dos64.h>

#include "res.h"

sap_object *mv_find(sap_object *root, uintptr_t value)
{
    for(sap_object *o = root ? root->child : NULL; o; o = o->next)
    {
        if(o->value == value) return o;

        sap_object *found = mv_find(o, value);

        if(found) return found;
    }

    return NULL;
}

sap_object *mv_find_kind(sap_object *root, int kind)
{
    for(sap_object *o = root ? root->child : NULL; o; o = o->next)
    {
        if(o->kind == kind) return o;

        sap_object *found = mv_find_kind(o, kind);

        if(found) return found;
    }

    return NULL;
}

sap_object *mv_find_label(sap_object *root, const char *label)
{
    for(sap_object *o = root ? root->child : NULL; o; o = o->next)
    {
        if(o->text && label && strcmp(o->text, label) == 0) return o;

        sap_object *found = mv_find_label(o, label);

        if(found) return found;
    }

    return NULL;
}

bool mv_checked(sap_object *root, uintptr_t value)
{
    sap_object *o = mv_find(root, value);

    return o && (o->state & SAP_OBJ_STATE_CHECKED) != 0;
}

bool mv_sound = true;

int mv_stop_alert(sap_handle *h, const char *text, const char *buttons, int default_button)
{
    if(mv_sound) dos64_beep(880, 100);

    return sap_dialog_alert(h, SAP_ICON_STOP, text, buttons, default_button);
}
