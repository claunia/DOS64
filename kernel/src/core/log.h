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
 * wait for these lines on COM1. The log also goes to a ring buffer in memory.
 */

#ifndef DOS64_KERNEL_CORE_LOG_H
#define DOS64_KERNEL_CORE_LOG_H

#include <stdarg.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/// Bytes of log text kept in memory.
#define KLOG_RING_SIZE (64 * 1024)

/** Logs one line, "[tag] message". */
void klog(const char *tag, const char *format, ...) __attribute__((format(printf, 2, 3)));

/** Same as klog(), with a va_list. */
void kvlog(const char *tag, const char *format, va_list args);

/** Writes text to the log sinks as is, without a tag or a line break. For multi-line dumps such as a panic. */
void klog_raw(const char *format, ...) __attribute__((format(printf, 1, 2)));

/**
 * Shows the log on the screen as it is written, or stops: for LOADER.INI's log=screen, from when the framebuffer is up,
 * over what the console shows. Nothing happens without a framebuffer.
 */
void klog_screen(bool on);

/** With the log on the screen, goes on with it through the console's text once the console has started. */
void klog_screen_console(void);

/** Writes the log to COM1, or not, as LOADER.INI's log= says (D262); it does unless told. */
void klog_serial(bool on);

/** Whether the log goes to COM1: panics and the debug monitor follow it. */
bool klog_on_serial(void);

/**
 * Draws each log line on the screen at once instead of at the next flush, which only comes with the tick: for code
 * that runs to its end without waiting, such as switching off, where the last lines are the ones that matter.
 */
void klog_draw_at_once(void);

/** Total bytes ever logged. The ring keeps the last KLOG_RING_SIZE of them. */
uint64_t klog_written(void);

/**
 * Copies logged text starting at byte @p offset (counted since boot) into @p buffer. Text that has already left the
 * ring is skipped.
 * @return Bytes copied; @p offset is advanced past them.
 */
size_t klog_read(uint64_t *offset, char *buffer, size_t size);

#endif  // DOS64_KERNEL_CORE_LOG_H