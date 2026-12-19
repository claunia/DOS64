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
 * @file page_bench.c
 * @brief SYSINFO's benchmark pages: the processor's, with its memory, and the disks'.
 */

#include <stdio.h>
#include <string.h>

#include <dos64/dos64.h>

#include "bench.h"
#include "sysinfo.h"

#define TEST_MILLISECONDS 400
#define MEMORY_MAX        (64u << 20)

static uint64_t clock_now(void) { return (uint64_t)dos64_microseconds(); }

void page_cpu_bench(doc *d)
{
    dos64_memory_info m = {.size = sizeof(m)};
    bench_results     r;
    char              size[32];

    // As much as 64 MB for the memory tests, but no more than a quarter of what is free.
    size_t memory = MEMORY_MAX;

    if(dos64_get_memory_info(&m) >= 0 && m.free / 4 < memory) memory = (size_t)(m.free / 4);

    doc_heading(d, "Processor benchmark");
    doc_text(d, "One processor, %u ms a test, with %s of memory. Larger is faster, but for latencies.",
             TEST_MILLISECONDS, sysinfo_size(memory, size, sizeof(size)));

    if(!bench_run(clock_now, TEST_MILLISECONDS, memory, &r))
    {
        doc_text(d, "There is not enough memory to run it.");
        return;
    }

    doc_heading(d, "Integer");
    doc_pair(d, "Prime sieves", "%.0f a second", r.sieves);
    doc_pair(d, "CRC-32", "%.1f MB a second", r.crc_mb);

    doc_heading(d, "Floating point");
    doc_pair(d, "Matrix multiply", "%.0f MFLOPS, double precision", r.mflops);

    doc_heading(d, "Memory bandwidth");

    double best = r.read_mb > r.write_mb ? r.read_mb : r.write_mb;

    if(r.copy_mb > best) best = r.copy_mb;

    doc_bar(d, "Read", (uint64_t)r.read_mb, (uint64_t)best, "%.0f MB/s", r.read_mb);
    doc_bar(d, "Write", (uint64_t)r.write_mb, (uint64_t)best, "%.0f MB/s", r.write_mb);
    doc_bar(d, "Copy", (uint64_t)r.copy_mb, (uint64_t)best, "%.0f MB/s", r.copy_mb);

    // Each cache's latency, then the memory's, as the chain outgrows them.
    double slowest = 0;

    for(unsigned i = 0; i < BENCH_LATENCIES; i++)
        if(r.latency_ns[i] > slowest) slowest = r.latency_ns[i];

    doc_heading(d, "Latency of a load");

    for(unsigned i = 0; i < BENCH_LATENCIES; i++)
    {
        if(!r.latency_ns[i]) continue;

        doc_bar(d, sysinfo_size(r.latency_size[i], size, sizeof(size)), (uint64_t)(r.latency_ns[i] * 10),
                (uint64_t)(slowest * 10), "%.1f ns", r.latency_ns[i]);
    }

    const cpu_info *c = sysinfo_cpu();

    if(c->cache_count)
    {
        char list[160] = "";

        for(unsigned i = 0; i < c->cache_count; i++)
            if(c->caches[i].type != 'I')
                snprintf(list + strlen(list), sizeof(list) - strlen(list), "%sL%u %s", list[0] ? ", " : "",
                         c->caches[i].level, sysinfo_size((uint64_t)c->caches[i].size_kb * 1024, size, sizeof(size)));

        doc_text(d, "The processor's caches: %s. A load's time rises as the chain outgrows each.", list);
    }
}