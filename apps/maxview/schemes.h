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
 * @file schemes.h
 * @brief The system theme as MAXVIEW draws it, and the Color Schemes dialog (D269).
 *
 * The theme is system-wide: one is chosen for the whole of DOS64, kept in SAPPHIRE.INI, and used by every
 * program. MAXVIEW keeps no colour schemes of its own; its dialog chooses among the built-in presets and
 * sets the system theme.
 */

#ifndef MAXVIEW_SCHEMES_H
#define MAXVIEW_SCHEMES_H

#include <stdbool.h>

#include <sapphire/sapphire.h>

#include "ui.h"

#ifdef __cplusplus
extern "C"
{
#endif

    /** The system theme as MAXVIEW draws it: the host's sap_theme field for field, plus the dialog title
     *  bar, which MAXVIEW derives from the text and paper colours. */
    ui_theme ui_theme_from_system(const sap_theme *sys);

    /** The Color Schemes dialog: a chooser of the built-in presets — the default, FreeGEM's classic look
     *  and DR DOS 6's eight colour sets — that sets the system theme for the whole of DOS64 (D269), which
     *  every program then uses. True when one was chosen with OK. */
    bool schemes_dialog(sap_handle *h);

#ifdef __cplusplus
}
#endif

#endif  // MAXVIEW_SCHEMES_H
