// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
 * <https://llvm.org/LICENSE.txt> for the license and its exceptions.
 */
/**
 * @file interp.h
 * @brief RBASIC's interpreter: a machine of slots that runs the IR with the runtime (D319, D323, D326).
 *
 * rbi_new() makes a machine for a checked program (check/check.h): its global slots, with the $STATIC arrays
 * allocated, its string space, and the runtime's parts it owns: the console (screen/text.h), which owns the graphics
 * screen (graphics/gfx.h), the files and devices (io/io.h) and the music (sound/sound.h). The system they run on comes
 * through the callbacks of an rbi_host, which DOS64's entry fills with libdos64's calls and the unit tests with their
 * own. rbi_run() runs the program until it ends, stops (STOP), fails with a run-time error that no ON ERROR handler
 * takes, a number of statements has run, the hook asks it to break or rbi_break() was called; it can then be run on
 * from where it is, which is how the IDE's debugger steps. The machine never jumps out of a function: a run-time error
 * is returned, with its number and its statement (rbir_program's stmts: its line).
 *
 * Whoever shows the program's screen reads it from rbi_console(): the visible text page and the cursor
 * (rbs_visible_cells, rbs_cursor), and in the graphics modes the console's gfx (its visual page, rbg_rgb).
 */

#ifndef RBASIC_INTERP_INTERP_H
#define RBASIC_INTERP_INTERP_H

#include "hw/hw.h"
#include "io/files.h"
#include "ir/ir.h"
#include "screen/text.h"
#include "sound/sound.h"

#ifdef __cplusplus
extern "C"
{
#endif

    /** The events of devices only the system sees, which rbi_host's device_event reports. */
    typedef enum
    {
        RBI_DEVICE_STRIG,  ///< A joystick's button was pressed: n is STRIG's 0 to 7
        RBI_DEVICE_PEN,    ///< The light pen was pressed: n is 0
    } rbi_device;

    /**
     * What the machine needs from the system it runs on. Every pointer may be NULL: a missing part does nothing, or
     * fails with Advanced feature unavailable where QBasic would use it.
     */
    typedef struct rbi_host
    {
        /**
         * The console's keyboard, clock, beep and fonts (screen/text.h). The machine reads the keyboard through
         * them, taking the keys ON KEY traps before INKEY$, INPUT and SLEEP see them, and uses the clock for TIMER,
         * ON TIMER and the music clock.
         */
        rbs_env             screen;
        const rbio_host    *files;      ///< Files, directories and devices (io/files.h)
        void               *files_ctx;  ///< What the files' callbacks are given
        /**
         * Where tones go (sound/sound.h). Its wait callback lets time pass while PLAY, SOUND and BEEP wait. NULL: the
         * music is silent and its waits follow the console's clock.
         */
        const rbsnd_output *sound;
        const char *const  *environment;  ///< ENVIRON$'s strings at the start, NAME=value, a NULL last
        const char         *command;      ///< COMMAND$: the command line after the program's name
        void               *device_ctx;
        /** Whether a device's event came since the last call for it: ON STRIG(n), ON PEN. NULL: never. */
        bool (*device_event)(void *ctx, rbi_device device, int n);
        /**
         * What the model of the PC (hw/hw.h) asks of the system: its clock of microseconds, the keyboard's shift
         * flags and last scan code, Ctrl+Break, the joystick, the mouse and the speaker. Its key_peek is the machine's
         * own, which sees the keys the machine keeps; a NULL speaker is the sound's output.
         */
        rbhw_env hw;
        /**
         * CHAIN and RUN file$: loads the BASIC program a file holds (".BAS" added to a name without an extension),
         * checks it and gives it, to stay valid as long as the machine (D339). It returns QBasic's error: File not
         * found when there is no such file. NULL: CHAIN and RUN file$ fail with Advanced feature unavailable.
         * RBI_LOAD_CANCELLED: the user would not leave the program (the IDE's "Save it now?" cancelled); the machine
         * breaks before the statement, as at a breakpoint, and may go on from there.
         */
        int (*load)(void *ctx, const char *name, const rbir_program **prog);
        void *load_ctx;
    } rbi_host;

#define RBI_LOAD_CANCELLED (-1)  ///< rbi_host's load: the user cancelled; CHAIN or RUN breaks before it runs

    /** Why rbi_run() returned. */
    typedef enum
    {
        RBI_END,    ///< The program ended: END, SYSTEM or its last line
        RBI_STOP,   ///< STOP
        RBI_ERROR,  ///< A run-time error: rbi_error() and rbi_stmt()
        RBI_STEPS,  ///< The number of statements given ran; the next is rbi_stmt()
        RBI_BREAK,  ///< The hook or rbi_break() asked to break before statement rbi_stmt()
    } rbi_status;

    typedef struct rbi_machine rbi_machine;

    /**
     * A machine for @p prog, which must outlive it, on @p host, which is copied (the contexts it names must outlive
     * the machine), with a string space of @p string_space bytes (0: QBasic's own, about 60 KB less what the program
     * uses). The console starts as QBasic starts a program (SCREEN 0, 80 by 25, VIEW PRINT 1 TO 24). NULL if out of
     * memory.
     */
    rbi_machine *rbi_new(const rbir_program *prog, const rbi_host *host, size_t string_space);
    /** Frees the machine; it closes the files left open and stops the music first, as the end of a program does. */
    void         rbi_free(rbi_machine *m);

    /**
     * Runs the program from where it is: until it ends, stops, fails, or @p steps statements have started (0: no
     * limit). Each statement mark counts one; the hook, if any, is called at each mark first. When the program ends
     * (END, SYSTEM, its last line, or an error), its files are closed and its music stops.
     */
    rbi_status rbi_run(rbi_machine *m, uint64_t steps);
    /** The run-time error's number, after RBI_ERROR. */
    int        rbi_error(const rbi_machine *m);
    /** The statement the machine is at: the one that failed or stopped, or the next to run. */
    uint32_t   rbi_stmt(const rbi_machine *m);
    /** The depth of procedure calls and handlers, 0 in the main module: Procedure Step steps over deeper statements. */
    uint32_t   rbi_depth(const rbi_machine *m);
    /** Whether the program ended with SYSTEM, which leaves RBASIC at once, rather than END. */
    bool       rbi_system(const rbi_machine *m);

    /**
     * Calls @p hook at every statement mark before the statement runs; when it returns true the machine stops there
     * with RBI_BREAK, and rbi_run() starts again with that statement without calling the hook for it once more.
     */
    void rbi_set_hook(rbi_machine *m, bool (*hook)(void *ctx, uint32_t stmt), void *ctx);
    /**
     * Ctrl+Break: the machine stops with RBI_BREAK at the next statement mark. It may be called from the keyboard's
     * callbacks while a statement waits; a callback that is reading a line should then give Enter to end it.
     */
    void rbi_break(rbi_machine *m);
    /**
     * A stopped program's music, when it is foreground music (MF), plays to its end, as QBasic 1.1 plays it on while
     * its editor shows the program stopped: what sounds and what waits, at most the last notes of a PLAY or SOUND that
     * Ctrl+Break did not cut short. Background music (MB) is left to the program, which plays it on when it goes on.
     */
    void rbi_music_play_out(rbi_machine *m);

    /**
     * Set Next Statement: the stopped machine goes on at statement @p stmt, without calling the hook for it. False
     * when the program has ended or the statement is not in the procedure the machine is in.
     */
    bool rbi_set_stmt(rbi_machine *m, uint32_t stmt);

    /**
     * The Immediate window in a stopped program (D336): runs statements @p first to @p last of @p prog, the machine's
     * own program checked again with a line added in the procedure the machine is in (edit/debug.h), among the
     * machine's variables there, and comes back to where it stopped. The slots the machine has must have kept their
     * numbers in @p prog. The machine's hook is still called at each statement, and may break the line (Ctrl+Break),
     * but not end it at the line's last statement, which the machine does. RBI_BREAK when the statements ran to their
     * end, or the hook broke them; RBI_STOP, or RBI_ERROR with rbi_error(),
     * which end the line but not the program; RBI_END when the line ended the program (END, SYSTEM).
     */
    rbi_status rbi_immediate(rbi_machine *m, const rbir_program *prog, uint32_t first, uint32_t last);

    /** The program the machine runs: the one it was made for, or the one CHAIN or RUN file$ loaded. */
    const rbir_program *rbi_program(const rbi_machine *m);

    /**
     * How the program a stopped machine runs maps to the same program checked again after an edit (D340), which
     * rbi_remap_program() follows. UINT32_MAX in a table is "none".
     */
    typedef struct
    {
        const uint32_t        *procs;    ///< The new procedure of each old one
        const uint32_t        *globals;  ///< The old global slot of each new one: none for a slot the edit made
        const uint32_t *const *slots;    ///< For each new procedure, the old slot of each of its slots
        /**
         * Where instruction @p pc of old procedure @p proc is in the new program: its instruction and its statement.
         * False when it is not there. @p current is the statement the machine stopped at, whose code @p pc is in or
         * just after (after STOP): the machine's place may move to the start of its line when the line changed, or to
         * the next statement when its own went. The other places must be where they were: RBI_REMAP_AFTER where a
         * CALL or a GOSUB comes back, just after the instruction of its statement that made it; UINT32_MAX for a
         * handler, or where an event's handler or an error comes back to.
         */
        bool (*pc)(void *ctx, uint32_t proc, uint32_t pc, uint32_t current, uint32_t *new_pc, uint32_t *new_stmt);
        /** The new statement of old statement @p stmt; false when it is gone. */
        bool (*stmt)(void *ctx, uint32_t stmt, uint32_t *new_stmt);
        void *ctx;
    } rbi_remap;

#define RBI_REMAP_AFTER (UINT32_MAX - 1)  ///< rbi_remap's pc: where a CALL or a GOSUB comes back

    /**
     * Edit and continue (D340): the stopped machine runs @p prog, the program it ran checked again after an edit, from
     * where it stopped, as @p r maps it. Every frame's cells are made for its procedure in @p prog, with the values of
     * the slots @p r maps (strings, arrays, records and fixed-length strings moved, and the addresses a procedure was
     * given by reference moved with them); the new slots start as a program starts them. Where the machine is, where
     * each procedure, GOSUB and event's handler comes back to, ON ERROR's and the traps' handlers and the statement an
     * error handler would RESUME are moved; FOR loops go on with the limits and steps they kept. FIELD's variables
     * of the cells that moved are forgotten. RB_OK; -1 when a place the machine must come back
     * to, or a procedure it is in, is not in @p prog; or RB_ERR_OUT_OF_MEMORY: then the machine is as it was.
     * @p prog must outlive the machine, or the next rbi_remap_program().
     */
    int rbi_remap_program(rbi_machine *m, const rbir_program *prog, const rbi_remap *r);

    /** The program's console: its text pages and cursor, and its graphics screen (the console's gfx). */
    rbs_console *rbi_console(rbi_machine *m);
    /** The program's PC: whoever shows the screen takes its colours from rbhw_rgb() and rbhw_blink(). */
    rbhw        *rbi_hw(rbi_machine *m);

#define RBI_MAX_DEPTH                2000
#define RBI_ERR_OUT_OF_STACK         28
/**
 * String space corrupt: FRE("") found a string POKE had broken. QBasic stops at once, without a number ON ERROR could
 * trap (D339).
 */
#define RBI_ERR_STRING_SPACE_CORRUPT 1000

    /** The message QBasic shows for a run-time error the machine stopped with. */
    const char *rbi_error_text(int err);

#ifdef __cplusplus
}
#endif

#endif