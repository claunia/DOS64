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
 * @file extents.c
 * @brief Checks DOS64_IOCTL_FILE_EXTENTS (D195): a file made in two runs, with another file between them, gives its
 * runs, and C:'s sectors there, read with the drive IOCTL, hold the file's data. The failure mask goes to AUX.
 *
 * Run from the prompt of the disk variant: it makes C:\EXT1.TMP and C:\EXT2.TMP, and deletes them.
 */

#include <ioctl.h>
#include "dos64.h"

#define DRIVE_C 3
#define CHUNK   16384

static uint8_t data[CHUNK], sector[512];

static int64_t ioctl(uint64_t handle, unsigned function, void *argument)
{ return DOS64_CALL3(DOS64_SYS_IOCTL, handle, function, argument); }

static void fill(int seed)
{
    for(int i = 0; i < CHUNK; i++) data[i] = (uint8_t)((i * 7 + seed) % 253);
}

static int64_t write_chunk(int64_t handle, int seed)
{
    fill(seed);
    return DOS64_CALL3(DOS64_SYS_WRITE, handle, data, CHUNK);
}

int main(dos64_pib *pib)
{
    int          failed = 0;
    dos64_extent runs[8];

    (void)pib;

    // EXT1.TMP's first chunk, EXT2.TMP after it, then EXT1.TMP's second chunk after both.
    int64_t one = DOS64_CALL3(DOS64_SYS_OPEN, "C:\\EXT1.TMP", DOS64_OPEN_READ_WRITE | DOS64_OPEN_CREATE, 0);
    int64_t two = DOS64_CALL3(DOS64_SYS_OPEN, "C:\\EXT2.TMP", DOS64_OPEN_READ_WRITE | DOS64_OPEN_CREATE, 0);

    if(one < 0 || two < 0 || write_chunk(one, 1) != CHUNK || DOS64_CALL1(DOS64_SYS_FLUSH, one) < 0 ||
       write_chunk(two, 2) != CHUNK || DOS64_CALL1(DOS64_SYS_FLUSH, two) < 0 || write_chunk(one, 3) != CHUNK)
        failed |= 1 << 0;

    dos64_file_extents request = {.first = 0, .max = 8, .extents = runs};

    if(ioctl((uint64_t)one, DOS64_IOCTL_FILE_EXTENTS, &request) != 0 || request.count < 2) failed |= 1 << 1;

    // Each 512-byte sector of the runs, in order, holds the file's next 512 bytes.
    uint64_t offset = 0;

    for(uint32_t r = 0; r < request.count && offset < 2 * CHUNK && !(failed & 1 << 2); r++)
        for(uint64_t s = 0; s < runs[r].count && offset < 2 * CHUNK; s++, offset += 512)
        {
            dos64_sector_request read = {.sector = runs[r].sector + s, .count = 1, .buffer = sector};

            fill(offset < CHUNK ? 1 : 3);

            if(ioctl(DRIVE_C, DOS64_IOCTL_READ_SECTORS, &read) != 0)
            {
                failed |= 1 << 2;
                break;
            }

            for(int i = 0; i < 512; i++)
                if(sector[i] != data[offset % CHUNK + (uint64_t)i])
                {
                    failed |= 1 << 3;
                    break;
                }
        }

    if(offset < 2 * CHUNK) failed |= 1 << 4;

    // Runs past the last: none.
    request.first = request.count;

    if(ioctl((uint64_t)one, DOS64_IOCTL_FILE_EXTENTS, &request) != 0 || request.count != 0) failed |= 1 << 5;

    // A device has no runs.
    if(ioctl(DOS64_STDOUT, DOS64_IOCTL_FILE_EXTENTS, &request) != -DOS64_E_INVALID_FUNCTION) failed |= 1 << 6;

    DOS64_CALL1(DOS64_SYS_CLOSE, one);
    DOS64_CALL1(DOS64_SYS_CLOSE, two);
    DOS64_CALL1(DOS64_SYS_DELETE, "C:\\EXT1.TMP");
    DOS64_CALL1(DOS64_SYS_DELETE, "C:\\EXT2.TMP");

    return test_report("EXTENTS", failed);
}