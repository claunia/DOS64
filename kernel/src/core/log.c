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
#include "core/log.h"
#include "dev/serial.h"

static char     ring[KLOG_RING_SIZE];
static uint64_t written;

static void sink(void *context, char c)
{
    (void)context;
    ring[written++ % KLOG_RING_SIZE] = c;
    serial_putc(c);
}

void kvlog(const char *tag, const char *format, va_list args)
{
    // A whole line at a time, so lines logged from interrupt handlers do not interleave.
    uint64_t flags = cpu_save_flags_and_disable();

    base_format(sink, NULL, "[%s] ", tag);
    base_vformat(sink, NULL, format, args);
    sink(NULL, '\n');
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