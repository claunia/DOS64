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
 * @file sharing.h
 * @brief File sharing modes: whether a file may be opened again as it is open already, as SHARE gave DOS 3 (D264).
 */

#ifndef DOS64_KERNEL_PROC_SHARING_H
#define DOS64_KERNEL_PROC_SHARING_H

#include <stdbool.h>
#include <stdint.h>

typedef enum
{
    SHARE_ALLOWED,   ///< The second open goes ahead.
    SHARE_REFUSED,   ///< It fails with DOS64_E_SHARING_VIOLATION.
    SHARE_CRITICAL,  ///< It fails as a critical error: compatibility mode met another mode.
} share_answer;

/**
 * Whether a file open with the DOS64_OPEN_* mode @p first may be opened again with @p second, as table 01403 of Ralf
 * Brown's Interrupt List gives DOS 3 to 6.22's behaviour; @p read_only, the file's attribute, lets some opens to read
 * go ahead. Only the access and sharing bits count.
 */
share_answer share_check(uint32_t first, uint32_t second, bool read_only);

/** Whether @p mode's sharing bits are a sharing mode. */
bool share_valid(uint32_t mode);

#endif  // DOS64_KERNEL_PROC_SHARING_H