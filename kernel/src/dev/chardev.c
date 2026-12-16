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
 * ports found when first used. A port that is not there, or does not take a byte in time, is "not ready", unless
 * MODE's retry setting says otherwise, and MODE LPTn=COMm sends what is printed to a serial port. CLOCK$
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

#define LINE_SIZE 1024  ///< A line of 255 characters of three UTF-8 bytes each, at most.

#define SYSCALL_NOT_READY  (-(int64_t)DOS64_E_NOT_READY)
#define SYSCALL_ERROR_DATA (-(int64_t)DOS64_E_INVALID_DATA)

#define SYSCALL_ERROR_PARAMETER (-(int64_t)DOS64_E_INVALID_PARAMETER)

static char   line[LINE_SIZE + 2];
static size_t line_length, line_at;

static int64_t con_read(const char_device *self, void *buffer, size_t length)
{
    uint8_t *out = buffer;

    (void)self;

    if(!length) return 0;

    if(con_is_raw())
    {
        for(size_t i = 0; i < length; i++) out[i] = (uint8_t)con_read_char(false, false, con_is_utf8());

        return (int64_t)length;
    }

    // Cooked: a new line when the last one is used up, then as much of it as fits.
    if(line_at == line_length)
    {
        int n = con_read_line(line, LINE_SIZE, con_is_utf8());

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
    con_write_text(buffer, length);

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

// Ports, found when first used, and what MODE set them to.

enum
{
    UNKNOWN,
    PRESENT,
    ABSENT
};

typedef struct
{
    uint16_t address;
    uint8_t  state;
    uint8_t  retry;     ///< DOS64_RETRY_*.
    uint8_t  redirect;  ///< Parallel ports: the DOS64_PORT_COMn their output goes to, or 0.
    uint8_t  line;      ///< Serial ports: the line control register.
    uint32_t baud;
} port_info;

#define PORT_COUNT 7

/// COM1 to COM4, then LPT1 to LPT3. COM1 is the kernel log's, set up by serial_init().
static port_info ports[PORT_COUNT] = {
    {0x3F8, UNKNOWN, 0, 0, 0x03, 115200},
    {0x2F8, UNKNOWN, 0, 0, 0x03,   9600},
    {0x3E8, UNKNOWN, 0, 0, 0x03,   9600},
    {0x2E8, UNKNOWN, 0, 0, 0x03,   9600},
    {0x378, UNKNOWN, 0, 0,    0,      0},
    {0x278, UNKNOWN, 0, 0,    0,      0},
    {0x3BC, UNKNOWN, 0, 0,    0,      0},
};

static bool is_serial(const port_info *p) { return p < &ports[4]; }

static port_info *info_of(uint16_t address)
{
    for(int i = 0; i < PORT_COUNT; i++)
        if(ports[i].address == address) return &ports[i];

    return NULL;
}

/** Whether the port is there, looking the first time. */
static bool port_present(port_info *p)
{
    if(p->state == UNKNOWN)
    {
        if(p == &ports[0])
            p->state = inb(0x3F8 + 5) != 0xFF ? PRESENT : ABSENT;  // A missing UART reads as all ones.
        else if(is_serial(p))
            p->state = uart_probe(p->address) ? PRESENT : ABSENT;
        else
            p->state = lpt_probe(p->address) ? PRESENT : ABSENT;
    }

    return p->state == PRESENT;
}

static bool present(const char_device *self) { return port_present(info_of(self->port)); }

/**
 * What a write does when a port does not take byte @p done: with RETRY=P, true to try again until Ctrl-C; with
 * RETRY=R, skips it and *@p done moves on. False ends the write.
 */
static bool retry(const port_info *p, size_t *done)
{
    if(p->retry == DOS64_RETRY_READY)
    {
        ++*done;
        return true;
    }

    return p->retry == DOS64_RETRY_CONTINUOUS && !con_break_pending();
}

static int64_t com_read(const char_device *self, void *buffer, size_t length)
{
    uint8_t *out = buffer;
    size_t   n   = 0;

    if(!present(self)) return SYSCALL_NOT_READY;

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
    port_info     *p  = info_of(self->port);

    if(!port_present(p)) return SYSCALL_NOT_READY;

    for(size_t i = 0; i < length;)
        if(uart_write(self->port, in[i]))
            i++;
        else if(!retry(p, &i))
            return i ? (int64_t)i : SYSCALL_NOT_READY;

    return (int64_t)length;
}

static bool com_ready(const char_device *self) { return present(self) && (uart_line_status(self->port) & 0x01); }

static int64_t lpt_write_bytes(const char_device *self, const void *buffer, size_t length)
{
    const uint8_t *in = buffer;
    port_info     *p  = info_of(self->port);

    // MODE LPTn=COMm: the serial port prints instead.
    if(p->redirect)
    {
        char               name[5] = {'C', 'O', 'M', (char)('0' + p->redirect), '\0'};
        const char_device *target  = chardev_find(name);

        return target ? target->write(target, buffer, length) : SYSCALL_NOT_READY;
    }

    if(!port_present(p)) return p->retry == DOS64_RETRY_READY ? (int64_t)length : SYSCALL_NOT_READY;

    for(size_t i = 0; i < length;)
        if(lpt_write(self->port, in[i]))
            i++;
        else if(!retry(p, &i))
            return i ? (int64_t)i : SYSCALL_NOT_READY;

    return (int64_t)length;
}

/** The port of DOS64_PORT_* number @p number, or NULL. */
static port_info *port_numbered(unsigned number)
{
    if(number >= DOS64_PORT_COM1 && number < DOS64_PORT_COM1 + 4) return &ports[number - DOS64_PORT_COM1];

    if(number >= DOS64_PORT_LPT1 && number < DOS64_PORT_LPT1 + 3) return &ports[4 + number - DOS64_PORT_LPT1];

    return NULL;
}

int64_t chardev_port_get(unsigned number, dos64_port_settings *out)
{
    port_info *p = port_numbered(number);

    if(!p) return SYSCALL_ERROR_PARAMETER;

    base_memset(out, 0, sizeof(*out));
    out->present  = port_present(p);
    out->address  = p->address;
    out->retry    = p->retry;
    out->redirect = p->redirect;

    if(!is_serial(p))
    {
        if(out->present) out->status = lpt_status(p->address);

        return 0;
    }

    static const uint8_t parities[8] = {DOS64_PARITY_NONE, DOS64_PARITY_ODD,  DOS64_PARITY_NONE, DOS64_PARITY_EVEN,
                                        DOS64_PARITY_NONE, DOS64_PARITY_MARK, DOS64_PARITY_NONE, DOS64_PARITY_SPACE};

    out->baud        = p->baud;
    out->data_bits   = (uint8_t)(5 + (p->line & 0x03));
    out->stop_halves = !(p->line & 0x04) ? 2 : out->data_bits == 5 ? 3 : 4;
    out->parity      = parities[p->line >> 3 & 0x07];

    if(out->present)
    {
        out->status       = uart_line_status(p->address);
        out->modem_status = uart_modem_status(p->address);
    }

    return 0;
}

int64_t chardev_port_set(unsigned number, const dos64_port_settings *in)
{
    port_info *p = port_numbered(number);

    if(!p || in->retry > DOS64_RETRY_READY) return SYSCALL_ERROR_PARAMETER;

    if(!is_serial(p))
    {
        if(in->redirect && (in->redirect < DOS64_PORT_COM1 || in->redirect >= DOS64_PORT_COM1 + 4))
            return SYSCALL_ERROR_PARAMETER;

        p->retry    = in->retry;
        p->redirect = in->redirect;
        return 0;
    }

    static const uint8_t parity_bits[5] = {0x00, 0x08, 0x18, 0x28, 0x38};

    bool long_stop = in->data_bits == 5 ? in->stop_halves == 3 : in->stop_halves == 4;

    if(in->baud < 50 || in->baud > 115200 || in->data_bits < 5 || in->data_bits > 8 ||
       (in->stop_halves != 2 && !long_stop) || in->parity > DOS64_PARITY_SPACE)
        return SYSCALL_ERROR_PARAMETER;

    if(!port_present(p)) return SYSCALL_NOT_READY;

    uint32_t divisor = (115200 + in->baud / 2) / in->baud;

    p->baud  = in->baud;
    p->line  = (uint8_t)((in->data_bits - 5) | (long_stop ? 0x04 : 0) | parity_bits[in->parity]);
    p->retry = in->retry;
    uart_configure(p->address, (uint16_t)divisor, p->line);

    return 0;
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