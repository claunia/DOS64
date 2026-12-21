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
 * @file diskcopy.c
 * @brief DISKCOPY: copies a whole diskette to another, to an image file, or from one (D184).
 *
 *     DISKCOPY [source [target]] [/1] [/V] [/M] [/A]
 *
 * The source and the target are diskette drives, "A:", or image files: DR-DOS DISKCOPY's, which an image written
 * always is, or the sectors alone. The source is read whole, then written, so one drive copies with one change of
 * diskette. A target diskette that has another format, or none, is formatted while it is copied, and gets a volume
 * serial number of its own, as with MS-DOS's DISKCOPY.
 */

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <dos64.h>
#include <ioctl.h>

#include "disk.h"

static struct
{
    disk          source, target;
    bool          one_side, verify, multiple;
    disk_contents contents;
    int           result;  ///< 0, or 1 when a track could not be read or written, 3 when a copy ended early.
} c;

static void usage(void)
{
    printf("Copies the contents of one diskette to another, or to and from an image file.\n\n"
           "DISKCOPY [drive1: | file1 [drive2: | file2]] [/1] [/V] [/M] [/A]\n\n"
           "  drive1: file1  The diskette, or the image file, to copy.\n"
           "  drive2: file2  The diskette, or the image file, to copy to.\n"
           "  /1             Copies only the first side of the diskette.\n"
           "  /V             Verifies that the information is copied correctly.\n"
           "  /M             Makes more copies of the source without reading it again.\n"
           "  /A             Sounds an alarm when a diskette is to be changed.\n\n"
           "An image file is written in DR-DOS's format; one of DR-DOS or the sectors\n"
           "alone is read.\n");
}

static unsigned sides(const img_geometry *g) { return c.one_side ? 1 : g->heads; }

/** Reads the source into c.contents: false when it cannot be copied. */
static bool read_source(void)
{
    if(!disk_load(&c.source, &c.contents, c.one_side, "Copying")) return false;

    if(c.contents.read_errors) c.result = 1;

    return true;
}

/** Whether the target drive can write the source's format. */
static bool compatible(const dos64_floppy_info *floppy, const img_geometry *g)
{
    for(unsigned i = 0; i < floppy->count; i++)
        if(floppy->formats[i].cylinders == g->cylinders && floppy->formats[i].heads == g->heads &&
           floppy->formats[i].sectors == g->sectors && floppy->formats[i].sector_size == g->sector_size)
            return true;

    return false;
}

/** A new volume serial number in the copy's boot sector when it has one, as MS-DOS's DISKCOPY gave each copy. */
static void new_serial(uint8_t *boot)
{
    if(boot[38] != 0x29) return;

    dos64_time now;

    dos64_get_time(&now);

    uint16_t high = (uint16_t)((now.hour << 8 | now.minute) + now.year);
    uint16_t low  = (uint16_t)((now.month << 8 | now.day) + (now.second << 8 | now.hundredths));

    boot[39] = (uint8_t)low;
    boot[40] = (uint8_t)(low >> 8);
    boot[41] = (uint8_t)high;
    boot[42] = (uint8_t)(high >> 8);
    printf("Volume Serial Number is %04X-%04X\n\n", high, low);
}

/** Writes a track, formatting it first when @p format; reads it back with /V. A DOS64_E_* code when it fails. */
static int64_t write_track(const img_geometry *g, unsigned cylinder, unsigned head, const uint8_t *data, bool format)
{
    int     drive = c.target.drive;
    int64_t result;

    if(format)
    {
        dos64_format_track track = {
            .geometry = {g->cylinders, g->heads, g->sectors, g->sector_size, 0},
            .cylinder = (uint16_t)cylinder,
            .head     = (uint8_t)head
        };

        if((result = dos64_ioctl(drive, DOS64_IOCTL_FORMAT_TRACK, (uint64_t)&track)) < 0) return result;
    }

    uint64_t             first   = ((uint64_t)cylinder * g->heads + head) * g->sectors;
    dos64_sector_request request = {.sector = first, .count = g->sectors, .buffer = (void *)data};

    if((result = dos64_ioctl(drive, DOS64_IOCTL_WRITE_SECTORS, (uint64_t)&request)) < 0) return result;

    if(!c.verify) return 0;

    static uint8_t back[64 * 1024];
    size_t         bytes = (size_t)g->sectors * g->sector_size;

    request.buffer = back;

    if(bytes > sizeof(back) || dos64_ioctl(drive, DOS64_IOCTL_READ_SECTORS, (uint64_t)&request) < 0 ||
       memcmp(back, data, bytes))
        return DOS64_E_GENERAL_FAILURE;

    return 0;
}

/** Writes the source to the target diskette: false when the copy ended early. */
static bool write_diskette(void)
{
    const img_geometry *g = &c.contents.geometry;
    dos64_floppy_info   floppy;
    dos64_disk_info     info;
    char                letter = c.target.letter;

    if(dos64_ioctl(c.target.drive, DOS64_IOCTL_FLOPPY_INFO, (uint64_t)&floppy) < 0 || !compatible(&floppy, g) ||
       (c.one_side && g->heads > 1 && floppy.media.heads == 1))
    {
        printf("Drive types or diskette types\nnot compatible\n");
        return false;
    }

    if(dos64_ioctl(c.target.drive, DOS64_IOCTL_DISK_INFO, (uint64_t)&info) >= 0 && info.read_only)
    {
        printf("Target diskette is write protected\n");
        return false;
    }

    // A diskette of another format, or of none, takes the source's as it is copied.
    bool format = floppy.media.cylinders != g->cylinders || floppy.media.heads != g->heads ||
                  floppy.media.sectors != g->sectors || floppy.media.sector_size != g->sector_size;

    if(format) printf("Formatting while copying\n");

    if(dos64_ioctl(c.target.drive, DOS64_IOCTL_LOCK_VOLUME, 0) < 0)
    {
        printf("Drive %c: is in use: close the files open on it and try again.\n", letter);
        return false;
    }

    // The copy's own serial number goes into the copy only, so that the next one gets another.
    size_t   track_bytes = (size_t)g->sectors * g->sector_size;
    uint8_t *first       = malloc(track_bytes);
    bool     ok          = first != NULL;

    if(ok)
    {
        memcpy(first, c.contents.data, track_bytes);
        new_serial(first);
    }

    for(unsigned cylinder = 0; ok && cylinder < g->cylinders; cylinder++)
        for(unsigned head = 0; ok && head < sides(g); head++)
        {
            const uint8_t *data   = cylinder || head ? disk_track(&c.contents, cylinder, head) : first;
            int64_t        result = write_track(g, cylinder, head, data, format);

            // A track that does not take the data may be unformatted: formatted, it is written again.
            if(result < 0 && result != DOS64_E_WRITE_PROTECT && !format)
                result = write_track(g, cylinder, head, data, true);

            if(result == DOS64_E_WRITE_PROTECT)
            {
                printf("Target diskette is write protected\n");
                ok = false;
            }
            else if(result < 0)
            {
                printf("Unrecoverable %s error on drive %c:\nSide %u, track %u\n", c.verify ? "verify" : "write",
                       letter, head, cylinder);
                c.result = 1;

                // Track 0 holds the boot sector, the FATs and the root directory: nothing works without it.
                if(!cylinder && !head) ok = false;
            }
        }

    dos64_ioctl(c.target.drive, DOS64_IOCTL_UNLOCK_VOLUME, 0);
    free(first);
    return ok;
}

static bool write_target(void)
{
    bool ok = c.target.drive ? write_diskette() : disk_save_image(&c.target, &c.contents);

    if(ok && c.contents.read_errors) printf("Target diskette may be unusable\n");

    return ok;
}

/** One copy, from asking for the diskettes to the last track written: false when it ended early. */
static bool copy(bool read)
{
    bool same = disk_same(&c.source, &c.target);

    if(read && c.source.drive)
    {
        printf("\nInsert SOURCE diskette in drive %c:\n\n", c.source.letter);

        if(c.target.drive && !same) printf("Insert TARGET diskette in drive %c:\n\n", c.target.letter);

        disk_wait_key();
    }
    else if(c.target.drive && (!same || !read))
    {
        printf("\nInsert TARGET diskette in drive %c:\n\n", c.target.letter);
        disk_wait_key();
    }

    if(read && !read_source()) return false;

    if(read && same)
    {
        printf("Insert TARGET diskette in drive %c:\n\n", c.target.letter);
        disk_wait_key();
    }

    return write_target();
}

int main(int argc, char **argv)
{
    const char *names[2];
    int         count = 0;

    for(int i = 1; i < argc; i++)
    {
        const char *a = argv[i];

        if(a[0] != '/')
        {
            if(count == 2)
            {
                printf("Too many parameters - %s\n", a);
                return 4;
            }

            names[count++] = a;
            continue;
        }

        char s = (char)toupper((unsigned char)a[1]);

        if(!strcmp(a, "/?"))
        {
            usage();
            return 0;
        }
        else if(s == '1' && !a[2])
            c.one_side = true;
        else if(s == 'V' && !a[2])
            c.verify = true;
        else if(s == 'M' && !a[2])
            c.multiple = true;
        else if(s == 'A' && !a[2])
            disk_alarm = true;
        else
        {
            printf("Invalid switch - %s\n", a);
            return 4;
        }
    }

    // A drive left out is the current one.
    if(!(count > 0 ? disk_name(names[0], &c.source) : disk_current(&c.source)) ||
       !(count > 1 ? disk_name(names[1], &c.target) : disk_current(&c.target)))
        return 4;

    if(!c.source.drive && !c.target.drive && !dos64_stricmp(c.source.path, c.target.path))
    {
        printf("Source and target are the same file\n");
        return 4;
    }

    // The whole diskette, both sides, goes to and from image files.
    if(!c.source.drive || !c.target.drive) c.one_side = false;

    bool diskettes = c.source.drive || c.target.drive;

    for(bool read = true;;)
    {
        if(!copy(read))
        {
            printf("\nCopy process ended\n");
            c.result = 3;
        }

        if(!diskettes || !disk_ask("Copy another diskette (Y/N)? ")) break;

        // Another copy of the same source, with /M, needs only another target.
        read = !(c.multiple && c.source.drive && c.target.drive && c.contents.data);
    }

    free(c.contents.data);
    return c.result;
}