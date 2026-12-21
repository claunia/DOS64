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
 * @file port.c
 * @brief FILELINK's serial port, through DOS64's COM devices: raw, polled for what has come, Ctrl-C taken.
 */

#include "port.h"

#include <stdio.h>
#include <string.h>

#include <dos64.h>
#include <ioctl.h>

#define POLL_MS 1    ///< How long a wait sleeps between looks at the port.
#define KEYS_MS 50   ///< How often a wait looks at the keyboard for Ctrl-C.
#define SPIN_MS 250  ///< How often the spinner turns.

static int64_t       handle = -1;
static uint8_t       buffer[512];
static size_t        at, count;
static volatile bool broken;
static bool          spinning;
static unsigned      spin_at;

/** Ctrl-C: the waits give up, and FILELINK ends tidily, telling the other end. */
static int on_break(void)
{
    broken = true;
    return 1;
}

bool fl_port_open(unsigned port, unsigned long baud)
{
    dos64_port_settings settings;
    char                name[8];

    if(dos64_port_get(DOS64_PORT_COM1 + port - 1, &settings) < 0 || !settings.present) return false;

    settings.baud        = (uint32_t)baud;
    settings.parity      = DOS64_PARITY_NONE;
    settings.data_bits   = 8;
    settings.stop_halves = 2;
    settings.flow        = 0;
    settings.rts         = DOS64_SIGNAL_ON;
    settings.dtr         = DOS64_SIGNAL_ON;
    settings.timeout     = 0;
    settings.retry       = DOS64_RETRY_NONE;

    if(dos64_port_set(DOS64_PORT_COM1 + port - 1, &settings) < 0) return false;

    snprintf(name, sizeof(name), "COM%u", port);
    handle = dos64_open(name, DOS64_OPEN_READ_WRITE, 0);

    if(handle < 0) return false;

    dos64_ioctl(handle, DOS64_IOCTL_SET_INFO, DOS64_DEVICE_RAW);
    dos64_set_handler(DOS64_HANDLER_CTRL_C, (void *)on_break);
    return true;
}

void fl_port_close(void)
{
    if(handle >= 0) dos64_close(handle);

    handle = -1;
}

void fl_port_break(void) { broken = true; }

bool fl_port_broken(void) { return broken; }

void fl_port_spin(bool on)
{
    spinning = on;
    spin_at  = 0;
}

static void spin(void)
{
    static const char marks[] = "|/-\\";
    static unsigned   turn;

    printf("%c\b", marks[turn++ % 4]);
    fflush(stdout);
}

static int port_read(void *context, uint32_t milliseconds)
{
    (void)context;

    if(at < count) return buffer[at++];

    int64_t start = dos64_microseconds() / 1000, last_keys = start;

    for(;;)
    {
        if(broken) return FL_BREAK;

        if(dos64_ioctl(handle, DOS64_IOCTL_INPUT, 0) == 1)
        {
            int64_t n = dos64_read(handle, buffer, sizeof(buffer));

            if(n > 0)
            {
                count = (size_t)n;
                at    = 1;
                return buffer[0];
            }
        }

        int64_t now = dos64_microseconds() / 1000;

        if(now - start >= milliseconds) return FL_TIMEOUT;

        // Looking at the keyboard lets Ctrl-C through.
        if(now - last_keys >= KEYS_MS)
        {
            last_keys = now;
            dos64_console_status();

            if(broken) return FL_BREAK;
        }

        if(spinning && (unsigned)(now - start) / SPIN_MS != spin_at)
        {
            spin_at = (unsigned)(now - start) / SPIN_MS;
            spin();
        }

        dos64_sleep(POLL_MS);
    }
}

static void port_write(void *context, const uint8_t *bytes, size_t length)
{
    (void)context;

    while(length)
    {
        int64_t n = dos64_write(handle, bytes, length);

        if(n <= 0) return;

        bytes += n;
        length -= (size_t)n;
    }
}

fl_io fl_port_io(void) { return (fl_io){port_read, port_write, NULL}; }