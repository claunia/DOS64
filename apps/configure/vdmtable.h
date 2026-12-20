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
 * @file vdmtable.h
 * @brief The VDM's settings, each with what it does and what each of its choices does, for CONFIGURE (D263).
 *
 * vdmtable.c is made by tools/vdm/gen_settings.py from what VDM /SETTINGS lists, with the explanations of
 * tools/vdm/choices.txt where DOSBox Staging's help gives none: it changes only when DOSBox Staging is updated.
 */

#ifndef DOS64_CONFIGURE_VDMTABLE_H
#define DOS64_CONFIGURE_VDMTABLE_H

#include <stddef.h>

/** A value a setting takes, and what it does. */
typedef struct
{
    const char *value;
    const char *help;
} vdm_choice;

typedef struct
{
    const char       *section;  ///< As VDM.INI names it: "sblaster".
    const char       *name;
    const char       *type;  ///< bool, int, hex, double, string or list.
    const char       *default_value;
    const char       *help;     ///< What it does, its lines ended by \n.
    const vdm_choice *choices;  ///< The values it takes, or NULL when it takes any of its type.
    unsigned          choice_count;
} vdm_setting;

extern const vdm_setting vdm_settings[];
extern const unsigned    vdm_setting_count;

#endif /* DOS64_CONFIGURE_VDMTABLE_H */