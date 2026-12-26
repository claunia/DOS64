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
 * @file theme_ini.h
 * @brief The system theme as SAPPHIRE.INI keeps it: loading it and writing it back (D269).
 *
 * The path is a parameter so the host's unit tests can work on temporary files; SAPPHIRE itself passes
 * SAPPHIRE.INI. The parsing and formatting of the keys themselves is lib/sapphire's sap_theme_ini_pair()
 * and sap_theme_ini_format().
 */

#ifndef SAPPHIRE_THEME_INI_H
#define SAPPHIRE_THEME_INI_H

#include <stdbool.h>
#include <stddef.h>

#include "sap_theme.h"

#ifdef __cplusplus
extern "C"
{
#endif

    /**
     * Reads the theme from the INI file at @p path into @p theme and the selector name it was read under
     * into @p name of @p name_size. Without the file, or without a Theme key in it, the theme is the default
     * and the name "Default". A preset key gives that preset and its canonical name; "Custom" or any field
     * key gives the name "Custom".
     */
    void theme_ini_load(const char *path, sap_theme *theme, char *name, size_t name_size);

    /**
     * Writes @p theme to the INI file at @p path under the selector name @p name, keeping the file's other
     * keys: every line but the Theme keys is copied as it is and the new theme block is appended. The
     * selector line keeps @p name when the theme is exactly the preset it names (DR DOS's Color and the
     * default are the same scheme, and either name may be the one chosen); otherwise the block is what
     * sap_theme_ini_format() gives. Returns false when the file could not be read or written.
     */
    bool theme_ini_save(const char *path, const sap_theme *theme, const char *name);

#ifdef __cplusplus
}
#endif

#endif /* SAPPHIRE_THEME_INI_H */
