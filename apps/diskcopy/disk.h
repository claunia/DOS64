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
 * @file disk.h
 * @brief What DISKCOPY and DISKCOMP share: the diskettes and image files they read and write, and their prompts
 * (D184).
 */

#ifndef DOS64_DISKCOPY_DISK_H
#define DOS64_DISKCOPY_DISK_H

#include <stdbool.h>
#include <stdint.h>

#include "image.h"

#define DISK_PATH 512

/** A diskette drive or an image file, as named on the command line. */
typedef struct
{
    int      drive;  ///< 1 for A:, or 0 for an image file.
    char     letter;
    char     path[DISK_PATH];  ///< The image file's.
    uint16_t drive_kib;        ///< The drive's own capacity.
} disk;

/** A whole disk's sectors in memory, and its shape. */
typedef struct
{
    img_geometry geometry;
    uint8_t      device_type;  ///< For DR-DOS's footer.
    uint8_t     *data;
    uint32_t     sectors;
    bool         read_errors;  ///< Some sectors could not be read and are zeros.
} disk_contents;

/**
 * Names a disk: "A:" a diskette drive, anything else an image file. False, with MS-DOS's message, for a drive that is
 * not a diskette drive.
 */
bool disk_name(const char *name, disk *d);

/** The current drive as a disk, for a name left out: false, with the message, when it is not a diskette drive. */
bool disk_current(disk *d);

static inline bool disk_same(const disk *a, const disk *b) { return a->drive && a->drive == b->drive; }

/** Sounds the alarm that a diskette is to be changed, with DR-DOS's /A. */
extern bool disk_alarm;

/** "Press any key to continue . . .", and waits for one. */
void disk_wait_key(void);

/** Asks @p question until Y or N is pressed: true for Y. */
bool disk_ask(const char *question);

/** The geometry of the diskette in a drive: false when it has none DOS64 knows. */
bool disk_geometry(const disk *d, img_geometry *g);

/**
 * Reads a track of a diskette into @p buffer, sector by sector when the whole does not read: false when a sector could
 * not be read, which is left as zeros.
 */
bool disk_read_track(const disk *d, const img_geometry *g, unsigned cylinder, unsigned head, uint8_t *buffer);

/** Loads an image file, DR-DOS's or raw: false, with a message, when it cannot be read or is neither. */
bool disk_load_image(const disk *d, disk_contents *c);

/**
 * Reads a whole diskette, or loads an image file, into @p c, freeing what it held; with @p one_side a diskette's first
 * side only. A diskette's shape is said first, after @p verb ("Copying"), and each track that cannot be read. False,
 * with a message, when nothing could be read.
 */
bool disk_load(const disk *d, disk_contents *c, bool one_side, const char *verb);

/** Writes an image file in DR-DOS's format: false, with a message, when it cannot be written. */
bool disk_save_image(const disk *d, const disk_contents *c);

/** The first sector of track (@p cylinder, @p head) in @p c's data. */
static inline uint8_t *disk_track(const disk_contents *c, unsigned cylinder, unsigned head)
{ return c->data + ((uint64_t)cylinder * c->geometry.heads + head) * c->geometry.sectors * c->geometry.sector_size; }

#endif  // DOS64_DISKCOPY_DISK_H