// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
 * <https://llvm.org/LICENSE.txt> for the license and its exceptions.
 */
/**
 * @file dos64.c
 * @brief The text-mode user interface on DOS64's screen and keyboard.
 *
 * The cells go to the text screen row by row. Keys come from the console as DOS gives them, a zero and a scan code
 * for those without a character; Alt pressed and let go with no key in between, which the console does not report,
 * is found by watching the shift state while waiting.
 *
 * The mouse is reset and its cursor shown while the screen is open (D066). Its state is looked at while waiting, and
 * turned into events: the presses and releases the kernel counted since the last look, with where they were, so that a
 * click between two looks is not lost; a move when the pointer is on another cell; the wheel's steps; and while a
 * button is held, a repeat after 400 ms and then every 60 ms.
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

#define MOUSE_QUEUE     8
#define DOUBLE_CLICK    500  ///< Milliseconds between the presses of a double click.
#define REPEAT_DELAY    400  ///< Milliseconds a button is held before it repeats.
#define REPEAT_INTERVAL 60

typedef struct
{
    uint16_t *saved;               ///< What the screen showed.
    unsigned  row, column, shape;  ///< The cursor as the program had it, put back when the screen closes.
    unsigned  insert_first;        ///< The first scan line of the insert cursor, in sixteenths of the cell.
    bool      alt_down, alt_used;
    int64_t   encoding;  ///< The console's, put back when the screen closes.

    bool      mouse;           ///< There is a mouse, and the screen uses it.
    unsigned  step_x, step_y;  ///< Virtual coordinates of a cell.
    uint8_t   buttons;         ///< The buttons down, as the events said.
    uint16_t  mouse_row, mouse_column;
    int64_t   last_click;  ///< When the left button was last pressed, and where.
    uint16_t  click_row, click_column;
    int64_t   next_repeat;
    tui_event queue[MOUSE_QUEUE];
    unsigned  queued, taken;
} dos64_state;

static dos64_state state;
static bool        use_mouse = true;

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

/**
 * The first scan line of a cursor on the last two scan lines of a cell @p height lines high. DOS64's console takes a
 * cursor's scan lines in sixteenths of the cell, whatever its height, and scales them to it: this is the first
 * sixteenth that becomes the cell's last line but one.
 */
static unsigned insert_first(unsigned height)
{
    if(height < 2 || height > 16) height = 16;

    return ((height - 2) * 16 + height - 1) / height;
}

static void cursor(void *context, unsigned row, unsigned column, tui_cursor_shape shape)
{
    (void)context;

    if(shape == TUI_CURSOR_HIDDEN)
    {
        dos64_video_cursor_shape(0, 0, 1);
        return;
    }

    // As MS-DOS 6's EDIT: a line under the character while inserting, the whole cell while overtyping.
    dos64_video_set_cursor(row, column, 0);
    dos64_video_cursor_shape(shape == TUI_CURSOR_OVERTYPE ? 0 : state.insert_first, 15, 0);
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
    // The Ctrl and Alt forms of the arrows, the editing keys, Tab, Enter, Backspace, Esc and the punctuation, and the
    // Shift, Ctrl and Alt forms of the function keys, have codes of their own: the key that makes them is held with
    // them, even when it is let go before the key is read.
    static const uint8_t ctrl_codes[] = {0x73, 0x74, 0x75, 0x76, 0x77, 0x84, 0x8D, 0x91, 0x92, 0x93, 0x94, 0x89, 0x8A};
    static const uint8_t alt_codes[]  = {0x01, 0x0E, 0x1A, 0x1B, 0x1C, 0x27, 0x28, 0x29, 0x2B, 0x33, 0x34,
                                         0x35, 0x37, 0x4A, 0x4E, 0x82, 0x83, 0x97, 0x98, 0x99, 0x9B, 0x9D,
                                         0x9F, 0xA0, 0xA1, 0xA2, 0xA3, 0xA4, 0xA5, 0xA6, 0x8B, 0x8C};

    for(unsigned i = 0; i < sizeof(ctrl_codes); i++)
        if(scan == ctrl_codes[i]) *modifiers |= TUI_MOD_CTRL;

    for(unsigned i = 0; i < sizeof(alt_codes); i++)
        if(scan == alt_codes[i]) *modifiers |= TUI_MOD_ALT;

    if((scan >= 0x54 && scan <= 0x5D) || scan == 0x87 || scan == 0x88) *modifiers |= TUI_MOD_SHIFT;
    if(scan >= 0x5E && scan <= 0x67) *modifiers |= TUI_MOD_CTRL;
    if(scan >= 0x68 && scan <= 0x71) *modifiers |= TUI_MOD_ALT;

    switch(scan)
    {
        case 0x48:
        case 0x8D:
        case 0x98:
            return TUI_KEY_UP;
        case 0x50:
        case 0x91:
        case 0xA0:
            return TUI_KEY_DOWN;
        case 0x4B:
        case 0x73:
        case 0x9B:
            return TUI_KEY_LEFT;
        case 0x4D:
        case 0x74:
        case 0x9D:
            return TUI_KEY_RIGHT;
        case 0x47:
        case 0x77:
        case 0x97:
            return TUI_KEY_HOME;
        case 0x4F:
        case 0x75:
        case 0x9F:
            return TUI_KEY_END;
        case 0x49:
        case 0x84:
        case 0x99:
            return TUI_KEY_PAGE_UP;
        case 0x51:
        case 0x76:
        case 0xA1:
            return TUI_KEY_PAGE_DOWN;
        case 0x52:
        case 0x92:
        case 0xA2:
            return TUI_KEY_INSERT;
        case 0x53:
        case 0x93:
        case 0xA3:
            return TUI_KEY_DELETE;
        case 0x0F:
            return TUI_KEY_BACKTAB;
        case 0x94:
        case 0xA5:
            return '\t';
        case 0x01:
            return 27;
        case 0x0E:
            return 8;
        case 0x1C:
        case 0xA6:
            return '\r';
        case 0x85:
        case 0x87:
        case 0x89:
        case 0x8B:
            return TUI_KEY_F1 + 10;
        case 0x86:
        case 0x88:
        case 0x8A:
        case 0x8C:
            return TUI_KEY_F1 + 11;
        default:
            break;
    }

    // Alt with the punctuation of the US layout's keys, and of the keypad.
    static const struct
    {
        uint8_t scan;
        char    key;
    } alt_punctuation[] = {
        {0x1A,  '['},
        {0x1B,  ']'},
        {0x27,  ';'},
        {0x28, '\''},
        {0x29,  '`'},
        {0x2B, '\\'},
        {0x33,  ','},
        {0x34,  '.'},
        {0x35,  '/'},
        {0x37,  '*'},
        {0x4A,  '-'},
        {0x4E,  '+'},
        {0x82,  '-'},
        {0x83,  '='},
        {0xA4,  '/'}
    };

    for(unsigned i = 0; i < sizeof(alt_punctuation) / sizeof(alt_punctuation[0]); i++)
        if(scan == alt_punctuation[i].scan) return (uint16_t)alt_punctuation[i].key;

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

/** Queues a mouse event at virtual coordinates @p x, @p y. */
static void queue_mouse(int32_t x, int32_t y, uint8_t pressed, uint8_t released, int wheel, uint8_t modifiers)
{
    if(state.queued - state.taken >= MOUSE_QUEUE) return;

    tui_event *e = &state.queue[state.queued++ % MOUSE_QUEUE];

    memset(e, 0, sizeof(*e));
    state.buttons = (uint8_t)((state.buttons | pressed) & ~released);
    e->kind       = TUI_EVENT_MOUSE;
    e->row        = (uint16_t)(y > 0 ? (unsigned)y / state.step_y : 0);
    e->column     = (uint16_t)(x > 0 ? (unsigned)x / state.step_x : 0);
    e->buttons    = state.buttons;
    e->pressed    = pressed;
    e->released   = released;
    e->wheel      = (int8_t)(wheel > 127 ? 127 : wheel < -127 ? -127 : wheel);
    e->modifiers  = modifiers;

    state.mouse_row    = e->row;
    state.mouse_column = e->column;

    if(pressed & TUI_MOUSE_LEFT)
    {
        int64_t now = dos64_ticks();

        e->double_click =
            now - state.last_click < DOUBLE_CLICK && state.click_row == e->row && state.click_column == e->column;
        state.last_click   = e->double_click ? 0 : now;
        state.click_row    = e->row;
        state.click_column = e->column;
    }

    if(pressed) state.next_repeat = dos64_ticks() + REPEAT_DELAY;
}

/** Looks at the mouse, queueing what it did since the last look. */
static void poll_mouse(uint8_t modifiers)
{
    dos64_mouse_status status;

    if(!state.mouse || dos64_mouse_get_status(&status) < 0) return;

    unsigned before = state.queued;

    // The left, right and middle buttons' presses and releases in the order they must have come in.
    for(int button = 0; button < 3; button++)
    {
        uint8_t           bit = (uint8_t)(1 << button);
        dos64_mouse_count presses, releases;

        dos64_mouse_presses(button, &presses);
        dos64_mouse_releases(button, &releases);

        if((state.buttons & bit) && releases.count > 0)
        {
            queue_mouse(releases.x, releases.y, 0, bit, 0, modifiers);
            releases.count--;
        }

        if(!(state.buttons & bit) && presses.count > 0) queue_mouse(presses.x, presses.y, bit, 0, 0, modifiers);

        if((state.buttons & bit) && releases.count > 0) queue_mouse(releases.x, releases.y, 0, bit, 0, modifiers);

        // Whatever was missed, as the buttons are now.
        if((status.buttons & bit) != (state.buttons & bit))
            queue_mouse(status.x, status.y, status.buttons & bit ? bit : 0, status.buttons & bit ? 0 : bit, 0,
                        modifiers);
    }

    unsigned row = (unsigned)status.y / state.step_y, column = (unsigned)status.x / state.step_x;

    if(status.wheel)
        queue_mouse(status.x, status.y, 0, 0, status.wheel, modifiers);
    else if(row != state.mouse_row || column != state.mouse_column)
        queue_mouse(status.x, status.y, 0, 0, 0, modifiers);

    // Buttons held where they are repeat.
    if(state.queued == before && (state.buttons & (TUI_MOUSE_LEFT | TUI_MOUSE_RIGHT)) &&
       dos64_ticks() >= state.next_repeat)
    {
        queue_mouse(status.x, status.y, 0, 0, 0, modifiers);
        state.queue[(state.queued - 1) % MOUSE_QUEUE].repeat = true;
        state.next_repeat                                    = dos64_ticks() + REPEAT_INTERVAL;
    }
}

static bool next_event(void *context, tui_event *event, bool wait)
{
    (void)context;

    for(;;)
    {
        if(state.taken != state.queued)
        {
            *event = state.queue[state.taken++ % MOUSE_QUEUE];
            return true;
        }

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

        poll_mouse(modifiers_now(shift));

        if(state.taken != state.queued) continue;

        if(!wait) return false;

        dos64_sleep(10);
    }
}

bool tui_dos64_open(tui_screen *screen, const tui_theme *theme)
{
    dos64_video_mode mode;
    unsigned         columns = 80, rows = 25, height = 16;

    if(dos64_video_get_mode(&mode) >= 0 && mode.columns && mode.rows)
    {
        columns = mode.columns;
        rows    = mode.rows;
        height  = mode.font_height;
    }

    tui_backend backend = {.present    = present,
                           .next_event = next_event,
                           .cursor     = cursor,
                           .allocate   = malloc,
                           .free       = free,
                           .glyphs     = code_page_glyphs(),
                           .lead_bytes = double_byte() ? dbcs_table + 2 : NULL};

    memset(&state, 0, sizeof(state));
    state.encoding     = dos64_console_encoding(DOS64_CONSOLE_CODEPAGE);
    state.insert_first = insert_first(height);
    dos64_video_get_cursor(0, &state.row, &state.column, &state.shape);
    state.saved = malloc((size_t)columns * rows * sizeof(uint16_t));

    bool read = state.saved != NULL;

    for(unsigned r = 0; r < rows && read; r++)
        read = dos64_video_read_cells(r, 0, state.saved + (size_t)r * columns, columns) >= 0;

    if(!read || !tui_open(screen, columns, rows, &backend, theme))
    {
        if(state.encoding >= 0) dos64_console_encoding((int)state.encoding);

        free(state.saved);
        state.saved = NULL;
        return false;
    }

    // The screen starts as it was, so that a program may draw only part of it.
    memcpy(screen->cells, state.saved, (size_t)columns * rows * sizeof(uint16_t));
    dos64_video_cursor_shape(0, 0, 1);

    dos64_mouse_info info;

    if(use_mouse && dos64_mouse_reset() > 0 && dos64_mouse_get_info(&info) >= 0 && info.width > 0 && info.height > 0)
    {
        state.mouse        = true;
        state.step_x       = (unsigned)info.width / columns ? (unsigned)info.width / columns : 1;
        state.step_y       = (unsigned)info.height / rows ? (unsigned)info.height / rows : 1;
        state.mouse_row    = 0xFFFF;
        state.mouse_column = 0xFFFF;
        dos64_mouse_show();
    }

    return true;
}

void tui_dos64_use_mouse(bool enabled) { use_mouse = enabled; }

void tui_dos64_close(tui_screen *screen)
{
    if(state.mouse) dos64_mouse_hide();

    state.mouse = false;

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