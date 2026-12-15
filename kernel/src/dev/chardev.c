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
 * @file chardev.c
 * @brief Character devices: CON, AUX, PRN, NUL and the others, whose names work in any directory.
 *
 * CON reads whole edited lines in cooked mode, as DOS did: a read takes what is left of the last line typed, or waits
 * for a new one, which ends with a carriage return and a line feed. In raw mode it reads characters as they come. AUX
 * is COM1. PRN takes what it is given until there is a printer driver.
 */

#include <base/string.h>

#include <dos64/syscalls.h>

#include "console/con.h"
#include "dev/chardev.h"
#include "dev/serial.h"

#define LINE_SIZE 512

static char   line[LINE_SIZE + 2];
static size_t line_length, line_at;

static int64_t con_read(void *buffer, size_t length)
{
    uint8_t *out = buffer;

    if(!length) return 0;

    if(con_is_raw())
    {
        for(size_t i = 0; i < length; i++)
        {
            int c = con_read_char(false, false);

            out[i] = (uint8_t)c;
        }

        return (int64_t)length;
    }

    // Cooked: a new line when the last one is used up, then as much of it as fits.
    if(line_at == line_length)
    {
        int n = con_read_line(line, LINE_SIZE);

        if(n < 0) n = 0;

        line[n]     = '\r';
        line[n + 1] = '\n';
        line_length = (size_t)n + 2;
        line_at     = 0;
        con_write("\r\n", 2);
    }

    size_t part = line_length - line_at < length ? line_length - line_at : length;

    base_memcpy(out, line + line_at, part);
    line_at += part;

    return (int64_t)part;
}

static int64_t con_write_bytes(const void *buffer, size_t length)
{
    con_write(buffer, length);

    return (int64_t)length;
}

static bool con_ready(void) { return line_at < line_length || con_key_waiting(); }

static int64_t aux_read(void *buffer, size_t length)
{
    uint8_t *out = buffer;
    size_t   n   = 0;

    // What has arrived, waiting for at least one byte.
    while(n < length)
    {
        int c = serial_getc();

        if(c < 0)
        {
            if(n) break;

            __asm__ volatile("hlt");
            continue;
        }

        out[n++] = (uint8_t)c;
    }

    return (int64_t)n;
}

static int64_t aux_write(const void *buffer, size_t length)
{
    const char *in = buffer;

    for(size_t i = 0; i < length; i++) serial_putc(in[i]);

    return (int64_t)length;
}

static int64_t nul_read(void *buffer, size_t length)
{
    (void)buffer;
    (void)length;

    return 0;
}

static int64_t nul_write(const void *buffer, size_t length)
{
    (void)buffer;

    return (int64_t)length;
}

static bool never(void) { return false; }

static const char_device devices[] = {
    {"CON", DOS64_DEVICE_CHAR | DOS64_DEVICE_STDIN | DOS64_DEVICE_STDOUT, con_read, con_write_bytes, con_ready},
    {"AUX",                                            DOS64_DEVICE_CHAR, aux_read,       aux_write,     never},
    {"PRN",                                            DOS64_DEVICE_CHAR, nul_read,       nul_write,     never},
    {"NUL",                         DOS64_DEVICE_CHAR | DOS64_DEVICE_NUL, nul_read,       nul_write,     never},
};

const char_device *chardev_find(const char *name)
{
    size_t length = base_strlen(name);

    if(length && name[length - 1] == ':') length--;

    for(size_t i = 0; i < sizeof(devices) / sizeof(devices[0]); i++)
        if(base_strlen(devices[i].name) == length && !base_strncasecmp(devices[i].name, name, length))
            return &devices[i];

    return NULL;
}