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
 * @file eltorito.c
 * @brief Reading the El Torito boot catalogue of a CD.
 *
 * The boot record volume descriptor points to the catalogue: a validation entry with a checksum, the default entry, and
 *  * sections of further entries for other platforms, each led by a section header. Section entry extensions are
 *  * skipped.
 */

#include <base/string.h>

#include <fs/eltorito.h>

#define BLOCK_SIZE       2048
#define ENTRY_SIZE       32
#define CATALOGUE_BLOCKS 4  ///< Catalogues longer than this are not read further.

#define HEADER_MORE  0x90
#define HEADER_FINAL 0x91
#define EXTENSION    0x44

static uint32_t get32(const uint8_t *p)
{ return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24; }

static uint16_t get16(const uint8_t *p) { return (uint16_t)(p[0] | p[1] << 8); }

/** Reads 2048-byte blocks through a device with smaller sectors. */
static bool read_blocks(const fs_device *device, uint32_t block, uint32_t count, void *buffer)
{
    uint32_t per    = BLOCK_SIZE / device->sector_size;
    uint64_t sector = (uint64_t)block * per;

    if(sector + (uint64_t)count * per > device->sectors) return false;

    return device->read(device->context, sector, count * per, buffer);
}

static void store(const uint8_t *e, uint8_t platform, fs_boot_entry *entries, size_t max, size_t *count)
{
    if(*count < max)
    {
        fs_boot_entry *out = &entries[*count];

        out->platform     = platform;
        out->bootable     = e[0] == 0x88;
        out->media        = e[1] & 0x0F;
        out->load_segment = get16(e + 2);
        out->system_type  = e[4];
        out->sectors      = get16(e + 6);
        out->block        = get32(e + 8);
    }

    (*count)++;
}

/** Walks a catalogue held in @p catalogue, @p size bytes long. */
static fs_status parse(const uint8_t *catalogue, size_t size, fs_boot_entry *entries, size_t max, size_t *count)
{
    // The validation entry: header 1, key 55 AA, and 16-bit words that add up to zero.
    uint16_t sum = 0;

    for(size_t i = 0; i < ENTRY_SIZE; i += 2) sum = (uint16_t)(sum + get16(catalogue + i));

    if(catalogue[0] != 1 || catalogue[30] != 0x55 || catalogue[31] != 0xAA || sum) return FS_CORRUPT;

    store(catalogue + ENTRY_SIZE, catalogue[1], entries, max, count);

    // Sections follow until the final one.
    size_t at = 2 * ENTRY_SIZE;

    while(at + ENTRY_SIZE <= size)
    {
        const uint8_t *header = catalogue + at;

        if(header[0] != HEADER_MORE && header[0] != HEADER_FINAL) break;

        uint8_t  platform = header[1];
        uint32_t left     = get16(header + 2);

        at += ENTRY_SIZE;

        while(left && at + ENTRY_SIZE <= size)
        {
            if(catalogue[at] != EXTENSION)
            {
                store(catalogue + at, platform, entries, max, count);
                left--;
            }

            at += ENTRY_SIZE;
        }

        if(header[0] == HEADER_FINAL) break;
    }

    return FS_OK;
}

fs_status fs_eltorito_read(const fs_device *device, fs_boot_entry *entries, size_t max, size_t *count)
{
    *count = 0;

    if(!device->sector_size || device->sector_size > BLOCK_SIZE || BLOCK_SIZE % device->sector_size) return FS_NOT_FS;

    uint8_t *buffer = device->allocate(BLOCK_SIZE * CATALOGUE_BLOCKS);

    if(!buffer) return FS_NO_MEMORY;

    // The boot record is a volume descriptor of type 0 naming the El Torito specification.
    static const char system[] = "EL TORITO SPECIFICATION";
    fs_status         status   = FS_NOT_FS;
    uint32_t          location = 0;

    for(uint32_t at = 16; at < 16 + 64 && read_blocks(device, at, 1, buffer); at++)
    {
        if(base_memcmp(buffer + 1, "CD001", 5) || buffer[0] == 255) break;

        if(buffer[0] == 0 && !base_memcmp(buffer + 7, system, sizeof(system) - 1))
        {
            location = get32(buffer + 71);
            status   = FS_OK;
            break;
        }
    }

    if(status == FS_OK)
    {
        // As much of the catalogue as the disc holds, up to CATALOGUE_BLOCKS.
        uint32_t blocks = 0;

        base_memset(buffer, 0, BLOCK_SIZE * CATALOGUE_BLOCKS);

        while(blocks < CATALOGUE_BLOCKS && read_blocks(device, location + blocks, 1, buffer + blocks * BLOCK_SIZE))
            blocks++;

        status = blocks ? parse(buffer, (size_t)blocks * BLOCK_SIZE, entries, max, count) : FS_IO_ERROR;
    }

    device->free(buffer);

    return status;
}