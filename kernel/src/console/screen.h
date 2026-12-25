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
 * @file screen.h
 * @brief The text screen: a grid of character cells drawn on the framebuffer.
 *
 * Like VGA text mode, each cell holds a code page 437 character and an attribute: foreground colour in bits 0-3,
 * background in bits 4-6, and bit 7 for blinking text or, when blinking is off, a bright background. Changes are kept
 * in the cell grid and drawn in batches, at each of the display's frames or when screen_flush() is called.
 */

#ifndef DOS64_KERNEL_CONSOLE_SCREEN_H
#define DOS64_KERNEL_CONSOLE_SCREEN_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define SCREEN_COLUMNS  80  ///< The most columns; 40-column modes use half.
#define SCREEN_MAX_ROWS 50
#define SCREEN_PAGES    8  ///< Pages of 25-row modes; 43- and 50-row modes have half as many.

/// The default attribute: light grey on black.
#define SCREEN_DEFAULT_ATTRIBUTE 0x07

/** Sets up an 80x25 screen, cleared, with the cursor at the top left. Returns false without a framebuffer. */
bool screen_init(void);

/**
 * Switches to 25 lines with the 8x16 font, or 43 or 50 lines with the 8x8 font, like MODE CON LINES=. The screen is
 * cleared. Returns false for any other number of lines.
 */
bool screen_set_rows(uint32_t rows);

/**
 * Sets a text mode: 40 or 80 columns of 25 rows, 80 columns of 43 or 50 rows, or monochrome 80x25 as on MDA. With
 * @p clear every page is blanked; page 0 is shown either way. False for any other combination.
 */
bool screen_set_mode(uint32_t columns, uint32_t rows, bool mono, bool clear);

uint32_t screen_columns(void);
uint32_t screen_rows(void);
uint32_t screen_pages(void);
bool     screen_mono(void);

/** The page shown, which the console and the other screen_* functions use. */
uint32_t screen_page(void);

/** Shows another page. False when there is no such page in this mode. */
bool screen_set_page(uint32_t page);

/** Cells and cursors of any page, shown or not. */
void     screen_put_page(uint32_t page, uint32_t column, uint32_t row, uint8_t character, uint8_t attribute);
uint16_t screen_get_page(uint32_t page, uint32_t column, uint32_t row);
void     screen_set_cursor_page(uint32_t page, uint32_t column, uint32_t row);
void     screen_get_cursor_page(uint32_t page, uint32_t *column, uint32_t *row);

/** Stores one cell. Out of range positions are ignored. */
void screen_put(uint32_t column, uint32_t row, uint8_t character, uint8_t attribute);

/** Returns a cell as character | attribute << 8, like VGA text memory. */
uint16_t screen_get(uint32_t column, uint32_t row);

/** Clears the whole screen with @p attribute and moves the cursor to the top left. */
void screen_clear(uint8_t attribute);

/**
 * Scrolls the window from (left, top) to (right, bottom), inclusive, by @p lines: up when positive, down when
 * negative. Lines scrolled in are blank with @p attribute; 0 lines blanks the whole window. Like INT 10h AH=06h/07h.
 */
void screen_scroll(uint32_t left, uint32_t top, uint32_t right, uint32_t bottom, int lines, uint8_t attribute);

/** The attribute screen_write() uses. */
void    screen_set_attribute(uint8_t attribute);
uint8_t screen_attribute(void);

/** Moves the cursor, clipped to the screen. */
void screen_set_cursor(uint32_t column, uint32_t row);
void screen_get_cursor(uint32_t *column, uint32_t *row);

/**
 * Writes text at the cursor like the BIOS teletype: carriage return, line feed, backspace (moves left without
 * erasing) and bell are obeyed, every other byte is shown as its glyph in the code page. Writing past the bottom
 * scrolls the screen up. In a double-byte code page the two bytes of a character stay in one row (screen_set_dbcs).
 */
void screen_write(const char *text, size_t length);

/**
 * Sets the cursor shape like INT 10h AH=01h: the first and last scan lines it covers, counted in a 16-line cell
 * (scaled for smaller cells). Bit 5 of @p start hides the cursor. The default is lines 13 to 14, an underline.
 */
void screen_set_cursor_shape(uint8_t start, uint8_t end);

/** The cursor shape, with bit 5 of @p start set when it is hidden. */
void screen_get_cursor_shape(uint8_t *start, uint8_t *end);

/** Chooses what attribute bit 7 means: blinking text (the default) or a bright background, like INT 10h AX=1003h. */
void screen_set_blink(bool enabled);

/** Whether the top attribute bit blinks rather than giving bright backgrounds. */
bool screen_blink(void);

/** Puts back the VGA text palette registers, EGA's 64 colours in the DAC, a black border and blinking. */
void screen_reset_colors(void);

/** Puts back the default colours of VGA's 256-colour modes: the default DAC, and palette registers 0 to 15. */
void screen_reset_colors_256(void);

/** The 0xRRGGBB colour of a DAC entry. */
uint32_t screen_dac_rgb(uint8_t entry);

/** The DAC entry palette register @p index gives. */
uint8_t screen_palette_register(uint32_t index);

/** The DAC entry of the border. */
uint8_t screen_border(void);

/** The bitmap of a character in the 8-line or the 16-line font. */
const uint8_t *screen_glyph(uint32_t height, uint8_t character);

/** Sets count DAC entries from first, three bytes (red, green, blue) each, 8 bits a component. */
void screen_set_dac(uint32_t first, uint32_t count, const uint8_t *rgb);
void screen_get_dac(uint32_t first, uint32_t count, uint8_t *rgb);

/** Sets the 16 palette registers and the border, each a DAC entry. */
void screen_set_palette(const uint8_t registers[16], uint8_t border);
void screen_get_palette(uint8_t registers[16], uint8_t *border);

/** Scan lines of a character in the current mode: 16, or 8 with 43 or 50 rows. */
uint32_t screen_font_height(void);

/**
 * Replaces count characters from first in the current mode's font with bitmaps of height lines each, at most the
 * mode's own height; shorter glyphs get blank lines below.
 */
bool screen_load_font(uint32_t height, uint32_t first, uint32_t count, const uint8_t *bitmaps);

/** Copies the 256 characters of the 16-line or the 8-line font. */
bool screen_get_font(uint32_t height, uint8_t *bitmaps);

/**
 * Sets the code page's fonts, 256 glyphs of 16 and of 8 lines, which text modes start with from now on, and shows them
 * at once; NULL for either goes back to the built-in code page 437 one. The memory must stay.
 */
void screen_set_codepage_font(const uint8_t *font16_glyphs, const uint8_t *font8_glyphs);

/** The glyph of a character of two bytes, 16x16 with 2 bytes a line, the left half first; NULL when there is none. */
typedef const uint8_t *(*screen_wide_glyph)(uint8_t lead, uint8_t trail);

/**
 * Makes the screen show a double-byte code page (decision D056), or single bytes again with NULL: @p lead_bytes are
 * ranges of lead bytes, first and last, then 0, 0, as nls_codepage has them. A lead byte and a trail byte (0x40 and
 * up) after it in the same row are one character, drawn across the two cells with @p glyph, each half in its own
 * cell's colours, as DOS/V did. The teletype keeps the two together: a character that would start in the last column
 * goes to the next line, and writing over half of one blanks the other half. The memory must stay.
 */
void screen_set_dbcs(const uint8_t *lead_bytes, screen_wide_glyph glyph);

#define SCREEN_OVERLAYS         3            ///< Overlays the screen shows at once.
#define SCREEN_PROGRAM_OVERLAYS 2            ///< Those programs may set, 0 and 1; the next is the kernel's.
#define SCREEN_OVERLAY_SOUNDS   2            ///< The kernel's: ShowSounds's symbol for a sound (D237).
#define SCREEN_AT_CURSOR        0xFFFFFFFFU  ///< screen_set_overlay's column: from the cursor of the page shown.

/**
 * Shows @p count cells (character | attribute << 8) over the screen from (@p column, @p row) on, the cells under them
 * unchanged, as an input method shows what is being converted (decision D060): they continue on the next row at the
 * end of one, and a character of two bytes that would start in the last column starts the next row; a @p column of
 * SCREEN_AT_CURSOR puts them where the cursor of the page shown is. @p cursor is the cell the cursor is shown on
 * instead of its own place, @p count for just after the last one, or -1. Overlay @p index (0 to SCREEN_OVERLAYS - 1)
 * is shown over the earlier ones; @p count 0 removes it. A mode change removes them all. False for a position out of
 * the screen or too many cells.
 */
bool screen_set_overlay(uint32_t index, uint32_t column, uint32_t row, const uint16_t *cells, uint32_t count,
                        int32_t cursor);

/** Draws every cell with its foreground and background colours swapped, or as they are again: ShowSounds's flash. */
void screen_set_flash(bool on);

/** Bytes screen_save_state() writes: the mode, cursors, palette, DAC and fonts, not the cells. */
size_t screen_state_size(void);
void   screen_save_state(void *buffer);
bool   screen_restore_state(const void *buffer);

/** Draws every changed cell now. */
void screen_flush(void);

/** Whether the start-up logo is shown (D271). */
bool screen_logo_shown(void);

/** Takes the start-up logo away, at the next flush, for the text behind it to be seen; from interrupts too. */
void screen_logo_hide(void);

/**
 * Blanks the screen, for the power timers (D406), or shows it again, at the next flush; from interrupts too. Blanking
 * is refused, false, behind the start-up logo and in the native graphics mode, whose display programs draw on
 * themselves.
 */
bool screen_set_blank(bool blank);

/** Whether the screen is blank. */
bool screen_blank(void);

/**
 * The cells of every page, SCREEN_COLUMNS to a row and SCREEN_MAX_ROWS * SCREEN_COLUMNS to a page, for mapping into a
 * program: their physical address and size in pages, and the offset of the page shown.
 */
uint64_t screen_cells_physical(void);
uint64_t screen_cells_pages(void);
uint64_t screen_page_offset(void);

/** A program has the cells mapped: they are checked for changes at every redraw from now on. */
void screen_note_mapped(void);

/**
 * The mouse cursor (D066), drawn over the cell at @p column and @p row of the page shown without changing the cell:
 * its character and attribute word ANDed with @p and_mask and XORed with @p xor_mask, or with @p hardware, the scan
 * lines @p and_mask to @p xor_mask inverted. Hidden when not @p shown.
 */
void screen_set_pointer(bool shown, uint32_t column, uint32_t row, bool hardware, uint16_t and_mask, uint16_t xor_mask);

#endif  // DOS64_KERNEL_CONSOLE_SCREEN_H