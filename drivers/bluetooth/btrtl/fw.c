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
 * @file fw.c
 * @brief BTRTL.SYS's firmware files, without the controller (D377).
 *
 * Written from FreeBSD's rtlbtfw (usr.sbin/bluetooth/rtlbtfw/rtlbt_fw.c, BSD-2-Clause, Copyright (c) 2013 Adrian
 * Chadd, (c) 2019 Vladimir Kondratyev, (c) 2023 Future Crew LLC): its table of chips and project IDs, and the layouts
 * it reads. A file of the first format, "Realtech", holds a patch for each ROM version: the chips' IDs (the ROM
 * version plus one), then their lengths, then their offsets, and the patch's last four bytes are replaced by the
 * file's version. One of the second, "RTBTCore", holds sections of subsections, each for a ROM version (its "eco",
 * plus one) with a priority: the patch is those of the chip's ROM version, by their priority. Both end with the
 * extension's signature and, before it, instructions read backwards, one of which, 00h, gives the project ID.
 */

#include "fw.h"

typedef struct
{
    const uint8_t *data;
    uint32_t       length;
    uint8_t        priority;
} subsection;

#define SUBSECTIONS 64

#define SECTION_SNIPPETS 0x01
#define SECTION_DUMMY    0x02
#define SECTION_SECURITY 0x03

static const btrtl_chip chips[] = {
    {0x1200, 0x000B, 0x06,                 0,   "rtl8723a",    "_fw.bin"},
    {0x8723, 0x000B, 0x06,                 0,   "rtl8723b",    "_fw.bin"},
    {0x8723, 0x000D, 0x08, BTRTL_CHIP_CONFIG,   "rtl8723d",    "_fw.bin"},
    {0x8821, 0x000A, 0x06,                 0,   "rtl8821a",    "_fw.bin"},
    {0x8821, 0x000C, 0x08,                 0,   "rtl8821c",    "_fw.bin"},
    {0x8761, 0x000A, 0x06,                 0,   "rtl8761a",    "_fw.bin"},
    {0x8761, 0x000B, 0x0A,                 0,  "rtl8761bu",    "_fw.bin"},
    {0x8822, 0x000C, 0x0A,                 0,  "rtl8822cu",    "_fw.bin"},
    {0x8822, 0x000B, 0x07, BTRTL_CHIP_CONFIG,   "rtl8822b",    "_fw.bin"},
    {0x8852, 0x000A, 0x0B,                 0,  "rtl8852au",    "_fw.bin"},
    {0x8852, 0x000B, 0x0B,                 0,  "rtl8852bu",    "_fw.bin"},
    {0x8852, 0x000C, 0x0C,                 0,  "rtl8852cu", "_fw_v2.bin"},
    {0x8851, 0x000B, 0x0C,                 0,  "rtl8851bu",    "_fw.bin"},
    {0x8922, 0x000A, 0x0C,                 0,  "rtl8922au",    "_fw.bin"},
    {0x8852, 0x0087, 0x0C,                 0, "rtl8852btu",    "_fw.bin"},
};

/// The LMP subversions of the chips the project IDs of a file's instructions name.
static const uint16_t projects[] = {
    [0] = 0x1200,  [1] = 0x8723,  [2] = 0x8821,  [3] = 0x8761,  [7] = 0x8703,  [8] = 0x8822,
    [9] = 0x8723,  [10] = 0x8821, [13] = 0x8822, [14] = 0x8761, [18] = 0x8852, [19] = 0x8723,
    [20] = 0x8852, [25] = 0x8852, [33] = 0x8822, [36] = 0x8851, [44] = 0x8922, [47] = 0x8852,
};

static const uint8_t signature_v1[8] = {'R', 'e', 'a', 'l', 't', 'e', 'c', 'h'};
static const uint8_t signature_v2[8] = {'R', 'T', 'B', 'T', 'C', 'o', 'r', 'e'};
static const uint8_t extension[4]    = {0x51, 0x04, 0xFD, 0x77};

#define HEADER_V1 14  ///< The signature, the version (4 bytes) and the patches' count (2).
#define HEADER_V2 20  ///< The signature, the version (8 bytes) and the sections' count (4).

static uint16_t le16(const uint8_t *p) { return (uint16_t)(p[0] | p[1] << 8); }

static uint32_t le32(const uint8_t *p)
{ return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24; }

static bool same(const uint8_t *a, const uint8_t *b, size_t length)
{
    for(size_t i = 0; i < length; i++)
        if(a[i] != b[i]) return false;

    return true;
}

const btrtl_chip *btrtl_find_chip(uint16_t lmp_subversion, uint16_t hci_revision, uint8_t hci_version)
{
    for(size_t i = 0; i < sizeof(chips) / sizeof(chips[0]); i++)
        if(chips[i].lmp_subversion == lmp_subversion && chips[i].hci_revision == hci_revision &&
           chips[i].hci_version == hci_version)
            return &chips[i];

    return NULL;
}

btrtl_format btrtl_file_format(const uint8_t *file, size_t size, uint16_t *lmp_subversion)
{
    btrtl_format format;
    size_t       header;

    if(size >= 8 && same(file, signature_v1, 8))
    {
        format = BTRTL_FORMAT_V1;
        header = HEADER_V1;
    }
    else if(size >= 8 && same(file, signature_v2, 8))
    {
        format = BTRTL_FORMAT_V2;
        header = HEADER_V2;
    }
    else
        return BTRTL_FORMAT_UNKNOWN;

    if(size < header + sizeof(extension) + 4 || !same(file + size - sizeof(extension), extension, sizeof(extension)))
        return BTRTL_FORMAT_UNKNOWN;

    // The instructions, read backwards from the extension's signature: their code, their length, their data.
    size_t at = size - sizeof(extension);

    while(at >= header + 2)
    {
        uint8_t code = file[at - 1], length = file[at - 2];

        if(at - 2 < header + length) break;

        at -= 2 + (size_t)length;

        if(code == 0x00)
        {
            if(length != 1 || file[at] >= sizeof(projects) / sizeof(projects[0]) || !projects[file[at]]) break;

            *lmp_subversion = projects[file[at]];
            return format;
        }

        if(code == 0xFF) break;
    }

    return BTRTL_FORMAT_UNKNOWN;
}

static long patch_v1(const uint8_t *file, size_t file_size, uint8_t rom_version, uint8_t *out, size_t size)
{
    uint16_t count = le16(file + 12);

    if(file_size < HEADER_V1 + sizeof(extension) + 4 + 8 * (size_t)count) return BTRTL_E_FORMAT;

    const uint8_t *ids = file + HEADER_V1;

    for(uint16_t i = 0; i < count; i++)
    {
        if(le16(ids + 2 * i) != rom_version + 1) continue;

        uint16_t length = le16(ids + 2 * ((size_t)count + i));
        uint32_t offset = le32(ids + 4 * ((size_t)count + i));

        if(length < 4 || (size_t)offset + length > file_size || length > size) return BTRTL_E_FORMAT;

        // The patch, its last four bytes the file's version.
        for(uint16_t k = 0; k < length - 4; k++) out[k] = file[offset + k];

        for(int k = 0; k < 4; k++) out[length - 4 + k] = file[8 + k];

        return length;
    }

    return BTRTL_E_NO_ROM;
}

/** Adds the subsections of a section for @p rom_version to @p list: false when the list is full. */
static bool section_v2(const uint8_t *data, uint32_t length, uint32_t opcode, uint8_t rom_version, uint8_t key_id,
                       subsection *list, int *count)
{
    if(length < 4) return true;

    uint16_t number = le16(data);
    uint32_t at     = 4;

    for(uint16_t i = 0; i < number; i++)
    {
        if(length - at < 8) break;

        const uint8_t *header = data + at;
        uint32_t       size   = le32(header + 4);

        at += 8;

        if(length - at < size) break;

        const uint8_t *payload = data + at;

        at += size;

        if(header[0] != rom_version + 1) continue;

        // The security header of the chip's key, alone: the first of them ends the section.
        if(opcode == SECTION_SECURITY)
        {
            if(header[2] == key_id) break;

            continue;
        }

        if(*count == SUBSECTIONS) return false;

        list[(*count)++] = (subsection){.data = payload, .length = size, .priority = header[1]};
    }

    return true;
}

static long patch_v2(const uint8_t *file, size_t file_size, uint8_t rom_version, uint8_t key_id, uint8_t *out,
                     size_t size)
{
    subsection list[SUBSECTIONS];
    int        count = 0;

    // The last seven bytes are the project ID's instruction and the extension's signature.
    size_t   end      = file_size - 7;
    uint32_t sections = le32(file + 16);
    size_t   at       = HEADER_V2;

    for(uint32_t i = 0; i < sections; i++)
    {
        if(end - at < 8) break;

        uint32_t opcode = le32(file + at), length = le32(file + at + 4);

        at += 8;

        if(end - at < length) break;

        const uint8_t *data = file + at;

        at += length;

        if(opcode == SECTION_SECURITY && key_id == 0) continue;

        if(opcode == SECTION_SNIPPETS || opcode == SECTION_DUMMY || opcode == SECTION_SECURITY)
            if(!section_v2(data, length, opcode, rom_version, key_id, list, &count)) return BTRTL_E_FORMAT;
    }

    if(!count) return BTRTL_E_NO_ROM;

    // By priority, the lowest first; of one priority, the last in the file first, as rtlbtfw orders them.
    size_t length = 0;

    for(int priority = 0; priority < 256; priority++)
        for(int i = count - 1; i >= 0; i--)
        {
            if(list[i].priority != priority) continue;
            if(list[i].length > size - length) return BTRTL_E_FORMAT;

            for(uint32_t k = 0; k < list[i].length; k++) out[length + k] = list[i].data[k];

            length += list[i].length;
        }

    return length ? (long)length : BTRTL_E_NO_ROM;
}

long btrtl_build_patch(const uint8_t *file, size_t file_size, btrtl_format format, uint8_t rom_version, uint8_t key_id,
                       uint8_t *out, size_t size)
{
    if(format == BTRTL_FORMAT_V1 && file_size >= HEADER_V1) return patch_v1(file, file_size, rom_version, out, size);

    if(format == BTRTL_FORMAT_V2 && file_size >= HEADER_V2 + 7)
        return patch_v2(file, file_size, rom_version, key_id, out, size);

    return BTRTL_E_FORMAT;
}

bool btrtl_fragment(size_t length, size_t n, uint8_t *index, size_t *offset, uint8_t *bytes)
{
    size_t count = (length + BTRTL_FRAGMENT - 1) / BTRTL_FRAGMENT;

    if(n >= count) return false;

    *index  = (uint8_t)(n <= 0x7F ? n : (n - 0x80) % 0x7F + 1);
    *offset = n * BTRTL_FRAGMENT;
    *bytes  = (uint8_t)(length - *offset < BTRTL_FRAGMENT ? length - *offset : BTRTL_FRAGMENT);

    if(n == count - 1) *index |= 0x80;

    return true;
}