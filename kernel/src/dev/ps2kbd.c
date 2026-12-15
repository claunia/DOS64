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
 * @file ps2kbd.c
 * @brief PS/2 keyboard.
 *
 * The keyboard is set to scan code set 2 and the controller translates it to set 1, which is what DOS programs expect
 * to see.
 */

#include "dev/ps2kbd.h"
#include "arch/cpu.h"
#include "arch/irq.h"
#include "core/log.h"
#include "dev/i8042.h"

#define ACK            0xFA
#define SELF_TEST_PASS 0xAA

#define KEYBOARD_RESET          0xFF
#define KEYBOARD_SET_SCAN_CODES 0xF0
#define KEYBOARD_ENABLE         0xF4

static kbd_decoder    decoder;
static ps2kbd_handler handler;

/** Sends a command byte to the keyboard and waits for its acknowledgement, with interrupts not yet in use. */
static bool send(uint8_t byte)
{
    uint8_t answer;

    for(int attempt = 0; attempt < 3; attempt++)
    {
        if(!i8042_write(byte)) return false;

        if(!i8042_read(&answer, 200)) return false;

        if(answer == ACK) return true;

        if(answer != 0xFE) return false;  // 0xFE asks to resend
    }

    return false;
}

static void interrupt(interrupt_frame *frame)
{
    (void)frame;

    while(inb(I8042_STATUS) & I8042_STATUS_OUTPUT_FULL)
    {
        uint8_t   status = inb(I8042_STATUS);
        uint8_t   byte   = inb(I8042_DATA);
        kbd_event event;

        if(status & I8042_STATUS_AUX) continue;  // The mouse port is not in use yet.

        if(kbd_decode_set1(&decoder, byte, &event) && handler) handler(event);
    }
}

bool ps2kbd_init(ps2kbd_handler on_key)
{
    uint8_t answer = 0;

    if(!i8042_init()) return false;

    if(!send(KEYBOARD_RESET) || !i8042_read(&answer, 1000) || answer != SELF_TEST_PASS)
    {
        klog("ps2", "no keyboard (reset answered %x)", answer);
        return false;
    }

    if(!send(KEYBOARD_SET_SCAN_CODES) || !send(2) || !send(KEYBOARD_ENABLE))
    {
        klog("ps2", "the keyboard does not accept commands");
        return false;
    }

    handler = on_key;

    if(!irq_install_isa(1, interrupt)) return false;

    i8042_enable_keyboard_interrupt(true);
    klog("ps2", "keyboard ready");

    return true;
}