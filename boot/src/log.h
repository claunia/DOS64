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
 * @brief Loader logging to COM1 and the UEFI console.
 *
 * Every message goes to COM1 at 115200 8N1, prefixed with the [boot] tag that runtime tests wait for. Errors and the
 * banner also go to the UEFI console, so a user without a serial port sees them. OVMF mirrors its console to COM1, so
 * those lines appear twice in a serial log. After ExitBootServices only COM1 is used.
 */

#ifndef DOS64_BOOT_LOG_H
#define DOS64_BOOT_LOG_H

#include <efi.h>

/** Sets up COM1 and remembers the UEFI console. Call first. */
void log_init(EFI_SYSTEM_TABLE *system_table);

/** Stops using the UEFI console. Call right after ExitBootServices succeeds. */
void log_boot_services_exited(void);

/** Shows the progress messages on the UEFI console as well, for LOADER.INI's log=screen. */
void log_set_verbose(bool on);

/** Logs a progress message to COM1, and to the UEFI console when verbose. */
void log_info(const char *format, ...) __attribute__((format(printf, 1, 2)));

/** Logs an error to COM1 and the UEFI console. */
void log_error(const char *format, ...) __attribute__((format(printf, 1, 2)));

/** Shows a message on the UEFI console and logs it to COM1. */
void log_console(const char *format, ...) __attribute__((format(printf, 1, 2)));

#endif  // DOS64_BOOT_LOG_H