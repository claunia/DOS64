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
 * @file output.c
 * @brief "Press any key to continue" on the visible page, and taken away again (D336).
 */

#include "edit/output.h"

#include <string.h>

void rbe_prompt_show(rbs_console *c, const char *text, rbe_prompt *p)
{
    p->active     = c->active_page;
    p->gfx_active = c->gfx ? c->gfx->active_page : 0;

    // The page that shows is the one written on, for the while of the prompt.
    if(c->mode == 0)
        c->active_page = c->visual_page;
    else if(c->gfx)
        c->gfx->active_page = c->gfx->visual_page;

    p->page = c->active_page;
    p->row  = c->cursor_row[p->page];
    p->col  = c->cursor_col[p->page];

    if(c->mode == 0)
        memcpy(p->cells, c->vram + (size_t)p->page * c->page_size + (size_t)(c->rows - 1) * c->cols * 2,
               (size_t)c->cols * 2);

    c->cursor_row[p->page] = c->rows;
    c->cursor_col[p->page] = 1;
    rbs_write(c, (const uint8_t *)text, strlen(text));
}

void rbe_prompt_hide(rbs_console *c, const rbe_prompt *p)
{
    if(c->mode == 0)
        memcpy(c->vram + (size_t)p->page * c->page_size + (size_t)(c->rows - 1) * c->cols * 2, p->cells,
               (size_t)c->cols * 2);

    c->cursor_row[p->page] = p->row;
    c->cursor_col[p->page] = p->col;
    c->active_page         = p->active;

    if(c->gfx) c->gfx->active_page = p->gfx_active;
}