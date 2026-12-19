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
 * @file smartdrv.c
 * @brief SMARTDRV: shows and changes the kernel's disk cache, as MS-DOS's SMARTDRV set up its own (D190).
 *
 *     SMARTDRV [/X] [[drive[+|-]]...] [/U] [/C | /R] [/F | /N] [/L] [/V | /Q | /S] [InitCacheSize [WinCacheSize]]
 *              [/E:ElementSize] [/B:BufferSize]
 *
 * The cache is the kernel's, made at start and shared by every drive (D188); SMARTDRV changes its settings (D189) and
 * stays nowhere in memory. A drive's setting is its disk's, which its other drives share.
 */

#include <ctype.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <dos64/dos64.h>

#define DISKS 64

/** A drive's caching asked for on the command line. */
typedef struct
{
    char letter;
    int  mode;  ///< DOS64_CACHE_*.
} drive_request;

static struct
{
    drive_request drives[26];
    int           drive_count;
    bool          no_write_behind, no_cdrom, commit, reset, status, verbose, flush_set, flush;
    long          cache_kib;
    int           sizes;
} o;

static void usage(void)
{
    printf("Shows and changes the disk cache.\n\n"
           "SMARTDRV [/X] [[drive[+|-]]...] [/U] [/C | /R] [/F | /N] [/L] [/V | /Q | /S]\n"
           "         [InitCacheSize [WinCacheSize]] [/E:ElementSize] [/B:BufferSize]\n\n"
           "  /X             Disables write-behind caching for all drives.\n"
           "  drive          Sets caching options on specific drive(s). The specified\n"
           "                 drive(s) will have write-caching disabled unless you add +.\n"
           "  +              Enables write-behind caching for the specified drive.\n"
           "  -              Disables all caching for the specified drive.\n"
           "  /U             Disables caching of CD-ROM drives.\n"
           "  /C             Writes all information currently in write-cache to hard disk.\n"
           "  /R             Clears the cache and restarts SMARTDRV.\n"
           "  /F             Writes cached data when each program ends (default).\n"
           "  /N             Writes cached data only after a moment without writes.\n"
           "  /L             Accepted: the cache is the kernel's, in no memory of DOS's.\n"
           "  /V             Displays status messages when SMARTDRV runs.\n"
           "  /Q             Does not display status information (default).\n"
           "  /S             Displays additional information about SMARTDRV's status.\n"
           "  InitCacheSize  Sets the size of the cache, in KB.\n"
           "  WinCacheSize   Accepted: DOS64 runs no Windows.\n"
           "  /E:ElementSize Accepted: the cache keeps whole sectors, up to 4,096 bytes.\n"
           "  /B:BufferSize  Accepted: the kernel reads no more than asked.\n\n"
           "SMARTDRV alone shows the cache's settings.\n");
}

/** @p n with thousands separators, in @p out. */
static const char *grouped(unsigned long long n, char *out, size_t size)
{
    char   digits[32];
    size_t length = (size_t)snprintf(digits, sizeof(digits), "%llu", n), j = 0;

    for(size_t i = 0; i < length && j + 2 < size; i++)
    {
        if(i && (length - i) % 3 == 0) out[j++] = ',';

        out[j++] = digits[i];
    }

    out[j] = '\0';
    return out;
}

/** The index of the disk drive @p letter is on, or -1. */
static int disk_of(char letter)
{
    dos64_buffer_disk disk;

    for(int i = 0; i < DISKS && dos64_get_buffer_disk((uint64_t)i, &disk) >= 0; i++)
        if(strchr(disk.drives, letter)) return i;

    return -1;
}

static bool is_cdrom(char letter)
{
    dos64_drive_info info;

    return dos64_get_drive_info(letter - 'A' + 1, &info) >= 0 && info.kind == DOS64_DRIVE_CDROM;
}

/** A drive's caching: read, write or neither. */
static const char *yes(bool on) { return on ? "yes" : "no"; }

static void show_status(void)
{
    dos64_buffer_settings settings = {
        .buffers = 0, .write_delay = DOS64_BUFFER_KEEP_DELAY, .flush_at_exit = DOS64_BUFFER_KEEP_FLAG};
    dos64_buffer_info info = {0};
    char              a[32], b[32];

    dos64_set_buffers(&settings);
    dos64_get_buffer_info(&info);

    printf("DOS64 SMARTDRV, the disk cache\n\n");

    if(o.status)
    {
        printf("Room for %s elements of %s bytes each\n", grouped(settings.buffers, a, sizeof(a)),
               grouped(settings.buffer_bytes, b, sizeof(b)));
        printf("There have been %s cache hits\n", grouped(info.hits, a, sizeof(a)));
        printf("and %s cache misses\n\n", grouped(info.misses, a, sizeof(a)));
    }

    printf("Cache size: %s bytes\n\n",
           grouped((unsigned long long)settings.buffers * settings.buffer_bytes, a, sizeof(a)));
    printf("            Disk Caching Status\n");
    printf("drive   read cache   write cache   buffering\n");
    printf("--------------------------------------------\n");

    for(char letter = 'A'; letter <= 'Z'; letter++)
    {
        int disk = disk_of(letter);

        if(disk < 0) continue;

        int64_t mode = dos64_buffer_mode((uint64_t)disk, -1);

        printf("  %c:       %-3s           %-3s          no\n", letter, yes(mode != DOS64_CACHE_NONE),
               yes(mode == DOS64_CACHE_WRITE));
    }

    printf("\nWrite behind data is written after %s ms without writes", grouped(settings.write_delay, a, sizeof(a)));
    printf(settings.flush_at_exit ? ",\nand before each program ends.\n" : ".\n");
    printf("\nFor help, type \"SMARTDRV /?\".\n");
}

/** Reads a switch's number after its colon: false when there is none. */
static bool switch_number(const char *text, long *value)
{
    char *end;

    if(text[0] != ':' || !isdigit((unsigned char)text[1])) return false;

    *value = strtol(text + 1, &end, 10);
    return *end == '\0';
}

static bool parse(int argc, char **argv)
{
    for(int i = 1; i < argc; i++)
    {
        const char *a = argv[i];
        long        value;

        if(a[0] == '/')
        {
            char s = (char)toupper((unsigned char)a[1]);

            if(!strcmp(a, "/?"))
            {
                usage();
                exit(0);
            }
            else if(a[1] && !a[2] && strchr("XUCRFNLVQS", s))
                switch(s)
                {
                    case 'X':
                        o.no_write_behind = true;
                        break;
                    case 'U':
                        o.no_cdrom = true;
                        break;
                    case 'C':
                        o.commit = true;
                        break;
                    case 'R':
                        o.reset = true;
                        break;
                    case 'F':
                        o.flush_set = o.flush = true;
                        break;
                    case 'N':
                        o.flush_set = true;
                        o.flush     = false;
                        break;
                    case 'V':
                        o.verbose = true;
                        break;
                    case 'Q':
                        o.verbose = o.status = false;
                        break;
                    case 'S':
                        o.status = true;
                        break;
                    default:
                        break;  // /L: the cache is in no memory of DOS's.
                }
            else if(s == 'E' && switch_number(a + 2, &value))
            {
                if(value != 1024 && value != 2048 && value != 4096 && value != 8192)
                {
                    printf("Invalid element size - %s\n", a);
                    return false;
                }
            }
            else if(s == 'B' && switch_number(a + 2, &value))
                ;  // The kernel reads no more than asked: no read-ahead buffer to size.
            else
            {
                printf("Invalid switch - %s\n", a);
                return false;
            }

            continue;
        }

        // A size, in KB, then Windows' size, which there is nothing to use for.
        if(isdigit((unsigned char)a[0]))
        {
            char *end;

            value = strtol(a, &end, 10);

            if(*end || o.sizes == 2)
            {
                printf("Invalid parameter - %s\n", a);
                return false;
            }

            if(o.sizes++ == 0) o.cache_kib = value;

            continue;
        }

        // A drive: C, C: (read caching), C+ (and write-behind) or C- (none).
        char        letter = (char)toupper((unsigned char)a[0]);
        const char *rest   = a + 1 + (a[1] == ':');

        if(!isalpha((unsigned char)a[0]) || (rest[0] && (rest[1] || (rest[0] != '+' && rest[0] != '-'))))
        {
            printf("Invalid parameter - %s\n", a);
            return false;
        }

        if(disk_of(letter) < 0)
        {
            printf("Invalid drive specification - %c:\n", letter);
            return false;
        }

        o.drives[o.drive_count++ % 26] = (drive_request){letter, rest[0] == '+'   ? DOS64_CACHE_WRITE
                                                                 : rest[0] == '-' ? DOS64_CACHE_NONE
                                                                                  : DOS64_CACHE_READ};
    }

    return true;
}

int main(int argc, char **argv)
{
    if(!parse(argc, argv)) return 1;

    bool changed = false;

    // The size first, as a new cache starts empty.
    if(o.sizes || o.flush_set)
    {
        dos64_buffer_settings settings = {.buffers       = o.sizes ? (uint32_t)((o.cache_kib * 1024 + 4095) / 4096) : 0,
                                          .write_delay   = DOS64_BUFFER_KEEP_DELAY,
                                          .flush_at_exit = o.flush_set ? (uint8_t)o.flush : DOS64_BUFFER_KEEP_FLAG};

        if(o.sizes && (o.cache_kib < 64 || o.cache_kib > 65536))
        {
            printf("Invalid cache size - %ld: from 64 to 65536 KB\n", o.cache_kib);
            return 1;
        }

        int64_t result = dos64_set_buffers(&settings);

        if(result < 0)
        {
            printf("Insufficient memory for a cache of %ld KB\n", o.cache_kib);
            return 1;
        }

        changed = true;
    }

    // Each drive asked for, then every drive with /X and /U.
    for(int i = 0; i < o.drive_count && i < 26; i++)
        dos64_buffer_mode((uint64_t)disk_of(o.drives[i].letter), o.drives[i].mode);

    for(char letter = 'A'; letter <= 'Z' && (o.no_write_behind || o.no_cdrom); letter++)
    {
        int disk = disk_of(letter);

        if(disk < 0) continue;

        if(o.no_cdrom && is_cdrom(letter))
            dos64_buffer_mode((uint64_t)disk, DOS64_CACHE_NONE);
        else if(o.no_write_behind && dos64_buffer_mode((uint64_t)disk, -1) == DOS64_CACHE_WRITE)
            dos64_buffer_mode((uint64_t)disk, DOS64_CACHE_READ);
    }

    changed = changed || o.drive_count || o.no_write_behind || o.no_cdrom;

    if((o.commit || o.reset) && dos64_commit_buffers(o.reset ? DOS64_BUFFER_EMPTY : 0) < 0)
    {
        printf("Unable to write the cache to the disks\n");
        return 1;
    }

    // Alone, or with /S or /V, SMARTDRV shows the settings, as MS-DOS's did once loaded.
    if(o.status || o.verbose || (!changed && !o.commit && !o.reset)) show_status();

    return 0;
}