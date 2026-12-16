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
 * @file dos64.c
 * @brief The text-mode user interface on DOS64's screen and keyboard.
 *
 * The cells go to the text screen row by row. Keys come from the console as DOS gives them, a zero and a scan code
 * for those without a character; Alt pressed and let go with no key in between, which the console does not report,
 * is found by watching the shift state while waiting. Mouse events will come with the mouse driver (M11).
 *
 * The cells hold the screen's code page, so while the screen is open the console gives typed characters in the code
 * page too, rather than as UTF-8 (decision D053). Code page 437's lines and symbols, which the library and its
 * programs draw, are turned into the code page's, with lib/nls, which the programs link.
 */

#include <stdlib.h>
#include <string.h>

#include <dos64/dos64.h>
#include <nls/codepage.h>
#include <nls/console.h>
#include <tui/dos64.h>

typedef struct
{
    uint16_t *saved;  ///< What the screen showed.
    unsigned  row, column, shape;
    bool      alt_down, alt_used;
    int64_t   encoding;  ///< The console's, put back when the screen closes.
} dos64_state;

static dos64_state state;

/**
 * Code page 437's shades, lines, boxes and blocks (0xB0 to 0xDF) in ASCII, for code pages that have neither them nor
 * anything near them among their single bytes, as double-byte code pages do (D056).
 */
static const uint8_t ascii_lines[48] = {':', ':', '#', '|', '+', '+', '+', '+', '+', '+', '|', '+', '+', '+', '+', '+',
                                        '+', '+', '+', '+', '-', '+', '+', '+', '+', '+', '+', '+', '+', '=', '+', '+',
                                        '+', '+', '+', '+', '+', '+', '+', '+', '+', '+', '+', '#', ' ', ' ', ' ', ' '};

/** What shows code page 437's characters 0x80 to 0xFF in the console's code page. */
static uint8_t glyphs[128];

/** ASCII for a character of code page 437 that the console's code page has nothing near to. */
static uint8_t ascii_glyph(uint8_t byte)
{
    switch(byte)
    {
        case 0xFB:  // √, the check mark
            return '*';
        case 0xFE:  // ■
            return '#';
        case 0xF8:  // °
            return 'o';
        case 0xF9:  // ∙
        case 0xFA:  // ·
            return '.';
        case 0xF0:  // ≡
            return '=';
        case 0xF1:  // ±
            return '+';
        case 0xAE:  // «
            return '<';
        case 0xAF:  // »
            return '>';
        default:
            return byte >= 0xB0 && byte <= 0xDF ? ascii_lines[byte - 0xB0] : '?';
    }
}

/**
 * The glyphs for the console's code page: each character's own byte there, or the nearest one the console would show
 * for it (D053), or ASCII. NULL in code page 437, or when lib/nls does not know the code page.
 */
static const uint8_t *code_page_glyphs(void)
{
    int64_t             number = dos64_syscall(DOS64_SYS_NLS_GET_CODEPAGE, 0, 0, 0, 0, 0, 0);
    const nls_codepage *active = number > 0 ? nls_codepage_find((uint16_t)number) : NULL;
    const nls_codepage *cp437  = nls_codepage_find(437);

    if(!active || !cp437 || active->number == 437) return NULL;

    for(unsigned i = 0; i < 128; i++)
    {
        uint8_t  exact;
        uint32_t character = cp437->to_unicode[i];

        // A double-byte code page keeps D056's ASCII lines, shades and blocks, which are drawn the same everywhere.
        if(nls_unicode_to_byte(active, character, &exact) && !nls_is_lead_byte(active, exact))
        {
            glyphs[i] = exact;
            continue;
        }

        if(nls_codepage_is_dbcs(active) && i >= 0x30 && i <= 0x5F)
        {
            glyphs[i] = ascii_lines[i - 0x30];
            continue;
        }

        int byte = nls_console_byte(active, character);

        // A byte that would start a pair is never a glyph of its own.
        glyphs[i] = (uint8_t)(byte <= 0 || byte == NLS_CONSOLE_UNKNOWN || nls_is_lead_byte(active, (uint8_t)byte)
                                  ? ascii_glyph((uint8_t)(0x80 + i))
                                  : byte);
    }

    return glyphs;
}

/** The console's code page's DBCS lead byte table: a length word, then the ranges, ending with 0, 0. */
static uint8_t dbcs_table[DOS64_DBCS_TABLE_SIZE + 2];

/** Whether the console shows a double-byte code page: its DBCS lead byte table has ranges. */
static bool double_byte(void)
{
    int64_t length =
        dos64_syscall(DOS64_SYS_NLS_DBCS, 0, 0, (uint64_t)(uintptr_t)dbcs_table, DOS64_DBCS_TABLE_SIZE, 0, 0);

    // Always ended by 0, 0, whatever the call gave.
    dbcs_table[sizeof(dbcs_table) - 2] = dbcs_table[sizeof(dbcs_table) - 1] = 0;

    return length > 4;
}

static void present(void *context, const uint16_t *cells, unsigned columns, unsigned top, unsigned count)
{
    (void)context;

    for(unsigned r = top; r < top + count; r++) dos64_video_write_cells(r, 0, cells + (size_t)r * columns, columns);
}

static void cursor(void *context, unsigned row, unsigned column, bool visible)
{
    (void)context;

    if(!visible)
    {
        dos64_video_cursor_shape(0, 0, 1);
        return;
    }

    dos64_video_set_cursor(row, column, 0);
    dos64_video_cursor_shape(state.shape >> 8 & 0xFF, state.shape & 0xFF, 0);
}

/** The letter of an Alt key's scan code, or 0: Q to P, A to L, Z to M, and the digits. */
static uint16_t alt_letter(uint8_t scan)
{
    static const char top[] = "QWERTYUIOP", middle[] = "ASDFGHJKL", bottom[] = "ZXCVBNM";

    if(scan >= 0x10 && scan <= 0x19) return (uint16_t)top[scan - 0x10];
    if(scan >= 0x1E && scan <= 0x26) return (uint16_t)middle[scan - 0x1E];
    if(scan >= 0x2C && scan <= 0x32) return (uint16_t)bottom[scan - 0x2C];
    if(scan >= 0x78 && scan <= 0x80) return (uint16_t)('1' + scan - 0x78);
    if(scan == 0x81) return '0';

    return 0;
}

/** The key of an extended scan code, with the modifiers it implies. */
static uint16_t extended_key(uint8_t scan, uint8_t *modifiers)
{
    // The Ctrl forms of the arrows and the editing keys have codes of their own: Ctrl is pressed with them, even when
    // it is let go before the key is read.
    static const uint8_t ctrl_codes[] = {0x73, 0x74, 0x75, 0x76, 0x77, 0x84, 0x8D, 0x91, 0x92, 0x93};

    for(unsigned i = 0; i < sizeof(ctrl_codes); i++)
        if(scan == ctrl_codes[i]) *modifiers |= TUI_MOD_CTRL;

    switch(scan)
    {
        case 0x48:
        case 0x8D:
            return TUI_KEY_UP;
        case 0x50:
        case 0x91:
            return TUI_KEY_DOWN;
        case 0x4B:
        case 0x73:
            return TUI_KEY_LEFT;
        case 0x4D:
        case 0x74:
            return TUI_KEY_RIGHT;
        case 0x47:
        case 0x77:
            return TUI_KEY_HOME;
        case 0x4F:
        case 0x75:
            return TUI_KEY_END;
        case 0x49:
        case 0x84:
            return TUI_KEY_PAGE_UP;
        case 0x51:
        case 0x76:
            return TUI_KEY_PAGE_DOWN;
        case 0x52:
        case 0x92:
            return TUI_KEY_INSERT;
        case 0x53:
        case 0x93:
            return TUI_KEY_DELETE;
        case 0x0F:
            return TUI_KEY_BACKTAB;
        case 0x85:
        case 0x86:
            return (uint16_t)(TUI_KEY_F1 + 10 + scan - 0x85);
        default:
            break;
    }

    // F1 to F10, alone and with Shift, Ctrl or Alt.
    if(scan >= 0x3B && scan <= 0x44) return (uint16_t)(TUI_KEY_F1 + scan - 0x3B);
    if(scan >= 0x54 && scan <= 0x5D) return (uint16_t)(TUI_KEY_F1 + scan - 0x54);
    if(scan >= 0x5E && scan <= 0x67) return (uint16_t)(TUI_KEY_F1 + scan - 0x5E);
    if(scan >= 0x68 && scan <= 0x71) return (uint16_t)(TUI_KEY_F1 + scan - 0x68);

    uint16_t letter = alt_letter(scan);

    if(letter) *modifiers |= TUI_MOD_ALT;

    return letter;
}

static uint8_t modifiers_now(int64_t shift)
{
    uint8_t m = 0;

    if(shift & (DOS64_KEY_LEFT_SHIFT | DOS64_KEY_RIGHT_SHIFT)) m |= TUI_MOD_SHIFT;
    if(shift & DOS64_KEY_CTRL) m |= TUI_MOD_CTRL;
    if(shift & DOS64_KEY_ALT) m |= TUI_MOD_ALT;

    return m;
}

static bool next_event(void *context, tui_event *event, bool wait)
{
    (void)context;

    for(;;)
    {
        int64_t shift = dos64_keyboard_state(-1);

        if(dos64_console_status() > 0)
        {
            int     key       = (int)(dos64_console_read(0) & 0xFF);
            uint8_t modifiers = modifiers_now(shift);

            event->kind = TUI_EVENT_KEY;

            if(key)
                event->key = (uint16_t)key;
            else
                event->key = extended_key((uint8_t)(dos64_console_read(0) & 0xFF), &modifiers);

            event->modifiers = modifiers;
            state.alt_used   = true;

            if(event->key) return true;

            continue;
        }

        // Alt let go with nothing pressed while it was down.
        if(shift & DOS64_KEY_ALT)
        {
            if(!state.alt_down) state.alt_used = false;

            state.alt_down = true;
        }
        else if(state.alt_down)
        {
            state.alt_down = false;

            if(!state.alt_used)
            {
                event->kind = TUI_EVENT_KEY;
                event->key  = TUI_KEY_ALT;
                return true;
            }
        }

        if(!wait) return false;

        dos64_sleep(10);
    }
}

bool tui_dos64_open(tui_screen *screen, const tui_theme *theme)
{
    dos64_video_mode mode;
    unsigned         columns = 80, rows = 25;

    if(dos64_video_get_mode(&mode) >= 0 && mode.columns && mode.rows)
    {
        columns = mode.columns;
        rows    = mode.rows;
    }

    tui_backend backend = {.present    = present,
                           .next_event = next_event,
                           .cursor     = cursor,
                           .allocate   = malloc,
                           .free       = free,
                           .glyphs     = code_page_glyphs(),
                           .lead_bytes = double_byte() ? dbcs_table + 2 : NULL};

    memset(&state, 0, sizeof(state));
    state.encoding = dos64_console_encoding(DOS64_CONSOLE_CODEPAGE);
    dos64_video_get_cursor(0, &state.row, &state.column, &state.shape);
    state.saved = malloc((size_t)columns * rows * sizeof(uint16_t));

    if(!state.saved || !tui_open(screen, columns, rows, &backend, theme))
    {
        if(state.encoding >= 0) dos64_console_encoding((int)state.encoding);

        free(state.saved);
        return false;
    }

    for(unsigned r = 0; r < rows; r++) dos64_video_read_cells(r, 0, state.saved + (size_t)r * columns, columns);

    // The screen starts as it was, so that a program may draw only part of it.
    memcpy(screen->cells, state.saved, (size_t)columns * rows * sizeof(uint16_t));
    dos64_video_cursor_shape(0, 0, 1);
    return true;
}

void tui_dos64_close(tui_screen *screen)
{
    if(state.saved)
        for(unsigned r = 0; r < screen->rows; r++)
            dos64_video_write_cells(r, 0, state.saved + (size_t)r * screen->columns, screen->columns);

    dos64_video_set_cursor(state.row, state.column, 0);
    dos64_video_cursor_shape(state.shape >> 8 & 0xFF, state.shape & 0xFF, 0);
    free(state.saved);
    state.saved = NULL;

    if(state.encoding >= 0) dos64_console_encoding((int)state.encoding);

    tui_close(screen);
}