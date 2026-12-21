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
#include <stdlib.h>
#include <string.h>

#include <dos64.h>
#include <ioctl.h>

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

// ----- Disks

#define READ_SECONDS_US   1500000  ///< Sequential reads, in microseconds.
#define RANDOM_SECONDS_US 1000000
#define PIECE_BYTES       (1024 * 1024)
#define RANDOM_SECTORS    16  ///< Transfers this long go around the disk cache.
#define CACHED_SECTORS    8   ///< And these through it.
#define CACHED_US         500000
#define WRITE_BYTES       (16 * 1024 * 1024)

static bool read_sectors(int disk, uint64_t sector, uint32_t count, void *buffer)
{
    dos64_sector_request request = {.sector = sector, .count = count, .buffer = buffer};

    return dos64_ioctl(disk, DOS64_IOCTL_READ_SECTORS, (uint64_t)&request) >= 0;
}

/** Megabytes a second of @p bytes in @p microseconds. */
static double rate_of(uint64_t bytes, uint64_t microseconds)
{ return microseconds ? (double)bytes / (double)microseconds : 0; }

static void disk_reads(doc *d, int disk, const dos64_disk_info *info, uint8_t *buffer)
{
    uint32_t per    = PIECE_BYTES / info->sector_size;
    uint64_t sector = 0, bytes = 0, start = clock_now(), elapsed = 0;

    // Sequential: from the start of the disk, in pieces that go around the cache.
    while(elapsed < READ_SECONDS_US && sector + per <= info->sectors)
    {
        if(!read_sectors(disk, sector, per, buffer))
        {
            doc_pair(d, "Sequential read", "The disk cannot be read");
            return;
        }

        sector += per;
        bytes += PIECE_BYTES;
        elapsed = clock_now() - start;
    }

    doc_pair(d, "Sequential read", "%.1f MB/s, %llu MB read", rate_of(bytes, elapsed),
             (unsigned long long)(bytes >> 20));

    // Random: pieces of 16 sectors, the shortest that go around the cache, all over the disk.
    uint32_t count = RANDOM_SECTORS;
    uint64_t reads = 0, seed = 0x2545F4914F6CDD1Dull;

    start   = clock_now();
    elapsed = 0;

    while(elapsed < RANDOM_SECONDS_US && info->sectors > count)
    {
        seed ^= seed << 13;
        seed ^= seed >> 7;
        seed ^= seed << 17;

        if(!read_sectors(disk, seed % (info->sectors - count), count, buffer)) break;

        reads++;
        elapsed = clock_now() - start;
    }

    if(reads)
    {
        char name[32], size[32];

        snprintf(name, sizeof(name), "Random %s reads", sysinfo_size((uint64_t)count * info->sector_size, size, 32));
        doc_pair(d, name, "%.0f a second", (double)reads * 1000000.0 / (double)elapsed);
        doc_pair(d, "Access time", "%.2f ms", (double)elapsed / (double)reads / 1000.0);
    }

    // Cached: a region half the cache's size, read once to bring it in, then again from the cache, in pieces short
    // enough to go through it.
    dos64_buffer_info cache = {.size = sizeof(cache)};

    if(dos64_get_buffer_info(&cache) < 0 || !cache.buffers || info->sector_size > cache.buffer_bytes) return;

    uint64_t region = (uint64_t)cache.buffers / 2 * info->sector_size;

    if(region > 4 * PIECE_BYTES) region = 4 * PIECE_BYTES;

    uint64_t sectors = region / info->sector_size;

    if(sectors < CACHED_SECTORS || sectors > info->sectors) return;

    for(uint64_t at = 0; at + CACHED_SECTORS <= sectors; at += CACHED_SECTORS)
        if(!read_sectors(disk, at, CACHED_SECTORS, buffer)) return;

    bytes   = 0;
    start   = clock_now();
    elapsed = 0;

    while(elapsed < CACHED_US)
    {
        for(uint64_t at = 0; at + CACHED_SECTORS <= sectors; at += CACHED_SECTORS)
            if(!read_sectors(disk, at, CACHED_SECTORS, buffer)) return;

        bytes += sectors / CACHED_SECTORS * CACHED_SECTORS * info->sector_size;
        elapsed = clock_now() - start;
    }

    char size[32];

    doc_pair(d, "Cached read", "%.1f MB/s, %s from DOS64's cache again and again", rate_of(bytes, elapsed),
             sysinfo_size(region, size, sizeof(size)));
}

/** Writes 16 MB into a temporary file on drive @p letter, through its filesystem, and deletes it. */
static void file_write(doc *d, char letter, uint8_t *buffer)
{
    char    path[32], name[48];
    int64_t handle;

    snprintf(path, sizeof(path), "%c:\\SYSINFO.TMP", letter);
    snprintf(name, sizeof(name), "%c: file write", letter);

    if((handle = dos64_open(path, DOS64_OPEN_WRITE | DOS64_OPEN_CREATE | DOS64_OPEN_TRUNCATE, 0)) < 0)
    {
        doc_pair(d, name, "A file cannot be made there");
        return;
    }

    for(size_t i = 0; i < PIECE_BYTES; i++) buffer[i] = (uint8_t)(i * 7);

    uint64_t start = clock_now(), written = 0;
    bool     ok = true;

    while(ok && written < WRITE_BYTES)
    {
        ok = dos64_write(handle, buffer, PIECE_BYTES) == PIECE_BYTES;
        written += PIECE_BYTES;
    }

    // Until it is on the disk, not in the cache.
    ok = ok && dos64_flush(handle) >= 0 && dos64_commit_buffers(0) >= 0;

    uint64_t elapsed = clock_now() - start;

    dos64_close(handle);
    dos64_delete(path);

    if(ok)
        doc_pair(d, name, "%.1f MB/s, 16 MB written and deleted", rate_of(written, elapsed));
    else
        doc_pair(d, name, "The file could not be written: the drive may be full");
}

void page_disk_bench(doc *d)
{
    uint8_t *buffer = malloc(PIECE_BYTES);
    char     size[32];

    doc_heading(d, "Disk benchmark");
    doc_text(d, "Each disk is read as it is, never written; each fixed drive with room gets a temporary file of "
                "16 MB, which is deleted.");

    if(!buffer)
    {
        doc_text(d, "There is not enough memory to run it.");
        return;
    }

    for(unsigned n = 0; n < 32; n++)
    {
        dos64_disk_info info;

        if(dos64_ioctl(DOS64_DISK_FIRST + n, DOS64_IOCTL_DISK_INFO, (uint64_t)&info) < 0) break;

        char heading[64];

        snprintf(heading, sizeof(heading), "%s, %s", info.name,
                 sysinfo_size(info.sectors * info.sector_size, size, sizeof(size)));
        doc_heading(d, heading);

        if(!info.media_present || !info.sectors)
            doc_pair(d, "Read", "No media");
        else
            disk_reads(d, DOS64_DISK_FIRST + n, &info, buffer);
    }

    doc_heading(d, "Writing through the file system");

    bool any = false;

    for(int drive = 1; drive <= 26; drive++)
    {
        dos64_drive_info info;

        if(dos64_get_drive_info(drive, &info) < 0 || info.kind != DOS64_DRIVE_FIXED || info.flags) continue;

        if(info.free_clusters * info.cluster_size < 4ULL * WRITE_BYTES) continue;

        file_write(d, (char)('A' + drive - 1), buffer);
        any = true;
    }

    if(!any) doc_text(d, "No fixed drive has room for the test.");

    free(buffer);
}