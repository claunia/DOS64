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
 * @file sound.h
 * @brief RBASIC's sound: BEEP, SOUND and PLAY's music language, turned into tones and silences on QBasic's music
 *        clock and played through a queue as QBasic 1.1 plays them (D325).
 *
 * QBasic runs its music on the timer at 32 times its usual rate, 1193182 / 2048 interrupts a second (measured from
 * what it writes to the timer), and keeps a queue of what is still to play. RBASIC does the same with a clock of that
 * rate: SOUND and PLAY put tones and silences in the queue, and the clock, which the program's runtime advances (in
 * DOS64 from its timer; in the unit tests by hand), starts each one when the one before it is done, through a sound
 * output that DOS64's beeper or mixer implements. Nothing here calls the system.
 *
 * Like the rest of the runtime, each function returns QBasic's error number (common/errors.h), RB_OK when it did not
 * fail.
 */

#ifndef RBASIC_SOUND_SOUND_H
#define RBASIC_SOUND_SOUND_H

#include "common/rbasic.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C"
{
#endif

#define RBSND_CLOCK_HZ    (1193182.0 / 2048)  ///< The music clock: 32 ticks of it to a tick of TIMER.
#define RBSND_DURATION_HZ 600       ///< The rate QBasic counts the music clock at to turn durations into ticks
#define RBSND_TONE_CLOCK  1193180u  ///< The clock QBasic divides by a SOUND's frequency
#define RBSND_QUEUE       38  ///< How many tones and silences wait in QBasic's queue at most, the playing one apart.

    /** What a queue's entry is. */
    typedef enum
    {
        RBSND_TONE,   ///< A note, or a SOUND.
        RBSND_GAP,    ///< The silence that ends a note played legato (MN) or staccato (MS).
        RBSND_PAUSE,  ///< A pause or a rest: P, N0.
    } rbsnd_kind;

    /** A tone or a silence. */
    typedef struct
    {
        rbsnd_kind kind;
        uint16_t   divisor;  ///< What QBasic programs the timer's channel 2 with for the tone: 0 for a silence.
        uint32_t   ticks;    ///< How long it lasts, in ticks of the music clock.
    } rbsnd_entry;

    /** Where the tones go: DOS64's beeper or mixer, or a test's record. */
    typedef struct
    {
        void *ctx;
        /** Starts a tone of the timer's input clock divided by @p divisor (about 1193182 / divisor Hz). */
        void (*tone)(void *ctx, uint16_t divisor);
        /** Stops the tone. */
        void (*silence)(void *ctx);
        /**
         * Lets time pass while PLAY, SOUND or BEEP waits: returns once the music clock has ticked, with the number of
         * its ticks since the last call. The runtime calls rbsnd_advance with them.
         */
        uint32_t (*wait)(void *ctx);
    } rbsnd_output;

    /** A variable VARPTR$ names in PLAY's string: X with a string, = with a number. */
    typedef struct
    {
        bool           is_string;
        const uint8_t *s;  ///< A string's bytes.
        size_t         len;
        double         number;  ///< A number's value.
    } rbsnd_value;

    /** How PLAY reads VARPTR$'s three bytes (the variable's type, then its address), which the interpreter made. */
    typedef struct
    {
        void *ctx;
        int (*resolve)(void *ctx, const uint8_t ref[3], rbsnd_value *out);
    } rbsnd_vars;

    /** The state of the music: PLAY's settings, which last from one PLAY to the next, and the queue. */
    typedef struct
    {
        const rbsnd_output *out;
        uint8_t             octave;      ///< O: 0 to 6
        uint8_t             length;      ///< L: 1 to 64
        uint8_t             tempo;       ///< T: 32 to 255 quarter notes a minute
        uint8_t             style;       ///< 8 for MN (7/8 of each note), 4 for MS (3/4), 0 for ML (all of it)
        bool                background;  ///< MB, rather than MF
        rbsnd_entry         queue[RBSND_QUEUE];
        size_t              head, count;
        rbsnd_entry         current;  ///< What plays: its ticks are those left of it.
        bool                playing;
        size_t              last_entries;  ///< The entries of the last note, pause or SOUND put in the queue.
        int                 trigger;       ///< ON PLAY(n)'s n, 0 when none.
        bool                event;         ///< The queue's notes fell below the trigger.
    } rbsnd_state;

    /** Starts with QBasic's settings: O4, L4, T120, MN, MF, nothing playing. */
    void rbsnd_init(rbsnd_state *s, const rbsnd_output *out);

    /** PLAY string: @p vars resolves X and = with VARPTR$; NULL when the program has none. */
    int  rbsnd_play(rbsnd_state *s, const uint8_t *text, size_t len, const rbsnd_vars *vars);
    /**
     * SOUND frequency, duration: the frequency (37 to 32767 Hz) as an INTEGER, the duration in ticks of TIMER (0 to
     * 65535). A duration of 0 stops what plays and empties the queue.
     */
    int  rbsnd_sound(rbsnd_state *s, int frequency, double duration);
    /** BEEP: 800 Hz for a quarter of a second, after what the queue holds. */
    int  rbsnd_beep(rbsnd_state *s);
    /** PLAY(n): the notes and pauses waiting in the queue. */
    int  rbsnd_notes(const rbsnd_state *s, int n, rb_integer *out);
    /** ON PLAY(n): the event comes when the notes waiting fall from n to n - 1; n is 1 to 32. */
    int  rbsnd_on_play(rbsnd_state *s, int n);
    /** Whether ON PLAY's event came since the last call; the event's ON, OFF and STOP are the runtime's. */
    bool rbsnd_take_event(rbsnd_state *s);
    /** Lets @p ticks of the music clock pass: what plays ends and the queue's next entries start. */
    void rbsnd_advance(rbsnd_state *s, uint32_t ticks);
    /** Stops everything: the end of the program, and SOUND with a duration of 0. */
    void rbsnd_stop(rbsnd_state *s);

    /** The timer's divisor of a note (1 to 84, as N counts them) and of a frequency in Hz. */
    uint16_t rbsnd_note_divisor(int note);
    uint16_t rbsnd_hz_divisor(int frequency);

#ifdef __cplusplus
}
#endif

#endif