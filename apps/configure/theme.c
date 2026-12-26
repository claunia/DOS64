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
 * @file theme.c
 * @brief CONFIGURE's Sapphire theme: the system theme's colours, edited as hex and written to SAPPHIRE.INI (D269).
 *
 * The theme is system-wide — one for the whole of DOS64, used by every Sapphire program — and SAPPHIRE.INI keeps
 * it. This page edits its seventeen colours; the patterns come with the theme, and MAXVIEW's Color Schemes dialog
 * chooses the built-in presets. The parsing and formatting of the keys is lib/sapphire's, so what this writes is
 * exactly what SAPPHIRE reads.
 */

#include <stdio.h>
#include <string.h>

#include "configure.h"
#include "sap_theme.h"

/** The theme's seventeen colours, in the order the pages edit them: the label, and the colour's offset. */
typedef struct
{
    const char *label;
    size_t      offset;  ///< Offset of the sap_colour in sap_theme.
} theme_colour;

static const theme_colour colours[] = {
    {"Text", offsetof(sap_theme, text)},
    {"Paper", offsetof(sap_theme, paper)},
    {"Mnemonic", offsetof(sap_theme, mnemonic)},
    {"Highlight", offsetof(sap_theme, highlight)},
    {"Shadow", offsetof(sap_theme, shadow)},
    {"Desktop foreground", offsetof(sap_theme, desktop_fg)},
    {"Desktop background", offsetof(sap_theme, desktop_bg)},
    {"Face foreground", offsetof(sap_theme, face_fg)},
    {"Face background", offsetof(sap_theme, face_bg)},
    {"Title foreground", offsetof(sap_theme, title_fg)},
    {"Title background", offsetof(sap_theme, title_bg)},
    {"Inactive foreground", offsetof(sap_theme, inactive_fg)},
    {"Inactive background", offsetof(sap_theme, inactive_bg)},
    {"Info foreground", offsetof(sap_theme, info_fg)},
    {"Info background", offsetof(sap_theme, info_bg)},
    {"Track foreground", offsetof(sap_theme, track_fg)},
    {"Track background", offsetof(sap_theme, track_bg)},
};

#define COLOUR_COUNT (sizeof(colours) / sizeof(colours[0]))

static struct
{
    sap_theme theme, was;        ///< The working theme, and what the file set.
    char      name[32], was_name[32];
    char      hex[COLOUR_COUNT][8];  ///< The colours as the fields edit them: RRGGBB.
    char     *values[COLOUR_COUNT];   ///< The fields' pointers into hex.
} c;

static unsigned page_count;  ///< The page being shown, for valid_colours().

static int hex_digit(char ch)
{
    if(ch >= '0' && ch <= '9') return ch - '0';
    if(ch >= 'a' && ch <= 'f') return ch - 'a' + 10;
    if(ch >= 'A' && ch <= 'F') return ch - 'A' + 10;

    return -1;
}

/** The colour @p hex gives, six digits RRGGBB, opaque; the fields' validation keeps it well formed. */
static sap_colour hex_colour(const char *hex)
{
    sap_colour col = {0, 0, 0, 0xFF};
    int        v[6];

    for(int i = 0; i < 6; i++)
        v[i] = hex_digit(hex[i]);

    col.r = (uint8_t)(v[0] * 16 + v[1]);
    col.g = (uint8_t)(v[2] * 16 + v[3]);
    col.b = (uint8_t)(v[4] * 16 + v[5]);

    return col;
}

static void read(void)
{
    c.theme = sap_theme_default();
    snprintf(c.name, sizeof(c.name), "Default");

    const config_text *text = configure_original(FILE_SAPPHIRE);

    for(size_t i = 0; i < text->count; i++)
    {
        char line[512];
        snprintf(line, sizeof(line), "%s", text->lines[i]);

        char *p = line;

        while(*p == ' ' || *p == '\t')
            p++;

        size_t len = strlen(p);

        while(len && (p[len - 1] == ' ' || p[len - 1] == '\t'))
            p[--len] = 0;

        if(!*p || *p == ';' || *p == '#') continue;

        char *eq = strchr(p, '=');

        if(!eq) continue;

        *eq = 0;

        switch(sap_theme_ini_pair(&c.theme, p, eq + 1))
        {
        case SAP_THEME_INI_PRESET:
        {
            int idx = sap_theme_preset_find(eq + 1);

            snprintf(c.name, sizeof(c.name), "%s", idx >= 0 ? sap_theme_preset_name(idx) : "Custom");
            break;
        }
        case SAP_THEME_INI_CUSTOM:
        case SAP_THEME_INI_FIELD:
            /* A field key over a preset makes the theme custom. */
            snprintf(c.name, sizeof(c.name), "Custom");
            break;
        default:
            break;
        }
    }

    c.was = c.theme;
    snprintf(c.was_name, sizeof(c.was_name), "%s", c.name);

    for(size_t i = 0; i < COLOUR_COUNT; i++)
    {
        const sap_colour *col = (const sap_colour *)((const char *)&c.theme + colours[i].offset);

        snprintf(c.hex[i], sizeof(c.hex[i]), "%02X%02X%02X", col->r, col->g, col->b);
        c.values[i] = c.hex[i];
    }
}

static bool valid_colours(char **values, char *why, size_t why_size)
{
    for(unsigned i = 0; i < page_count; i++)
    {
        const char *v = values[i];

        if(strlen(v) != 6)
        {
            snprintf(why, why_size, "Each colour is six hex digits, RRGGBB; \"%s\" is not.", v);
            return false;
        }

        for(int k = 0; k < 6; k++)
            if(hex_digit(v[k]) < 0)
            {
                snprintf(why, why_size, "Each colour is six hex digits, RRGGBB; \"%s\" is not.", v);
                return false;
            }
    }

    return true;
}

static int colours_page(bool first, unsigned start, unsigned count, const char *title)
{
    static char explanation[512];
    const char *labels[6];

    page_count = count;

    for(unsigned i = 0; i < count; i++)
        labels[i] = colours[start + i].label;

    snprintf(explanation, sizeof(explanation),
             "The system theme's colours, used by every Sapphire program — MAXVIEW, the dialogs and the "
             "accessories — and kept in SAPPHIRE.INI. Each colour is six hex digits, RRGGBB. Changing one makes "
             "the theme custom; MAXVIEW's Color Schemes dialog chooses the built-in presets. The theme now is: "
             "%s.",
             c.name);

    return configure_fields_page(title, explanation, labels, c.values + start, sizeof(c.hex[0]), count,
                                 valid_colours, false, first);
}

static int text_page(bool first) { return colours_page(first, 0, 5, "Colours: text and edges"); }
static int parts_page(bool first) { return colours_page(first, 5, 6, "Colours: desktop, face, title"); }
static int lines_page(bool first) { return colours_page(first, 11, 6, "Colours: inactive, info, track"); }

/** Puts @p theme into SAPPHIRE.INI's @p text: every line that sets a Theme key out — sap_theme_ini_pair()
 *  says which those are, so a key this CONFIGURE does not know is kept — and the new block in at the end,
 *  every other line as it was. */
void configure_theme_write(config_text *text, const sap_theme *theme)
{
    for(size_t i = text->count; i-- > 0;)
    {
        char line[512];
        snprintf(line, sizeof(line), "%s", text->lines[i]);

        char *p = line;

        while(*p == ' ' || *p == '\t')
            p++;

        if(!*p || *p == ';' || *p == '#') continue;

        char *eq = strchr(p, '=');

        if(!eq) continue;

        *eq = 0;

        sap_theme scratch = *theme;

        if(sap_theme_ini_pair(&scratch, p, eq + 1) != SAP_THEME_INI_IGNORED)
            config_text_remove(text, i, i + 1);
    }

    char block[SAP_THEME_INI_MAX];
    sap_theme_ini_format(theme, block, sizeof(block));

    for(char *p = block; *p;)
    {
        char *e = strstr(p, "\r\n");

        if(!e) break;

        *e = 0;
        config_text_append(text, p);
        p = e + 2;
    }
}

/** Writes the theme when it changed. */
static void apply(void)
{
    for(size_t i = 0; i < COLOUR_COUNT; i++)
        *(sap_colour *)((char *)&c.theme + colours[i].offset) = hex_colour(c.hex[i]);

    if(sap_theme_equal(&c.theme, &c.was) && !strcmp(c.name, c.was_name)) return;

    configure_theme_write(configure_text(FILE_SAPPHIRE), &c.theme);
}

static const configure_page pages[] = {
    {"Text and edges", text_page, NULL},
    {"Desktop, face, title", parts_page, NULL},
    {"Inactive, info, track", lines_page, NULL},
};

const configure_subject configure_theme = {"Sapphire theme", read, apply, pages,
                                           sizeof(pages) / sizeof(pages[0])};
