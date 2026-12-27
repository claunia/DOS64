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
 * @file groups.h
 * @brief MAXVIEW's program groups: named sets of program shortcuts, each shown in a window of its own,
 *        after Windows 3.1's Program Manager. Kept in MAXVIEW.INI's [GroupN] sections.
 *
 * A shortcut is a label and the command line run() runs; the groups and their shortcuts are read at
 * start-up and written when they change. Makes no system call, so the host's unit tests check it.
 */

#ifndef MAXVIEW_GROUPS_H
#define MAXVIEW_GROUPS_H

#include <stdbool.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C"
{
#endif

#define GROUPS_MAX       16   ///< The most groups MAXVIEW keeps.
#define GROUP_NAME       64   ///< Bytes of a group's name, UTF-8.
#define GROUP_SHORTCUTS  64   ///< The most shortcuts a group holds.
#define SHORTCUT_LABEL   64   ///< Bytes of a shortcut's label, UTF-8.
#define SHORTCUT_COMMAND 512  ///< Bytes of a shortcut's command line.

    /** A program shortcut: the label shown under its icon, and the command line that runs it. */
    typedef struct
    {
        char label[SHORTCUT_LABEL];
        char command[SHORTCUT_COMMAND];
    } group_shortcut;

    /** A program group: its name and its shortcuts, in the order they show. */
    typedef struct
    {
        char           name[GROUP_NAME];
        group_shortcut shortcut[GROUP_SHORTCUTS];
        int            count;
    } group;

    typedef struct
    {
        group list[GROUPS_MAX];
        int   count;
    } group_list;

    /** The groups of a first start, when MAXVIEW.INI has none: Main, with the Control Panel, and
     *  Accessories, with the calculator and the clock. The names and labels are MV_STR's texts. */
    void groups_defaults(group_list *l);

    /** The group named @p name, letter case aside, or NULL. */
    group *groups_find(group_list *l, const char *name);

    /** Adds a group named @p name, empty, at the end; NULL when the list is full, the name is empty, or a
     *  group of that name is there already, letter case aside. */
    group *groups_add(group_list *l, const char *name);

    /** Removes the group at @p index, shifting the ones after it down; false when out of range. */
    bool groups_remove(group_list *l, int index);

    /** Renames the group at @p index; false when out of range, the name is empty, or another group has
     *  that name, letter case aside. */
    bool groups_rename(group_list *l, int index, const char *name);

    /** Adds a shortcut to @p g; false when it is full. */
    bool groups_add_shortcut(group *g, const char *label, const char *command);

    /** Removes the shortcut at @p index from @p g, shifting the ones after it down; false when out of range. */
    bool groups_remove_shortcut(group *g, int index);

    /**
     * Reads one key of a [GroupN] section: Name= sets the group's name, ShortcutM= adds its M-th
     * shortcut, its label and command separated by '|'. @p section is the section's name, @p key the
     * key's, @p value its value, trimmed. False when the key is not one of these.
     */
    bool groups_parse_key(group_list *l, const char *section, const char *key, const char *value);

    /** Writes @p value as a ShortcutM= value: the label, '|', the command. */
    void groups_format_shortcut(const group_shortcut *s, char *out, size_t size);

#ifdef __cplusplus
}
#endif

#endif /* MAXVIEW_GROUPS_H */