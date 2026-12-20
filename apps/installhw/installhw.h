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
 * @file installhw.h
 * @brief INSTALLHW.EXE: CONFIG.SYS's DEVICE lines.
 */

#ifndef DOS64_INSTALLHW_H
#define DOS64_INSTALLHW_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include <hwmatch/hwmatch.h>

#ifdef __cplusplus
extern "C"
{
#endif

    /// CONFIG.SYS.

    /** A DEVICE= or DEVICEHIGH= line of CONFIG.SYS. */
    typedef struct
    {
        unsigned line;        ///< From 0.
        char     driver[13];  ///< Its file's name, in capitals, as "HDA.SYS".
        bool     manual;      ///< It names its hardware itself (/IO:, an ISA card's port), which nothing detects.
    } config_device;

    /** CONFIG.SYS's DEVICE= and DEVICEHIGH= lines, DEVICE?= and the others included, at most @p max: their number. */
    unsigned config_devices(const char *text, size_t length, config_device *out, unsigned max);

    /** Writes @p text without its line @p line into @p out, its length into @p written: false when it does not fit. */
    bool config_remove_line(const char *text, size_t length, unsigned line, char *out, size_t size, size_t *written);

    /**
     * Writes @p text with the line @p line added into @p out, its length into @p written: at the end, in a [COMMON]
     * block of its own when the file has the blocks of a boot menu and its last block is not [COMMON] already. False
     * when it does not fit.
     */
    bool config_add_line(const char *text, size_t length, const char *line, char *out, size_t size, size_t *written);

#ifdef __cplusplus
}
#endif

#endif  // DOS64_INSTALLHW_H