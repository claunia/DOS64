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
 * @brief Character devices: CON, AUX, PRN, NUL, CLOCK$, COM1 to COM4 and LPT1 to LPT3, whose names work in any
 * directory.
 *
 * CON reads whole edited lines in cooked mode, as DOS did: a read takes what is left of the last line typed, or waits
 * for a new one, which ends with a carriage return and a line feed. In raw mode it reads characters as they come.
 * COM1, which AUX is, shares its UART with the kernel log; COM2 to COM4 and LPT1 to LPT3, which PRN is, are polled
 * ports found when first used. A port that is not there, or does not take a byte in time, is "not ready". CLOCK$
 * reads and sets the date and time in DOS's six-byte form: days since 1980, minutes, hours, hundredths and seconds.
 */

#include <base/string.h>

#include <dos64/syscalls.h>

#include "arch/cpu.h"
#include "console/con.h"
#include "dev/chardev.h"
#include "dev/ports.h"
#include "dev/rtc.h"
#include "dev/serial.h"
#include "dev/timer.h"

#define LINE_SIZE 512

#define SYSCALL_NOT_READY  (-(int64_t)DOS64_E_NOT_READY)
#define SYSCALL_ERROR_DATA (-(int64_t)DOS64_E_INVALID_DATA)

static char   line[LINE_SIZE + 2];
static size_t line_length, line_at;

static int64_t con_read(const char_device *self, void *buffer, size_t length)
{
    uint8_t *out = buffer;

    (void)self;

    if(!length) return 0;

    if(con_is_raw())
    {
        for(size_t i = 0; i < length; i++) out[i] = (uint8_t)con_read_char(false, false);

        return (int64_t)length;
    }

    // Cooked: a new line when the last one is used up, then as much of it as fits.
    if(line_at == line_length)
    {
        int n = con_read_line(line, LINE_SIZE);

        // Ctrl-C: an empty line; the break check after the syscall ends the program or calls its handler.
        if(n < 0)
        {
            n = 0;
            con_stuff_break();
        }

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

static int64_t con_write_bytes(const char_device *self, const void *buffer, size_t length)
{
    (void)self;
    con_write(buffer, length);

    return (int64_t)length;
}

static bool con_ready(const char_device *self)
{
    (void)self;

    return line_at < line_length || con_key_waiting();
}

static int64_t aux_read(const char_device *self, void *buffer, size_t length)
{
    uint8_t *out = buffer;
    size_t   n   = 0;

    (void)self;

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

static int64_t aux_write(const char_device *self, const void *buffer, size_t length)
{
    const char *in = buffer;

    (void)self;

    for(size_t i = 0; i < length; i++) serial_putc(in[i]);

    return (int64_t)length;
}

static int64_t nul_read(const char_device *self, void *buffer, size_t length)
{
    (void)self;
    (void)buffer;
    (void)length;

    return 0;
}

static int64_t nul_write(const char_device *self, const void *buffer, size_t length)
{
    (void)self;
    (void)buffer;

    return (int64_t)length;
}

static bool never(const char_device *self)
{
    (void)self;

    return false;
}

// Ports found when first used.

enum
{
    UNKNOWN,
    PRESENT,
    ABSENT
};

static uint8_t port_state[8];  ///< By port number below 0x400 / 0x80: 0x2F8, 0x3E8, 0x2E8, 0x378, 0x278, 0x3BC.

static uint8_t *state_of(uint16_t port)
{
    static const uint16_t ports[] = {0x2F8, 0x3E8, 0x2E8, 0x378, 0x278, 0x3BC};

    for(int i = 0; i < 6; i++)
        if(ports[i] == port) return &port_state[i];

    return &port_state[7];
}

static bool present(const char_device *self, bool serial)
{
    uint8_t *state = state_of(self->port);

    if(*state == UNKNOWN) *state = (serial ? uart_probe(self->port) : lpt_probe(self->port)) ? PRESENT : ABSENT;

    return *state == PRESENT;
}

static int64_t com_read(const char_device *self, void *buffer, size_t length)
{
    uint8_t *out = buffer;
    size_t   n   = 0;

    if(!present(self, true)) return SYSCALL_NOT_READY;

    while(n < length)
    {
        int c = uart_read(self->port);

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

static int64_t com_write(const char_device *self, const void *buffer, size_t length)
{
    const uint8_t *in = buffer;

    if(!present(self, true)) return SYSCALL_NOT_READY;

    for(size_t i = 0; i < length; i++)
        if(!uart_write(self->port, in[i])) return i ? (int64_t)i : SYSCALL_NOT_READY;

    return (int64_t)length;
}

static bool com_ready(const char_device *self)
{ return present(self, true) && (inb((uint16_t)(self->port + 5)) & 0x01); }

static int64_t lpt_write_bytes(const char_device *self, const void *buffer, size_t length)
{
    const uint8_t *in = buffer;

    if(!present(self, false)) return SYSCALL_NOT_READY;

    for(size_t i = 0; i < length; i++)
        if(!lpt_write(self->port, in[i])) return i ? (int64_t)i : SYSCALL_NOT_READY;

    return (int64_t)length;
}

// CLOCK$.

static const uint16_t month_days[12] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};

static bool leap(unsigned year) { return (year % 4 == 0 && year % 100 != 0) || year % 400 == 0; }

static int64_t clock_read(const char_device *self, void *buffer, size_t length)
{
    rtc_time now;
    uint8_t  record[6];

    (void)self;

    if(length < sizeof(record)) return SYSCALL_ERROR_DATA;

    if(!rtc_get(&now)) return SYSCALL_NOT_READY;

    uint32_t days = 0;

    for(unsigned y = 1980; y < now.year; y++) days += leap(y) ? 366 : 365;

    for(unsigned m = 1; m < now.month; m++) days += month_days[m - 1] + (m == 2 && leap(now.year) ? 1 : 0);

    days += now.day - 1u;
    record[0] = (uint8_t)days;
    record[1] = (uint8_t)(days >> 8);
    record[2] = now.minute;
    record[3] = now.hour;
    record[4] = (uint8_t)(timer_ticks() % 1000 / 10);
    record[5] = now.second;
    base_memcpy(buffer, record, sizeof(record));

    return sizeof(record);
}

static int64_t clock_write(const char_device *self, const void *buffer, size_t length)
{
    const uint8_t *in = buffer;

    (void)self;

    if(length < 6) return SYSCALL_ERROR_DATA;

    uint32_t days = (uint32_t)(in[0] | in[1] << 8);
    rtc_time when = {1980, 1, 1, in[3], in[2], in[5]};

    while(days >= (leap(when.year) ? 366u : 365u)) days -= leap(when.year++) ? 366 : 365;

    for(unsigned m = 0; m < 12; m++)
    {
        unsigned length_of = month_days[m] + (m == 1 && leap(when.year) ? 1 : 0);

        if(days < length_of) break;

        days -= length_of;
        when.month++;
    }

    when.day = (uint8_t)(days + 1);

    if(when.hour > 23 || when.minute > 59 || when.second > 59) return SYSCALL_ERROR_DATA;

    return rtc_set(&when) ? 6 : SYSCALL_NOT_READY;
}

#define CHAR DOS64_DEVICE_CHAR

// clang-format off
static const char_device devices[] = {
    {"CON",    CHAR | DOS64_DEVICE_STDIN | DOS64_DEVICE_STDOUT, 0,     con_read,   con_write_bytes, con_ready},
    {"AUX",    CHAR,                                            0x3F8, aux_read,   aux_write,       never},
    {"COM1",   CHAR,                                            0x3F8, aux_read,   aux_write,       never},
    {"COM2",   CHAR,                                            0x2F8, com_read,   com_write,       com_ready},
    {"COM3",   CHAR,                                            0x3E8, com_read,   com_write,       com_ready},
    {"COM4",   CHAR,                                            0x2E8, com_read,   com_write,       com_ready},
    {"PRN",    CHAR,                                            0x378, nul_read,   lpt_write_bytes, never},
    {"LPT1",   CHAR,                                            0x378, nul_read,   lpt_write_bytes, never},
    {"LPT2",   CHAR,                                            0x278, nul_read,   lpt_write_bytes, never},
    {"LPT3",   CHAR,                                            0x3BC, nul_read,   lpt_write_bytes, never},
    {"NUL",    CHAR | DOS64_DEVICE_NUL,                         0,     nul_read,   nul_write,       never},
    {"CLOCK$", CHAR | DOS64_DEVICE_CLOCK,                       0,     clock_read, clock_write,     never},
};
// clang-format on

#define ADDED_MAX 32

static const char_device *added[ADDED_MAX];
static unsigned           added_count;

bool chardev_add(const char_device *device)
{
    if(added_count == ADDED_MAX) return false;

    added[added_count++] = device;

    return true;
}

bool chardev_is_added(const char *name)
{
    for(unsigned i = 0; i < added_count; i++)
        if(!base_strcasecmp(added[i]->name, name)) return true;

    return false;
}

const char_device *chardev_find(const char *name)
{
    size_t length = base_strlen(name);

    if(length && name[length - 1] == ':') length--;

    // The latest first, as DOS's device chain had them.
    for(unsigned i = added_count; i-- > 0;)
        if(base_strlen(added[i]->name) == length && !base_strncasecmp(added[i]->name, name, length)) return added[i];

    for(size_t i = 0; i < sizeof(devices) / sizeof(devices[0]); i++)
        if(base_strlen(devices[i].name) == length && !base_strncasecmp(devices[i].name, name, length))
            return &devices[i];

    return NULL;
}

const char_device *chardev_at(unsigned index)
{
    if(index < added_count) return added[added_count - 1 - index];

    index -= added_count;

    return index < sizeof(devices) / sizeof(devices[0]) ? &devices[index] : NULL;
}