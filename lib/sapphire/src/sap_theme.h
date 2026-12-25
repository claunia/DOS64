// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
 * <https://llvm.org/LICENSE.txt> for the license and its exceptions.
 */
/**
 * @file sap_theme.h
 * @brief Sapphire's themes: the colours and patterns everything is drawn with, and the built-in presets (D269).
 *
 * One theme is chosen for the whole of DOS64 and used by every program: the host reads it at start-up and gives
 * it to each program, and MAXVIEW's Color Schemes dialog and CONFIGURE's page set it. A theme may give any
 * colour, not only GEM's sixteen. The presets are the default (DR DOS 6's Color set), FreeGEM's classic look,
 * and DR DOS 6's eight colour sets, converted from GEM's VDI terms to true colour.
 */

#ifndef DOS64_SAPPHIRE_THEME_H
#define DOS64_SAPPHIRE_THEME_H

#include <stdbool.h>
#include <stdint.h>

#include "sap_draw.h"

#ifdef __cplusplus
extern "C"
{
#endif

    /** The colours and patterns things are drawn with, which the themes change (D269). */
    typedef struct
    {
        sap_colour  text, paper;
        sap_colour  mnemonic;
        sap_colour  highlight, shadow;
        sap_pattern desktop_pattern;
        sap_colour  desktop_fg, desktop_bg;
        sap_pattern face_pattern;
        sap_colour  face_fg, face_bg;
        sap_pattern title_pattern;
        sap_colour  title_fg, title_bg;
        sap_pattern inactive_pattern;
        sap_colour  inactive_fg, inactive_bg;
        sap_pattern info_pattern;
        sap_colour  info_fg, info_bg;
        sap_pattern track_pattern;
        sap_colour  track_fg, track_bg;
    } sap_theme;

    /** The default theme, ViewMAX's Color scheme: blue desktop, cyan and grey raised things, black on white. */
    sap_theme sap_theme_default(void);

    /* ----- The built-in presets. */

    /** The built-in theme presets, in the order MAXVIEW's Color Schemes dialog lists them. */
    typedef enum
    {
        SAP_THEME_PRESET_DEFAULT = 0, ///< The default theme; the same scheme as DR DOS 6's Color set.
        SAP_THEME_PRESET_FREEGEM,     ///< FreeGEM/OpenGEM's classic look, measured from OpenGEM on VGA.
        SAP_THEME_PRESET_MONOCHROME,  ///< DR DOS 6's eight colour sets, from VIEWMAX.INI.
        SAP_THEME_PRESET_COLOR,
        SAP_THEME_PRESET_LCD_PLASMA,
        SAP_THEME_PRESET_BRIGHT,
        SAP_THEME_PRESET_PASTEL,
        SAP_THEME_PRESET_PASTURE,
        SAP_THEME_PRESET_TRAD,
        SAP_THEME_PRESET_SUNSET,
        SAP_THEME_PRESET_COUNT
    } sap_theme_preset_id;

    /** The number of built-in presets. */
    int sap_theme_preset_count(void);

    /** Preset @p index's name, or NULL when out of range. */
    const char *sap_theme_preset_name(int index);

    /** Gives @p theme preset @p index's colours and patterns; false when out of range. */
    bool sap_theme_preset(int index, sap_theme *theme);

    /* ----- GEM's colours and patterns, for converting GEM's schemes. */

    /** GEM's colour for VDI index @p vdi (0 to 15, wrapped), as DOS64 renders it. */
    sap_colour sap_theme_vdi_colour(int vdi);

    /** GEM's dither pattern of density @p style, 1 (lightest) to 8 (solid); out-of-range styles are clamped. */
    const sap_pattern *sap_theme_gem_pattern(int style);

#ifdef __cplusplus
}
#endif

#endif /* DOS64_SAPPHIRE_THEME_H */
