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
 * @file internal.h
 * @brief What the hardware model's files share: its state, the VGA's, the processor's and the mouse driver's.
 */

#ifndef RBASIC_HW_INTERNAL_H
#define RBASIC_HW_INTERNAL_H

#include "hw/hw.h"

#define RBHW_ROM_STUBS 0xFF00u  ///< Offset in F000h of the interrupt vectors the model serves: F000:FF00 + n.

/** A block mapped into the address space. */
typedef struct rbhw_map
{
    void     *host;
    size_t    size;
    rbhw_kind kind;
    uint32_t  linear;  ///< Its first byte's address.
    uint32_t  span;    ///< The address space it takes: its size, in paragraphs for an array's segment.
    bool      far;
    bool      temporary;  ///< Mapped for one CALL ABSOLUTE.
} rbhw_map;

/** The 8086's registers. */
typedef struct rbhw_cpu
{
    uint16_t r[8];  ///< AX, CX, DX, BX, SP, BP, SI, DI.
    uint16_t s[4];  ///< ES, CS, SS, DS.
    uint16_t ip;
    uint16_t flags;
} rbhw_cpu;

enum
{
    RBHW_AX,
    RBHW_CX,
    RBHW_DX,
    RBHW_BX,
    RBHW_SP,
    RBHW_BP,
    RBHW_SI,
    RBHW_DI
};

enum
{
    RBHW_ES,
    RBHW_CS,
    RBHW_SS,
    RBHW_DS
};

/** The mouse driver's state, as INT 33h keeps it. */
typedef struct rbhw_mouse_driver
{
    int      visible;  ///< The show counter: the pointer shows at 0, below hides it.
    int      min_x, max_x, min_y, max_y;
    unsigned buttons;  ///< As last seen.
    unsigned presses[3], releases[3];
    int      press_x[3], press_y[3], release_x[3], release_y[3];
    int      last_x, last_y;  ///< In the driver's coordinates, for its motion counters.
    int      mickeys_x, mickeys_y;
    int      mode_key;  ///< The mode it set itself up for: a new one centres the pointer, as the driver does.
} rbhw_mouse_driver;

struct rbhw
{
    rbs_console *con;
    rbrt_heap   *heap;
    rbhw_env     env;
    uint8_t     *ram;  ///< The plain memory: RBHW_MEMORY_SIZE bytes.
    uint16_t     segment;

    rbhw_map *maps;
    size_t    map_count, map_capacity;
    size_t    last_map;  ///< The mapping found last: the next access is likely in it.

    uint64_t ticks;  ///< The model's clock in microseconds when env has none: advanced at each port's access.

    /* The VGA. */
    int      mode_key;  ///< The mode the registers were set up for: SCREEN's mode, and its text size in SCREEN 0.
    uint8_t  seq[5], seq_index;
    uint8_t  gc[9], gc_index;
    uint8_t  crtc[25], crtc_index;
    uint8_t  ac[21], ac_index;
    bool     ac_data;  ///< The attribute controller's flip-flop: the next write to 3C0h is data.
    uint8_t  dac[256][3];
    uint8_t  dac_read, dac_write, dac_step_read, dac_step_write;
    uint8_t  dac_pending[3];
    uint8_t  dac_state;  ///< 3C7h: 0 after a write index, 3 after a read index.
    uint8_t  pel_mask;
    uint8_t  misc;
    bool     programmed;  ///< A program wrote to the DAC or the attribute controller: rbhw_rgb uses them.
    int32_t  palette_seen[256];
    uint8_t  latch[4];
    uint8_t *planes;         ///< 4 planes of 64 KB, for the bytes of A000h no page's pixels hold.
    uint64_t retrace_frame;  ///< The last frame whose retrace a read of 3DAh showed.
    bool     hsync;

    /* The timer and the speaker. */
    uint16_t pit_reload[3];
    uint8_t  pit_mode[3];       ///< Its access: 1 low byte, 2 high byte, 3 both.
    bool     pit_high[3];       ///< The next byte of a two-byte access is the high one (writes).
    bool     pit_read_high[3];  ///< The same for reads.
    bool     pit_latched[3];
    uint16_t pit_latch[3];
    uint64_t pit_start[3];  ///< When it was loaded, in microseconds.
    uint8_t  port61;
    bool     refresh;
    bool     sounding;
    uint16_t sounding_divisor;
    uint8_t  port21;

    /* The joystick. */
    int      stick[4];
    unsigned strig_since;  ///< Pressed since STRIG(n) last asked, by button.
    unsigned strig_event;  ///< Pressed since ON STRIG's check last asked.
    unsigned joy_reads;    ///< 201h's reads since a write fired its one-shots.

    rbhw_mouse_driver mouse;
    rbhw_cpu          cpu;
};

/* memory.c */
/** The VGA's mode key of the console's state now; the registers are set up again when it changes. */
int      rbhw_mode_key(const rbhw *hw);
/** Maps a block, or finds its mapping: 0 or Out of memory. */
int      rbhw_map_block(rbhw *hw, const rbhw_block *block, bool temporary, rbhw_map **out);
/** Forgets the mappings made for one CALL ABSOLUTE. */
void     rbhw_release_temporary(rbhw *hw);
/** The BIOS's video mode of the console's state. */
uint8_t  rbhw_bios_mode(const rbhw *hw);
/** The equipment word, 0410h. */
uint16_t rbhw_equipment(const rbhw *hw);
/** The timer's ticks since midnight, from the console's clock. */
uint32_t rbhw_bios_ticks(const rbhw *hw);
/** The time now in microseconds. */
uint64_t rbhw_now(rbhw *hw);

/* vga.c */
/** Sets the VGA's registers, DAC and palette up as QBasic leaves them in the console's mode, if it changed. */
void    rbhw_vga_sync(rbhw *hw);
/** A byte of A000h to AFFFh, or of B800h in SCREEN 1 and 2: false when the mode has no memory there. */
bool    rbhw_video_read(rbhw *hw, uint32_t linear, uint8_t *value);
bool    rbhw_video_write(rbhw *hw, uint32_t linear, uint8_t value);
uint8_t rbhw_vga_port_read(rbhw *hw, uint16_t port, bool *handled);
void    rbhw_vga_port_write(rbhw *hw, uint16_t port, uint8_t value, bool *handled);
/** Sets one of the DAC's colours, as INT 10h does. */
void    rbhw_dac_set(rbhw *hw, int index, uint8_t r, uint8_t g, uint8_t b);
/** Sets one of the attribute controller's registers, as INT 10h does. */
void    rbhw_ac_set(rbhw *hw, int index, uint8_t value);

/* bios.c */
/** Serves interrupt @p n for the processor: 0, or an error that stops the code. */
int  rbhw_bios_interrupt(rbhw *hw, int n);
/** Whether the model serves interrupt @p n, whose vector it puts in the ROM. */
bool rbhw_bios_serves(int n);
/** The mouse driver as it is when the program starts, and after INT 33h's reset. */
void rbhw_mouse_reset(rbhw *hw);
/** Looks at the mouse, counting the presses and releases INT 33h reports. */
void rbhw_mouse_track(rbhw *hw);

/* cpu.c */
/** Runs the processor from its CS:IP until it reaches @p stop_cs:@p stop_ip. */
int rbhw_cpu_run(rbhw *hw, uint16_t stop_cs, uint16_t stop_ip);

#endif