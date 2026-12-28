// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
 * <https://llvm.org/LICENSE.txt> for the license and its exceptions.
 */
/**
 * @file theme.h
 * @brief The system theme, as programs see it: one theme for the whole of DOS64 (D269).
 *
 * The theme is system-wide: stored once in SAPPHIRE.INI, read by SAPPHIRE at start-up and on every program
 * start, and used by every program. A program reads it through sap_theme_get() and changes it through
 * sap_theme_set(), which applies it live and persists it; CONFIGURE's page edits the same file. The types
 * (sap_theme, sap_colour, sap_pattern) are defined in <sapphire/sapphire.h>, which includes this header.
 */

#ifndef DOS64_SDK_SAPPHIRE_THEME_H
#define DOS64_SDK_SAPPHIRE_THEME_H

#include <stdbool.h>

#include <sapphire/sapphire.h>

#ifdef __cplusplus
extern "C"
{
#endif

    /** The system theme, as a live pointer the program reads in its own address space (D343, D403). The
     *  pointer stays valid while the program runs; the theme changes under it when any program sets a new
     *  one. */
    const sap_theme *sap_theme_get(sap_handle *h);

    /** The system theme's selector name, as SAPPHIRE.INI gives it: a preset's name, or "Custom". */
    const char *sap_theme_name(sap_handle *h);

    /** Sets the system theme to @p theme under the selector name @p name (a preset's name, or "Custom"),
     *  applies it live to every program, and persists it to SAPPHIRE.INI. Returns false when the file could
     *  not be written; the theme is set either way. */
    bool sap_theme_set(sap_handle *h, const sap_theme *theme, const char *name);

    /** The number of built-in theme presets (SAP_THEME_PRESET_COUNT). */
    int sap_theme_preset_count(sap_handle *h);

    /** Preset @p index's name, or NULL when out of range. */
    const char *sap_theme_preset_name(sap_handle *h, int index);

    /** Gives @p theme preset @p index's colours and patterns, read from the host; false when out of range.
     *  The presets are the default, the classic ViewMAX scheme, FreeGEM's classic look, and DR DOS 6's eight
     *  colour sets. */
    bool sap_theme_preset(sap_handle *h, int index, sap_theme *theme);

#ifdef __cplusplus
}
#endif

#endif /* DOS64_SDK_SAPPHIRE_THEME_H */
