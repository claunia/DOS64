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
 * @file log.h
 * @brief Kernel log.
 *
 * Every line has the form [tag] message, where the tag names the subsystem, such as kernel, mm or acpi. Runtime tests
 * wait for these lines on COM1.
 */

#ifndef DOS64_KERNEL_CORE_LOG_H
#define DOS64_KERNEL_CORE_LOG_H

#include <stdarg.h>
#include <stddef.h>

/** Logs one line, "[tag] message". */
void klog(const char *tag, const char *format, ...) __attribute__((format(printf, 2, 3)));

/** Same as klog(), with a va_list. */
void kvlog(const char *tag, const char *format, va_list args);

/** Writes text to the log sinks as is, without a tag or a line break. For multi-line dumps such as a panic. */
void klog_raw(const char *format, ...) __attribute__((format(printf, 1, 2)));

#endif  // DOS64_KERNEL_CORE_LOG_H