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
 * @file ps2mouse.c
 * @brief The PS/2 mouse, on the i8042's auxiliary port and IRQ 12.
 *
 * The mouse is reset, then asked for the IntelliMouse wheel by setting the sample rate to 200, 100 and 80, after which
 * a mouse with a wheel answers device ID 3; one that then takes 200, 200 and 80 and answers 4 has buttons 4 and 5 too.
 * It then reports at 100 samples a second, 4 counts a millimetre. Its packets are decoded by ps2_packet.c, which finds
 * the start of a packet again after a lost byte, and handed to the kernel's mouse.
 */

#include "dev/ps2_packet.h"

#include "arch/cpu.h"
#include "arch/irq.h"
#include "core/log.h"
#include "dev/i8042.h"
#include "dev/mouse.h"
#include "dev/ps2mouse.h"
#include "dev/timer.h"

#define ACK            0xFA
#define RESEND         0xFE
#define SELF_TEST_PASS 0xAA

#define MOUSE_SET_RESOLUTION  0xE8
#define MOUSE_SET_SCALING_1_1 0xE6
#define MOUSE_GET_ID          0xF2
#define MOUSE_SET_RATE        0xF3
#define MOUSE_ENABLE          0xF4
#define MOUSE_DISABLE         0xF5
#define MOUSE_RESET           0xFF

#define ANSWER_WAIT 100   ///< Milliseconds for the mouse to acknowledge a byte.
#define RESET_WAIT  1000  ///< For its self test after a reset.

#define IRQ 12

static mouse_ps2 decoder;
static int       device = -1;

/** Sends a byte to the mouse until it acknowledges it. */
static bool send(uint8_t byte)
{
    uint8_t answer;

    for(int attempt = 0; attempt < 3; attempt++)
    {
        if(!i8042_aux_write(byte) || !i8042_aux_read(&answer, ANSWER_WAIT)) return false;

        if(answer == ACK) return true;

        if(answer != RESEND) return false;
    }

    return false;
}

static bool set_rate(uint8_t rate) { return send(MOUSE_SET_RATE) && send(rate); }

/** The device ID after a knock of three sample rates, or -1. */
static int knock(uint8_t first, uint8_t second, uint8_t third)
{
    uint8_t id;

    if(!set_rate(first) || !set_rate(second) || !set_rate(third) || !send(MOUSE_GET_ID) ||
       !i8042_aux_read(&id, ANSWER_WAIT))
        return -1;

    return id;
}

bool ps2mouse_set_rate(uint8_t rate)
{
    if(device < 0) return false;

    uint64_t flags = cpu_save_flags_and_disable();
    uint8_t  answer;
    bool     ok = false;

    i8042_enable_aux_interrupt(false);

    // Reports stopped, past the bytes of a packet that was on its way when the command went.
    if(i8042_aux_write(MOUSE_DISABLE))
        for(int i = 0; i < 16 && i8042_aux_read(&answer, ANSWER_WAIT); i++)
            if((ok = answer == ACK)) break;

    if(ok && rate) ok = set_rate(rate) && send(MOUSE_ENABLE);

    // A packet cut short starts again.
    mouse_ps2_init(&decoder, decoder.id);
    i8042_enable_aux_interrupt(true);
    i8042_dispatch();
    cpu_restore_flags(flags);
    return ok;
}

static void on_byte(uint8_t byte)
{
    mouse_packet packet;

    if(mouse_ps2_byte(&decoder, byte, timer_ticks(), &packet))
        mouse_report(device, packet.dx, packet.dy, packet.dz, packet.buttons);
}

static void interrupt(interrupt_frame *frame)
{
    (void)frame;
    i8042_dispatch();
}

/** Resets the mouse and finds what it is: its device ID, or -1 when there is none. */
static int detect(void)
{
    uint8_t answer = 0, id = 0;

    if(!send(MOUSE_RESET) || !i8042_aux_read(&answer, RESET_WAIT) || answer != SELF_TEST_PASS) return -1;

    // The ID follows the self test.
    i8042_aux_read(&id, ANSWER_WAIT);

    int found = knock(200, 100, 80);

    if(found == MOUSE_PS2_INTELLIMOUSE)
    {
        int explorer = knock(200, 200, 80);

        if(explorer == MOUSE_PS2_EXPLORER) found = explorer;
    }

    return found == MOUSE_PS2_INTELLIMOUSE || found == MOUSE_PS2_EXPLORER ? found : MOUSE_PS2_STANDARD;
}

bool ps2mouse_init(void)
{
    if(!i8042_ready()) return false;

    // The keyboard's bytes are read here meanwhile, and handed to it.
    i8042_enable_keyboard_interrupt(false);

    int  id = i8042_enable_aux() ? detect() : -1;
    bool ok = id >= 0 && set_rate(100) && send(MOUSE_SET_RESOLUTION) && send(2) && send(MOUSE_SET_SCALING_1_1);

    if(ok)
    {
        mouse_ps2_init(&decoder, (uint8_t)id);
        device = mouse_register(id == MOUSE_PS2_EXPLORER       ? "PS/2 mouse with five buttons"
                                : id == MOUSE_PS2_INTELLIMOUSE ? "PS/2 wheel mouse"
                                                               : "PS/2 mouse",
                                DOS64_MOUSE_PS2, IRQ, id == MOUSE_PS2_EXPLORER ? 5 : 3, id != MOUSE_PS2_STANDARD);
        i8042_set_handler(true, on_byte);
        ok = device >= 0 && irq_install_isa(IRQ, interrupt);
    }

    // Reports may come as soon as the mouse is enabled: whatever came before the interrupt was is read at once, as it
    // would hold up the bytes after it.
    if(ok && (ok = send(MOUSE_ENABLE)))
    {
        uint64_t flags = cpu_save_flags_and_disable();

        i8042_enable_aux_interrupt(true);
        i8042_dispatch();
        cpu_restore_flags(flags);
    }

    i8042_enable_keyboard_interrupt(true);

    if(!ok) klog("ps2", "no mouse");

    return ok;
}