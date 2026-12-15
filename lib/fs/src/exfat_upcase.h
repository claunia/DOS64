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
 * @file exfat_upcase.h
 * @brief The exFAT up-case table that formatting writes.
 */

#ifndef DOS64_FS_EXFAT_UPCASE_H
#define DOS64_FS_EXFAT_UPCASE_H

#include <stddef.h>
#include <stdint.h>

/** The table in its compressed form, as it goes on disk in little endian. */
extern const uint16_t fs_exfat_upcase[];
extern const size_t   fs_exfat_upcase_units;
extern const uint32_t fs_exfat_upcase_checksum;  ///< Over the bytes of the table on disk.

#endif  // DOS64_FS_EXFAT_UPCASE_H