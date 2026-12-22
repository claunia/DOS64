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
 * @file hw.h
 * @brief RBASIC's hardware: a model of the PC a QBasic program sees, for PEEK, POKE, DEF SEG, VARPTR, VARSEG, BLOAD,
 *        BSAVE, INP, OUT, WAIT, STICK, STRIG, PEN and CALL ABSOLUTE (D327).
 *
 * The model is a real-mode address space of 1 MB and the HMA above it, segment:offset as DEF SEG and an offset give
 * them, over the rest of the runtime:
 *
 * - 0000:0000 to 0000:03FF, the interrupt vectors, and 0040:0000, the BIOS's data, whose fields (the keyboard's flags
 *   and buffer, the video mode, columns, page size and start, the cursors, the timer's ticks, the equipment word) are
 *   read from the console and the clock as a VGA BIOS keeps them in each SCREEN mode, as measured on QBasic 1.1;
 * - the text pages at B800:0000 in SCREEN 0, which are the console's (screen/text.h);
 * - the graphics pages at A000:0000 in SCREEN 7 to 13, through a VGA's sequencer and graphics controller in the
 *   16-colour modes (map mask, read map, write modes 0 to 3, set/reset, the latches, the logical functions, the bit
 *   mask, colour compare), and SCREEN 1 and 2's interleaved CGA lines at B800:0000, which are the graphics part's
 *   surfaces (graphics/gfx.h);
 * - the program's data in QBasic's DGROUP, RBHW_DGROUP: its strings, where the string space (runtime/string.h) lies
 *   from its origin, and its variables and arrays, which the interpreter maps when VARPTR, VARSEG or CALL ABSOLUTE
 *   asks where they are (rbhw_varptr): QBasic's layout, an INTEGER in 2 bytes, a LONG in 4, a SINGLE and a DOUBLE in
 *   IEEE 754, a string as a descriptor of 4 bytes (its length, then SADD), a fixed-length string and a record as their
 *   bytes, an array's elements one after another. Arrays of numbers and records get a segment of their own, as
 *   QBasic gives them; variables and string arrays live in DGROUP;
 * - the ROM at F000:0000, which reads FFh but for the model byte, and plain memory everywhere else, which keeps what
 *   is written; nothing (FFh) where a VGA in that mode has no memory.
 *
 * The ports are a VGA's (the DAC at 3C7h to 3C9h, the attribute controller, the sequencer, the graphics controller,
 * the CRT controller, the input status at 3DAh with a vertical retrace 70 times a second), the timer (40h to 43h) and
 * the speaker (61h), which play through the sound part's output, the keyboard controller (60h, 64h) and the joystick
 * (201h). Other ports read FFh and take writes as a machine with nothing there.
 *
 * CALL ABSOLUTE runs the 16-bit code in an 8086 of the model's own (with the 80186's additions), over this address
 * space and these ports, as QBasic calls it: DS, SS and CS as QBasic sets them, the arguments' near addresses on the
 * stack, a far return. The BIOS, DOS and mouse services programs call (INT 10h, 11h, 12h, 16h, 1Ah, 21h, 33h) are
 * done in C over the console, the graphics, the keyboard and the mouse; code for a later processor (the 80386's
 * prefixes and instructions, the 8087's) stops with Advanced feature unavailable, as does an interrupt nothing
 * handles.
 *
 * Every function that can fail returns QBasic's error number (common/errors.h), 0 when it did not. Nothing here calls
 * DOS64: what only the system has comes through the callbacks of rbhw_env.
 */

#ifndef RBASIC_HW_HW_H
#define RBASIC_HW_HW_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "common/errors.h"
#include "common/rbasic.h"
#include "io/files.h"
#include "runtime/string.h"
#include "screen/text.h"
#include "sound/sound.h"

#ifdef __cplusplus
extern "C"
{
#endif

#define RBHW_DGROUP      0x428Au    ///< QBasic's DGROUP, where its variables and strings are: VARSEG of a variable.
#define RBHW_STACK_TOP   0x0A00u    ///< SP in DGROUP when CALL ABSOLUTE's code starts; the stack is below it.
#define RBHW_DATA_START  0x0A00u    ///< The first offset of DGROUP given to variables.
#define RBHW_FAR_START   0x5290u    ///< The first segment given to arrays.
#define RBHW_FAR_END     0x9FC0u    ///< The segment after the last given to arrays: the end of conventional memory.
#define RBHW_MEMORY_SIZE 0x10FFF0u  ///< The bytes of the address space: 1 MB and the HMA.

/** What rbhw_call_absolute and rbhw_wait return when rbhw_env's interrupted callback stopped them: Ctrl+Break. */
#define RBHW_BREAK (-1)

    /** What a mapped block's bytes are. */
    typedef enum
    {
        RBHW_BYTES,    ///< Bytes in QBasic's layout already: numbers, fixed-length strings, records, their arrays.
        RBHW_STRINGS,  ///< rbrt_str descriptors, each seen as QBasic's 4 bytes: the length, then SADD.
    } rbhw_kind;

    /**
     * A variable, an array or a temporary whose bytes the model can reach. The interpreter gives it to rbhw_varptr
     * when VARPTR or VARSEG asks for it, and to rbhw_call_absolute for each argument; the model maps it at the first
     * request and keeps it there until rbhw_release says the storage is gone.
     */
    typedef struct rbhw_block
    {
        void     *host;  ///< The storage's first byte (for RBHW_STRINGS, its first rbrt_str).
        size_t    size;  ///< Its bytes as QBasic lays them out: 4 a string for RBHW_STRINGS.
        rbhw_kind kind;
        bool      far;  ///< An array of numbers or records: a segment of its own, as QBasic's; else DGROUP.
    } rbhw_block;

    /**
     * An argument of CALL ABSOLUTE: the block of the variable, element or temporary, the offset of its bytes in it,
     * and how many they are (2 for an INTEGER, 4 for a string's descriptor).
     */
    typedef struct rbhw_arg
    {
        const rbhw_block *block;
        size_t            offset;
        size_t            size;
    } rbhw_arg;

    /** The joystick. */
    typedef struct rbhw_joystick
    {
        void *ctx;
        /**
         * Reads the joysticks: their axes (A's x and y, B's x and y) in STICK's units, 1 to about 200; the buttons held
         * (bit 0 A's first, 1 B's first, 2 A's second, 3 B's second, as STRIG counts them); and those pressed since
         * the last call. Returns false when there is no joystick.
         */
        bool (*read)(void *ctx, int axes[4], unsigned *buttons, unsigned *pressed);
    } rbhw_joystick;

    /**
     * The mouse, as INT 33h's driver serves it. Positions are in the screen's own units: its pixels in the graphics
     * modes, its character cells (column and row from 0) in SCREEN 0; the model turns them into the driver's.
     */
    typedef struct rbhw_mouse
    {
        void *ctx;
        /** How many buttons the mouse has; 0 when there is none. */
        int (*buttons)(void *ctx);
        /** Where it is, and the buttons held: bit 0 the left, 1 the right, 2 the middle. */
        void (*state)(void *ctx, int *x, int *y, unsigned *buttons);
        /** Puts the pointer there. May be NULL. */
        void (*move)(void *ctx, int x, int y);
        /** Shows or hides the pointer. May be NULL. */
        void (*show)(void *ctx, bool visible);
        /** How far it moved since the last call, in mickeys. May be NULL: the model counts from the positions. */
        void (*motion)(void *ctx, int *dx, int *dy);
    } rbhw_mouse;

    /** What the model needs from outside. Any callback may be NULL. */
    typedef struct rbhw_env
    {
        void *ctx;
        /** A clock of microseconds that never goes back: the retrace and the timer. NULL: 50 a port's access. */
        uint64_t (*microseconds)(void *ctx);
        /** The key waiting, as the console's keyboard gives them, without taking it: false when none waits. */
        bool (*key_peek)(void *ctx, int *key);
        /** Empties the keyboard's buffer: a program that set the BIOS's head to its tail. */
        void (*flush_keys)(void *ctx);
        /** The BIOS's keyboard flags at 0417h (low byte) and 0418h (high byte). */
        unsigned (*shift_flags)(void *ctx);
        /** A program wrote them: the locks it set or cleared. */
        void (*set_shift_flags)(void *ctx, unsigned flags);
        /** The last scan code the keyboard sent, a key's make or break: port 60h. */
        uint8_t (*scan_code)(void *ctx);
        /** Whether Ctrl+Break was pressed: it stops CALL ABSOLUTE's code and WAIT. */
        bool (*interrupted)(void *ctx);
        rbhw_joystick       joystick;
        rbhw_mouse          mouse;
        const rbsnd_output *speaker;  ///< Where the timer's channel 2 sounds when port 61h lets it; NULL: silent.
    } rbhw_env;

    typedef struct rbhw rbhw;

    /**
     * A model over the console (and its graphics screen) and the string space, which must outlive it. NULL if out of
     * memory. DEF SEG starts at DGROUP.
     */
    rbhw *rbhw_new(rbs_console *console, rbrt_heap *heap, const rbhw_env *env);
    void  rbhw_free(rbhw *hw);

    /* Memory */

    /** DEF SEG [= segment]: without one, DGROUP. The segment is -32768 to 65535 (negative ones as unsigned). */
    int      rbhw_def_seg(rbhw *hw, bool has_segment, long segment);
    /** The segment DEF SEG set. */
    uint16_t rbhw_segment(const rbhw *hw);
    /** PEEK(offset): offset is -32768 to 65535, in DEF SEG's segment. */
    int      rbhw_peek(rbhw *hw, long offset, rb_integer *out);
    /** POKE offset, value: the value's low byte, as QBasic takes it. */
    int      rbhw_poke(rbhw *hw, long offset, long value);
    /** A byte of the address space, by its linear address (wrapping past the HMA). */
    uint8_t  rbhw_read(rbhw *hw, uint32_t linear);
    void     rbhw_write(rbhw *hw, uint32_t linear, uint8_t value);

    /**
     * VARPTR and VARSEG: where the byte at @p offset of a block is, mapping the block first if it is not yet. Out of
     * memory when DGROUP and the arrays' memory are full.
     */
    int  rbhw_varptr(rbhw *hw, const rbhw_block *block, size_t offset, uint16_t *segment, uint16_t *pointer);
    /** The storage at @p host is gone (ERASE, REDIM, a procedure's return): its mapping goes. */
    void rbhw_release(rbhw *hw, const void *host);
    /** Every block whose storage starts from @p low to before @p high is gone: a procedure's frame. */
    void rbhw_release_range(rbhw *hw, const void *low, const void *high);

    /**
     * BSAVE path, offset, length: QBasic's file, a byte FDh, the segment, the offset and the length (16 bits each,
     * little-endian), then the bytes from DEF SEG's segment.
     */
    int rbhw_bsave(rbhw *hw, const rbio_host *host, void *ctx, const char *path, long offset, long length);
    /**
     * BLOAD path [, offset]: the bytes at DEF SEG's segment and the offset given, or where the file says they came
     * from. A file that does not start with FDh is Bad file mode.
     */
    int rbhw_bload(rbhw *hw, const rbio_host *host, void *ctx, const char *path, bool has_offset, long offset);

    /* Ports */

    /** INP(port): port is -32768 to 65535. */
    int     rbhw_inp(rbhw *hw, long port, rb_integer *out);
    /** OUT port, value: the value's low byte. */
    int     rbhw_out(rbhw *hw, long port, long value);
    /** WAIT port, and [, xor]: reads the port until (value XOR xor) AND and is not 0; RBHW_BREAK on Ctrl+Break. */
    int     rbhw_wait(rbhw *hw, long port, long and_mask, long xor_mask);
    /** A port's byte as the processor reads and writes it. */
    uint8_t rbhw_port_read(rbhw *hw, uint16_t port);
    void    rbhw_port_write(rbhw *hw, uint16_t port, uint8_t value);

    /* Devices */

    /** STICK(n): 0 reads both joysticks and gives A's x; 1 to 3 give A's y, B's x and B's y as STICK(0) read them. */
    int  rbhw_stick(rbhw *hw, long n, rb_integer *out);
    /** STRIG(n), 0 to 7: an even n whether the button was pressed since the last STRIG(n), an odd one if it is held. */
    int  rbhw_strig(rbhw *hw, long n, rb_integer *out);
    /** PEN(n), 0 to 9, without a light pen: 0, and 1 for the rows and columns (6 to 9), as QBasic gives them. */
    int  rbhw_pen(long n, rb_integer *out);
    /** Reads the joystick's buttons at a statement's mark, for STRIG and ON STRIG. */
    void rbhw_poll(rbhw *hw);
    /** ON STRIG(n)'s event (n 0, 2, 4 or 6): whether its button was pressed since the last call. */
    bool rbhw_strig_event(rbhw *hw, int n);

    /* The VGA, for whoever shows the screen */

    /**
     * The colour an attribute shows, as 0xRRGGBB, with what OUT wrote to the DAC and the attribute controller: the
     * graphics part's rbg_rgb() until a program does, the VGA's own colours in SCREEN 0.
     */
    uint32_t rbhw_rgb(rbhw *hw, int attribute, bool blink);
    /** Whether SCREEN 0's attribute bit 7 blinks (the default), or gives the background's bright colours. */
    bool     rbhw_blink(rbhw *hw);
    /**
     * A graphics statement ran: QBasic leaves the graphics controller as it draws, with set/reset disabled, write mode
     * 0, the whole bit mask and every plane, in SCREEN 7 to 10 and 12.
     */
    void     rbhw_graphics_used(rbhw *hw);

    /* CALL ABSOLUTE */

    /**
     * CALL ABSOLUTE ([arguments,] offset): runs the code at DEF SEG's segment and @p offset, with the arguments' near
     * addresses pushed in order, as QBasic passes them, until it returns far.
     */
    int rbhw_call_absolute(rbhw *hw, long offset, size_t argc, const rbhw_arg *args);

#ifdef __cplusplus
}
#endif

#endif