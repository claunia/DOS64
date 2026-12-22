// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
 * <https://llvm.org/LICENSE.txt> for the license and its exceptions.
 */
/**
 * @file internal.h
 * @brief What the console's files share: cells, the cursor, scrolling and the graphics modes' characters.
 */

#ifndef RBASIC_SCREEN_INTERNAL_H
#define RBASIC_SCREEN_INTERNAL_H

#include "screen/text.h"

/** The active page's cursor. */
#define RBS_ROW(c) ((c)->cursor_row[(c)->active_page])
#define RBS_COL(c) ((c)->cursor_col[(c)->active_page])

/** What characters are written with: the attribute in SCREEN 0, the foreground colour in the graphics modes. */
int  rbs_text_color(const rbs_console *c);
/** Writes a cell of the active page, the cursor left where it is. */
void rbs_cell_set(rbs_console *c, int row, int col, uint8_t ch, int color);
/** Blanks rows of the active page: spaces of the current attribute in SCREEN 0, colour 0 in the graphics modes. */
void rbs_clear_rows(rbs_console *c, int top, int bottom);
/** Moves VIEW PRINT's rows up by one, the bottom one blank. */
void rbs_scroll(rbs_console *c);
/** To the start of the next line, scrolling when the cursor is on the view's last row or below it. */
void rbs_line_feed(rbs_console *c);
/** Writes a character at the cursor and moves it on, to the next line after the last column. */
void rbs_put(rbs_console *c, uint8_t ch);

/* The graphics modes' characters (gtext.c). */
void rbs_glyph(rbs_console *c, int row, int col, uint8_t ch, int color);
void rbs_gfx_scroll(rbs_console *c, int top, int bottom);
void rbs_gfx_clear_rows(rbs_console *c, int top, int bottom);
/** What SCREEN(row, col) reads in a graphics mode: the character whose glyph the cell shows, and its colour. */
void rbs_gfx_cell(const rbs_console *c, int row, int col, int *ch, int *attribute);

/* The function keys' line (keys.c). */
/** Draws the line on the last row when KEY ON, blanks the row otherwise. */
void rbs_key_draw(rbs_console *c);

#endif