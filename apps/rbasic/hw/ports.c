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
 * @file ports.c
 * @brief The hardware model's ports and devices: INP, OUT and WAIT on the timer, the speaker, the keyboard controller
 *        and the joystick (the VGA's are in vga.c), and STICK, STRIG and PEN (D327).
 *
 * The timer counts at 1,193,182 Hz from the model's clock; its channel 2 sounds through the sound part's output while
 * port 61h opens its gate and the speaker, as programs that drive the speaker themselves expect. Port 61h's refresh bit
 * changes at each read, as programs that time delays with it need. The joystick port's one-shots stay set for as many
 * reads as the axis's position, which is how programs that time them count.
 */

#include "hw/internal.h"

#define PIT_HZ 1193182u

/** The timer's counter now: its reload less what has passed, as a channel counting down from it. */
static uint16_t pit_count(rbhw *hw, int ch)
{
    uint32_t reload  = hw->pit_reload[ch] ? hw->pit_reload[ch] : 65536u;
    uint64_t elapsed = (rbhw_now(hw) - hw->pit_start[ch]) * PIT_HZ / 1000000u;
    return (uint16_t)(reload - (uint32_t)(elapsed % reload));
}

/** Starts or stops the speaker's tone as channel 2 and port 61h say. */
static void speaker_update(rbhw *hw)
{
    const rbsnd_output *out = hw->env.speaker;
    bool                on  = (hw->port61 & 3) == 3;
    uint16_t            div = hw->pit_reload[2] ? hw->pit_reload[2] : 0xFFFF;
    if(on && (!hw->sounding || hw->sounding_divisor != div))
    {
        if(out != NULL && out->tone != NULL) out->tone(out->ctx, div);
        hw->sounding         = true;
        hw->sounding_divisor = div;
    }
    else if(!on && hw->sounding)
    {
        if(out != NULL && out->silence != NULL) out->silence(out->ctx);
        hw->sounding = false;
    }
}

static uint8_t pit_read(rbhw *hw, int ch)
{
    uint16_t v = hw->pit_latched[ch] ? hw->pit_latch[ch] : pit_count(hw, ch);
    uint8_t  b;
    switch(hw->pit_mode[ch])
    {
        case 1:
            b                   = (uint8_t)v;
            hw->pit_latched[ch] = false;
            break;
        case 2:
            b                   = (uint8_t)(v >> 8);
            hw->pit_latched[ch] = false;
            break;
        default:
            b = hw->pit_read_high[ch] ? (uint8_t)(v >> 8) : (uint8_t)v;
            if(hw->pit_read_high[ch]) hw->pit_latched[ch] = false;
            hw->pit_read_high[ch] = !hw->pit_read_high[ch];
            break;
    }
    return b;
}

static void pit_write(rbhw *hw, int ch, uint8_t value)
{
    switch(hw->pit_mode[ch])
    {
        case 1:
            hw->pit_reload[ch] = value;
            break;
        case 2:
            hw->pit_reload[ch] = (uint16_t)(value << 8);
            break;
        default:
            if(!hw->pit_high[ch])
            {
                hw->pit_reload[ch] = (uint16_t)((hw->pit_reload[ch] & 0xFF00u) | value);
                hw->pit_high[ch]   = true;
                return;
            }
            hw->pit_reload[ch] = (uint16_t)((hw->pit_reload[ch] & 0x00FFu) | (unsigned)value << 8);
            hw->pit_high[ch]   = false;
            break;
    }
    hw->pit_start[ch] = rbhw_now(hw);
    if(ch == 2) speaker_update(hw);
}

static void pit_control(rbhw *hw, uint8_t value)
{
    int ch = value >> 6;
    if(ch == 3) return; /* The 8254's read-back: not modelled. */
    int access = (value >> 4) & 3;
    if(access == 0)
    {
        hw->pit_latch[ch]     = pit_count(hw, ch);
        hw->pit_latched[ch]   = true;
        hw->pit_read_high[ch] = false;
        return;
    }
    hw->pit_mode[ch]      = (uint8_t)access;
    hw->pit_high[ch]      = false;
    hw->pit_read_high[ch] = false;
    hw->pit_latched[ch]   = false;
}

/** Reads the joystick into the model: false when there is none. */
static bool joystick_read(rbhw *hw, int axes[4], unsigned *buttons)
{
    unsigned pressed = 0;
    *buttons         = 0;
    for(int i = 0; i < 4; i++) axes[i] = 0;
    if(hw->env.joystick.read == NULL || !hw->env.joystick.read(hw->env.joystick.ctx, axes, buttons, &pressed))
        return false;
    hw->strig_since |= pressed;
    hw->strig_event |= pressed;
    return true;
}

static uint8_t joystick_port(rbhw *hw)
{
    int      axes[4];
    unsigned buttons;
    if(!joystick_read(hw, axes, &buttons)) return 0xFF;
    uint8_t v = (uint8_t)((~buttons & 0x0Fu) << 4);
    for(int i = 0; i < 4; i++)
        if(hw->joy_reads < (unsigned)axes[i]) v |= (uint8_t)(1u << i);
    hw->joy_reads++;
    return v;
}

uint8_t rbhw_port_read(rbhw *hw, uint16_t port)
{
    if(hw->env.microseconds == NULL) hw->ticks += 50;
    bool    handled;
    uint8_t v = rbhw_vga_port_read(hw, port, &handled);
    if(handled) return v;
    switch(port)
    {
        case 0x20:
            return 0x10;
        case 0x21:
            return hw->port21;
        case 0x40:
        case 0x41:
        case 0x42:
            return pit_read(hw, port - 0x40);
        case 0x60:
            return hw->env.scan_code != NULL ? hw->env.scan_code(hw->env.ctx) : 0;
        case 0x61:
        {
            /* The refresh request toggles at each read; bit 5 is channel 2's output while its gate is open. */
            hw->refresh  = !hw->refresh;
            uint8_t out2 = 0;
            if(hw->port61 & 1)
            {
                uint32_t reload = hw->pit_reload[2] ? hw->pit_reload[2] : 65536u;
                out2            = pit_count(hw, 2) > reload / 2 ? 0x20 : 0;
            }
            return (uint8_t)((hw->port61 & 0x0F) | (hw->refresh ? 0x10 : 0) | out2);
        }
        case 0x64:
            return 0x1C;
        case 0x201:
            return joystick_port(hw);
        default:
            return 0xFF;
    }
}

void rbhw_port_write(rbhw *hw, uint16_t port, uint8_t value)
{
    if(hw->env.microseconds == NULL) hw->ticks += 50;
    bool handled;
    rbhw_vga_port_write(hw, port, value, &handled);
    if(handled) return;
    switch(port)
    {
        case 0x21:
            hw->port21 = value;
            return;
        case 0x40:
        case 0x41:
        case 0x42:
            pit_write(hw, port - 0x40, value);
            return;
        case 0x43:
            pit_control(hw, value);
            return;
        case 0x61:
            hw->port61 = value & 0x0F;
            speaker_update(hw);
            return;
        case 0x201:
            hw->joy_reads = 0;
            return;
        default:
            return; /* Nothing there, or a device the model does not let a program reach (the keyboard's controller). */
    }
}

static bool word_range(long v) { return v >= -32768 && v <= 65535; }

int rbhw_inp(rbhw *hw, long port, rb_integer *out)
{
    if(!word_range(port)) return RB_ERR_OVERFLOW;
    *out = rbhw_port_read(hw, (uint16_t)port);
    return RB_OK;
}

int rbhw_out(rbhw *hw, long port, long value)
{
    if(!word_range(port) || !word_range(value)) return RB_ERR_OVERFLOW;
    rbhw_port_write(hw, (uint16_t)port, (uint8_t)value);
    return RB_OK;
}

int rbhw_wait(rbhw *hw, long port, long and_mask, long xor_mask)
{
    if(!word_range(port) || !word_range(and_mask) || !word_range(xor_mask)) return RB_ERR_OVERFLOW;
    for(unsigned long n = 0;; n++)
    {
        uint8_t v = rbhw_port_read(hw, (uint16_t)port);
        if(((v ^ (uint8_t)xor_mask) & (uint8_t)and_mask) != 0) return RB_OK;
        if((n & 1023) == 1023 && hw->env.interrupted != NULL && hw->env.interrupted(hw->env.ctx)) return RBHW_BREAK;
    }
}

/* STICK, STRIG and PEN */

int rbhw_stick(rbhw *hw, long n, rb_integer *out)
{
    if(n < 0 || n > 3) return RB_ERR_ILLEGAL_FUNCTION_CALL;
    if(n == 0)
    {
        unsigned buttons;
        joystick_read(hw, hw->stick, &buttons);
    }
    *out = (rb_integer)hw->stick[n];
    return RB_OK;
}

int rbhw_strig(rbhw *hw, long n, rb_integer *out)
{
    if(n < 0 || n > 7) return RB_ERR_ILLEGAL_FUNCTION_CALL;
    int      axes[4];
    unsigned buttons;
    unsigned bit = 1u << (n / 2);
    joystick_read(hw, axes, &buttons);
    if(n % 2)
        *out = (buttons & bit) ? -1 : 0;
    else
    {
        *out = (hw->strig_since & bit) ? -1 : 0;
        hw->strig_since &= ~bit;
    }
    return RB_OK;
}

int rbhw_pen(long n, rb_integer *out)
{
    if(n < 0 || n > 9) return RB_ERR_ILLEGAL_FUNCTION_CALL;
    *out = n >= 6 ? 1 : 0;
    return RB_OK;
}

void rbhw_poll(rbhw *hw)
{
    int      axes[4];
    unsigned buttons;
    joystick_read(hw, axes, &buttons);
    rbhw_mouse_track(hw);
}

bool rbhw_strig_event(rbhw *hw, int n)
{
    if(n < 0 || n > 7) return false;
    unsigned bit = 1u << (n / 2);
    bool     hit = (hw->strig_event & bit) != 0;
    hw->strig_event &= ~bit;
    return hit;
}