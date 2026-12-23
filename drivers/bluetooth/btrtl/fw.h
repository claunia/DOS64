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
 * @file fw.h
 * @brief BTRTL.SYS's firmware files, without the controller (D377): Realtek's chips, the rtl_bt patch files of the
 * "Realtech" (first) and "RTBTCore" (second) formats, and the patch a chip's ROM takes from them.
 *
 * Written from FreeBSD's rtlbtfw (usr.sbin/bluetooth/rtlbtfw, BSD-2-Clause, Vladimir Kondratyev and Future Crew LLC):
 * its table of chips, the files' layouts, and how the patch for a ROM version is cut from them.
 */

#ifndef DOS64_DRIVERS_BLUETOOTH_BTRTL_FW_H
#define DOS64_DRIVERS_BLUETOOTH_BTRTL_FW_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C"
{
#endif

#define BTRTL_READ_ROM_VERSION 0xFC6D  ///< Realtek's ROM version: the chip's cut, which chooses its patch.
#define BTRTL_READ_REGISTER    0xFC61  ///< Reads a register: the second format's key ID.
#define BTRTL_DOWNLOAD         0xFC20  ///< A fragment of the patch: its index, then up to 252 bytes.
#define BTRTL_FRAGMENT         252

#define BTRTL_CHIP_CONFIG 0x01  ///< The chip needs its config file.

#define BTRTL_E_FORMAT (-1)  ///< A file not as it should be.
#define BTRTL_E_NO_ROM (-2)  ///< The file has no patch for the chip's ROM version.

    typedef enum
    {
        BTRTL_FORMAT_UNKNOWN,
        BTRTL_FORMAT_V1,  ///< "Realtech": patches for each ROM version.
        BTRTL_FORMAT_V2,  ///< "RTBTCore": sections of subsections for each ROM version.
    } btrtl_format;

    /** A Realtek chip, as Read Local Version Information tells it. */
    typedef struct
    {
        uint16_t    lmp_subversion, hci_revision;
        uint8_t     hci_version;
        uint8_t     flags;   ///< BTRTL_CHIP_*.
        const char *name;    ///< Its files' names start so: "rtl8761bu".
        const char *suffix;  ///< Its patch file's ending: "_fw.bin", or "_fw_v2.bin".
    } btrtl_chip;

    /** The chip of a controller running its ROM's code: NULL for one not known. */
    const btrtl_chip *btrtl_find_chip(uint16_t lmp_subversion, uint16_t hci_revision, uint8_t hci_version);

    /** A patch file's format, and the LMP subversion of the chip it is for from its project ID. */
    btrtl_format btrtl_file_format(const uint8_t *file, size_t size, uint16_t *lmp_subversion);

    /**
     * Writes the patch a chip of ROM version @p rom_version takes from a file of @p format to @p out, which takes @p
     * size bytes (the file's size is always enough): its length, BTRTL_E_NO_ROM when the file has none for the version,
     * or BTRTL_E_FORMAT. @p key_id is the second format's, read from the chip, 0 when it has none.
     */
    long btrtl_build_patch(const uint8_t *file, size_t file_size, btrtl_format format, uint8_t rom_version,
                           uint8_t key_id, uint8_t *out, size_t size);

    /**
     * The fragment @p n of a patch of @p length bytes: its index byte (from 0, wrapping from 7Fh to 1, 80h added to the
     * last), its offset and its length. False past the last.
     */
    bool btrtl_fragment(size_t length, size_t n, uint8_t *index, size_t *offset, uint8_t *bytes);

#ifdef __cplusplus
}
#endif

#endif  // DOS64_DRIVERS_BLUETOOTH_BTRTL_FW_H