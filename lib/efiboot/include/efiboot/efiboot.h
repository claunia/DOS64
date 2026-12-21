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
 * @file efiboot.h
 * @brief UEFI boot entries, which SYS and SETUP make: a volume's Boot#### load option, BootOrder, and listing them;
 * the loader and the files beside it, as LOADER.INI, which CONFIGURE changes.
 */

#ifndef DOS64_EFIBOOT_EFIBOOT_H
#define DOS64_EFIBOOT_EFIBOOT_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include <dos64.h>
#include <ioctl.h>

/// Where the firmware looks for a loader of its own accord, as it starts removable media: DOS64's loader goes there.
#define EFIBOOT_LOADER_PATH "\\EFI\\BOOT\\BOOTX64.EFI"

/// Where DOS64's loader goes instead on an EFI System partition whose \EFI\BOOT holds another system's loader.
#define EFIBOOT_OWN_LOADER_PATH "\\EFI\\DOS64\\BOOTX64.EFI"

/** The partition a boot entry points to. */
typedef struct
{
    uint32_t number;  ///< As UEFI numbers it: MBR primary 1-4 and logical from 5, or the GPT entry.
    uint64_t first, sectors;
    uint8_t  signature[16];  ///< The MBR disk signature, in the first four bytes, or the partition's GPT GUID.
    bool     gpt;
    bool     own_directory;  ///< The loader is EFIBOOT_OWN_LOADER_PATH, else EFIBOOT_LOADER_PATH.
} efiboot_partition;

/** Whether @p data, a loader, is DOS64's: it reads \EFI\DOS64\LOADER.INI, which no other system's loader names. */
bool efiboot_is_dos64_loader(const uint8_t *data, size_t size);

/**
 * Creates the Boot#### entry starting DOS64 from the loader on @p where, or updates the one there is, with
 * @p description; it goes first in BootOrder with @p make_default, else last when new. Its number goes to @p number.
 */
bool efiboot_install(const efiboot_partition *where, const char *description, bool make_default, uint16_t *number);

/** Moves Boot@p number to the front of BootOrder. False when there is no such entry. */
bool efiboot_set_default(uint16_t number);

/** Lists the boot entries in BootOrder's order. */
void efiboot_list(void);

// ----- The loader on the EFI System partition

/**
 * Finds the partition of disk @p disk (DOS64_DISK_FIRST and up) starting at @p first, or with @p first 0 its EFI System
 * partition, for its boot entry; its disk's sector size in @p sector_size. False when there is none.
 */
bool efiboot_find_partition(uint8_t disk, uint64_t first, efiboot_partition *where, uint32_t *sector_size);

/**
 * Reads DOS64's loader from the EFI System partition @p esp of @p disk, from malloc: EFIBOOT_OWN_LOADER_PATH, else
 * EFIBOOT_LOADER_PATH when it is DOS64's. NULL when it cannot.
 */
uint8_t *efiboot_read_loader(uint8_t disk, const efiboot_partition *esp, uint32_t sector_size, size_t *size);

/**
 * Writes the loader on the EFI System partition @p esp of @p disk, formatting it first when it holds no file system:
 * as EFIBOOT_LOADER_PATH, or as EFIBOOT_OWN_LOADER_PATH when EFIBOOT_LOADER_PATH is another system's, which stays.
 * Which one in @p own_directory, when not NULL.
 */
bool efiboot_write_loader(uint8_t disk, const efiboot_partition *esp, uint32_t sector_size, const uint8_t *loader,
                          size_t size, bool *own_directory);

typedef enum
{
    EFIBOOT_OK,
    EFIBOOT_NOT_A_DRIVE,  ///< The drive is no volume of a disk DOS64 can read.
    EFIBOOT_NEEDS_ESP,    ///< An exFAT drive, on a disk without an EFI System partition: FDISK /ESP makes one.
    EFIBOOT_LOADER,       ///< The loader could not be written.
    EFIBOOT_ENTRY         ///< The UEFI boot entry could not be written.
} efiboot_status;

/** What efiboot_place did. */
typedef struct
{
    bool     esp;        ///< The loader is on the disk's EFI System partition, else in the drive's \EFI\BOOT.
    bool     own;        ///< On the EFI System partition, in \EFI\DOS64, as \EFI\BOOT has another system's.
    bool     unchanged;  ///< The EFI System partition had this loader already, and was not written.
    bool     entry;      ///< A boot entry was made or updated.
    uint16_t number;     ///< Its number, Boot####.
    char     description[80];
} efiboot_placed;

/**
 * Puts @p loader where the firmware starts it for drive @p drive, DOS64's system drive: on its disk's EFI System
 * partition, in \EFI\BOOT or, when that holds another system's loader, \EFI\DOS64; or in the drive's own \EFI\BOOT
 * when the disk has none and the drive is FAT. With @p boot_entry, makes or
 * updates the drive's UEFI boot entry, "DOS64 (label)", first in BootOrder with @p make_default, else where it is, or
 * last when new. A disk without a partition table gets no entry.
 */
efiboot_status efiboot_place(char drive, const uint8_t *loader, size_t size, bool boot_entry, bool make_default,
                             efiboot_placed *placed);

// ----- Other files beside the loader

/**
 * Reads @p path, as \EFI\DOS64\LOADER.INI, from the volume the firmware started the loader from (D262): through its
 * drive when it has a letter, else straight from its disk, as the EFI System partition has none. From malloc, its size
 * in @p size; NULL when it is not there.
 */
uint8_t *efiboot_read_file(const char *path, size_t *size);

/** Writes @p path where efiboot_read_file() reads it, making its directories. */
bool efiboot_write_file(const char *path, const uint8_t *data, size_t size);

#endif  // DOS64_EFIBOOT_EFIBOOT_H