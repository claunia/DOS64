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
 * @file eltorito.h
 * @brief Reading the El Torito boot catalogue of a CD.
 */

#ifndef DOS64_FS_ELTORITO_H
#define DOS64_FS_ELTORITO_H

#include <fs/fs.h>

#ifdef __cplusplus
extern "C"
{
#endif

#define FS_BOOT_PLATFORM_X86 0x00
#define FS_BOOT_PLATFORM_PPC 0x01
#define FS_BOOT_PLATFORM_MAC 0x02
#define FS_BOOT_PLATFORM_EFI 0xEF

#define FS_BOOT_MEDIA_NONE      0  ///< No emulation.
#define FS_BOOT_MEDIA_FLOPPY12  1  ///< 1.2 MB floppy emulation.
#define FS_BOOT_MEDIA_FLOPPY144 2  ///< 1.44 MB floppy emulation.
#define FS_BOOT_MEDIA_FLOPPY288 3  ///< 2.88 MB floppy emulation.
#define FS_BOOT_MEDIA_HARD_DISK 4  ///< Hard disk emulation.

    /** One boot image of the catalogue. */
    typedef struct
    {
        uint8_t  platform;      ///< FS_BOOT_PLATFORM_*: of the section the entry is in.
        bool     bootable;      ///< Marked bootable (0x88).
        uint8_t  media;         ///< FS_BOOT_MEDIA_*.
        uint16_t load_segment;  ///< Real mode segment to load to; 0 means the BIOS default, 0x7C0.
        uint8_t  system_type;   ///< Partition type of an emulated hard disk.
        uint16_t sectors;       ///< 512-byte sectors to load; 0 or 1 often stands for "the whole image".
        uint32_t block;         ///< First 2048-byte block of the image.
    } fs_boot_entry;

    /**
     * Reads the boot catalogue of a CD: the default entry first, then the entries of each section in order.
     * @param count Set to the number of entries found, which may exceed @p max; only @p max are stored.
     * @return FS_NOT_FS when the disc has no El Torito boot record, FS_CORRUPT when the catalogue is not valid.
     */
    fs_status fs_eltorito_read(const fs_device *device, fs_boot_entry *entries, size_t max, size_t *count);

#ifdef __cplusplus
}
#endif

#endif  // DOS64_FS_ELTORITO_H