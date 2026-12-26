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
 * @file schemes.c
 * @brief The system theme as MAXVIEW draws it (D269).
 *
 * The theme is system-wide: one for the whole of DOS64, kept in SAPPHIRE.INI and read from the host
 * through the bindings (D269). MAXVIEW keeps no colour schemes of its own and does not edit the theme:
 * CONFIGURE's Sapphire theme pages edit it today, and the control panel takes that over when it comes.
 */

#include "schemes.h"

ui_theme ui_theme_from_system(const sap_theme *sys)
{
    /* GEM's lightest dither, density 1: an eighth of the pixels in the foreground. */
    static const sap_pattern lightest = {{0x44, 0x00, 0x11, 0x00, 0x44, 0x00, 0x11, 0x00}};

    ui_theme t;

    t.text      = sys->text;
    t.paper     = sys->paper;
    t.mnemonic  = sys->mnemonic;
    t.highlight = sys->highlight;
    t.shadow    = sys->shadow;

    t.desktop  = (ui_fill){sys->desktop_pattern, sys->desktop_fg, sys->desktop_bg};
    t.face     = (ui_fill){sys->face_pattern, sys->face_fg, sys->face_bg};
    t.title    = (ui_fill){sys->title_pattern, sys->title_fg, sys->title_bg};
    t.inactive = (ui_fill){sys->inactive_pattern, sys->inactive_fg, sys->inactive_bg};
    t.info     = (ui_fill){sys->info_pattern, sys->info_fg, sys->info_bg};
    t.track    = (ui_fill){sys->track_pattern, sys->track_fg, sys->track_bg};

    /* The dialog title bar MAXVIEW derives: the text colour on the paper colour under the lightest dither,
     * which is what ViewMAX's Color scheme — the default theme — had. */
    t.dialog_title = (ui_fill){lightest, sys->text, sys->paper};

    return t;
}
