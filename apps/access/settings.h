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
 * @file settings.h
 * @brief ACCESS's settings: ACCESS.INI, which /A and /X install, and AccessDOS's choices for each of them.
 */

#ifndef ACCESS_SETTINGS_H
#define ACCESS_SETTINGS_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include <dos64/syscalls.h>

#ifdef __cplusplus
extern "C"
{
#endif

    /**
     * Reads ACCESS.INI's text over @p s, which holds the defaults: what the file names, in range, takes their place;
     * what it does not, or wrongly, leaves them.
     */
    void access_ini_read(const char *text, size_t length, dos64_access_settings *s);

    /**
     * Writes @p s as ACCESS.INI; its length, or 0 when @p size is too small. SlowKeys and BounceKeys are saved off, as
     * AccessDOS saved them, so that the next start does not find them on for someone else.
     */
    size_t access_ini_write(const dos64_access_settings *s, char *out, size_t size);

#ifdef __cplusplus
}
#endif

#endif  // ACCESS_SETTINGS_H