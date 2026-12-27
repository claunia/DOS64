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
 * @file groups.c
 * @brief MAXVIEW's program groups: the first-start groups, the lookup, and the [GroupN] keys of
 *        MAXVIEW.INI. Makes no system call, so the host's unit tests check it.
 */

#include <ctype.h>
#include <stdio.h>
#include <string.h>

#include "commands.h"
#include "groups.h"
#include "mvstrings.h"

/** The calculator's and the clock's commands, as the Accessories menu runs them (D402). */
#define CALC_COMMAND  "C:\\DOS64\\SAPPHIRE\\CALC.ACC"
#define CLOCK_COMMAND "C:\\DOS64\\SAPPHIRE\\CLOCK.ACC"

/** Whether @p a begins with @p b, letter case aside. */
static bool begins(const char *a, const char *b)
{
    for(; *b; a++, b++)
        if(toupper((unsigned char)*a) != toupper((unsigned char)*b)) return false;

    return true;
}

/** Whether @p a and @p b are the same text, letter case aside. */
static bool same(const char *a, const char *b)
{
    return begins(a, b) && !a[strlen(b)];
}

void groups_defaults(group_list *l)
{
    memset(l, 0, sizeof(*l));

    group *main = &l->list[l->count++];

    snprintf(main->name, sizeof(main->name), "%s", MV_STR(MV_STR_GROUP_MAIN));
    groups_add_shortcut(main, MV_STR(MV_STR_CONTROL_PANEL), MAXVIEW_CPANEL_COMMAND);

    group *acc = &l->list[l->count++];

    snprintf(acc->name, sizeof(acc->name), "%s", MV_STR(MV_STR_GROUP_ACCESSORIES));
    groups_add_shortcut(acc, MV_STR(MV_STR_SHORTCUT_CALCULATOR), CALC_COMMAND);
    groups_add_shortcut(acc, MV_STR(MV_STR_SHORTCUT_CLOCK), CLOCK_COMMAND);
}

group *groups_find(group_list *l, const char *name)
{
    for(int i = 0; i < l->count; i++)
        if(l->list[i].name[0] && same(l->list[i].name, name)) return &l->list[i];

    return NULL;
}

bool groups_add_shortcut(group *g, const char *label, const char *command)
{
    if(g->count >= GROUP_SHORTCUTS) return false;

    group_shortcut *s = &g->shortcut[g->count++];

    snprintf(s->label, sizeof(s->label), "%s", label);
    snprintf(s->command, sizeof(s->command), "%s", command);
    return true;
}

/** The group a [GroupN] section's keys go to, growing the list to N; NULL when N is out of range. */
static group *section_group(group_list *l, const char *section)
{
    if(!begins(section, "Group")) return NULL;

    const char *n = section + 5;
    int         index = 0;

    if(!isdigit((unsigned char)*n)) return NULL;

    while(isdigit((unsigned char)*n)) index = index * 10 + (*n++ - '0');

    if(*n || index < 1 || index > GROUPS_MAX) return NULL;

    while(l->count < index) memset(&l->list[l->count++], 0, sizeof(l->list[0]));

    return &l->list[index - 1];
}

bool groups_parse_key(group_list *l, const char *section, const char *key, const char *value)
{
    group *g = section_group(l, section);

    if(!g) return false;

    if(same(key, "Name"))
    {
        snprintf(g->name, sizeof(g->name), "%s", value);
        return true;
    }

    if(!begins(key, "Shortcut")) return false;

    const char *n = key + 8;

    if(!isdigit((unsigned char)*n)) return false;

    while(isdigit((unsigned char)*n)) n++;

    if(*n) return false;

    /* The value is the label, '|', the command; a label with no command is not a shortcut. */
    const char *bar = strchr(value, '|');

    if(!bar || bar == value || !bar[1]) return false;

    char label[SHORTCUT_LABEL];

    snprintf(label, sizeof(label), "%.*s", (int)(bar - value), value);

    return groups_add_shortcut(g, label, bar + 1);
}

void groups_format_shortcut(const group_shortcut *s, char *out, size_t size)
{
    snprintf(out, size, "%s|%s", s->label, s->command);
}
