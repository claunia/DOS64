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
 * @file undelete.c
 * @brief Delete protection's files (D198): their headers and records, the patterns of the files protected, and what
 * the Sentry purges.
 *
 * A header: the magic "DOS64 UNDELETE  ", the kind, the version, the capacity, the next record and the next name
 * number, and a CRC-32 in its last four bytes. A record: flags (used, more runs), attributes, the date and time of the
 * delete, the size, the count of runs, the name in \SENTRY, the runs, the path, and a CRC-32 in its last four bytes.
 */

#include <undelete/undelete.h>

#include <base/crc32.h>
#include <base/string.h>

#include <fs/names.h>

static const char magic[] = "DOS64 UNDELETE  ";

enum
{
    FLAG_USED = 1,
    FLAG_MORE = 2,

    AT_SIZE    = 16,
    AT_EXTENTS = 24,
    AT_KEPT    = 32,
    AT_RUNS    = 64,
    AT_PATH    = AT_RUNS + UNDELETE_EXTENTS * 16,
};

static void put16(uint8_t *p, uint16_t v)
{
    p[0] = (uint8_t)v;
    p[1] = (uint8_t)(v >> 8);
}

static void put32(uint8_t *p, uint32_t v)
{
    put16(p, (uint16_t)v);
    put16(p + 2, (uint16_t)(v >> 16));
}

static void put64(uint8_t *p, uint64_t v)
{
    put32(p, (uint32_t)v);
    put32(p + 4, (uint32_t)(v >> 32));
}

static uint16_t get16(const uint8_t *p) { return (uint16_t)(p[0] | p[1] << 8); }

static uint32_t get32(const uint8_t *p)
{ return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24; }

static uint64_t get64(const uint8_t *p) { return get32(p) | (uint64_t)get32(p + 4) << 32; }

void undelete_header_write(uint8_t out[UNDELETE_HEADER], const undelete_header *header)
{
    base_memset(out, 0, UNDELETE_HEADER);
    base_memcpy(out, magic, 16);
    put32(out + 16, header->kind);
    put32(out + 20, 1);  // Version.
    put32(out + 24, header->capacity);
    put32(out + 28, header->next);
    put32(out + 32, header->serial);
    put32(out + UNDELETE_HEADER - 4, base_crc32(0, out, UNDELETE_HEADER - 4));
}

bool undelete_header_read(const uint8_t in[UNDELETE_HEADER], uint32_t kind, undelete_header *header)
{
    if(base_memcmp(in, magic, 16) || get32(in + 16) != kind || get32(in + 20) != 1 ||
       get32(in + UNDELETE_HEADER - 4) != base_crc32(0, in, UNDELETE_HEADER - 4))
        return false;

    header->kind     = kind;
    header->capacity = get32(in + 24);
    header->next     = get32(in + 28);
    header->serial   = get32(in + 32);
    return true;
}

uint64_t undelete_record_offset(uint32_t index) { return UNDELETE_HEADER + (uint64_t)index * UNDELETE_RECORD; }

void undelete_record_write(uint8_t out[UNDELETE_RECORD], const undelete_record *record)
{
    base_memset(out, 0, UNDELETE_RECORD);
    out[0] = (uint8_t)(FLAG_USED | (record->more ? FLAG_MORE : 0));
    out[1] = record->attributes;
    put16(out + 2, record->deleted.year);
    out[4] = record->deleted.month;
    out[5] = record->deleted.day;
    out[6] = record->deleted.hour;
    out[7] = record->deleted.minute;
    out[8] = record->deleted.second;
    out[9] = record->deleted.hundredths;
    put64(out + AT_SIZE, record->size);

    uint32_t runs = record->extent_count < UNDELETE_EXTENTS ? record->extent_count : UNDELETE_EXTENTS;

    put32(out + AT_EXTENTS, runs);
    base_strlcpy((char *)out + AT_KEPT, record->kept, UNDELETE_KEPT);

    for(uint32_t i = 0; i < runs; i++)
    {
        put64(out + AT_RUNS + i * 16, record->extents[i].sector);
        put64(out + AT_RUNS + i * 16 + 8, record->extents[i].count);
    }

    base_strlcpy((char *)out + AT_PATH, record->path, UNDELETE_PATH);
    put32(out + UNDELETE_RECORD - 4, base_crc32(0, out, UNDELETE_RECORD - 4));
}

void undelete_record_clear(uint8_t out[UNDELETE_RECORD]) { base_memset(out, 0, UNDELETE_RECORD); }

bool undelete_record_read(const uint8_t in[UNDELETE_RECORD], undelete_record *record)
{
    if(!(in[0] & FLAG_USED) || get32(in + UNDELETE_RECORD - 4) != base_crc32(0, in, UNDELETE_RECORD - 4)) return false;

    base_memset(record, 0, sizeof(*record));
    record->more       = in[0] & FLAG_MORE;
    record->attributes = in[1];
    record->deleted    = (fs_time){get16(in + 2), in[4], in[5], in[6], in[7], in[8], in[9]};
    record->size       = get64(in + AT_SIZE);

    uint32_t runs = get32(in + AT_EXTENTS);

    record->extent_count = runs < UNDELETE_EXTENTS ? runs : UNDELETE_EXTENTS;
    base_memcpy(record->kept, in + AT_KEPT, UNDELETE_KEPT - 1);

    for(uint32_t i = 0; i < record->extent_count; i++)
        record->extents[i] = (fs_extent){get64(in + AT_RUNS + i * 16), get64(in + AT_RUNS + i * 16 + 8)};

    base_memcpy(record->path, in + AT_PATH, UNDELETE_PATH - 1);
    return true;
}

bool undelete_wanted(const char *patterns, const char *name)
{
    bool included = false;

    while(*patterns)
    {
        while(*patterns == ' ') patterns++;

        const char *end = patterns;

        while(*end && *end != ' ') end++;

        if(end > patterns)
        {
            bool   minus = *patterns == '-';
            char   pattern[64];
            size_t length = (size_t)(end - patterns) - minus;

            if(length >= sizeof(pattern)) length = sizeof(pattern) - 1;

            base_memcpy(pattern, patterns + minus, length);
            pattern[length] = '\0';

            if(fs_wildcard_match(pattern, name))
            {
                if(minus) return false;

                included = true;
            }
        }

        patterns = end;
    }

    return included;
}

uint32_t undelete_tracker_entries(uint64_t bytes)
{
    if(bytes <= 368640) return 25;
    if(bytes <= 737280) return 50;
    if(bytes <= 2949120) return 75;
    if(bytes <= 20ull * 1024 * 1024) return 101;
    if(bytes <= 32ull * 1024 * 1024) return 202;

    return 303;
}

int64_t undelete_day(const fs_time *time)
{
    // Days from the civil calendar's start, less those to 1980-01-01.
    int64_t  y = time->year, m = time->month ? time->month : 1, d = time->day ? time->day : 1;
    int64_t  era;
    uint64_t yoe, doy, doe;

    y -= m <= 2;
    era = (y >= 0 ? y : y - 399) / 400;
    yoe = (uint64_t)(y - era * 400);
    doy = (uint64_t)((153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1);
    doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;

    return era * 146097 + (int64_t)doe - 723120;
}

/** A record's time as one number, to find the oldest. */
static uint64_t stamp(const fs_time *t)
{
    return (uint64_t)t->year << 40 | (uint64_t)t->month << 32 | (uint64_t)t->day << 24 | (uint64_t)t->hour << 16 |
           (uint64_t)t->minute << 8 | t->second;
}

size_t undelete_choose_purge(const undelete_record *records, const bool *used, size_t count, const fs_time *now,
                             uint32_t days, uint64_t limit, bool *purge)
{
    int64_t  today  = undelete_day(now);
    uint64_t total  = 0;
    size_t   marked = 0;

    for(size_t i = 0; i < count; i++)
    {
        purge[i] = used[i] && days && today - undelete_day(&records[i].deleted) > (int64_t)days;

        if(purge[i])
            marked++;
        else if(used[i])
            total += records[i].size;
    }

    // Then the oldest, until the rest fit.
    while(total > limit)
    {
        size_t oldest = count;

        for(size_t i = 0; i < count; i++)
            if(used[i] && !purge[i] &&
               (oldest == count || stamp(&records[i].deleted) < stamp(&records[oldest].deleted)))
                oldest = i;

        if(oldest == count) break;

        purge[oldest] = true;
        total -= records[oldest].size;
        marked++;
    }

    return marked;
}