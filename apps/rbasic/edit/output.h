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
 * This program is distributed in the hope that it will be useful, but
 * WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the GNU
 * General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program. If not, see <https://www.gnu.org/licenses/>.
 */
/**
 * @file output.h
 * @brief The output screen's prompt, "Press any key to continue", on the page that shows (D336).
 *
 * QBasic 1.1 writes its prompt on the last row of the page that is shown, also when a program left another page
 * active (SCREEN 0, , 1, 0 or SCREEN 7, , 1, 0), and the prompt is not part of the output screen F4 shows again. This
 * part writes it and takes it away on a program's console (screen/text.h); the IDE waits for the key in between.
 */

#ifndef RBASIC_EDIT_OUTPUT_H
#define RBASIC_EDIT_OUTPUT_H

#include "screen/text.h"

#ifdef __cplusplus
extern "C"
{
#endif

    /** What rbe_prompt_show() changed, for rbe_prompt_hide(). */
    typedef struct
    {
        int     active, gfx_active;  ///< The pages that were active.
        int     page;                ///< The page written on.
        int     row, col;            ///< That page's cursor.
        uint8_t cells[2 * 80];       ///< In SCREEN 0, the row written over.
    } rbe_prompt;

    /** Writes @p text from the first column of the visible page's last row. */
    void rbe_prompt_show(rbs_console *c, const char *text, rbe_prompt *p);
    /** Puts back the row in SCREEN 0, the cursor and the active pages. */
    void rbe_prompt_hide(rbs_console *c, const rbe_prompt *p);

#ifdef __cplusplus
}
#endif

#endif