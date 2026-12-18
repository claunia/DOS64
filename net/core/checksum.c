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
 * @file checksum.c
 * @brief The Internet checksum (RFC 1071).
 */

#include <net/wire.h>

uint32_t net_checksum_add(uint32_t sum, const void *data, size_t length)
{
    const uint8_t *p = data;

    for(; length > 1; p += 2, length -= 2) sum += (uint32_t)(p[0] << 8 | p[1]);

    if(length) sum += (uint32_t)p[0] << 8;

    // Fold now and then, so that long data cannot overflow the sum.
    while(sum >> 16) sum = (sum & 0xFFFF) + (sum >> 16);

    return sum;
}

uint16_t net_checksum_finish(uint32_t sum)
{
    while(sum >> 16) sum = (sum & 0xFFFF) + (sum >> 16);

    return (uint16_t)~sum;
}