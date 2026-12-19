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
 * @brief UEFI boot entries, which SYS and SETUP make: a volume's Boot#### load option, BootOrder, and listing them.
 */

#ifndef DOS64_EFIBOOT_EFIBOOT_H
#define DOS64_EFIBOOT_EFIBOOT_H

#include <stdbool.h>
#include <stdint.h>

#include <dos64/dos64.h>

/** The partition a boot entry points to. */
typedef struct
{
    uint32_t number;  ///< As UEFI numbers it: MBR primary 1-4 and logical from 5, or the GPT entry.
    uint64_t first, sectors;
    uint8_t  signature[16];  ///< The MBR disk signature, in the first four bytes, or the partition's GPT GUID.
    bool     gpt;
} efiboot_partition;

/**
 * Creates the Boot#### entry starting DOS64 from the loader on @p where, or updates the one there is, with
 * @p description; it goes first in BootOrder with @p make_default, else last when new. Its number goes to @p number.
 */
bool efiboot_install(const efiboot_partition *where, const char *description, bool make_default, uint16_t *number);

/** Moves Boot@p number to the front of BootOrder. False when there is no such entry. */
bool efiboot_set_default(uint16_t number);

/** Lists the boot entries in BootOrder's order. */
void efiboot_list(void);

#endif  // DOS64_EFIBOOT_EFIBOOT_H