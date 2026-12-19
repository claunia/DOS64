// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
 * <https://llvm.org/LICENSE.txt> for the license and its exceptions.
 */
/**
 * @file dos.c
 * @brief The DOS C library's <dos.h> on DOS64's calls (D221).
 */

#include <dos.h>
#include <string.h>

#include <dos64/dos64.h>

unsigned char _osmajor = 7, _osminor = 10;

/** DOS's version as DOS64 gives it to programs. */
__attribute__((constructor)) static void dos_version(void)
{
    unsigned version;

    if(dos64_version(&version) >= 0)
    {
        _osmajor = (unsigned char)(version >> 8);
        _osminor = (unsigned char)version;
    }
}

/** 0, or the DOS error code of a DOS64 call's negated result. */
static unsigned status_of(int64_t result) { return result < 0 ? (unsigned)-result : 0; }

static unsigned pack_date(const dos64_time *t)
{ return t->year < 1980 ? 0 : (unsigned)((t->year - 1980) << 9 | t->month << 5 | t->day); }

static unsigned pack_time(const dos64_time *t) { return (unsigned)(t->hour << 11 | t->minute << 5 | t->second / 2); }

static void unpack(unsigned date, unsigned time, dos64_time *t)
{
    memset(t, 0, sizeof(*t));
    t->year   = (uint16_t)(1980 + (date >> 9));
    t->month  = (uint8_t)(date >> 5 & 15);
    t->day    = (uint8_t)(date & 31);
    t->hour   = (uint8_t)(time >> 11);
    t->minute = (uint8_t)(time >> 5 & 63);
    t->second = (uint8_t)((time & 31) * 2);
}

void _dos_getdrive(unsigned *drive) { *drive = (unsigned)dos64_get_drive() + 1; }

void _dos_setdrive(unsigned drive, unsigned *total)
{
    int64_t letters = dos64_set_drive((int)drive - 1);

    if(total) *total = letters < 0 ? 26 : (unsigned)letters;
}

/** 0 for Sunday, by Sakamoto's method. */
static unsigned char day_of_week(unsigned year, unsigned month, unsigned day)
{
    static const unsigned char offsets[] = {0, 3, 2, 5, 0, 3, 5, 1, 4, 6, 2, 4};

    if(month < 3) year--;

    return (unsigned char)((year + year / 4 - year / 100 + year / 400 + offsets[(month - 1) % 12] + day) % 7);
}

void _dos_getdate(struct dosdate_t *date)
{
    dos64_time now;

    dos64_get_time(&now);
    date->day       = now.day;
    date->month     = now.month;
    date->year      = now.year;
    date->dayofweek = day_of_week(now.year, now.month ? now.month : 1, now.day);
}

unsigned _dos_setdate(const struct dosdate_t *date)
{
    dos64_time now;

    dos64_get_time(&now);
    now.day   = date->day;
    now.month = date->month;
    now.year  = date->year;
    return status_of(dos64_set_time(&now));
}

void _dos_gettime(struct dostime_t *time)
{
    dos64_time now;

    dos64_get_time(&now);
    time->hour    = now.hour;
    time->minute  = now.minute;
    time->second  = now.second;
    time->hsecond = now.hundredths;
}

unsigned _dos_settime(const struct dostime_t *time)
{
    dos64_time now;

    dos64_get_time(&now);
    now.hour       = time->hour;
    now.minute     = time->minute;
    now.second     = time->second;
    now.hundredths = time->hsecond;
    return status_of(dos64_set_time(&now));
}

unsigned _dos_getdiskfree(unsigned drive, struct diskfree_t *free)
{
    dos64_drive_info info;
    unsigned         status = status_of(dos64_get_drive_info((int)drive, &info));

    if(status) return status;

    // As DOS gives them: sectors of 512 bytes, and counts that DOS's 32 bits hold.
    free->bytes_per_sector    = 512;
    free->sectors_per_cluster = info.cluster_size >= 512 ? info.cluster_size / 512 : 1;
    free->total_clusters      = info.clusters > 0xFFFFFFFFu ? 0xFFFFFFFFu : (unsigned)info.clusters;
    free->avail_clusters      = info.free_clusters > 0xFFFFFFFFu ? 0xFFFFFFFFu : (unsigned)info.free_clusters;
    return 0;
}

unsigned _dos_getfileattr(const char *path, unsigned *attributes)
{
    int64_t result = dos64_get_attributes(path);

    if(result < 0) return status_of(result);

    *attributes = (unsigned)result;
    return 0;
}

unsigned _dos_setfileattr(const char *path, unsigned attributes)
{ return status_of(dos64_set_attributes(path, attributes)); }

unsigned _dos_getftime(int handle, unsigned *date, unsigned *time)
{
    dos64_file_info info;
    unsigned        status = status_of(dos64_handle_info(handle, &info));

    if(status) return status;

    *date = pack_date(&info.modified);
    *time = pack_time(&info.modified);
    return 0;
}

unsigned _dos_setftime(int handle, unsigned date, unsigned time)
{
    dos64_time modified;

    unpack(date, time, &modified);
    return status_of(dos64_set_file_times(handle, NULL, &modified, NULL));
}

// ----- Searches: the search handle in the first bytes of reserved, and whether it is open after it.

enum
{
    SEARCH_OPEN = sizeof(int64_t)
};

static void fill(struct find_t *found, const dos64_find_data *data)
{
    const char *name = data->short_name[0] ? data->short_name : data->name;

    found->attrib  = (char)data->info.attributes;
    found->wr_time = (unsigned short)pack_time(&data->info.modified);
    found->wr_date = (unsigned short)pack_date(&data->info.modified);
    found->size    = data->info.size > 0xFFFFFFFFu ? 0xFFFFFFFFu : (unsigned long)data->info.size;
    strncpy(found->name, name, sizeof(found->name) - 1);
    found->name[sizeof(found->name) - 1] = '\0';
}

unsigned _dos_findfirst(const char *path, unsigned attributes, struct find_t *found)
{
    dos64_find_data data;
    int64_t         search = dos64_find_first(path, attributes, &data);

    memset(found, 0, sizeof(*found));

    if(search < 0) return status_of(search);

    memcpy(found->reserved, &search, sizeof(search));
    found->reserved[SEARCH_OPEN] = 1;
    fill(found, &data);
    return 0;
}

unsigned _dos_findnext(struct find_t *found)
{
    dos64_find_data data;
    int64_t         search;

    if(!found->reserved[SEARCH_OPEN]) return DOS64_E_NO_MORE_FILES;

    memcpy(&search, found->reserved, sizeof(search));

    int64_t result = dos64_find_next(search, &data);

    // The search ends with its last match, as DOS's did.
    if(result < 0)
    {
        _dos_findclose(found);
        return status_of(result);
    }

    fill(found, &data);
    return 0;
}

unsigned _dos_findclose(struct find_t *found)
{
    int64_t search;

    if(!found->reserved[SEARCH_OPEN]) return 0;

    memcpy(&search, found->reserved, sizeof(search));
    found->reserved[SEARCH_OPEN] = 0;
    return status_of(dos64_find_close(search));
}