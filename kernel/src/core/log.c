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

#include "core/log.h"
#include "dev/serial.h"

static void sink(void *context, char c)
{
    (void)context;
    serial_putc(c);
}

void kvlog(const char *tag, const char *format, va_list args)
{
    base_format(sink, NULL, "[%s] ", tag);
    base_vformat(sink, NULL, format, args);
    sink(NULL, '\n');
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