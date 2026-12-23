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
 * @file watch.c
 * @brief The debug registers' values for a debugged program's watchpoints: DR0 to DR3 and DR7, and what DR6 says.
 *
 * DR7 holds, for each breakpoint n, its local enable bit at 2n, its condition at 16 + 4n (00 execution, 01 writes,
 * 11 reads and writes; 10, I/O, is not offered) and its length at 18 + 4n (00 one byte, 01 two, 11 four, 10 eight).
 * The processor compares the address with its low bits cleared to the length, so a data watchpoint must be aligned to
 * it, and an execution breakpoint must be of one byte. LE (bit 8) is set while any is enabled, as Intel advises for
 * exact data breakpoints.
 */

#include "arch/watch.h"

#define USER_END 0x0000800000000000ULL
#define DR7_LE   0x100ULL

bool watch_set_one(watch_set *set, unsigned index, uint64_t address, uint64_t bytes, unsigned kind)
{
    if(index >= WATCH_COUNT) return false;

    uint64_t field = 0xFULL << (16 + 4 * index), enable = 3ULL << (2 * index);

    if(kind == DOS64_WATCH_OFF)
    {
        set->dr7 &= ~(field | enable);
        set->address[index] = 0;

        if(!(set->dr7 & 0xFF)) set->dr7 = 0;

        return true;
    }

    uint64_t condition, length;

    switch(kind)
    {
        case DOS64_WATCH_EXECUTE:
            condition = 0;
            break;
        case DOS64_WATCH_WRITE:
            condition = 1;
            break;
        case DOS64_WATCH_ACCESS:
            condition = 3;
            break;
        default:
            return false;
    }

    switch(bytes)
    {
        case 1:
            length = 0;
            break;
        case 2:
            length = 1;
            break;
        case 4:
            length = 3;
            break;
        case 8:
            length = 2;
            break;
        default:
            return false;
    }

    if((kind == DOS64_WATCH_EXECUTE && bytes != 1) || address & (bytes - 1) || address >= USER_END ||
       USER_END - address < bytes)
        return false;

    set->address[index] = address;
    set->dr7 =
        (set->dr7 & ~(field | enable)) | (condition | length << 2) << (16 + 4 * index) | 1ULL << (2 * index) | DR7_LE;

    return true;
}

unsigned watch_hits(uint64_t dr6, uint64_t dr7)
{
    unsigned hits = 0;

    for(unsigned n = 0; n < WATCH_COUNT; n++)
        if(dr6 & 1ULL << n && dr7 & 3ULL << (2 * n)) hits |= 1U << n;

    return hits;
}

bool watch_is_execute(uint64_t dr7, unsigned index)
{ return index < WATCH_COUNT && dr7 & 3ULL << (2 * index) && !(dr7 >> (16 + 4 * index) & 3); }