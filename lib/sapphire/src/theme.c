// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
 * <https://llvm.org/LICENSE.txt> for the license and its exceptions.
 */
/**
 * @file theme.c
 * @brief Sapphire's themes: the default, the built-in presets, and GEM's colours and dither patterns (D269).
 *
 * The presets carry what MAXVIEW's colour schemes carried — GEM's palette, DR DOS 6's eight colour sets, the
 * fills and frames — converted from GEM's VDI terms (a foreground and a background colour, an interior and a
 * style) to true-colour sap_theme's, so a theme may give any colour, not only GEM's sixteen. FreeGEM's classic
 * look was measured from OpenGEM Release 7 RC3 running on VGA, its GEM.CFG decoded through GEM's VDI colours.
 * The default theme is a purples-and-pinks scheme (D454); the ViewMAX Color scheme it was until then is kept
 * as the ViewMAX preset, and DR DOS 6's sets keep taking their scalar colours from it.
 */

#include <stdio.h>
#include <string.h>

#include "sap_theme.h"

static int hex_digit(char c)
{
    if(c >= '0' && c <= '9') return c - '0';
    if(c >= 'a' && c <= 'f') return c - 'a' + 10;
    if(c >= 'A' && c <= 'F') return c - 'A' + 10;

    return -1;
}

static char lower(char c)
{
    return (c >= 'A' && c <= 'Z') ? (char)(c + ('a' - 'A')) : c;
}

/** Case-insensitive equality. */
static bool ci_equal(const char *a, const char *b)
{
    while(*a && *b)
    {
        if(lower(*a) != lower(*b)) return false;
        a++;
        b++;
    }

    return *a == *b;
}

/** Whether @p s begins with @p prefix, case-insensitively. */
static bool ci_prefix(const char *s, const char *prefix)
{
    while(*prefix)
    {
        if(!*s || lower(*s) != lower(*prefix)) return false;
        s++;
        prefix++;
    }

    return true;
}

/* ----- GEM's dither patterns. */

const sap_pattern *sap_theme_gem_pattern(int style)
{
    /* GEM's dither patterns, from an eighth of the pixels in the foreground to all of them, as MAXVIEW's
     * schemes_pattern() measured them from GEM on VGA. */
    static const sap_pattern patterns[8] = {
        {{0x44, 0x00, 0x11, 0x00, 0x44, 0x00, 0x11, 0x00}}, {{0x00, 0x55, 0x00, 0x55, 0x00, 0x55, 0x00, 0x55}},
        {{0x55, 0x88, 0x55, 0x22, 0x55, 0x88, 0x55, 0x22}}, {{0xAA, 0x55, 0xAA, 0x55, 0xAA, 0x55, 0xAA, 0x55}},
        {{0xAA, 0x77, 0xAA, 0xDD, 0xAA, 0x77, 0xAA, 0xDD}}, {{0xFF, 0xAA, 0xFF, 0xAA, 0xFF, 0xAA, 0xFF, 0xAA}},
        {{0xBB, 0xFF, 0xEE, 0xFF, 0xBB, 0xFF, 0xEE, 0xFF}}, {{0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF}},
    };

    if(style < 1) style = 1;
    if(style > 8) style = 8;

    return &patterns[style - 1];
}

/* ----- GEM's colours. */

sap_colour sap_theme_vdi_colour(int vdi)
{
    /* GEM's sixteen VDI colours in VDI order: white, black, the six bright ones, the two greys, then the six
     * dark ones (the order MAXVIEW's schemes_colour() measured from ViewMAX). The values are the SAP_*
     * constants — how the default theme, DR DOS 6's Color set, has always rendered and was checked against a
     * real DR DOS 6 installation — except index 14: GEM's "brown" slot, which GEM's VGA palette carries as
     * olive, #AAAA00 (measured from OpenGEM running on VGA; MAXVIEW's schemes_palette() measured #A8A800 on
     * real hardware), not the standard palette's #AA5500 brown. */
    static const sap_colour olive = {0xAA, 0xAA, 0x00, 0xFF};

    switch(vdi & 15)
    {
    case 0:  return SAP_WHITE;
    case 1:  return SAP_BLACK;
    case 2:  return SAP_LIGHT_RED;
    case 3:  return SAP_LIGHT_GREEN;
    case 4:  return SAP_LIGHT_BLUE;
    case 5:  return SAP_LIGHT_CYAN;
    case 6:  return SAP_YELLOW;
    case 7:  return SAP_LIGHT_MAGENTA;
    case 8:  return SAP_LIGHT_GRAY;
    case 9:  return SAP_DARK_GRAY;
    case 10: return SAP_RED;
    case 11: return SAP_GREEN;
    case 12: return SAP_BLUE;
    case 13: return SAP_CYAN;
    case 14: return olive;
    default: return SAP_MAGENTA;
    }
}

/* ----- The default theme. */

sap_theme sap_theme_default(void)
{
    sap_theme t = {0};

    /* Purples and pinks easy on the eyes (D454): a dark aubergine text on a near-white pink paper, a soft
     * lavender dithered desktop, pale pink raised things, light purple title bars the dark text stays
     * readable over (the title's text is the theme's text colour), and soft pink info lines. Every colour is
     * a low-saturation pastel but the text and the mnemonic, so nothing large-area shouts. */
    t.text      = (sap_colour){0x3A, 0x2A, 0x4A, 0xFF}; /* dark aubergine */
    t.paper     = (sap_colour){0xFF, 0xF6, 0xFA, 0xFF}; /* white with a pink whisper */
    t.mnemonic  = (sap_colour){0xB0, 0x3A, 0x7A, 0xFF}; /* raspberry */
    t.highlight = SAP_WHITE;
    t.shadow    = (sap_colour){0x7A, 0x64, 0x88, 0xFF}; /* muted purple-grey */

    t.desktop_pattern = sap_half;
    t.desktop_fg      = (sap_colour){0xC9, 0xB6, 0xDC, 0xFF}; /* lavender */
    t.desktop_bg      = (sap_colour){0xE7, 0xDD, 0xF1, 0xFF}; /* lighter lavender */

    t.face_pattern = sap_solid;
    t.face_fg      = (sap_colour){0xF7, 0xE8, 0xF1, 0xFF}; /* pale pink */
    t.face_bg      = (sap_colour){0xEB, 0xD9, 0xE7, 0xFF};

    t.title_pattern = (sap_pattern){{0xAA, 0x77, 0xAA, 0xDD, 0xAA, 0x77, 0xAA, 0xDD}};
    t.title_fg      = (sap_colour){0xB7, 0x9B, 0xD4, 0xFF}; /* medium-light purple */
    t.title_bg      = (sap_colour){0xDC, 0xCD, 0xEE, 0xFF}; /* light purple */

    t.inactive_pattern = sap_half;
    t.inactive_fg      = (sap_colour){0xCF, 0xC2, 0xDE, 0xFF};
    t.inactive_bg      = (sap_colour){0xEF, 0xE8, 0xF5, 0xFF};

    t.info_pattern = sap_half;
    t.info_fg      = (sap_colour){0xF2, 0xD7, 0xE6, 0xFF}; /* soft pink */
    t.info_bg      = (sap_colour){0xFB, 0xF0, 0xF6, 0xFF};

    t.track_pattern = (sap_pattern){{0x00, 0x55, 0x00, 0x55, 0x00, 0x55, 0x00, 0x55}};
    t.track_fg      = (sap_colour){0xD6, 0xC8, 0xE4, 0xFF};
    t.track_bg      = (sap_colour){0xF3, 0xED, 0xF8, 0xFF};

    return t;
}

/* ----- The classic ViewMAX scheme, kept as the ViewMAX preset (D454). */

/** ViewMAX's Color scheme, as MAXVIEW's ui_default_theme() gave it (D269) and the default theme was until
 *  D454: black on white, a light blue and light grey desktop, cyan and grey raised things, light blue titles
 *  on light cyan. DR DOS 6's eight sets take their scalar colours from it, as VIEWMAX.INI gives only the
 *  fills. */
static sap_theme viewmax_theme(void)
{
    sap_theme t = {0};

    t.text      = SAP_BLACK;
    t.paper     = SAP_WHITE;
    t.mnemonic  = SAP_LIGHT_RED;
    t.highlight = SAP_WHITE;
    t.shadow    = SAP_DARK_GRAY;

    t.desktop_pattern = sap_half;
    t.desktop_fg      = SAP_LIGHT_BLUE;
    t.desktop_bg      = SAP_LIGHT_GRAY;

    t.face_pattern = sap_half;
    t.face_fg      = SAP_LIGHT_CYAN;
    t.face_bg      = SAP_LIGHT_GRAY;

    t.title_pattern = (sap_pattern){{0xAA, 0x77, 0xAA, 0xDD, 0xAA, 0x77, 0xAA, 0xDD}};
    t.title_fg      = SAP_LIGHT_BLUE;
    t.title_bg      = SAP_LIGHT_CYAN;

    t.inactive_pattern = sap_half;
    t.inactive_fg      = SAP_LIGHT_CYAN;
    t.inactive_bg      = SAP_WHITE;

    t.info_pattern = sap_half;
    t.info_fg      = SAP_LIGHT_GRAY;
    t.info_bg      = SAP_WHITE;

    t.track_pattern = (sap_pattern){{0x00, 0x55, 0x00, 0x55, 0x00, 0x55, 0x00, 0x55}};
    t.track_fg      = SAP_LIGHT_CYAN;
    t.track_bg      = SAP_LIGHT_GRAY;

    return t;
}

/* ----- DR DOS 6's eight colour sets. */

/** A fill as GEM's VDI gives it: a foreground and a background colour, an interior and a style. */
typedef struct
{
    uint8_t foreground, background;
    uint8_t interior; ///< 0 hollow, 1 solid, 2 pattern, 3 hatch.
    uint8_t style;    ///< A pattern's density, 1 to 8.
} gem_fill;

/** A colour set, its parts named as VIEWMAX.INI names them. */
typedef struct
{
    const char *name;
    gem_fill    title;     ///< Name: an active window's title bar.
    gem_fill    info;      ///< Info: information lines.
    gem_fill    inactive;  ///< Slctdname: other windows' title bars, which are dimmed.
    gem_fill    desktop;   ///< Desktop: between the windows.
    gem_fill    track;     ///< Slider: scroll bars, under the slider.
    gem_fill    face;      ///< Button: raised things.
} gem_set;

/* DR DOS 6's eight colour sets, from VIEWMAX.INI, as MAXVIEW's schemes_defaults() carried them. */
static const gem_set drdos_sets[] = {
    {"Monochrome", {1, 0, 2, 5}, {0, 0, 2, 4}, {1, 0, 2, 4}, {1, 0, 2, 4}, {1, 0, 2, 2}, {0, 0, 2, 4}},
    {"Color",      {4, 5, 2, 5}, {8, 0, 2, 4}, {5, 0, 2, 4}, {4, 8, 2, 4}, {5, 8, 2, 2}, {5, 8, 2, 4}},
    {"LCD/Plasma", {0, 1, 2, 5}, {0, 1, 1, 0}, {1, 0, 2, 4}, {0, 0, 1, 0}, {1, 0, 2, 2}, {0, 0, 1, 0}},
    {"Bright",     {2, 0, 1, 0}, {5, 0, 1, 0}, {6, 0, 1, 0}, {6, 6, 1, 0}, {5, 5, 1, 0}, {3, 0, 1, 0}},
    {"Pastel",     {3, 0, 2, 4}, {6, 0, 2, 4}, {5, 0, 2, 4}, {5, 0, 2, 4}, {0, 6, 2, 4}, {3, 0, 2, 4}},
    {"Pasture",    {3, 6, 2, 4}, {3, 5, 2, 4}, {3, 6, 2, 4}, {5, 3, 2, 4}, {3, 6, 2, 4}, {3, 6, 2, 4}},
    {"Trad",       {7, 5, 2, 4}, {2, 0, 2, 4}, {11, 0, 2, 4}, {4, 2, 2, 4}, {11, 0, 2, 4}, {6, 4, 2, 4}},
    {"Sunset",     {2, 2, 2, 2}, {6, 6, 2, 4}, {6, 2, 2, 4}, {2, 6, 2, 1}, {6, 6, 2, 5}, {2, 6, 2, 4}},
};

/** Converts a GEM fill to a pattern and two colours, as MAXVIEW's schemes_fill() drew it. */
static void gem_fill_convert(gem_fill f, sap_pattern *pattern, sap_colour *fg, sap_colour *bg)
{
    *fg      = sap_theme_vdi_colour(f.foreground);
    *bg      = sap_theme_vdi_colour(f.background);
    *pattern = sap_solid;

    /* Hollow is GEM's colour 0, white; hatches, which no set uses, are taken as patterns. */
    if(f.interior == 0)
        *fg = sap_theme_vdi_colour(0);
    else if(f.interior != 1)
        *pattern = *sap_theme_gem_pattern(f.style);
}

/** Gives @p t the colour set's six fills; the scalar colours stay the ViewMAX scheme's, as VIEWMAX.INI gives
 *  only the fills. */
static void gem_set_apply(const gem_set *s, sap_theme *t)
{
    gem_fill_convert(s->title, &t->title_pattern, &t->title_fg, &t->title_bg);
    gem_fill_convert(s->info, &t->info_pattern, &t->info_fg, &t->info_bg);
    gem_fill_convert(s->inactive, &t->inactive_pattern, &t->inactive_fg, &t->inactive_bg);
    gem_fill_convert(s->desktop, &t->desktop_pattern, &t->desktop_fg, &t->desktop_bg);
    gem_fill_convert(s->track, &t->track_pattern, &t->track_fg, &t->track_bg);
    gem_fill_convert(s->face, &t->face_pattern, &t->face_fg, &t->face_bg);
}

/* ----- FreeGEM's classic look. */

static sap_theme freegem_theme(void)
{
    sap_theme t = {0};

    /* Measured from OpenGEM Release 7 RC3 running on VGA, its GEM.CFG decoded through GEM's VDI colours and
     * checked against the screen: a khaki desktop (olive dithered over light grey), solid red title and info
     * bars, solid light grey buttons and inactive titles, a light grey dithered scrollbar track, white
     * highlights and dark grey shadows, black on white text. GEM underlines a mnemonic in the text's own
     * colour, so the mnemonic is black here. */
    t.text      = SAP_BLACK;
    t.paper     = SAP_WHITE;
    t.mnemonic  = SAP_BLACK;
    t.highlight = SAP_WHITE;   /* GEM.CFG's 3D highlight/shadow {0, 9}. */
    t.shadow    = SAP_DARK_GRAY;

    t.desktop_pattern = sap_half;  /* Desktop {14, 8, 2, 4}: olive dithered over light grey. */
    t.desktop_fg      = sap_theme_vdi_colour(14);
    t.desktop_bg      = SAP_LIGHT_GRAY;

    t.face_pattern = sap_solid;     /* Buttons {8, 0, 1, 0}: solid light grey. */
    t.face_fg      = SAP_LIGHT_GRAY;
    t.face_bg      = SAP_WHITE;

    t.title_pattern = sap_half;     /* Active titlebar {10, 10, 2, 4}: red on red, solid red. */
    t.title_fg      = SAP_RED;
    t.title_bg      = SAP_RED;

    t.inactive_pattern = sap_solid; /* Inactive titlebar {8, 0, 1, 0}: solid light grey. */
    t.inactive_fg      = SAP_LIGHT_GRAY;
    t.inactive_bg      = SAP_WHITE;

    t.info_pattern = sap_half;      /* Info line {10, 10, 2, 4}: red on red, solid red. */
    t.info_fg      = SAP_RED;
    t.info_bg      = SAP_RED;

    t.track_pattern = sap_half;     /* Scrollbar {8, 0, 2, 4}: light grey dithered over white. */
    t.track_fg      = SAP_LIGHT_GRAY;
    t.track_bg      = SAP_WHITE;

    return t;
}

/* ----- The presets. */

int sap_theme_preset_count(void)
{
    return SAP_THEME_PRESET_COUNT;
}

const char *sap_theme_preset_name(int index)
{
    if(index < 0 || index >= SAP_THEME_PRESET_COUNT) return NULL;
    if(index == SAP_THEME_PRESET_DEFAULT) return "Default";
    if(index == SAP_THEME_PRESET_VIEWMAX) return "ViewMAX";
    if(index == SAP_THEME_PRESET_FREEGEM) return "FreeGEM";

    return drdos_sets[index - SAP_THEME_PRESET_MONOCHROME].name;
}

bool sap_theme_preset(int index, sap_theme *theme)
{
    if(index < 0 || index >= SAP_THEME_PRESET_COUNT || theme == NULL) return false;

    switch(index)
    {
    case SAP_THEME_PRESET_DEFAULT: *theme = sap_theme_default(); break;
    case SAP_THEME_PRESET_VIEWMAX: *theme = viewmax_theme(); break;
    case SAP_THEME_PRESET_FREEGEM: *theme = freegem_theme(); break;
    default:
        /* The DR DOS 6 sets keep the ViewMAX scheme's scalar colours; VIEWMAX.INI gives only the fills. */
        *theme = viewmax_theme();
        gem_set_apply(&drdos_sets[index - SAP_THEME_PRESET_MONOCHROME], theme);
        break;
    }

    return true;
}

/* ----- SAPPHIRE.INI. */

/** The scalar colours of a theme, by their SAPPHIRE.INI key names. */
typedef struct
{
    const char *name;
    size_t      offset; ///< Offset of the sap_colour in sap_theme.
} theme_scalar;

static const theme_scalar theme_scalars[] = {
    {"Text", offsetof(sap_theme, text)},       {"Paper", offsetof(sap_theme, paper)},
    {"Mnemonic", offsetof(sap_theme, mnemonic)}, {"Highlight", offsetof(sap_theme, highlight)},
    {"Shadow", offsetof(sap_theme, shadow)},
};

/** The six filled parts of a theme, by their SAPPHIRE.INI key names. */
typedef struct
{
    const char *name;
    size_t      pattern, fg, bg; ///< Offsets in sap_theme.
} theme_part;

static const theme_part theme_parts[] = {
    {"Desktop", offsetof(sap_theme, desktop_pattern), offsetof(sap_theme, desktop_fg), offsetof(sap_theme, desktop_bg)},
    {"Face", offsetof(sap_theme, face_pattern), offsetof(sap_theme, face_fg), offsetof(sap_theme, face_bg)},
    {"Title", offsetof(sap_theme, title_pattern), offsetof(sap_theme, title_fg), offsetof(sap_theme, title_bg)},
    {"Inactive", offsetof(sap_theme, inactive_pattern), offsetof(sap_theme, inactive_fg),
     offsetof(sap_theme, inactive_bg)},
    {"Info", offsetof(sap_theme, info_pattern), offsetof(sap_theme, info_fg), offsetof(sap_theme, info_bg)},
    {"Track", offsetof(sap_theme, track_pattern), offsetof(sap_theme, track_fg), offsetof(sap_theme, track_bg)},
};

#define theme_scalars_count (sizeof(theme_scalars) / sizeof(theme_scalars[0]))
#define theme_parts_count   (sizeof(theme_parts) / sizeof(theme_parts[0]))

/** Two themes agree when every field agrees; member by member, so no padding is ever compared. */
static bool theme_equal(const sap_theme *a, const sap_theme *b)
{
    for(size_t i = 0; i < theme_scalars_count; i++)
        if(memcmp((const char *)a + theme_scalars[i].offset, (const char *)b + theme_scalars[i].offset,
                  sizeof(sap_colour)) != 0)
            return false;

    for(size_t i = 0; i < theme_parts_count; i++)
    {
        const theme_part *p = &theme_parts[i];

        if(memcmp((const char *)a + p->pattern, (const char *)b + p->pattern, sizeof(sap_pattern)) != 0 ||
           memcmp((const char *)a + p->fg, (const char *)b + p->fg, sizeof(sap_colour)) != 0 ||
           memcmp((const char *)a + p->bg, (const char *)b + p->bg, sizeof(sap_colour)) != 0)
            return false;
    }

    return true;
}

int sap_theme_preset_match(const sap_theme *theme)
{
    for(int i = 0; i < SAP_THEME_PRESET_COUNT; i++)
    {
        sap_theme p;

        sap_theme_preset(i, &p);

        if(theme_equal(theme, &p)) return i;
    }

    return -1;
}

int sap_theme_preset_find(const char *name)
{
    if(!name) return -1;

    for(int i = 0; i < SAP_THEME_PRESET_COUNT; i++)
        if(ci_equal(name, sap_theme_preset_name(i))) return i;

    return -1;
}

bool sap_theme_equal(const sap_theme *a, const sap_theme *b)
{
    return theme_equal(a, b);
}

/* ----- Parsing and formatting the values. */

/** Parses six hex digits RRGGBB into @p out, opaque; false when malformed. */
static bool parse_colour(const char *s, sap_colour *out)
{
    int v[6];

    if(strlen(s) != 6) return false;

    for(int i = 0; i < 6; i++)
    {
        v[i] = hex_digit(s[i]);
        if(v[i] < 0) return false;
    }

    out->r = (uint8_t)(v[0] * 16 + v[1]);
    out->g = (uint8_t)(v[2] * 16 + v[3]);
    out->b = (uint8_t)(v[4] * 16 + v[5]);
    out->a = 0xFF;

    return true;
}

/** Parses a pattern: a GEM density digit 1 to 8, or sixteen hex digits, two a row; false when malformed. */
static bool parse_pattern(const char *s, sap_pattern *out)
{
    size_t len = strlen(s);

    if(len == 1 && s[0] >= '1' && s[0] <= '8')
    {
        *out = *sap_theme_gem_pattern(s[0] - '0');
        return true;
    }

    if(len != 16) return false;

    for(int i = 0; i < 8; i++)
    {
        int hi = hex_digit(s[i * 2]), lo = hex_digit(s[i * 2 + 1]);

        if(hi < 0 || lo < 0) return false;
        out->rows[i] = (uint8_t)(hi * 16 + lo);
    }

    return true;
}

/** Parses a part's value, "RRGGBB,RRGGBB,P": the foreground, the background and the pattern. */
static bool parse_part(const char *value, sap_pattern *pattern, sap_colour *fg, sap_colour *bg)
{
    const char *c1 = strchr(value, ',');
    const char *c2 = c1 ? strchr(c1 + 1, ',') : NULL;
    char       buf[7];

    if(!c1 || !c2 || c1 - value != 6 || c2 - c1 - 1 != 6) return false;

    memcpy(buf, value, 6);
    buf[6] = 0;
    if(!parse_colour(buf, fg)) return false;

    memcpy(buf, c1 + 1, 6);
    buf[6] = 0;
    if(!parse_colour(buf, bg)) return false;

    return parse_pattern(c2 + 1, pattern);
}

/** Formats a pattern into @p out (17 bytes): the GEM density digit when it is one of GEM's patterns, else
 *  sixteen hex digits. */
static void format_pattern(char out[17], const sap_pattern *p)
{
    for(int d = 1; d <= 8; d++)
        if(memcmp(p->rows, sap_theme_gem_pattern(d)->rows, sizeof(p->rows)) == 0)
        {
            out[0] = (char)('0' + d);
            out[1] = 0;
            return;
        }

    for(int i = 0; i < 8; i++)
        snprintf(out + i * 2, 3, "%02X", p->rows[i]);
}

sap_theme_ini_result sap_theme_ini_pair(sap_theme *theme, const char *key, const char *value)
{
    while(*value == ' ' || *value == '\t')
        value++;

    if(ci_equal(key, "Theme"))
    {
        if(ci_equal(value, "Custom")) return SAP_THEME_INI_CUSTOM;

        for(int i = 0; i < SAP_THEME_PRESET_COUNT; i++)
            if(ci_equal(value, sap_theme_preset_name(i)))
            {
                sap_theme_preset(i, theme);
                return SAP_THEME_INI_PRESET;
            }

        return SAP_THEME_INI_ERROR;
    }

    if(!ci_prefix(key, "Theme.")) return SAP_THEME_INI_IGNORED;

    const char *name = key + 6;

    for(size_t i = 0; i < theme_scalars_count; i++)
        if(ci_equal(name, theme_scalars[i].name))
            return parse_colour(value, (sap_colour *)((char *)theme + theme_scalars[i].offset))
                       ? SAP_THEME_INI_FIELD
                       : SAP_THEME_INI_ERROR;

    for(size_t i = 0; i < theme_parts_count; i++)
        if(ci_equal(name, theme_parts[i].name))
        {
            const theme_part *p = &theme_parts[i];

            return parse_part(value, (sap_pattern *)((char *)theme + p->pattern),
                              (sap_colour *)((char *)theme + p->fg), (sap_colour *)((char *)theme + p->bg))
                       ? SAP_THEME_INI_FIELD
                       : SAP_THEME_INI_ERROR;
        }

    /* An unknown Theme.* key: skipped, so a newer SAPPHIRE's keys do not break an older one. */
    return SAP_THEME_INI_IGNORED;
}

size_t sap_theme_ini_format(const sap_theme *theme, char *out, size_t size)
{
    char   buf[SAP_THEME_INI_MAX];
    size_t n   = 0;
    int    preset = sap_theme_preset_match(theme);

    n += snprintf(buf + n, sizeof(buf) - n, "Theme=%s\r\n",
                  preset >= 0 ? sap_theme_preset_name(preset) : "Custom");

    if(preset < 0)
    {
        for(size_t i = 0; i < theme_scalars_count && n < sizeof(buf); i++)
        {
            const sap_colour *c = (const sap_colour *)((const char *)theme + theme_scalars[i].offset);

            n += snprintf(buf + n, sizeof(buf) - n, "Theme.%s=%02X%02X%02X\r\n", theme_scalars[i].name, c->r,
                          c->g, c->b);
        }

        for(size_t i = 0; i < theme_parts_count && n < sizeof(buf); i++)
        {
            const theme_part *p = &theme_parts[i];
            const sap_pattern *pat = (const sap_pattern *)((const char *)theme + p->pattern);
            const sap_colour *fg = (const sap_colour *)((const char *)theme + p->fg);
            const sap_colour *bg = (const sap_colour *)((const char *)theme + p->bg);
            char              patbuf[17];

            format_pattern(patbuf, pat);
            n += snprintf(buf + n, sizeof(buf) - n, "Theme.%s=%02X%02X%02X,%02X%02X%02X,%s\r\n", p->name, fg->r,
                          fg->g, fg->b, bg->r, bg->g, bg->b, patbuf);
        }
    }

    /* The length actually in buf: snprintf truncates rather than overflows, and n is the would-be length. */
    size_t len = 0;

    while(len < sizeof(buf) - 1 && buf[len]) len++;

    if(size)
    {
        size_t copy = len < size - 1 ? len : size - 1;

        memcpy(out, buf, copy);
        out[copy] = 0;
    }

    return n;
}
