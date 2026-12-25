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
 * @file madealias.c
 * @brief The 8.3 alias a name gets when it is made, for listing a name not there yet by the alias it will have.
 *
 * Apart from encoding.c, as it takes lib/fs's names.c, which only the programs that list names about to be made link.
 */

#include <stdio.h>

#include <fs/names.h>
#include <shell/encoding.h>

typedef struct
{
    const nls_codepage *codepage;
    shell_alias_taken   taken;
    void               *context;
} made;

static bool alias_exists(void *context, const uint8_t name[FS_SHORT_NAME])
{
    made *m = context;
    char  text[FS_SHORT_UTF8];

    fs_short_name_format(name, m->codepage, text, sizeof(text));
    return m->taken(m->context, text);
}

bool shell_made_alias(const char *name, const nls_codepage *codepage, shell_alias_taken taken, void *context, char *out,
                      size_t size)
{
    made    m = {codepage, taken, context};
    uint8_t alias[FS_SHORT_NAME];

    if(!size) return false;

    if(!codepage || !fs_alias_make(name, codepage, taken ? alias_exists : NULL, &m, alias))
    {
        snprintf(out, size, "%s", name);
        return false;
    }

    fs_short_name_format(alias, codepage, out, size);
    return true;
}