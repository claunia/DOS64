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
#include "dev/timer.h"

#define ACK            0xFA
#define SELF_TEST_PASS 0xAA

#define RESEND 0xFE

#define KEYBOARD_LEDS           0xED
#define KEYBOARD_TYPEMATIC      0xF3
#define KEYBOARD_RESET          0xFF
#define KEYBOARD_SET_SCAN_CODES 0xF0
#define KEYBOARD_ENABLE         0xF4

#define QUEUE_SIZE  16
#define ANSWER_WAIT 100  ///< Milliseconds to wait for the keyboard to acknowledge a byte.

static kbd_decoder    decoder;
static ps2kbd_handler handler;

/// Command bytes for the keyboard. Each is sent once the keyboard has acknowledged the previous one; the
/// acknowledgements arrive through the interrupt like key bytes.
static uint8_t           queue[QUEUE_SIZE];
static volatile uint32_t queue_head;
static volatile uint32_t queue_tail;
static volatile bool     waiting;  ///< The byte at queue_head was sent and not acknowledged yet.
static volatile uint64_t sent_at;  ///< When it was sent.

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

/** Sends the byte at the head of the queue, if any. Call with interrupts disabled. */
static void send_next(void)
{
    if(waiting || queue_head == queue_tail) return;

    waiting = true;
    sent_at = timer_ticks();
    outb(I8042_DATA, queue[queue_head % QUEUE_SIZE]);
}

/** Queues command bytes. A byte that was never acknowledged is dropped, so a confused keyboard cannot block. */
static void enqueue(const uint8_t *bytes, uint32_t count)
{
    uint64_t flags = cpu_save_flags_and_disable();

    if(waiting && timer_ticks() - sent_at > ANSWER_WAIT)
    {
        waiting = false;
        queue_head++;
    }

    for(uint32_t i = 0; i < count && queue_tail - queue_head < QUEUE_SIZE; i++)
        queue[queue_tail++ % QUEUE_SIZE] = bytes[i];

    send_next();
    cpu_restore_flags(flags);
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

        if(waiting && (byte == ACK || byte == RESEND))
        {
            waiting = false;

            if(byte == ACK) queue_head++;

            send_next();
            continue;
        }

        if(kbd_decode_set1(&decoder, byte, &event) && handler) handler(event);
    }
}

void ps2kbd_set_leds(uint8_t leds)
{
    uint8_t command[2] = {KEYBOARD_LEDS, (uint8_t)(leds & 7)};

    enqueue(command, 2);
}

void ps2kbd_set_typematic(uint8_t value)
{
    uint8_t command[2] = {KEYBOARD_TYPEMATIC, (uint8_t)(value & 0x7F)};

    enqueue(command, 2);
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