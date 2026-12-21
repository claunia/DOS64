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
 * @file disk.c
 * @brief DISKCOPY's and DISKCOMP's diskettes, through the drive and floppy IOCTLs (D037, D069), and image files
 * (D184).
 */

#include "disk.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <dos64.h>
#include <ioctl.h>

bool disk_alarm;

static bool floppy_drive(int drive, uint16_t *kib)
{
    dos64_drive_info  info;
    dos64_floppy_info floppy;

    // An ASSIGNed or SUBSTed letter names a directory or another drive, not a diskette; a blank diskette has no
    // volume to describe.
    if(dos64_get_drive_info(drive, &info) >= 0 && (info.flags & (DOS64_DRIVE_FLAG_SUBST | DOS64_DRIVE_FLAG_ASSIGNED)))
        return false;

    if(dos64_ioctl(drive, DOS64_IOCTL_FLOPPY_INFO, (uint64_t)&floppy) < 0) return false;

    *kib = floppy.drive_kib;
    return true;
}

static bool drive_disk(int drive, disk *d)
{
    memset(d, 0, sizeof(*d));
    d->drive  = drive;
    d->letter = (char)('A' + drive - 1);

    if(floppy_drive(drive, &d->drive_kib)) return true;

    printf("Invalid drive specification\nSpecified drive does not exist\nor is non-removable\n");
    return false;
}

bool disk_name(const char *name, disk *d)
{
    if(isalpha((unsigned char)name[0]) && name[1] == ':' && !name[2])
        return drive_disk(toupper((unsigned char)name[0]) - 'A' + 1, d);

    memset(d, 0, sizeof(*d));
    snprintf(d->path, sizeof(d->path), "%s", name);
    return true;
}

bool disk_current(disk *d) { return drive_disk((int)dos64_get_drive() + 1, d); }

void disk_wait_key(void)
{
    if(disk_alarm) dos64_beep(880, 300);

    printf("Press any key to continue . . .");
    fflush(stdout);

    // An extended key comes as two reads.
    if(!(dos64_console_read(0) & 0xFF)) dos64_console_read(0);

    printf("\n\n");
}

bool disk_ask(const char *question)
{
    printf("%s", question);
    fflush(stdout);

    for(;;)
    {
        int key = toupper((int)(dos64_console_read(0) & 0xFF));

        if(key == 'Y' || key == 'N')
        {
            printf("%c\n\n", key);
            return key == 'Y';
        }
    }
}

bool disk_geometry(const disk *d, img_geometry *g)
{
    dos64_floppy_info floppy;

    if(dos64_ioctl(d->drive, DOS64_IOCTL_FLOPPY_INFO, (uint64_t)&floppy) < 0 || !floppy.media.cylinders) return false;

    g->cylinders   = floppy.media.cylinders;
    g->heads       = floppy.media.heads;
    g->sectors     = floppy.media.sectors;
    g->sector_size = floppy.media.sector_size;
    return true;
}

bool disk_read_track(const disk *d, const img_geometry *g, unsigned cylinder, unsigned head, uint8_t *buffer)
{
    uint64_t             first   = ((uint64_t)cylinder * g->heads + head) * g->sectors;
    dos64_sector_request request = {.sector = first, .count = g->sectors, .buffer = buffer};

    if(dos64_ioctl(d->drive, DOS64_IOCTL_READ_SECTORS, (uint64_t)&request) >= 0) return true;

    bool ok = true;

    for(unsigned s = 0; s < g->sectors; s++)
    {
        dos64_sector_request one = {.sector = first + s, .count = 1, .buffer = buffer + s * g->sector_size};

        if(dos64_ioctl(d->drive, DOS64_IOCTL_READ_SECTORS, (uint64_t)&one) < 0)
        {
            memset(one.buffer, 0, g->sector_size);
            ok = false;
        }
    }

    return ok;
}

bool disk_load_image(const disk *d, disk_contents *c)
{
    dos64_file_info info;
    int64_t         file = dos64_open(d->path, DOS64_OPEN_READ, 0);

    if(file < 0 || dos64_handle_info(file, &info) < 0 || info.size > 64 * 1024 * 1024)
    {
        if(file >= 0) dos64_close(file);

        printf("Unable to read image file - %s\n", d->path);
        return false;
    }

    uint8_t *bytes = malloc(info.size ? (size_t)info.size : 1);
    bool     read  = bytes && dos64_read(file, bytes, (size_t)info.size) == (int64_t)info.size;

    dos64_close(file);

    if(!read)
    {
        free(bytes);
        printf("Unable to read image file - %s\n", d->path);
        return false;
    }

    // DR-DOS's image, known by its footer, or the sectors alone, known by their size and boot sector.
    memset(c, 0, sizeof(*c));

    if(info.size >= IMG_FOOTER &&
       img_read_footer(bytes + info.size - IMG_FOOTER, info.size, &c->geometry, &c->device_type))
        ;
    else if(img_guess_geometry(info.size, info.size >= 512 ? bytes : NULL, &c->geometry))
        c->device_type = 0xFF;
    else
    {
        free(bytes);
        printf("Not a disk image - %s\n", d->path);
        return false;
    }

    c->data    = bytes;
    c->sectors = img_sectors(&c->geometry);

    // A raw image's device type is that of a drive made for its size.
    if(c->device_type == 0xFF)
    {
        uint32_t kib = c->sectors * c->geometry.sector_size / 1024;

        c->device_type = img_device_type(kib <= 360    ? 360
                                         : kib <= 720  ? 720
                                         : kib <= 1200 ? 1200
                                         : kib <= 1440 ? 1440
                                                       : 2880);
    }

    return true;
}

bool disk_load(const disk *d, disk_contents *c, bool one_side, const char *verb)
{
    free(c->data);
    memset(c, 0, sizeof(*c));

    img_geometry *g     = &c->geometry;
    unsigned      sides = 0;

    if(!d->drive)
    {
        if(!disk_load_image(d, c)) return false;

        sides = one_side ? 1 : g->heads;

        if(verb) printf("%s %u tracks\n%u sectors per track, %u side(s)\n\n", verb, g->cylinders, g->sectors, sides);

        return true;
    }

    if(!disk_geometry(d, g))
    {
        printf("Unrecoverable read error on drive %c:\nSide 0, track 0\n", d->letter);
        return false;
    }

    sides          = one_side ? 1 : g->heads;
    c->sectors     = img_sectors(g);
    c->device_type = img_device_type(d->drive_kib);

    if(!(c->data = calloc(c->sectors, g->sector_size)))
    {
        printf("Insufficient memory\n");
        return false;
    }

    if(verb) printf("%s %u tracks\n%u sectors per track, %u side(s)\n\n", verb, g->cylinders, g->sectors, sides);

    for(unsigned cylinder = 0; cylinder < g->cylinders; cylinder++)
        for(unsigned head = 0; head < sides; head++)
            if(!disk_read_track(d, g, cylinder, head, disk_track(c, cylinder, head)))
            {
                printf("Unrecoverable read error on drive %c:\nSide %u, track %u\n", d->letter, head, cylinder);
                c->read_errors = true;
            }

    return true;
}

bool disk_save_image(const disk *d, const disk_contents *c)
{
    uint8_t  footer[IMG_FOOTER];
    uint64_t size = (uint64_t)c->sectors * c->geometry.sector_size;
    int64_t  file = dos64_open(d->path, DOS64_OPEN_WRITE | DOS64_OPEN_CREATE | DOS64_OPEN_TRUNCATE, 0);

    img_write_footer(footer, &c->geometry, c->device_type, c->data);

    bool ok = file >= 0 && dos64_write(file, c->data, (size_t)size) == (int64_t)size &&
              dos64_write(file, footer, sizeof(footer)) == (int64_t)sizeof(footer);

    if(file >= 0) ok = dos64_close(file) >= 0 && ok;

    if(!ok) printf("Unable to write image file - %s\n", d->path);

    return ok;
}