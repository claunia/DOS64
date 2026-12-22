// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
 * <https://llvm.org/LICENSE.txt> for the license and its exceptions.
 */
/**
 * @file host.h
 * @brief What RBASIC's parts ask of the system, on DOS64: the console's keyboard, clock, beep and fonts, the files and
 *        devices, the sound, and the display of the console's visible page (D328).
 *
 * RBASIC's parts never call DOS64 (D319): each takes a table of callbacks. This directory fills them with libdos64's
 * calls, gathered in one rbd_host that every callback is given as its context:
 *
 * - rbd_env(): the console's rbs_env (screen/text.h): DOS64's keyboard, polled, with extended keys as RBS_KEY_EXT and
 *   their scan code; its clock; the console's bell; the code page's fonts of 8, 14 and 16 lines.
 * - rbd_io: io/files.h's rbio_host, with rbd_host as its context: files, directories, SHELL, the screen and keyboard
 *   devices on the console, CONS: on standard output, the printer and the serial ports through DOS64's drivers.
 * - rbd_sound(): sound/sound.h's rbsnd_output, on DOS64's beeps (the PC speaker and the first sound card), with the
 *   music clock on DOS64's microseconds.
 * - rbd_show() and rbd_poll(): the console's visible page shown on DOS64's screen, text modes as text with their
 *   attributes, blinking and cursor, graphics modes on a graphics surface of their resolution with the mode's palette.
 *   rbd_poll() and rbd_refresh() show it again when a sixtieth of a second has passed, and DOS64 notices Ctrl+Break.
 *
 * The program's screen starts as DOS left it and is left as the program left it, as QBasic's /RUN does.
 */

#ifndef RBASIC_DOS64_HOST_H
#define RBASIC_DOS64_HOST_H

#include <stdbool.h>
#include <stdint.h>

#include "hw/hw.h"
#include "io/files.h"
#include "screen/text.h"
#include "sound/sound.h"

#ifdef __cplusplus
extern "C"
{
#endif

#define RBD_KEYS 64  ///< Keys taken from DOS64's keyboard and not read yet.

    /** The host: what the callbacks share. */
    typedef struct rbd_host
    {
        rbs_console *console;  ///< The console shown and that SCRN: and KYBD: use, once set up.
        /* The keyboard: keys taken from DOS64 by the console's SLEEP and waits, in order. */
        int          keys[RBD_KEYS];
        unsigned     key_head, key_count;
        /* The code page's fonts. */
        uint8_t      font8[256 * 8], font14[256 * 14], font16[256 * 16];
        /* The display: what DOS64's screen shows now. */
        int          shown_mode;  ///< SCREEN's mode shown, -1 before the first.
        int          shown_cols, shown_rows;
        void        *map;  ///< The mapped screen.
        uint32_t     pitch;
        uint32_t     rgb[256];    ///< The colours given to the DAC.
        int64_t      last_show;   ///< dos64_ticks() at the last showing.
        unsigned     polls;       ///< Statements since the clock was last looked at.
        unsigned     poll_every;  ///< How many statements go between two looks at the clock: about a millisecond.
        int64_t      last_poll;   ///< dos64_ticks() at the last look.
        uint8_t      shown_cells[80 * 50 * 2];  ///< The text page as last shown, to show it again only when it changed.
        int          shown_cursor[5];           ///< The cursor as last shown: row, column, visible, first, last line.
        int          text_rows;                 ///< The rows of DOS64's text mode the console's page shows in.
        /* The music clock. */
        int64_t      music_start;  ///< dos64_microseconds() when the clock started.
        uint64_t     music_ticks;  ///< Its ticks given to the runtime so far.
        /* The video state DOS64 had, given back at the end. */
        void        *saved;
        bool         graphics_used;
        /* DOS64's text palette at the start: its 16 palette registers and the border, and the DAC's first 16 entries,
           red, green and blue, which showing SCREEN 0's palette changes. */
        uint8_t      dos_palette[17];
        uint8_t      dos_dac[16][3];
        /**
         * Set by the IDE, which runs programs and comes back: Ctrl+Break while a program waits for a key gives the
         * wait RBS_KEY_BREAK, once, rather than ending RBASIC: INPUT and LINE INPUT stop their line, and the program
         * stops (screen/text.h).
         */
        bool         ide;
        bool         break_told;  ///< RBS_KEY_BREAK was given for the Ctrl+Break rbd_break() has not taken yet.

        /* The model of the PC: its colours shown, the mouse and the keyboard it reads. */
        rbhw   *hw;             ///< The machine's, once rbd_attach_hw() gave it: the colours shown are its.
        int     shown_blink;    ///< Whether the text mode blinks, as last set; -1 before.
        int     mouse_buttons;  ///< The mouse's buttons, -1 until DOS64's mouse was reset.
        uint8_t scan_code;      ///< The scan code of the last key taken from DOS64.
    } rbd_host;

    /**
     * Sets the host up: saves the video state, reads the fonts, and takes Ctrl+Break and critical errors (which fail
     * the call, as QBasic's own handler did). False if out of memory.
     */
    bool rbd_init(rbd_host *h);
    /**
     * Gives the console a host to show: its text page takes what DOS's screen shows and its cursor, as QBasic's output
     * screen starts with the screen it was started from.
     */
    void rbd_attach(rbd_host *h, rbs_console *console);
    /**
     * Ends: shows the console one last time, then gives back DOS64's text screen with what the console shows when it
     * is in a text mode of DOS64's, in DOS64's own colours whatever PALETTE did, as QBasic leaves the text at DOS's
     * prompt with the palette reset; or the video state found at the start after a graphics mode.
     */
    void rbd_end(rbd_host *h);

    /** The console's keyboard, clock, bell and fonts. */
    void                   rbd_env(rbd_host *h, rbs_env *env);
    /** The files and devices; their context is the rbd_host. */
    extern const rbio_host rbd_io;
    /** The sound's output, on DOS64's beeps. */
    void                   rbd_sound(rbd_host *h, rbsnd_output *out);
    /** The ticks of the music clock since the last call, for a runtime that plays in the background. */
    uint32_t               rbd_music_ticks(rbd_host *h);

    /**
     * The model of the PC's callbacks (hw/hw.h): DOS64's clock of microseconds, its keyboard's shift flags and the
     * last scan code, Ctrl+Break, and DOS64's mouse, whose virtual coordinates (D066) it turns into the screen's units.
     * DOS64 has no joystick: STICK and STRIG read none.
     */
    void rbd_hw(rbd_host *h, rbhw_env *env);
    /** The machine's model of the PC, whose colours (rbhw_rgb, rbhw_blink) the display shows from then on. */
    void rbd_attach_hw(rbd_host *h, rbhw *hw);
    /** Whether Ctrl+Break was pressed and not yet taken by rbd_break(). */
    bool rbd_breaking(void);
    /** Whether DOS64 wrote on the screen since the last call, as it writes ^C at Ctrl+Break: rbd_show() shows it all.
     */
    bool rbd_screen_written(void);

    /** Shows the console's visible page now. */
    void           rbd_show(rbd_host *h);
    /** Shows it if a sixtieth of a second has passed since it was last shown: while the program waits. */
    void           rbd_refresh(rbd_host *h);
    /** Shows it now and then: call it at each statement; it looks at the clock once every 64 calls. */
    void           rbd_poll(rbd_host *h);
    /** Whether Ctrl+Break was pressed since the last call. */
    bool           rbd_break(rbd_host *h);
    /**
     * Ctrl+Break while the program waits for a key: ends the host (rbd_end) and the program, with exit code 0; in the
     * IDE the wait is given RBS_KEY_BREAK instead, and the hook stops the program.
     */
    _Noreturn void rbd_stop(rbd_host *h);

    /**
     * Waits for a key and takes it, as rbs_keyboard's wait does, showing the console while it waits; RBS_KEY_BREAK
     * once for a Ctrl+Break in the IDE.
     */
    int rbd_wait_key(rbd_host *h);

#ifdef __cplusplus
}
#endif

#endif