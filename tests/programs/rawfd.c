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
 * @file rawfd.c
 * @brief Checks the raw floppy IOCTLs on A:, a 1.44M disk in the floppy controller's drive: a sector read by its
 * ID is the one sector reads give, a track formatted with its own IDs and fill holds them, and a sector written by
 * its ID reads back; the failure mask goes to AUX.
 *
 * Run with a 1.44M disk image whose last track may be overwritten in drive A:.
 */

#include <ioctl.h>
#include "dos64.h"

#define A 1

static uint8_t by_id[512], by_number[512], pattern[512];
static uint8_t ids[18 * 4];

static int64_t ioctl(uint64_t drive, unsigned function, void *argument)
{ return DOS64_CALL3(DOS64_SYS_IOCTL, drive, function, argument); }

static int64_t raw(unsigned function, uint8_t cylinder, uint8_t head, uint8_t id, uint8_t size_code, void *buffer)
{
    dos64_raw_sector request = {.cylinder  = cylinder,
                                .head      = head,
                                .id        = id,
                                .size_code = size_code,
                                .rate      = DOS64_FLOPPY_RATE_500K,
                                .buffer    = buffer};

    return ioctl(A, function, &request);
}

static int all(const uint8_t *data, uint8_t value)
{
    for(int i = 0; i < 512; i++)
        if(data[i] != value) return 0;

    return 1;
}

static int same(const uint8_t *a, const uint8_t *b)
{
    for(int i = 0; i < 512; i++)
        if(a[i] != b[i]) return 0;

    return 1;
}

int main(dos64_pib *pib)
{
    int                  failed = 0;
    dos64_sector_request read   = {.sector = 0, .count = 1, .buffer = by_number};

    (void)pib;

    // The boot sector by its ID, cylinder 0, head 0, sector 1, is sector 0.
    if(raw(DOS64_IOCTL_FLOPPY_READ_RAW, 0, 0, 1, 2, by_id) != 0) failed |= 1 << 0;
    if(ioctl(A, DOS64_IOCTL_READ_SECTORS, &read) != 0 || !same(by_id, by_number)) failed |= 1 << 1;

    // A sector no track has is an error, not a wait.
    if(raw(DOS64_IOCTL_FLOPPY_READ_RAW, 0, 0, 0x81, 2, by_id) >= 0) failed |= 1 << 2;

    // Formatting and writing take the volume's lock.
    for(int i = 0; i < 18; i++)
    {
        ids[i * 4]     = 79;
        ids[i * 4 + 1] = 1;
        ids[i * 4 + 2] = (uint8_t)(i + 1);
        ids[i * 4 + 3] = 2;
    }

    dos64_raw_format format = {.cylinder  = 79,
                               .head      = 1,
                               .size_code = 2,
                               .sectors   = 18,
                               .gap       = 0x6C,
                               .fill      = 0xE5,
                               .rate      = DOS64_FLOPPY_RATE_500K,
                               .ids       = ids};

    if(ioctl(A, DOS64_IOCTL_FLOPPY_FORMAT_RAW, &format) != -DOS64_E_ACCESS_DENIED) failed |= 1 << 3;
    if(ioctl(A, DOS64_IOCTL_LOCK_VOLUME, 0) != 0) failed |= 1 << 4;
    if(ioctl(A, DOS64_IOCTL_FLOPPY_FORMAT_RAW, &format) != 0) failed |= 1 << 5;
    // QEMU's controller formats with zeros, whatever the fill byte.
    if(raw(DOS64_IOCTL_FLOPPY_READ_RAW, 79, 1, 5, 2, by_id) != 0 || !(all(by_id, 0xE5) || all(by_id, 0)))
        failed |= 1 << 6;

    for(int i = 0; i < 512; i++) pattern[i] = (uint8_t)(i * 7);

    if(raw(DOS64_IOCTL_FLOPPY_WRITE_RAW, 79, 1, 5, 2, pattern) != 0) failed |= 1 << 7;
    if(raw(DOS64_IOCTL_FLOPPY_READ_RAW, 79, 1, 5, 2, by_id) != 0 || !same(by_id, pattern)) failed |= 1 << 8;
    if(ioctl(A, DOS64_IOCTL_UNLOCK_VOLUME, 0) != 0) failed |= 1 << 9;

    // The disk's own sectors read as before, its format found again.
    if(ioctl(A, DOS64_IOCTL_READ_SECTORS, &read) != 0) failed |= 1 << 10;

    // Hard disks have no ID fields to read by.
    if(DOS64_CALL3(DOS64_SYS_IOCTL, DOS64_DISK_FIRST, DOS64_IOCTL_FLOPPY_READ_RAW,
                   &(dos64_raw_sector){.buffer = by_id}) != -DOS64_E_NOT_SUPPORTED)
        failed |= 1 << 11;

    return test_report("RAWFD.EXE", failed);
}