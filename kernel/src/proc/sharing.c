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
 * @file sharing.c
 * @brief File sharing modes: whether a file may be opened again as it is open already (D264).
 *
 * DOS 3's SHARE made opens check those that came before them, by their access, read, write or both, and their sharing
 * mode: compatibility, deny all, deny write, deny read or deny none. Ralf Brown's Interrupt List gives the outcome of
 * each pair (table 01403): an open may go ahead, fail as a sharing violation, or fail as a critical error, which is
 * what compatibility mode meeting another mode gives; two cases depend on the file being read-only.
 */

#include <dos64/syscalls.h>

#include "proc/sharing.h"

/// Table 01403's cells: Y goes ahead, N is refused, C is a critical error; 1 goes ahead for a read-only file, else is
/// refused, and 2 goes ahead for a read-only file, else is a critical error.
enum
{
    Y,
    N,
    C,
    ONE,
    TWO
};

/** The table: the first open's mode and access down, the second's across, each sharing mode's read, write, both. */
// clang-format off
static const unsigned char table[15][15] = {
  // Compatibility  Deny all    Deny write    Deny read     Deny none       First:
    {Y, Y, Y, N, N, N, ONE, N, N, N, N, N, ONE, N, N}, // Compatibility, read
    {Y, Y, Y, N, N, N, N, N, N, N, N, N, N, N, N}, // write
    {Y, Y, Y, N, N, N, N, N, N, N, N, N, N, N, N}, // both
    {C, C, C, N, N, N, N, N, N, N, N, N, N, N, N}, // Deny all, read
    {C, C, C, N, N, N, N, N, N, N, N, N, N, N, N}, // write
    {C, C, C, N, N, N, N, N, N, N, N, N, N, N, N}, // both
    {TWO, C, C, N, N, N, Y, N, N, N, N, N, Y, N, N}, // Deny write, read
    {C, C, C, N, N, N, N, N, N, Y, N, N, Y, N, N}, // write
    {C, C, C, N, N, N, N, N, N, N, N, N, Y, N, N}, // both
    {C, C, C, N, N, N, N, Y, N, N, N, N, N, Y, N}, // Deny read, read
    {C, C, C, N, N, N, N, N, N, N, Y, N, N, Y, N}, // write
    {C, C, C, N, N, N, N, N, N, N, N, N, N, Y, N}, // both
    {TWO, C, C, N, N, N, Y, Y, Y, N, N, N, Y, Y, Y}, // Deny none, read
    {C, C, C, N, N, N, N, N, N, Y, Y, Y, Y, Y, Y}, // write
    {C, C, C, N, N, N, N, N, N, N, N, N, Y, Y, Y}, // both
};
// clang-format on

bool share_valid(uint32_t mode) { return (mode & DOS64_OPEN_SHARE) <= DOS64_OPEN_SHARE_DENY_NONE; }

/** A mode's row or column: its sharing mode's three, then its access among them. */
static unsigned index_of(uint32_t mode) { return ((mode & DOS64_OPEN_SHARE) >> 4) * 3 + (mode & DOS64_OPEN_ACCESS); }

share_answer share_check(uint32_t first, uint32_t second, bool read_only)
{
    if(!share_valid(first) || !share_valid(second) || (first & DOS64_OPEN_ACCESS) == DOS64_OPEN_ACCESS ||
       (second & DOS64_OPEN_ACCESS) == DOS64_OPEN_ACCESS)
        return SHARE_REFUSED;

    switch(table[index_of(first)][index_of(second)])
    {
        case Y:
            return SHARE_ALLOWED;
        case C:
            return SHARE_CRITICAL;
        case ONE:
            return read_only ? SHARE_ALLOWED : SHARE_REFUSED;
        case TWO:
            return read_only ? SHARE_ALLOWED : SHARE_CRITICAL;
        default:
            return SHARE_REFUSED;
    }
}