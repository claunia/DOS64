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
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the GNU
 * General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program. If not, see <https://www.gnu.org/licenses/>.
 */
/**
 * @file settings.h
 * @brief The files CPANEL edits, with the exact key semantics their readers use (D409).
 */

#ifndef CPANEL_SETTINGS_H
#define CPANEL_SETTINGS_H

#include <stdbool.h>

#ifdef __cplusplus
extern "C"
{
#endif

#define CP_SAPPHIRE_INI "C:\\DOS64\\SAPPHIRE.INI"

    /** SAPPHIRE.INI's Scale key, with SAPPHIRE.EXE's exact recognition and atoi() value semantics. */
    int cp_settings_scale_read(const char *path);

    /** Writes one canonical Scale key, removing every key SAPPHIRE.EXE would recognize and preserving all other
     *  bytes. The complete output is built before the original file is replaced. */
    bool cp_settings_scale_write(const char *path, int scale);

#ifdef __cplusplus
}
#endif

#endif