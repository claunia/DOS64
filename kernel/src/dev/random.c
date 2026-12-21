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
 * @file random.c
 * @brief Random bytes: from the processor's RDRAND when it has one, mixed into a splitmix64 state with the time
 * stamp counter and the HPET; on processors without RDRAND, from that state alone.
 *
 * Without RDRAND the bytes are unpredictable enough for games and seeds, not for keys. The state changes with
 * interrupts off, as drivers may ask for bytes from an interrupt.
 */

#include "dev/random.h"
#include "arch/cpu.h"
#include "dev/hpet.h"

#include <base/string.h>

static uint64_t state;
static int      rdrand_present = -1;  ///< -1 until CPUID has been asked.

static bool rdrand(uint64_t *value)
{
    // Intel suggests ten tries: RDRAND fails while its source refills.
    for(int i = 0; i < 10; i++)
    {
        unsigned char ok;

        __asm__ volatile("rdrand %0; setc %1" : "=r"(*value), "=qm"(ok));

        if(ok) return true;
    }

    return false;
}

static uint64_t next(void)
{
    if(rdrand_present < 0)
    {
        uint32_t a, b, c, d;

        cpuid(1, 0, &a, &b, &c, &d);
        rdrand_present = (c >> 30) & 1;
    }

    uint64_t hardware = 0;

    if(rdrand_present) rdrand(&hardware);

    uint64_t mix   = 0x9E3779B97F4A7C15ULL ^ rdtsc() ^ (hpet_available() ? hpet_microseconds() : 0) ^ hardware;
    uint64_t flags = cpu_save_flags_and_disable();

    // An interrupt between reading the state and storing it back would give its caller and this one the same bytes.
    uint64_t z = state += mix;

    cpu_restore_flags(flags);

    z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ULL;
    z = (z ^ (z >> 27)) * 0x94D049BB133111EBULL;
    return z ^ (z >> 31);
}

void random_bytes(void *buffer, size_t length)
{
    uint8_t *out = buffer;

    while(length)
    {
        uint64_t value = next();
        size_t   n     = length < sizeof(value) ? length : sizeof(value);

        base_memcpy(out, &value, n);
        out += n;
        length -= n;
    }
}

void random_stir(const void *buffer, size_t length)
{
    const uint8_t *in    = buffer;
    uint64_t       flags = cpu_save_flags_and_disable();

    for(size_t i = 0; i < length; i++) state = (state ^ in[i]) * 0x100000001B3ULL;

    cpu_restore_flags(flags);
}