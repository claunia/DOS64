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
 * @file keys.c
 * @brief KEY: the function keys' texts, their line on the last row, and KEY LIST (D324).
 *
 * QBasic gives the keys no text of its own. The line shows ten keys in 80 columns and five in 40, eight columns each:
 * the key's number, as much of its text as fits in the next 7 columns less the number's, and a space. In SCREEN 0 the
 * text is in reverse video (black on grey when COLOR's background is 0, grey on black otherwise), and its control
 * characters show as symbols; in the graphics modes all of it is in the text colour.
 */

#include <stdio.h>
#include <string.h>

#include "screen/internal.h"

/** What the key line shows for each control character. */
static const uint8_t line_symbol[32] = {
    ' ', 1,  2,  3,  4,  5,  6,  14, 254, 26, '<', 127, 22, 27, 14, 15,
    16,  17, 18, 19, 20, 21, 22, 23, 24,  25, 26,  27,  16, 17, 24, 25,
};

void rbs_key_draw(rbs_console *c)
{
    int row = c->rows;
    if(!c->key_line)
    {
        rbs_clear_rows(c, row, row);
        return;
    }
    int color   = rbs_text_color(c);
    int reverse = c->mode != 0 ? color : c->background == 0 ? 0x70 : 0x07;
    int keys    = c->cols >= 80 ? 10 : 5;
    for(int k = 0; k < keys; k++)
    {
        char label[3];
        int  col = k * 8 + 1;
        int  n   = snprintf(label, sizeof(label), "%d", k + 1);
        for(int i = 0; i < n; i++) rbs_cell_set(c, row, col++, (uint8_t)label[i], color);
        size_t length = c->key_length[k];
        for(int i = 0; i < 7 - n; i++)
        {
            if((size_t)i < length)
            {
                uint8_t ch = c->key_text[k][i];
                rbs_cell_set(c, row, col++, ch < 32 ? line_symbol[ch] : ch, reverse);
            }
            else
                rbs_cell_set(c, row, col++, ' ', length > 0 ? reverse : color);
        }
        rbs_cell_set(c, row, col, ' ', color);
    }
}

int rbs_key_set(rbs_console *c, long n, const uint8_t *text, size_t length)
{
    if(n >= 15 && n <= 26)
    {
        if(length != 2) return RB_ERR_ILLEGAL_FUNCTION_CALL;
        memcpy(c->key_trap[n - 15], text, 2);
        c->key_trap_set[n - 15] = true;
        return RB_OK;
    }
    int k;
    if(n >= 1 && n <= 10)
        k = (int)n - 1;
    else if(n == 30 || n == 31)
        k = (int)n - 20;
    else
        return RB_ERR_ILLEGAL_FUNCTION_CALL;
    if(length > RBS_KEY_TEXT) length = RBS_KEY_TEXT;
    memcpy(c->key_text[k], text, length);
    c->key_length[k] = (uint8_t)length;
    if(c->key_line && k < 10) rbs_key_draw(c);
    return RB_OK;
}

void rbs_key_line(rbs_console *c, bool on)
{
    c->key_line = on;
    rbs_key_draw(c);
}

void rbs_key_list(rbs_console *c)
{
    for(int k = 0; k < 12; k++)
    {
        char label[5];
        snprintf(label, sizeof(label), "F%-3d", k + 1);
        rbs_write(c, (const uint8_t *)label, 4);
        /* The text as PRINT writes it, a carriage return as a space, up to a NUL. */
        for(size_t i = 0; i < c->key_length[k] && c->key_text[k][i] != 0; i++)
        {
            uint8_t ch = c->key_text[k][i] == 13 ? ' ' : c->key_text[k][i];
            rbs_write(c, &ch, 1);
        }
        rbs_print_end(c);
    }
}