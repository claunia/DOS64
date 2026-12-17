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
 * @brief Kernel log.
 */

#include <base/format.h>

#include "arch/cpu.h"
#include "arch/idt.h"
#include "console/screen.h"
#include "core/log.h"
#include "dev/font.h"
#include "dev/framebuffer.h"
#include "dev/hpet.h"
#include "dev/serial.h"
#include "dev/timer.h"

static char     ring[KLOG_RING_SIZE];
static uint64_t written;

/** The log on the screen, while LOADER.INI's log=screen asks for it and the console has not started. */
static struct
{
    bool     on;
    bool     console;  ///< Through the console's text, once it has the screen.
    uint32_t column, row, columns, rows;
    char     line[160];  ///< A console line being gathered.
    uint32_t used;
} screen;

/** Clears a line of the screen log. */
static void screen_clear_row(uint32_t row)
{ framebuffer_fill(0, row * FONT_HEIGHT, framebuffer_width(), FONT_HEIGHT, 0x000000); }

static void screen_putc(char c)
{
    if(c == '\n' || screen.column == screen.columns)
    {
        screen.column = 0;

        // From the top again at the bottom, the line after the newest one kept blank to show where it ends.
        if(++screen.row == screen.rows) screen.row = 0;

        screen_clear_row(screen.row);
        screen_clear_row((screen.row + 1) % screen.rows);

        if(c == '\n') return;
    }

    framebuffer_draw_char(screen.column * FONT_WIDTH, screen.row * FONT_HEIGHT, (unsigned char)c, 0xC0C0C0, 0x000000);
    screen.column++;
}

static void status_line(const interrupt_frame *frame);

void klog_screen(bool on)
{
    uint64_t flags = cpu_save_flags_and_disable();

    screen.on = on && framebuffer_available();

    // A status line too, once the HPET tells the seconds.
    interrupt_status_hook = screen.on ? status_line : NULL;

    if(screen.on)
    {
        screen.columns = framebuffer_width() / FONT_WIDTH;
        screen.rows    = framebuffer_height() / FONT_HEIGHT;
        screen.column  = 0;
        screen.row     = 0;
        framebuffer_fill(0, 0, framebuffer_width(), framebuffer_height(), 0x000000);
    }

    cpu_restore_flags(flags);
}

/** Gathers a line for the console, which takes text a line at a time. */
static void console_putc(char c)
{
    if(c != '\n' && screen.used < sizeof(screen.line) - 2)
    {
        screen.line[screen.used++] = c;
        return;
    }

    if(c != '\n') return;

    screen.line[screen.used++] = '\r';
    screen.line[screen.used++] = '\n';
    screen_write(screen.line, screen.used);
    screen.used = 0;
}

static void sink(void *context, char c)
{
    (void)context;
    ring[written++ % KLOG_RING_SIZE] = c;
    serial_putc(c);

    if(screen.console)
        console_putc(c);
    else if(screen.on)
        screen_putc(c);
}

/**
 * log=screen's status line, drawn at the bottom of the screen straight into the framebuffer once an HPET second has
 * passed, from whichever interrupt comes: the HPET's time against the tick's, where the CPU was with its four callers,
 * and the interrupts of the busiest vectors in that second. It shows how a start-up that stops spends its time, even
 * when the timer's interrupt is starved and the console no longer draws.
 */
static void status_line(const interrupt_frame *frame)
{
    static uint64_t last_us, last_counts[256];

    if(!hpet_available()) return;

    uint64_t now = hpet_microseconds();

    if(now - last_us < 1000000) return;

    last_us = now;

    char   text[320];
    size_t used =
        (size_t)base_snprintf(text, sizeof(text), "hpet %llus ticks %llu rip %llx", (unsigned long long)(now / 1000000),
                              (unsigned long long)timer_ticks(), (unsigned long long)frame->rip);

    // Its callers, by the frame pointers, while they stay on the same kernel stack.
    const uint64_t *rbp = (const uint64_t *)frame->rbp;

    for(int n = 0; n < 4 && (frame->cs & 3) == 0; n++)
    {
        uint64_t at = (uint64_t)rbp;

        if(at < 0xFFFF800000000000ULL || (at & 7) || at < frame->rsp || at - frame->rsp > 0x10000) break;

        used += (size_t)base_snprintf(text + used, sizeof(text) - used, " < %llx", (unsigned long long)rbp[1]);
        rbp = (const uint64_t *)rbp[0];
    }

    used += (size_t)base_snprintf(text + used, sizeof(text) - used, " |");

    // The four busiest vectors of the last second.
    uint64_t delta[256];

    for(int v = 0; v < 256; v++)
    {
        delta[v]       = interrupt_counts[v] - last_counts[v];
        last_counts[v] = interrupt_counts[v];
    }

    for(int n = 0; n < 4; n++)
    {
        int best = -1;

        for(int v = 0; v < 256; v++)
            if(delta[v] && (best < 0 || delta[v] > delta[best])) best = v;

        if(best < 0) break;

        used += (size_t)base_snprintf(text + used, sizeof(text) - used, " %02x:%llu", best,
                                      (unsigned long long)delta[best]);
        delta[best] = 0;
    }

    uint32_t row = framebuffer_height() / FONT_HEIGHT - 1;

    for(uint32_t i = 0; i < framebuffer_width() / FONT_WIDTH; i++)
        framebuffer_draw_char(i * FONT_WIDTH, row * FONT_HEIGHT, i < used ? (unsigned char)text[i] : ' ', 0xFFFF55,
                              0x000080);
}

void klog_screen_console(void)
{
    uint64_t flags = cpu_save_flags_and_disable();

    screen.console = screen.on;
    screen.used    = 0;
    cpu_restore_flags(flags);
}

static bool draw_at_once;

void klog_draw_at_once(void) { draw_at_once = true; }

void kvlog(const char *tag, const char *format, va_list args)
{
    // A whole line at a time, so lines logged from interrupt handlers do not interleave.
    uint64_t flags = cpu_save_flags_and_disable();

    base_format(sink, NULL, "[%s] ", tag);
    base_vformat(sink, NULL, format, args);
    sink(NULL, '\n');

    if(draw_at_once && screen.console) screen_flush();

    cpu_restore_flags(flags);
}

void klog(const char *tag, const char *format, ...)
{
    va_list args;

    va_start(args, format);
    kvlog(tag, format, args);
    va_end(args);
}

void klog_raw(const char *format, ...)
{
    va_list args;

    va_start(args, format);
    base_vformat(sink, NULL, format, args);
    va_end(args);
}

uint64_t klog_written(void) { return written; }

size_t klog_read(uint64_t *offset, char *buffer, size_t size)
{
    uint64_t flags  = cpu_save_flags_and_disable();
    uint64_t oldest = written > KLOG_RING_SIZE ? written - KLOG_RING_SIZE : 0;
    size_t   copied = 0;

    if(*offset < oldest) *offset = oldest;

    while(copied < size && *offset < written) buffer[copied++] = ring[(*offset)++ % KLOG_RING_SIZE];

    cpu_restore_flags(flags);

    return copied;
}