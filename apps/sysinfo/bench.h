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
 * @file bench.h
 * @brief SYSINFO's processor benchmark: integer, floating point, memory bandwidth, and cache and memory latency, on
 * one processor.
 */

#ifndef DOS64_SYSINFO_BENCH_H
#define DOS64_SYSINFO_BENCH_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C"
{
#endif

    /** Microseconds from any start, for timing. */
    typedef uint64_t (*bench_clock)(void);

#define BENCH_LATENCIES 15  ///< Sizes the latency is measured at, 4 KB to 64 MB.

    typedef struct
    {
        double sieves;                      ///< Sieves of the primes below 8192 a second.
        double crc_mb;                      ///< MB a second of CRC-32 computed a byte at a time.
        double mflops;                      ///< Millions of double-precision operations a second, multiplying matrices.
        double read_mb, write_mb, copy_mb;  ///< Memory bandwidth, MB a second.
        size_t latency_size[BENCH_LATENCIES];
        double latency_ns[BENCH_LATENCIES];  ///< A dependent load's time at each size, 0 where it was not measured.
    } bench_results;

    /** The primes below 8192, by a sieve: 1028. */
    unsigned bench_sieve(void);

    /** CRC-32 of @p length bytes, a byte at a time. */
    uint32_t bench_crc32(const uint8_t *data, size_t length);

    /** C = A x B for square matrices of @p n doubles. */
    void bench_matrix(const double *a, const double *b, double *c, unsigned n);

    /**
     * Runs every test for about @p milliseconds each; @p memory is the largest buffer the memory tests may take.
     * False when memory is short.
     */
    bool bench_run(bench_clock now, unsigned milliseconds, size_t memory, bench_results *out);

#ifdef __cplusplus
}
#endif

#endif  // DOS64_SYSINFO_BENCH_H