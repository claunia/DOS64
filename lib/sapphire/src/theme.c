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
 */

#include "sap_theme.h"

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

    /* ViewMAX's Color scheme, as MAXVIEW's ui_default_theme() gave it (D269): black on white, a light blue and
     * light grey desktop, cyan and grey raised things, light blue titles on light cyan. */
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

/** Gives @p t the colour set's six fills; the scalar colours stay the default theme's, as VIEWMAX.INI gives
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
    if(index == SAP_THEME_PRESET_FREEGEM) return "FreeGEM";

    return drdos_sets[index - SAP_THEME_PRESET_MONOCHROME].name;
}

bool sap_theme_preset(int index, sap_theme *theme)
{
    if(index < 0 || index >= SAP_THEME_PRESET_COUNT || theme == 0) return false;

    switch(index)
    {
    case SAP_THEME_PRESET_DEFAULT: *theme = sap_theme_default(); break;
    case SAP_THEME_PRESET_FREEGEM: *theme = freegem_theme(); break;
    default:
        /* The DR DOS 6 sets keep the default theme's scalar colours; VIEWMAX.INI gives only the fills. */
        *theme = sap_theme_default();
        gem_set_apply(&drdos_sets[index - SAP_THEME_PRESET_MONOCHROME], theme);
        break;
    }

    return true;
}
