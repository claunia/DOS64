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
 * @file xdfcopy.c
 * @brief XDFCOPY: copies XDF diskettes and their image files, formatting the target diskette as XDF.
 *
 *     XDFCOPY source target [/Y] [/NV]
 *
 * The source and the target are each a floppy drive, as A:, or an image file. A diskette is read and written by its
 * sectors' ID fields through the raw floppy IOCTLs (D227), which only the floppy controller's drives take, laid out
 * as lib/floppy's XDF layouts say (D226); the whole disk goes through memory, in an image file's layout, so the same
 * drive can be the source and the target, with a diskette change between. A target diskette is formatted as XDF, a
 * cylinder at a time, written and read back, at its format's data rate: high density's, or extra-high density's with
 * the short GAP2 for 3.68 MB disks (D596).
 */

#include <ctype.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <dos64.h>
#include <ioctl.h>

#include <floppy/xdf.h>

/** A source or target: a floppy drive or an image file. */
typedef struct
{
    const char *name;
    int         drive;  ///< 1 for A:, or 0 for an image file.
} place;

static bool verify = true, no_wait;

static void usage(void)
{
    printf("Copies an XDF diskette, or an image file of one, formatting the target\n"
           "diskette as XDF.\n\n"
           "XDFCOPY source target [/Y] [/NV]\n\n"
           "  source   A floppy drive, as A:, or an XDF image file.\n"
           "  target   A floppy drive, or the image file to write.\n"
           "  /Y       Starts without waiting for a diskette to be inserted.\n"
           "  /NV      Does not read the target diskette back after writing it.\n\n"
           "Only the floppy controller's drives read and write XDF diskettes.\n");
}

static void wait_key(void)
{
    printf("Press any key to continue\n");

    // A key without a character gives a second byte.
    if(!(dos64_console_read(0) & 0xFF)) dos64_console_read(0);
}

/** A drive name, "A:", as a drive number, or 0 when @p text is not one. */
static int drive_of(const char *text)
{
    if(isalpha((unsigned char)text[0]) && text[1] == ':' && !text[2]) return toupper((unsigned char)text[0]) - 'A' + 1;

    return 0;
}

/** The capacity of @p drive's own format in KiB, as 1440; 0 when it is not one of the floppy controller's. */
static unsigned drive_kib(int drive)
{
    dos64_floppy_info info;

    memset(&info, 0, sizeof(info));

    if(dos64_ioctl(drive, DOS64_IOCTL_FLOPPY_INFO, (uint64_t)(uintptr_t)&info) < 0 || !info.drive_type) return 0;

    return info.drive_kib;
}

/** True when @p drive is one of the floppy controller's drives, which read XDF diskettes. */
static bool controller_drive(int drive) { return drive_kib(drive) != 0; }

/** True when @p drive records @p f: 5.25" XDF in 1.2M drives, 3.5" XDF in 1.44M and 2.88M ones, 3.68M in 2.88M ones. */
static bool drive_takes(int drive, const xdf_format *f)
{
    unsigned kib = drive_kib(drive);

    return f->sectors == 19 ? kib == 1200 : f->sectors == 23 ? kib == 1440 || kib == 2880 : kib == 2880;
}

/** A sector by its ID, at @p rate: read, or written when @p write. */
static int64_t raw(int drive, bool write, uint8_t rate, uint8_t cylinder, uint8_t head, xdf_sector sector,
                   uint8_t *data)
{
    dos64_raw_sector request = {.cylinder  = cylinder,
                                .head      = head,
                                .id        = sector.id,
                                .size_code = sector.size_code,
                                .rate      = rate,
                                .buffer    = data};

    return dos64_ioctl(drive, write ? DOS64_IOCTL_FLOPPY_WRITE_RAW : DOS64_IOCTL_FLOPPY_READ_RAW,
                       (uint64_t)(uintptr_t)&request);
}

/** Says what a diskette error was. */
static void disk_error(int64_t result, bool writing)
{
    if(result == -DOS64_E_WRITE_PROTECT)
        printf("The diskette is write protected.\n");
    else if(result == -DOS64_E_NOT_READY)
        printf("The diskette drive is not ready or no diskette is in the drive.\n");
    else if(writing)
        printf("An error occurred while writing to the target diskette or image file.\n"
               "Information on the diskette or image file might be incomplete or distorted.\n");
    else
        printf("An error occurred while reading from the source diskette or image file.\n");
}

static void progress(const char *what, int cylinder)
{
    printf("\r%s %3d%%", what, (cylinder + 1) * 100 / XDF_CYLINDERS);
    fflush(stdout);
}

/** Reads the XDF diskette in @p drive into @p image, in an image file's layout. */
static const xdf_format *read_disk(int drive, uint8_t **image)
{
    static uint8_t    sector[XDF_MAX_SECTOR];
    xdf_sector        boot_id = {0x81, 2};
    const xdf_format *f       = NULL;
    int64_t           result  = 0;

    // The boot sector at high density's rate, then in a 2.88M drive at extra-high density's, which 3.68M disks have.
    for(int pass = 0; !f && pass < (drive_kib(drive) == 2880 ? 2 : 1); pass++)
    {
        uint8_t rate = pass ? DOS64_FLOPPY_RATE_1M_SHORT : DOS64_FLOPPY_RATE_500K;

        if((result = raw(drive, false, rate, 0, 0, boot_id, sector)) == -DOS64_E_NOT_READY)
        {
            disk_error(result, false);
            return NULL;
        }

        if(result >= 0 && (f = xdf_format_of(sector)) != NULL && f->rate != rate) f = NULL;
    }

    if(!f)
    {
        printf("The diskette in drive %c: is not an XDF diskette.\n", 'A' + drive - 1);
        return NULL;
    }

    uint32_t per = 2u * f->sectors;

    if(!(*image = calloc(xdf_total(f), 512)))
    {
        printf("There is not enough available memory to process this command.\n");
        return NULL;
    }

    for(uint8_t cylinder = 0; cylinder < XDF_CYLINDERS; cylinder++)
    {
        progress("Reading...", cylinder);

        for(uint8_t head = 0; head < XDF_HEADS; head++)
        {
            xdf_sector sectors[XDF_MAX_TRACK];
            size_t     count = xdf_track_sectors(f, cylinder, head, sectors, XDF_MAX_TRACK);

            for(size_t i = 0; i < count; i++)
            {
                if((result = raw(drive, false, f->rate, cylinder, head, sectors[i], sector)) < 0)
                {
                    printf("\n");
                    disk_error(result, false);
                    free(*image);
                    return NULL;
                }

                // Every logical sector of the image that the sector holds, or a copy of.
                for(uint32_t position = 0; position < per; position++)
                {
                    xdf_place p;
                    uint32_t  lba = cylinder * per + position;

                    if(xdf_locate(f, lba, true, &p) && p.kind != XDF_NONE && p.head == head && p.id == sectors[i].id)
                        memcpy(*image + (uint64_t)lba * 512, sector + p.offset, 512);
                }
            }
        }
    }

    printf("\n");
    return f;
}

/** Writes @p image to the diskette in @p drive, formatting it as XDF, and reads it back unless /NV. */
static bool write_disk(int drive, const xdf_format *f, const uint8_t *image)
{
    static uint8_t sector[XDF_MAX_SECTOR], again[XDF_MAX_SECTOR];
    uint32_t       per = 2u * f->sectors;

    if(!drive_takes(drive, f))
    {
        printf("Drive %c: cannot write XDF %s diskettes.\n", 'A' + drive - 1, f->name);
        return false;
    }

    for(uint8_t cylinder = 0; cylinder < XDF_CYLINDERS; cylinder++)
    {
        progress("Writing...", cylinder);

        for(uint8_t head = 0; head < XDF_HEADS; head++)
        {
            uint8_t          ids[XDF_MAX_SLOTS * 4];
            xdf_track_format command;
            size_t           count  = xdf_format_track(f, cylinder, head, ids, &command);
            dos64_raw_format track  = {.cylinder  = cylinder,
                                       .head      = head,
                                       .size_code = command.size_code,
                                       .sectors   = (uint8_t)count,
                                       .gap       = command.gap,
                                       .fill      = command.fill,
                                       .rate      = f->rate,
                                       .ids       = ids};
            int64_t          result = dos64_ioctl(drive, DOS64_IOCTL_FLOPPY_FORMAT_RAW, (uint64_t)(uintptr_t)&track);

            if(result < 0)
            {
                printf("\n");

                if(cylinder == 0 && result != -DOS64_E_WRITE_PROTECT && result != -DOS64_E_NOT_READY)
                    printf("Track 0 cannot be formatted.\n");
                else
                    disk_error(result, true);

                return false;
            }

            xdf_sector sectors[XDF_MAX_TRACK];
            size_t     n = xdf_track_sectors(f, cylinder, head, sectors, XDF_MAX_TRACK);

            for(size_t i = 0; i < n; i++)
            {
                uint32_t size = 128u << sectors[i].size_code;

                // The sector from the logical sectors of the image it holds.
                for(uint32_t position = 0; position < per; position++)
                {
                    xdf_place p;
                    uint32_t  lba = cylinder * per + position;

                    if(xdf_locate(f, lba, true, &p) && p.kind == XDF_SECTOR && p.head == head && p.id == sectors[i].id)
                        memcpy(sector + p.offset, image + (uint64_t)lba * 512, 512);
                }

                if((result = raw(drive, true, f->rate, cylinder, head, sectors[i], sector)) < 0 ||
                   (verify && ((result = raw(drive, false, f->rate, cylinder, head, sectors[i], again)) < 0 ||
                               memcmp(sector, again, size))))
                {
                    printf("\n");
                    disk_error(result, true);
                    return false;
                }
            }
        }
    }

    printf("\n");
    return true;
}

/** Reads an XDF image file. */
static const xdf_format *read_image(const char *name, uint8_t **image)
{
    FILE *file = fopen(name, "rb");

    if(!file)
    {
        printf("The system cannot find the specified disk image file.\n");
        return NULL;
    }

    uint8_t boot[512];

    const xdf_format *f = fread(boot, 1, sizeof(boot), file) == sizeof(boot) ? xdf_format_of(boot) : NULL;
    long              size;

    // The whole disk, no more and no less.
    if(f && (fseek(file, 0, SEEK_END) || (size = ftell(file)) != (long)xdf_total(f) * 512)) f = NULL;

    if(f && !(*image = malloc(xdf_total(f) * 512u)))
    {
        fclose(file);
        printf("There is not enough available memory to process this command.\n");
        return NULL;
    }

    if(f && (fseek(file, 0, SEEK_SET) || fread(*image, 512, xdf_total(f), file) != xdf_total(f)))
    {
        free(*image);
        f = NULL;
    }

    fclose(file);

    if(!f) printf("%s is not a correct diskette image file.\n", name);

    return f;
}

static bool write_image(const char *name, const xdf_format *f, const uint8_t *image)
{
    FILE *file = fopen(name, "wb");
    bool  done = file && fwrite(image, 512, xdf_total(f), file) == xdf_total(f);

    if(file && fclose(file)) done = false;

    if(!done)
        printf("An error occurred while writing to the target diskette or image file.\n"
               "Information on the diskette or image file might be incomplete or distorted.\n");

    return done;
}

int main(int argc, char **argv)
{
    place source = {0}, target = {0};

    for(int i = 1; i < argc; i++)
    {
        const char *a = argv[i];

        if(!strcmp(a, "/?"))
        {
            usage();
            return 0;
        }

        if(a[0] == '/')
        {
            if(!dos64_stricmp(a, "/Y"))
                no_wait = true;
            else if(!dos64_stricmp(a, "/NV"))
                verify = false;
            else
            {
                printf("Invalid switch - %s\n", a);
                return 1;
            }
        }
        else if(!source.name)
            source = (place){a, drive_of(a)};
        else if(!target.name)
            target = (place){a, drive_of(a)};
        else
        {
            printf("Too many parameters - %s\n", a);
            return 1;
        }
    }

    if(!target.name)
    {
        usage();
        return 1;
    }

    const place *drives[2] = {&source, &target};

    for(int i = 0; i < 2; i++)
        if(drives[i]->drive && !controller_drive(drives[i]->drive))
        {
            printf("Drive %c: is not a floppy controller drive, which XDF diskettes need.\n",
                   'A' + drives[i]->drive - 1);
            return 1;
        }

    uint8_t          *image = NULL;
    const xdf_format *f;

    if(source.drive)
    {
        if(!no_wait)
        {
            printf("Insert the source diskette in drive %c:\n", 'A' + source.drive - 1);
            wait_key();
        }

        f = read_disk(source.drive, &image);
    }
    else
        f = read_image(source.name, &image);

    if(!f) return 1;

    bool done;

    if(target.drive)
    {
        // The same drive takes the target once the source is read; another one may need it inserted.
        if(target.drive == source.drive || !no_wait)
        {
            printf("Insert the target diskette in drive %c:\n", 'A' + target.drive - 1);
            wait_key();
        }

        // The volume is the program's while it is formatted, as FORMAT's.
        int64_t locked = dos64_ioctl(target.drive, DOS64_IOCTL_LOCK_VOLUME, 0);

        if(locked == -DOS64_E_ACCESS_DENIED)
        {
            printf("Drive %c: is in use.\n", 'A' + target.drive - 1);
            free(image);
            return 1;
        }

        done = write_disk(target.drive, f, image);

        if(locked >= 0) dos64_ioctl(target.drive, DOS64_IOCTL_UNLOCK_VOLUME, 0);
    }
    else
        done = write_image(target.name, f, image);

    free(image);

    if(done) printf("XDF %s diskette copied.\n", f->name);

    return done ? 0 : 1;
}