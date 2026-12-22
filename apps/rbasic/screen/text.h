// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
 * <https://llvm.org/LICENSE.txt> for the license and its exceptions.
 */
/**
 * @file text.h
 * @brief RBASIC's console: QBasic's screen of text, its keyboard and its clock, as a model in memory (D324).
 *
 * The console is what PRINT, INPUT, LOCATE, COLOR, CLS, WIDTH, VIEW PRINT, KEY, SCREEN, DATE$, TIME$, TIMER and SLEEP
 * work on. In SCREEN 0 it keeps the text pages as a VGA does, a character and an attribute a cell, row after row, in
 * a model of the 32 KB at B800h; in the graphics modes it draws the characters, with the font it is given, into the
 * graphics part's surfaces (graphics/gfx.h), and reads them back from there for SCREEN(row, col).
 *
 * What only DOS64 has comes through callbacks: the keyboard (keys typed, waiting for one), the clock (the date and
 * time, setting them) and the beep. Whoever shows the console (the IDE's output screen, a compiled program's runtime)
 * reads the visible page from it and the cursor, and the graphics surfaces from the graphics part.
 *
 * Rows and columns are counted from 1, as QBasic counts them. Every statement returns 0 or QBasic's error number
 * (common/errors.h). Nothing here calls DOS64.
 */

#ifndef RBASIC_SCREEN_TEXT_H
#define RBASIC_SCREEN_TEXT_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "common/errors.h"
#include "common/rbasic.h"
#include "graphics/gfx.h"
#include "runtime/number.h"

#ifdef __cplusplus
extern "C"
{
#endif

#define RBS_VRAM_SIZE  32768  ///< The text pages' memory, as a VGA's at B800h.
#define RBS_MAX_PAGES  8      ///< The most text pages: 8 in 25 rows, 4 in 43 and 50.
#define RBS_KEY_TEXT   15     ///< The longest text KEY n gives a function key.
#define RBS_LINE_MAX   255    ///< The longest line INPUT and LINE INPUT take.
#define RBS_KEY_EXT    0x100  ///< Added to a scan code: a key that INKEY$ gives as CHR$(0) + CHR$(scan).
#define RBS_FIELDS_MAX 64     ///< The most variables one INPUT reads.
/**
 * The key a keyboard gives, once for each press, when Ctrl+Break is pressed while a program run from the IDE waits for
 * one: INPUT, LINE INPUT and RANDOMIZE's question stop reading their line, as Ctrl+C does there, while INKEY$, INPUT$
 * and the ON KEY traps never see it.
 */
#define RBS_KEY_BREAK  0x200
/** What rbs_input() and rbs_line_input() return when Ctrl+Break or Ctrl+C stopped the line: nothing was read. */
#define RBS_BREAK      (-2)

    /* Scan codes of the extended keys the line editor uses. */
#define RBS_KEY_F1         (RBS_KEY_EXT | 59)
#define RBS_KEY_F10        (RBS_KEY_EXT | 68)
#define RBS_KEY_F11        (RBS_KEY_EXT | 133)
#define RBS_KEY_F12        (RBS_KEY_EXT | 134)
#define RBS_KEY_HOME       (RBS_KEY_EXT | 71)
#define RBS_KEY_UP         (RBS_KEY_EXT | 72)
#define RBS_KEY_LEFT       (RBS_KEY_EXT | 75)
#define RBS_KEY_RIGHT      (RBS_KEY_EXT | 77)
#define RBS_KEY_END        (RBS_KEY_EXT | 79)
#define RBS_KEY_DOWN       (RBS_KEY_EXT | 80)
#define RBS_KEY_INSERT     (RBS_KEY_EXT | 82)
#define RBS_KEY_DELETE     (RBS_KEY_EXT | 83)
#define RBS_KEY_CTRL_LEFT  (RBS_KEY_EXT | 115)
#define RBS_KEY_CTRL_RIGHT (RBS_KEY_EXT | 116)
#define RBS_KEY_CTRL_END   (RBS_KEY_EXT | 117)

    /**
     * The keyboard. A key is a character, 1 to 255, or RBS_KEY_EXT plus the scan code of a key without one (a function
     * key, an arrow, Alt with a letter), as INKEY$ gives them; the function keys come as they are, the console puts
     * the texts KEY gave them in their place.
     */
    typedef struct rbs_keyboard
    {
        void *ctx;
        /** Takes the next key typed: false when none is waiting. */
        bool (*read)(void *ctx, int *key);
        /** Waits for a key and takes it. */
        int (*wait)(void *ctx);
        /**
         * SLEEP: waits until a key is typed after the call, or the time passes (milliseconds; negative waits for a key
         * alone), and leaves the key to be read. A key already waiting does not end it.
         */
        void (*sleep)(void *ctx, long milliseconds);
    } rbs_keyboard;

    /** A date and a time of day, as DOS gives them. */
    typedef struct rbs_datetime
    {
        int year, month, day;                 ///< 1980 to 2099, 1 to 12, 1 to 31.
        int hour, minute, second, hundredth;  ///< 0 to 23, 0 to 59, 0 to 59, 0 to 99.
    } rbs_datetime;

    /** The clock. */
    typedef struct rbs_clock
    {
        void *ctx;
        /** The date and the time now. */
        void (*now)(void *ctx, rbs_datetime *now);
        /** Sets the date (only year, month and day are read): 0 or an error number. */
        int (*set_date)(void *ctx, const rbs_datetime *date);
        /** Sets the time of day (hour, minute and second; hundredth is 0): 0 or an error number. */
        int (*set_time)(void *ctx, const rbs_datetime *time);
    } rbs_clock;

    /** What the console needs from outside. Any callback may be NULL: the keyboard then has no keys, the clock stays at
     * midnight of 1 January 1980, and a beep is silent. */
    typedef struct rbs_env
    {
        rbs_keyboard keyboard;
        rbs_clock    clock;
        void        *beep_ctx;
        void (*beep)(void *ctx);  ///< CHR$(7) printed, a line the editor cannot take.
        /**
         * The fonts characters are drawn with in the graphics modes: 256 glyphs of 8, 14 and 16 lines, a byte a line,
         * the leftmost pixel in the top bit, as the code page's fonts are. Cells of 8 lines use the first (SCREEN 1, 2,
         * 7, 8, 13, and 43 or 60 rows), 14 the second (SCREEN 9 and 10), 16 the third (SCREEN 11 and 12). A NULL font
         * draws its cells blank.
         */
        const uint8_t *font8, *font14, *font16;
    } rbs_env;

    /** The console. Read its fields; change them with the functions below. */
    typedef struct rbs_console
    {
        rbg_screen *gfx;  ///< The graphics part's screen, which the graphics modes draw into.
        rbs_env     env;
        int         mode;       ///< SCREEN's mode: 0 is text.
        bool        color_off;  ///< SCREEN 0's colour switch was 0 last.
        int         cols, rows;
        int         char_height;  ///< In the graphics modes: pixel lines a character's cell has.
        /* SCREEN 0's pages, as at B800h: page n starts at n * page_size. */
        uint8_t     vram[RBS_VRAM_SIZE];
        size_t      page_size;
        int         pages;
        int         active_page, visual_page;  ///< In the graphics modes, the graphics part's.
        /* Each page's cursor, as the BIOS keeps them. Its column is cols + 1 after a character went into the last
         * column: the next character starts the next line. */
        int         cursor_row[RBS_MAX_PAGES], cursor_col[RBS_MAX_PAGES];
        int         view_top, view_bottom;  ///< VIEW PRINT's rows.
        /* COLOR in SCREEN 0, as given, and the attribute it makes. */
        int         foreground, background, border;
        uint8_t     attribute;
        /* LOCATE's cursor. */
        bool        cursor_visible;
        int         cursor_start, cursor_stop;
        bool        insert;   ///< The line editor is inserting: the cursor shows as a block.
        bool        editing;  ///< The line editor is reading a line: the cursor shows.
        /* KEY. */
        uint8_t     key_text[12][RBS_KEY_TEXT];  ///< F1 to F10, then F11 and F12.
        uint8_t     key_length[12];
        uint8_t     key_trap[12][2];  ///< KEY 15 to 26: shift flags and scan code of the keys ON KEY traps.
        bool        key_trap_set[12];
        bool        key_line;  ///< KEY ON.
        /* Keys taken from the keyboard but not yet given: a function key's text, an extended key's second byte. */
        uint8_t     pending[RBS_KEY_TEXT + 2];
        size_t      pending_length, pending_pos;
        /* The line INPUT read, which rbs_input's strings point into. */
        uint8_t     line[RBS_LINE_MAX + 1];
        size_t      line_length;
        unsigned    scrolls;  ///< How many times the text has scrolled: the editor follows its line with it.
    } rbs_console;

    /** Sets a console up as QBasic starts a program: SCREEN 0, 80 by 25, COLOR 7, 0, VIEW PRINT 1 TO 24, KEY OFF. */
    void rbs_init(rbs_console *c, rbg_screen *gfx, const rbs_env *env);
    /** Frees what the console holds: the graphics part's pages. */
    void rbs_free(rbs_console *c);

    /** The visible text page's cells, two bytes each (character, attribute), cols * rows of them, in SCREEN 0. */
    const uint8_t *rbs_visible_cells(const rbs_console *c);
    /** Where the cursor of the visible page is, and whether it shows (when LOCATE showed it or the editor reads). */
    void           rbs_cursor(const rbs_console *c, int *row, int *col, bool *visible);

    /**
     * Brings the cursor into the view as QBasic does when a program starts with it below the view's last row (DOS's
     * prompt on the screen's last row): the view scrolls once and the cursor goes to its last row.
     */
    void rbs_enter_view(rbs_console *c);
    /** SCREEN mode, , apage, vpage; -1 for one left out: SCREEN with its colour switch left out. */
    int  rbs_screen(rbs_console *c, long mode, long apage, long vpage);
    /**
     * SCREEN mode, colorswitch, apage, vpage; -1 for one left out. In SCREEN 0, a switch of 0 turns colour off and
     * any other, or none, on; SCREEN 0 in SCREEN 0 that changes it sets the text mode up again, as QBasic 1.1 does:
     * every page cleared, COLOR 7, 0, VIEW PRINT and the cursors reset, the palette the text mode's.
     */
    int  rbs_screen_switch(rbs_console *c, long mode, long colorswitch, long apage, long vpage);
    /** WIDTH columns, rows; -1 for one left out. */
    int  rbs_width(rbs_console *c, long cols, long rows);
    /** COLOR in any mode: in SCREEN 0 foreground (0 to 31), background (0 to 15) and border (0 to 15). */
    int rbs_color(rbs_console *c, bool has_first, long first, bool has_second, long second, bool has_third, long third);
    /** CLS n; -1 when left out. */
    int rbs_cls(rbs_console *c, long n);
    /** LOCATE row, col, cursor, start, stop; each with whether it was given. */
    int rbs_locate(rbs_console *c, bool has_row, long row, bool has_col, long col, bool has_cursor, long cursor,
                   bool has_start, long start, bool has_stop, long stop);
    /** VIEW PRINT top TO bottom; set false for VIEW PRINT alone, which takes every row. */
    int rbs_view_print(rbs_console *c, bool set, long top, long bottom);
    /** PCOPY source, destination, in every mode. */
    int rbs_pcopy(rbs_console *c, long source, long destination);
    /** CSRLIN. */
    int rbs_csrlin(const rbs_console *c);
    /** POS(n): the cursor's column, whatever n is. */
    int rbs_pos(const rbs_console *c);
    /** SCREEN(row, col [, flag]): the character, or its attribute when flag is given and not 0. */
    int rbs_screen_fn(const rbs_console *c, long row, long col, bool has_flag, long flag, int *result);

    /*
     * PRINT. The interpreter formats each item (a number with runtime/format.h's text and its spaces) and hands it
     * over; the console places it. A PRINT whose last item is followed by ';' or ',', or is a TAB or a SPC, ends
     * without rbs_print_end.
     */
    /** An item: on the next line first if it does not fit in what is left of this one, then its characters. */
    void rbs_print_item(rbs_console *c, const uint8_t *text, size_t length);
    /** Characters as they come, control characters doing what they do on QBasic's screen: PRINT USING's text. */
    void rbs_write(rbs_console *c, const uint8_t *text, size_t length);
    /** ',': the next zone of 14 columns, or the next line when no whole zone is left. */
    void rbs_print_comma(rbs_console *c);
    /** TAB(n). */
    void rbs_print_tab(rbs_console *c, long n);
    /** SPC(n). */
    void rbs_print_spc(rbs_console *c, long n);
    /** The newline that ends a PRINT. */
    void rbs_print_end(rbs_console *c);

    /** KEY n, text: F1 to F10 (1 to 10), F11 and F12 (30, 31), or the keys ON KEY traps (15 to 26, two bytes). */
    int  rbs_key_set(rbs_console *c, long n, const uint8_t *text, size_t length);
    /** KEY ON and KEY OFF: the function keys' line on the last row. */
    void rbs_key_line(rbs_console *c, bool on);
    /** KEY LIST. */
    void rbs_key_list(rbs_console *c);

    /** INKEY$: the next key, one byte or two (CHR$(0) + scan code), or none. */
    void rbs_inkey(rbs_console *c, uint8_t key[2], size_t *length);
    /** INPUT$(n) from the keyboard: n bytes, waiting for them, without echo. */
    int  rbs_input_chars(rbs_console *c, long n, uint8_t *out);
    /** SLEEP [seconds]: until a key is typed or the seconds pass; none, 0 or less waits for a key. */
    void rbs_sleep(rbs_console *c, bool has_seconds, long seconds);

    /** A variable's value read by INPUT. */
    typedef struct rbs_input_value
    {
        rbrt_num       number;  ///< A numeric variable's.
        const uint8_t *text;    ///< A string variable's, in the console's line, until the next INPUT.
        size_t         length;
    } rbs_input_value;

    /**
     * INPUT [;] ["prompt" ; | ,] variables: shows the prompt, with "? " after it when it was followed by ';' or when
     * there is none, reads a line, and splits it into one value of each type (RB_STRING for a string variable, any
     * numeric type), saying "Redo from start" and asking again until the line holds them. same_line is INPUT's ';':
     * the cursor stays after the line typed. RBS_BREAK when Ctrl+Break (RBS_KEY_BREAK) or Ctrl+C stopped the line, as
     * QBasic 1.1 stops: the values are not read, and the cursor stays after what was typed, which stays on the screen.
     */
    int rbs_input(rbs_console *c, const uint8_t *prompt, size_t prompt_length, bool question, bool same_line,
                  size_t count, const rb_type *types, rbs_input_value *values);
    /** LINE INPUT [;] ["prompt" ;] variable: the line as typed, in the console's line; RBS_BREAK as rbs_input(). */
    int rbs_line_input(rbs_console *c, const uint8_t *prompt, size_t prompt_length, bool same_line,
                       const uint8_t **text, size_t *length);

    /** DATE$: "mm-dd-yyyy". */
    void      rbs_date(rbs_console *c, char text[11]);
    /** TIME$: "hh:mm:ss". */
    void      rbs_time(rbs_console *c, char text[9]);
    /** DATE$ = text: "mm-dd-yy", "mm-dd-yyyy", with '-' or '/'. */
    int       rbs_set_date(rbs_console *c, const uint8_t *text, size_t length);
    /** TIME$ = text: "hh:mm:ss", the seconds may be left out after the second separator; with ':' or '.'. */
    int       rbs_set_time(rbs_console *c, const uint8_t *text, size_t length);
    /** TIMER: seconds since midnight, as the clock's ticks count them, in hundredths. */
    rb_double rbs_timer(rbs_console *c);

#ifdef __cplusplus
}
#endif

#endif