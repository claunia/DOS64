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
 * @file i8042.c
 * @brief The i8042 PS/2 keyboard and mouse controller.
 */

#include "dev/i8042.h"
#include "arch/cpu.h"
#include "core/log.h"
#include "dev/timer.h"

#define COMMAND_READ_CONFIG      0x20
#define COMMAND_WRITE_CONFIG     0x60
#define COMMAND_DISABLE_AUX      0xA7
#define COMMAND_ENABLE_AUX       0xA8
#define COMMAND_TEST_AUX         0xA9
#define COMMAND_SELF_TEST        0xAA
#define COMMAND_TEST_KEYBOARD    0xAB
#define COMMAND_DISABLE_KEYBOARD 0xAD
#define COMMAND_ENABLE_KEYBOARD  0xAE
#define COMMAND_WRITE_AUX        0xD4

#define CONFIG_KEYBOARD_IRQ   0x01
#define CONFIG_AUX_IRQ        0x02
#define CONFIG_KEYBOARD_CLOCK 0x10  ///< Set to disable the keyboard clock.
#define CONFIG_AUX_CLOCK      0x20  ///< Set to disable the mouse clock.
#define CONFIG_TRANSLATE      0x40

#define TIMEOUT 100  ///< Milliseconds to wait for the controller.
#define TEST_TIMEOUT \
    1000  ///< For its self test, which real controllers, and busy hosts' virtual ones, take longer over.

static uint8_t       config;
static bool          ready;
static i8042_handler keyboard_handler;
static i8042_handler aux_handler;

static bool wait_input_empty(void)
{
    uint64_t until = timer_ticks() + TIMEOUT;

    while(inb(I8042_STATUS) & I8042_STATUS_INPUT_FULL)
        if(timer_ticks() >= until) return false;

    return true;
}

static bool command(uint8_t value)
{
    if(!wait_input_empty()) return false;

    outb(I8042_STATUS, value);

    return true;
}

bool i8042_write(uint8_t byte)
{
    if(!wait_input_empty()) return false;

    outb(I8042_DATA, byte);

    return true;
}

bool i8042_read(uint8_t *byte, uint32_t milliseconds)
{
    uint64_t until = timer_ticks() + milliseconds;

    while(!(inb(I8042_STATUS) & I8042_STATUS_OUTPUT_FULL))
        if(timer_ticks() >= until) return false;

    *byte = inb(I8042_DATA);

    return true;
}

static bool write_config(uint8_t value)
{
    config = value;

    return command(COMMAND_WRITE_CONFIG) && i8042_write(value);
}

bool i8042_init(void)
{
    uint8_t byte;

    // A missing controller reads as all ones.
    if(inb(I8042_STATUS) == 0xFF)
    {
        klog("ps2", "no keyboard controller");
        return false;
    }

    if(!command(COMMAND_DISABLE_KEYBOARD) || !command(COMMAND_DISABLE_AUX))
    {
        klog("ps2", "the keyboard controller does not answer");
        return false;
    }

    for(int i = 0; i < 16 && (inb(I8042_STATUS) & I8042_STATUS_OUTPUT_FULL); i++) inb(I8042_DATA);

    if(!command(COMMAND_READ_CONFIG) || !i8042_read(&config, TIMEOUT)) return false;

    uint8_t wanted = (uint8_t)((config & ~(CONFIG_KEYBOARD_IRQ | CONFIG_AUX_IRQ | CONFIG_KEYBOARD_CLOCK)) |
                               CONFIG_AUX_CLOCK | CONFIG_TRANSLATE);

    if(!write_config(wanted)) return false;

    if(!command(COMMAND_SELF_TEST) || !i8042_read(&byte, TEST_TIMEOUT) || byte != 0x55)
    {
        klog("ps2", "keyboard controller self test failed");
        return false;
    }

    // Some controllers reset their configuration during the self test.
    write_config(wanted);
    ready = true;

    if(!command(COMMAND_TEST_KEYBOARD) || !i8042_read(&byte, TIMEOUT) || byte != 0x00)
    {
        klog("ps2", "keyboard port test failed");
        return false;
    }

    return command(COMMAND_ENABLE_KEYBOARD);
}

void i8042_enable_keyboard_interrupt(bool enabled)
{ write_config(enabled ? config | CONFIG_KEYBOARD_IRQ : config & ~CONFIG_KEYBOARD_IRQ); }

bool i8042_ready(void) { return ready; }

void i8042_set_handler(bool aux, i8042_handler handler)
{
    if(aux)
        aux_handler = handler;
    else
        keyboard_handler = handler;
}

void i8042_dispatch(void)
{
    uint8_t status;

    while((status = inb(I8042_STATUS)) & I8042_STATUS_OUTPUT_FULL)
    {
        uint8_t       byte    = inb(I8042_DATA);
        i8042_handler handler = status & I8042_STATUS_AUX ? aux_handler : keyboard_handler;

        if(handler) handler(byte);
    }
}

bool i8042_enable_aux(void)
{
    uint8_t answer;

    if(!ready || !command(COMMAND_ENABLE_AUX)) return false;

    if(!command(COMMAND_TEST_AUX) || !i8042_read(&answer, TIMEOUT) || answer != 0x00) return false;

    return write_config(config & ~CONFIG_AUX_CLOCK) && command(COMMAND_ENABLE_AUX);
}

void i8042_enable_aux_interrupt(bool enabled)
{ write_config(enabled ? config | CONFIG_AUX_IRQ : config & ~CONFIG_AUX_IRQ); }

bool i8042_aux_write(uint8_t byte) { return command(COMMAND_WRITE_AUX) && i8042_write(byte); }

bool i8042_aux_read(uint8_t *byte, uint32_t milliseconds)
{
    uint64_t until = timer_ticks() + milliseconds;

    for(;;)
    {
        uint8_t status = inb(I8042_STATUS);

        if(status & I8042_STATUS_OUTPUT_FULL)
        {
            uint8_t value = inb(I8042_DATA);

            if(status & I8042_STATUS_AUX)
            {
                *byte = value;
                return true;
            }

            if(keyboard_handler) keyboard_handler(value);

            continue;
        }

        if(timer_ticks() >= until) return false;
    }
}