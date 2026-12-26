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
 * @file theme_ini.c
 * @brief The system theme as SAPPHIRE.INI keeps it: loading it and writing it back (D269).
 */

#include <stdio.h>
#include <string.h>

#include "theme_ini.h"

/** Whether the line's key, of @p keylen characters, is @p key, case-insensitively. */
static bool key_equal(const char *line, size_t keylen, const char *key)
{
    if(strlen(key) != keylen) return false;

    for(size_t i = 0; i < keylen; i++)
    {
        char a = line[i], b = key[i];

        if(a >= 'A' && a <= 'Z') a += 'a' - 'A';
        if(b >= 'A' && b <= 'Z') b += 'a' - 'A';
        if(a != b) return false;
    }

    return true;
}

/** Whether the line is a Theme key: "Theme" itself or a "Theme.*" field, allowing leading spaces. */
static bool line_is_theme_key(const char *line)
{
    while(*line == ' ' || *line == '\t')
        line++;

    const char *eq = strchr(line, '=');

    if(!eq) return false;

    size_t keylen = (size_t)(eq - line);

    if(key_equal(line, keylen, "Theme")) return true;

    return keylen > 6 && line[5] == '.' && key_equal(line, 5, "Theme");
}

void theme_ini_load(const char *path, sap_theme *theme, char *name, size_t name_size)
{
    sap_theme t = sap_theme_default();
    char      selector[32] = "Default";
    FILE     *f = fopen(path, "rb");

    if(f)
    {
        char line[512];

        while(fgets(line, sizeof(line), f))
        {
            /* Strips the line ending and leading spaces, as SAPPHIRE's main.c does for the other keys. */
            char *p = line;

            while(*p == ' ' || *p == '\t')
                p++;

            size_t len = strlen(p);

            while(len && (p[len - 1] == '\r' || p[len - 1] == '\n' || p[len - 1] == ' ' || p[len - 1] == '\t'))
                p[--len] = 0;

            if(!*p || *p == ';' || *p == '#') continue;

            char *eq = strchr(p, '=');

            if(!eq) continue;

            *eq = 0;

            switch(sap_theme_ini_pair(&t, p, eq + 1))
            {
            case SAP_THEME_INI_PRESET:
            {
                int idx = sap_theme_preset_find(eq + 1);

                snprintf(selector, sizeof(selector), "%s", idx >= 0 ? sap_theme_preset_name(idx) : "Custom");
                break;
            }
            case SAP_THEME_INI_CUSTOM:
            case SAP_THEME_INI_FIELD:
                /* A field key over a preset makes the theme custom. */
                snprintf(selector, sizeof(selector), "Custom");
                break;
            default:
                break;
            }
        }

        fclose(f);
    }

    *theme = t;
    snprintf(name, name_size, "%s", selector);
}

bool theme_ini_save(const char *path, const sap_theme *theme, const char *name)
{
    /* Per call, not shared: two coroutines can save the theme at once (D253). */
    char   content[4096];
    size_t used = 0;
    FILE  *f = fopen(path, "rb");

    if(f)
    {
        char line[512];

        while(fgets(line, sizeof(line), f))
        {
            if(line_is_theme_key(line)) continue;

            size_t len = strlen(line);

            if(used + len >= sizeof(content))
            {
                fclose(f);
                return false;
            }

            memcpy(content + used, line, len);
            used += len;
        }

        fclose(f);
    }

    /* The selector line keeps the name the theme was set under when the theme is exactly that preset (DR
     *  DOS's Color and the default are the same scheme, and either name may be the one chosen); otherwise
     *  the block is what sap_theme_ini_format() gives. */
    char      block[SAP_THEME_INI_MAX];
    sap_theme preset_theme;
    int       named = name ? sap_theme_preset_find(name) : -1;

    if(named >= 0 && sap_theme_preset(named, &preset_theme) && sap_theme_equal(theme, &preset_theme))
        snprintf(block, sizeof(block), "Theme=%s\r\n", sap_theme_preset_name(named));
    else
        sap_theme_ini_format(theme, block, sizeof(block));

    size_t len = strlen(block);

    if(used + len >= sizeof(content)) return false;

    memcpy(content + used, block, len);
    used += len;

    f = fopen(path, "wb");

    if(!f) return false;

    bool ok = fwrite(content, 1, used, f) == used;

    fclose(f);
    return ok;
}
