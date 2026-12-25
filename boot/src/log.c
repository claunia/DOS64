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
 * @file log.c
 * @brief Loader logging to COM1 and the UEFI console.
 */

#include <stdarg.h>

#include <base/format.h>

#include "log.h"

#define COM1 0x3F8

/// How many times to poll the UART before giving up on a character, so a missing UART cannot hang the loader.
#define SERIAL_TIMEOUT 100000

static EFI_SIMPLE_TEXT_OUTPUT_PROTOCOL *console;
static bool                             verbose;  ///< Progress messages on the console too: LOADER.INI's log=screen.
static bool                             logo_up;  ///< The start-up logo is on the screen: an error clears it first.

/// The log on COM1: undecided until LOADER.INI is read, what comes before it kept until then.
static enum
{
    SERIAL_UNDECIDED,
    SERIAL_ON,
    SERIAL_OFF
} serial_log;

static char   early[2048];
static size_t early_used;

static inline void outb(uint16_t port, uint8_t value) { __asm__ volatile("outb %0, %1" : : "a"(value), "Nd"(port)); }

static inline uint8_t inb(uint16_t port)
{
    uint8_t value;

    __asm__ volatile("inb %1, %0" : "=a"(value) : "Nd"(port));

    return value;
}

static bool serial_present;  ///< A UART answers at COM1.

static void serial_init(void)
{
    // Only a UART keeps what is written to its scratch register. Without one, each byte would wait for a transmitter
    // that is not there: where the missing port reads as zeros, a tenth of a second a byte, which looks like a hang.
    outb(COM1 + 7, 0x5A);

    if(inb(COM1 + 7) != 0x5A) return;

    outb(COM1 + 7, 0xA5);

    if(inb(COM1 + 7) != 0xA5) return;

    serial_present = true;

    outb(COM1 + 1, 0x00);  // No interrupts
    outb(COM1 + 3, 0x80);  // Divisor latch access
    outb(COM1 + 0, 0x01);  // 115200 baud
    outb(COM1 + 1, 0x00);
    outb(COM1 + 3, 0x03);  // 8N1
    outb(COM1 + 2, 0xC7);  // FIFOs on and cleared, 14-byte threshold
    outb(COM1 + 4, 0x03);  // DTR and RTS
}

static void uart_putc(char c)
{
    if(c == '\n') uart_putc('\r');

    for(int i = 0; i < SERIAL_TIMEOUT && !(inb(COM1 + 5) & 0x20); i++) __asm__ volatile("pause");

    outb(COM1, (uint8_t)c);
}

static void serial_putc(void *context, char c)
{
    (void)context;

    if(!serial_present || serial_log == SERIAL_OFF) return;

    if(serial_log == SERIAL_UNDECIDED)
    {
        if(early_used < sizeof(early)) early[early_used++] = c;

        return;
    }

    uart_putc(c);
}

/** Buffers characters for the UEFI console, which takes UCS-2 strings. */
typedef struct
{
    CHAR16 text[128];
    int    used;
} console_buffer;

static void console_flush(console_buffer *b)
{
    b->text[b->used] = 0;
    console->OutputString(console, b->text);
    b->used = 0;
}

static void console_putc(void *context, char c)
{
    console_buffer *b = context;

    if(c == '\n') console_putc(context, '\r');

    b->text[b->used++] = (CHAR16)(unsigned char)c;

    if(b->used == (int)(sizeof(b->text) / sizeof(b->text[0])) - 1) console_flush(b);
}

static void to_serial(const char *format, va_list args)
{
    base_format(serial_putc, NULL, "[boot] ");
    base_vformat(serial_putc, NULL, format, args);
    serial_putc(NULL, '\n');
}

static void to_console(const char *prefix, const char *format, va_list args)
{
    if(!console) return;

    console_buffer b = {.used = 0};

    base_format(console_putc, &b, "%s", prefix);
    base_vformat(console_putc, &b, format, args);
    console_putc(&b, '\n');
    console_flush(&b);
}

void log_init(EFI_SYSTEM_TABLE *system_table)
{
    serial_init();
    console = system_table->ConOut;
}

void log_boot_services_exited(void) { console = NULL; }

void log_set_verbose(bool on) { verbose = on; }

void log_logo_shown(void) { logo_up = true; }

void log_set_serial(bool on)
{
    serial_log = on ? SERIAL_ON : SERIAL_OFF;

    if(on && serial_present)
        for(size_t i = 0; i < early_used; i++) uart_putc(early[i]);

    early_used = 0;
}

void log_info(const char *format, ...)
{
    va_list args;

    va_start(args, format);
    to_serial(format, args);
    va_end(args);

    if(!verbose) return;

    va_start(args, format);
    to_console("", format, args);
    va_end(args);
}

void log_error(const char *format, ...)
{
    va_list args;

    // An error before LOADER.INI is read goes out with what came before it, as the default is the serial port.
    if(serial_log == SERIAL_UNDECIDED) log_set_serial(true);

    va_start(args, format);
    to_serial(format, args);
    va_end(args);

    // An error goes on a cleared screen, not over the start-up logo, with the text cursor back.
    if(logo_up && console)
    {
        if(console->ClearScreen) console->ClearScreen(console);
        if(console->EnableCursor) console->EnableCursor(console, true);
        logo_up = false;
    }

    va_start(args, format);
    to_console("DOS64 loader error: ", format, args);
    va_end(args);
}

void log_console(const char *format, ...)
{
    va_list args;

    va_start(args, format);
    to_serial(format, args);
    va_end(args);

    va_start(args, format);
    to_console("", format, args);
    va_end(args);
}

/** Paints a box of the screen, straight into the framebuffer, as 32-bit pixels. */
static void paint(const dos64_framebuffer *fb, uint32_t left, uint32_t top, uint32_t width, uint32_t height,
                  uint32_t color)
{
    if(!fb->base || left + width > fb->width || top + height > fb->height) return;

    for(uint32_t y = top; y < top + height; y++)
    {
        uint32_t *row = (uint32_t *)(uintptr_t)(fb->base + (uint64_t)y * fb->pitch);

        for(uint32_t x = left; x < left + width; x++) row[x] = color;
    }
}

void log_mark(const dos64_boot_info *info, unsigned row, unsigned step)
{
    // Squares for the steps, thin bars for the attempts, so that the rows cannot be taken one for the other.
    if(info->flags & DOS64_BOOT_LOG_SCREEN)
        paint(&info->framebuffer, 8 + 24 * step, 4 + 24 * row, row ? 4 : 16, 16, 0x00FFFFFF);
}

void log_mark_failure(const dos64_boot_info *info)
{
    if(info->flags & DOS64_BOOT_LOG_SCREEN) paint(&info->framebuffer, 8, 52, 400, 16, 0x00808080);
}