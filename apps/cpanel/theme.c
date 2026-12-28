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
 * @brief CPANEL's Theme category: presets and seventeen colour fields, applied live on OK (D409).
 *
 * The dialog edits a working copy only. Changing tabs or asking for HELP never sets the system theme; OK
 * validates the fields and calls sap_theme_set(), which persists the theme and applies it to every program.
 */

#include "theme.h"

#include <stddef.h>
#include <stdio.h>
#include <string.h>

/** The seventeen colours CONFIGURE edits, in their pages' order: the label's string id and field offset. */
static const struct
{
    int    label_id;
    size_t offset;
} colours[CP_THEME_COLOUR_COUNT] = {
    {       CP_STR_COLOUR_TEXT, offsetof(sap_theme,        text)},
    {      CP_STR_COLOUR_PAPER, offsetof(sap_theme,       paper)},
    {   CP_STR_COLOUR_MNEMONIC, offsetof(sap_theme,    mnemonic)},
    {  CP_STR_COLOUR_HIGHLIGHT, offsetof(sap_theme,   highlight)},
    {     CP_STR_COLOUR_SHADOW, offsetof(sap_theme,      shadow)},
    { CP_STR_COLOUR_DESKTOP_FG, offsetof(sap_theme,  desktop_fg)},
    { CP_STR_COLOUR_DESKTOP_BG, offsetof(sap_theme,  desktop_bg)},
    {    CP_STR_COLOUR_FACE_FG, offsetof(sap_theme,     face_fg)},
    {    CP_STR_COLOUR_FACE_BG, offsetof(sap_theme,     face_bg)},
    {   CP_STR_COLOUR_TITLE_FG, offsetof(sap_theme,    title_fg)},
    {   CP_STR_COLOUR_TITLE_BG, offsetof(sap_theme,    title_bg)},
    {CP_STR_COLOUR_INACTIVE_FG, offsetof(sap_theme, inactive_fg)},
    {CP_STR_COLOUR_INACTIVE_BG, offsetof(sap_theme, inactive_bg)},
    {    CP_STR_COLOUR_INFO_FG, offsetof(sap_theme,     info_fg)},
    {    CP_STR_COLOUR_INFO_BG, offsetof(sap_theme,     info_bg)},
    {   CP_STR_COLOUR_TRACK_FG, offsetof(sap_theme,    track_fg)},
    {   CP_STR_COLOUR_TRACK_BG, offsetof(sap_theme,    track_bg)},
};

static const size_t pattern_offsets[] = {
    offsetof(sap_theme, desktop_pattern),  offsetof(sap_theme, face_pattern), offsetof(sap_theme, title_pattern),
    offsetof(sap_theme, inactive_pattern), offsetof(sap_theme, info_pattern), offsetof(sap_theme, track_pattern),
};

/** The preset labels' string ids, in the host's preset order. The host's names are used only for persistence. */
static const int preset_ids[] = {
    CP_STR_PRESET_DEFAULT,    CP_STR_PRESET_VIEWMAX, CP_STR_PRESET_FREEGEM, CP_STR_PRESET_MONOCHROME,
    CP_STR_PRESET_COLOR,      CP_STR_PRESET_LCD_PLASMA, CP_STR_PRESET_BRIGHT,  CP_STR_PRESET_PASTEL,
    CP_STR_PRESET_PASTURE,    CP_STR_PRESET_TRAD,       CP_STR_PRESET_SUNSET,
};

cp_theme_state theme_state;

/** Case-insensitive equality, for matching the current selector against the host's preset names. */
static bool same_name(const char *a, const char *b)
{
    if(!a || !b) return false;

    while(*a && *b)
    {
        char ca = *a++, cb = *b++;

        if(ca >= 'A' && ca <= 'Z') ca += 'a' - 'A';
        if(cb >= 'A' && cb <= 'Z') cb += 'a' - 'A';
        if(ca != cb) return false;
    }

    return *a == *b;
}

/** Rebuilds the hex fields from the working theme, after opening it or loading a preset. */
static void set_hex_from_theme(void)
{
    for(int i = 0; i < CP_THEME_COLOUR_COUNT; i++)
    {
        const sap_colour *col   = (const sap_colour *)((const char *)&theme_state.theme + colours[i].offset);
        sap_field        *field = &theme_state.fields[i];

        snprintf(theme_state.hex[i], sizeof(theme_state.hex[i]), "%02X%02X%02X", col->r, col->g, col->b);
        memset(field, 0, sizeof(*field));
        snprintf(field->text, sizeof(field->text), "%s", theme_state.hex[i]);
        field->length = 6;
        field->cursor = 6;
        field->max    = 6;
    }
}

/** Loads a preset into the working copy, without setting the system theme. */
static void load_preset(sap_handle *h, int index)
{
    if(index < 0 || index >= sap_theme_preset_count(h)) return;

    if(!sap_theme_preset(h, index, &theme_state.theme)) return;

    theme_state.preset        = index;
    theme_state.list.selected = index;
    set_hex_from_theme();
}

void cp_theme_open(sap_handle *h, const cpanel_category *cat)
{
    (void)cat;
    memset(&theme_state, 0, sizeof(theme_state));
    theme_state.preset = -1;

    const sap_theme *current = sap_theme_get(h);

    if(current)
        theme_state.theme = *current;
    else
        sap_theme_preset(h, SAP_THEME_PRESET_DEFAULT, &theme_state.theme);

    int count = sap_theme_preset_count(h);
    int cap   = (int)(sizeof(preset_ids) / sizeof(preset_ids[0]));

    if(count > cap) count = cap;

    size_t used          = 0;
    theme_state.names[0] = 0;

    for(int i = 0; i < count; i++)
    {
        int written = snprintf(theme_state.names + used, sizeof(theme_state.names) - used, "%s%s", i ? "\n" : "",
                               CP_STR(preset_ids[i]));

        if(written < 0 || (size_t)written >= sizeof(theme_state.names) - used) break;

        used += (size_t)written;
    }

    const char *name = sap_theme_name(h);

    for(int i = 0; i < count; i++)
        if(same_name(name, sap_theme_preset_name(h, i)))
        {
            theme_state.preset = i;
            break;
        }

    theme_state.list.selected = theme_state.preset;
    theme_state.list.top      = theme_state.preset > 5 ? theme_state.preset - 5 : 0;
    set_hex_from_theme();
}

/** The colour indices a tab edits. */
static bool colour_tab(int tab, int *start, int *rows)
{
    switch(tab)
    {
        case CP_THEME_TAB_TEXT:
            *start = 0;
            *rows  = 5;
            return true;
        case CP_THEME_TAB_PARTS:
            *start = 5;
            *rows  = 6;
            return true;
        case CP_THEME_TAB_LINES:
            *start = 11;
            *rows  = 6;
            return true;
        default:
            return false;
    }
}

static int build_preset(sap_handle *h, const cpanel_category *cat, sap_object *objs, int cap)
{
    (void)h;

    if(cap < 3) return -1;

    int y = CP_BODY_Y(cat);
    cpanel_set_object(&objs[0], SAP_OBJ_TEXT, 0, y, 440, 16, CP_STR(CP_STR_THEME_PRESET_LINE1), 0, 0);
    cpanel_set_object(&objs[1], SAP_OBJ_TEXT, 0, y + 18, 440, 16, CP_STR(CP_STR_THEME_PRESET_LINE2), 0, 0);
    cpanel_set_object(&objs[2], SAP_OBJ_LIST, 0, y + 40, 440, 160, theme_state.names, (uintptr_t)&theme_state.list,
                      SAP_OBJ_FLAG_SELECTABLE);
    return 3;
}

static int build_colours(const cpanel_category *cat, int tab, sap_object *objs, int cap)
{
    int start = 0, rows = 0;

    if(!colour_tab(tab, &start, &rows) || cap < 2 + rows * 2) return -1;

    int y = CP_BODY_Y(cat);
    cpanel_set_object(&objs[0], SAP_OBJ_TEXT, 0, y, 440, 16, CP_STR(CP_STR_THEME_COLOURS_LINE1), 0, 0);
    cpanel_set_object(&objs[1], SAP_OBJ_TEXT, 0, y + 18, 440, 16, CP_STR(CP_STR_THEME_COLOURS_LINE2), 0, 0);

    for(int row = 0; row < rows; row++)
    {
        int index = start + row;
        int oy    = y + 40 + row * 26;
        int at    = 2 + row * 2;

        cpanel_set_object(&objs[at], SAP_OBJ_TEXT, 0, oy, 220, 22, CP_STR(colours[index].label_id), 0, 0);
        cpanel_set_object(&objs[at + 1], SAP_OBJ_FIELD, 240, oy, 80, 22, NULL, (uintptr_t)&theme_state.fields[index],
                          SAP_OBJ_FLAG_SELECTABLE | SAP_OBJ_FLAG_EDITABLE);
    }

    return 2 + rows * 2;
}

int cp_theme_build(sap_handle *h, const cpanel_category *cat, int tab, sap_object *objs, int cap)
{
    if(tab == CP_THEME_TAB_PRESET) return build_preset(h, cat, objs, cap);

    return build_colours(cat, tab, objs, cap);
}

void cp_theme_sync(sap_handle *h, const cpanel_category *cat, int tab, const sap_object *objs, int count)
{
    if(tab == CP_THEME_TAB_PRESET)
    {
        (void)cat;
        (void)objs;
        (void)count;

        int selected = theme_state.list.selected;

        if(selected >= 0 && selected != theme_state.preset) load_preset(h, selected);

        return;
    }

    (void)h;
    int start = 0, rows = 0;

    if(!colour_tab(tab, &start, &rows) || count < 2 + rows * 2) return;

    for(int row = 0; row < rows; row++)
    {
        int              index = start + row;
        const sap_field *field = (const sap_field *)objs[2 + row * 2 + 1].value;

        if(!field || strcmp(field->text, theme_state.hex[index]) == 0) continue;

        snprintf(theme_state.hex[index], sizeof(theme_state.hex[index]), "%s", field->text);
        theme_state.preset        = -1;
        theme_state.list.selected = -1;
        theme_state.list.top      = 0;
    }
}

static int hex_digit(char ch)
{
    if(ch >= '0' && ch <= '9') return ch - '0';
    if(ch >= 'a' && ch <= 'f') return ch - 'a' + 10;
    if(ch >= 'A' && ch <= 'F') return ch - 'A' + 10;

    return -1;
}

static bool valid_hex(const char *hex)
{
    if(strlen(hex) != 6) return false;

    for(int i = 0; i < 6; i++)
        if(hex_digit(hex[i]) < 0) return false;

    return true;
}

/** The colour six valid hex digits give, opaque like SAPPHIRE.INI's colours. */
static sap_colour hex_colour(const char *hex)
{
    sap_colour col = {0, 0, 0, 0xFF};
    int        v[6];

    for(int i = 0; i < 6; i++) v[i] = hex_digit(hex[i]);

    col.r = (uint8_t)(v[0] * 16 + v[1]);
    col.g = (uint8_t)(v[2] * 16 + v[3]);
    col.b = (uint8_t)(v[4] * 16 + v[5]);
    return col;
}

/** Field-by-field equality: the host's own equality ignores any padding in sap_theme. */
static bool theme_equal(const sap_theme *a, const sap_theme *b)
{
    for(int i = 0; i < CP_THEME_COLOUR_COUNT; i++)
    {
        const sap_colour *ca = (const sap_colour *)((const char *)a + colours[i].offset);
        const sap_colour *cb = (const sap_colour *)((const char *)b + colours[i].offset);

        if(ca->r != cb->r || ca->g != cb->g || ca->b != cb->b || ca->a != cb->a) return false;
    }

    for(size_t i = 0; i < sizeof(pattern_offsets) / sizeof(pattern_offsets[0]); i++)
    {
        const sap_pattern *pa = (const sap_pattern *)((const char *)a + pattern_offsets[i]);
        const sap_pattern *pb = (const sap_pattern *)((const char *)b + pattern_offsets[i]);

        if(memcmp(pa->rows, pb->rows, sizeof(pa->rows)) != 0) return false;
    }

    return true;
}

/** The preset whose name can describe the working theme, preferring the selected Default/Color alias. */
static int matching_preset(sap_handle *h)
{
    int count = sap_theme_preset_count(h);

    if(theme_state.preset >= 0 && theme_state.preset < count)
    {
        sap_theme preset;

        if(sap_theme_preset(h, theme_state.preset, &preset) && theme_equal(&theme_state.theme, &preset))
            return theme_state.preset;
    }

    for(int i = 0; i < count; i++)
    {
        sap_theme preset;

        if(sap_theme_preset(h, i, &preset) && theme_equal(&theme_state.theme, &preset)) return i;
    }

    return -1;
}

int cp_theme_apply(sap_handle *h, const cpanel_category *cat)
{
    (void)cat;

    for(int i = 0; i < CP_THEME_COLOUR_COUNT; i++)
        if(!valid_hex(theme_state.hex[i]))
        {
            sap_dialog_alert(h, SAP_ICON_STOP, CP_STR(CP_STR_THEME_INVALID), CP_STR(CP_STR_BTN_OK), 0);
            return 1;
        }

    for(int i = 0; i < CP_THEME_COLOUR_COUNT; i++)
        *(sap_colour *)((char *)&theme_state.theme + colours[i].offset) = hex_colour(theme_state.hex[i]);

    int         preset = matching_preset(h);
    const char *name   = "Custom"; /* The selector SAPPHIRE.INI persists, not a text drawn by CPANEL. */

    if(preset >= 0)
    {
        const char *preset_name = sap_theme_preset_name(h, preset);
        if(preset_name) name = preset_name;
    }

    if(sap_theme_set(h, &theme_state.theme, name)) return 0;

    /* The host has applied the live theme even when its file write failed; the alert says both facts. */
    sap_dialog_alert(h, SAP_ICON_STOP, CP_STR(CP_STR_THEME_SAVE_FAILED), CP_STR(CP_STR_BTN_OK), 0);
    return 1;
}