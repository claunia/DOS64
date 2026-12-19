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
 * @file image.h
 * @brief DISKCOPY's and DISKCOMP's disk image files: DR-DOS DISKCOPY's, the disk's sectors and a footer, and raw
 * sector images (D184).
 *
 * DR-DOS's footer is the signature "DiskImage 2.01 (C) 1990,1991 Digital Research Inc." in 51 bytes, then two copies
 * of a 184-byte record laid out as the device parameters of DOS's generic IOCTL 440Dh/60h: special functions, device
 * type, attributes, cylinders, media type, the disk's BPB, and the track layout's sector count.
 */

#ifndef DOS64_DISKCOPY_IMAGE_H
#define DOS64_DISKCOPY_IMAGE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C"
{
#endif

#define IMG_SIGNATURE 51                                ///< Bytes of the footer's signature, with its terminator.
#define IMG_RECORD    184                               ///< Bytes of each copy of the device parameters.
#define IMG_FOOTER    (IMG_SIGNATURE + 2 * IMG_RECORD)  ///< 419.

    /** A floppy disk's shape. */
    typedef struct
    {
        uint16_t cylinders;
        uint8_t  heads;
        uint8_t  sectors;  ///< Per track.
        uint16_t sector_size;
    } img_geometry;

    /** The sectors of a disk of @p g. */
    uint32_t img_sectors(const img_geometry *g);

    /**
     * Reads DR-DOS's footer, the last IMG_FOOTER bytes of a file of @p file_size bytes: false when it is not one, or
     * its geometry does not account for the rest of the file. Gives the geometry and the device type.
     */
    bool img_read_footer(const uint8_t footer[IMG_FOOTER], uint64_t file_size, img_geometry *g, uint8_t *device_type);

    /**
     * Writes DR-DOS's footer for a disk of @p g whose first sector is @p boot: the boot sector's BPB when it describes
     * the disk, a standard one for its size when it does not.
     */
    void img_write_footer(uint8_t footer[IMG_FOOTER], const img_geometry *g, uint8_t device_type, const uint8_t *boot);

    /**
     * The geometry of a raw image of @p size bytes whose first sector is @p boot: the boot sector's when its BPB
     * describes a disk of that size, else the standard format of that size. False when there is none.
     */
    bool img_guess_geometry(uint64_t size, const uint8_t *boot, img_geometry *g);

    /** The IOCTL device type of a drive of @p drive_kib (360, 1200, 720, 1440, 2880), as DR-DOS records it. */
    uint8_t img_device_type(uint16_t drive_kib);

#ifdef __cplusplus
}
#endif

#endif  // DOS64_DISKCOPY_IMAGE_H