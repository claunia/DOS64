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
 * @file bench.c
 * @brief SYSINFO's processor benchmark.
 *
 * Each test repeats its work until its time is up and counts how often it did it. The memory tests use a buffer far
 * larger than the caches; the latency test follows a chain of pointers, each in a cache line of its own and shuffled
 * so that prefetching cannot guess the next, through buffers from 4 KB to 64 MB, which shows each cache's latency and
 * then the memory's. Results that the compiler could drop are kept in a volatile sink.
 */

#include "bench.h"

#include <stdlib.h>
#include <string.h>

#define SIEVE_LIMIT 8192
#define MATRIX      128
#define LINE        64

static volatile uint64_t sink;

unsigned bench_sieve(void)
{
    static uint8_t composite[SIEVE_LIMIT];
    unsigned       count = 0;

    memset(composite, 0, sizeof(composite));

    for(unsigned i = 2; i < SIEVE_LIMIT; i++)
    {
        if(composite[i]) continue;

        count++;

        for(unsigned j = i * 2; j < SIEVE_LIMIT; j += i) composite[j] = 1;
    }

    return count;
}

uint32_t bench_crc32(const uint8_t *data, size_t length)
{
    uint32_t crc = 0xFFFFFFFF;

    for(size_t i = 0; i < length; i++)
    {
        crc ^= data[i];

        for(int bit = 0; bit < 8; bit++) crc = crc >> 1 ^ (0xEDB88320 & -(crc & 1));
    }

    return ~crc;
}

void bench_matrix(const double *a, const double *b, double *c, unsigned n)
{
    for(unsigned i = 0; i < n; i++)
    {
        for(unsigned j = 0; j < n; j++) c[i * n + j] = 0;

        for(unsigned k = 0; k < n; k++)
        {
            double x = a[i * n + k];

            for(unsigned j = 0; j < n; j++) c[i * n + j] += x * b[k * n + j];
        }
    }
}

/** Runs @p work until @p milliseconds pass; returns how often it ran a second. */
static double rate(bench_clock now, unsigned milliseconds, void (*work)(void *), void *context)
{
    uint64_t start = now(), elapsed;
    uint64_t runs  = 0;

    do
    {
        work(context);
        runs++;
        elapsed = now() - start;
    } while(elapsed < (uint64_t)milliseconds * 1000);

    return (double)runs * 1000000.0 / (double)elapsed;
}

static void sieve_work(void *context)
{
    (void)context;
    sink += bench_sieve();
}

typedef struct
{
    uint8_t *buffer;
    size_t   length;
    double  *a, *b, *c;
} work;

static void crc_work(void *context)
{
    work *w = context;

    sink += bench_crc32(w->buffer, 64 * 1024);
}

static void matrix_work(void *context)
{
    work *w = context;

    bench_matrix(w->a, w->b, w->c, MATRIX);
    sink += (uint64_t)w->c[MATRIX + 1];
}

static void read_work(void *context)
{
    work           *w   = context;
    const uint64_t *p   = (const uint64_t *)w->buffer;
    uint64_t        sum = 0;

    for(size_t i = 0; i < w->length / 8; i += 4) sum += p[i] + p[i + 1] + p[i + 2] + p[i + 3];

    sink += sum;
}

static void write_work(void *context)
{
    work *w = context;

    memset(w->buffer, (int)sink, w->length);
    sink += w->buffer[w->length - 1];
}

static void copy_work(void *context)
{
    work *w = context;

    memcpy(w->buffer + w->length / 2, w->buffer, w->length / 2);
    sink += w->buffer[w->length - 1];
}

/** A dependent load's nanoseconds in a chain of pointers through @p size bytes. */
static double latency(bench_clock now, uint8_t *buffer, size_t size, unsigned milliseconds)
{
    size_t lines = size / LINE;

    if(lines < 2) return 0;

    // The lines in a shuffled order, each pointing to the next.
    size_t *order = malloc(lines * sizeof(size_t));

    if(!order) return 0;

    for(size_t i = 0; i < lines; i++) order[i] = i;

    uint64_t seed = 0x9E3779B97F4A7C15ull;

    for(size_t i = lines - 1; i > 0; i--)
    {
        seed ^= seed << 13;
        seed ^= seed >> 7;
        seed ^= seed << 17;

        size_t j = (size_t)(seed % (i + 1)), t = order[i];

        order[i] = order[j];
        order[j] = t;
    }

    for(size_t i = 0; i < lines; i++) *(void **)(buffer + order[i] * LINE) = buffer + order[(i + 1) % lines] * LINE;

    free(order);

    void   **p     = (void **)buffer;
    uint64_t loads = 0, start = now(), elapsed;

    do
    {
        for(int i = 0; i < 1024; i++)
        {
            p = (void **)*p;
            p = (void **)*p;
            p = (void **)*p;
            p = (void **)*p;
        }

        loads += 4096;
        elapsed = now() - start;
    } while(elapsed < (uint64_t)milliseconds * 1000);

    sink += (uint64_t)(uintptr_t)p;
    return (double)elapsed * 1000.0 / (double)loads;
}

bool bench_run(bench_clock now, unsigned milliseconds, size_t memory, bench_results *out)
{
    work w = {0};

    memset(out, 0, sizeof(*out));
    w.length = memory & ~(size_t)4095;
    w.buffer = malloc(w.length);
    w.a      = malloc(MATRIX * MATRIX * sizeof(double));
    w.b      = malloc(MATRIX * MATRIX * sizeof(double));
    w.c      = malloc(MATRIX * MATRIX * sizeof(double));

    bool ok = w.buffer && w.a && w.b && w.c && w.length >= 1024 * 1024;

    if(ok)
    {
        for(size_t i = 0; i < w.length; i++) w.buffer[i] = (uint8_t)(i * 31);

        for(unsigned i = 0; i < MATRIX * MATRIX; i++)
        {
            w.a[i] = (double)(i % 17) / 7.0;
            w.b[i] = (double)(i % 13) / 3.0;
        }

        out->sieves = rate(now, milliseconds, sieve_work, NULL);
        out->crc_mb = rate(now, milliseconds, crc_work, &w) * 64 * 1024 / 1000000.0;
        out->mflops = rate(now, milliseconds, matrix_work, &w) * 2.0 * MATRIX * MATRIX * MATRIX / 1000000.0;

        double runs   = rate(now, milliseconds, read_work, &w);
        out->read_mb  = runs * (double)w.length / 1000000.0;
        runs          = rate(now, milliseconds, write_work, &w);
        out->write_mb = runs * (double)w.length / 1000000.0;
        runs          = rate(now, milliseconds, copy_work, &w);
        out->copy_mb  = runs * (double)(w.length / 2) / 1000000.0;

        // Latencies, from 4 KB doubling, as far as the buffer goes.
        for(unsigned i = 0; i < BENCH_LATENCIES; i++)
        {
            size_t size = (size_t)4096 << i;

            out->latency_size[i] = size;

            if(size <= w.length) out->latency_ns[i] = latency(now, w.buffer, size, milliseconds / 4 + 1);
        }
    }

    free(w.buffer);
    free(w.a);
    free(w.b);
    free(w.c);
    return ok;
}