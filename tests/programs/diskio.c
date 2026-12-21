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
 * @file diskio.c
 * @brief Checks the drive IOCTLs: disk information, sector reads and writes, volume locks; the failure mask goes to
 * AUX.
 *
 * Run from the prompt of the disk variant, with no files open on C:. The writes put back what was read.
 */

#include <ioctl.h>
#include "dos64.h"

static uint8_t disk_sector[512], volume_sector[512], again[512];

static int64_t ioctl(uint64_t drive, unsigned function, void *argument)
{ return DOS64_CALL3(DOS64_SYS_IOCTL, drive, function, argument); }

static int64_t sectors(uint64_t drive, unsigned function, uint64_t sector, void *buffer)
{
    dos64_sector_request request = {.sector = sector, .count = 1, .buffer = buffer};

    return ioctl(drive, function, &request);
}

static int same(const uint8_t *a, const uint8_t *b)
{
    for(int i = 0; i < 512; i++)
        if(a[i] != b[i]) return 0;

    return 1;
}

int main(dos64_pib *pib)
{
    int             failed = 0;
    dos64_disk_info disk, volume;

    (void)pib;

    // The first disk, and C:, its first partition.
    if(ioctl(DOS64_DISK_FIRST, DOS64_IOCTL_DISK_INFO, &disk) != 0 || test_strcmp(disk.name, "hd0") ||
       disk.sector_size != 512 || disk.first_sector != 0 || disk.disk != DOS64_DISK_FIRST)
        failed |= 1 << 0;
    if(ioctl(3, DOS64_IOCTL_DISK_INFO, &volume) != 0 || test_strcmp(volume.name, "hd0p1") ||
       volume.kind != DOS64_DRIVE_FIXED || volume.partition_number != 1 || volume.disk != DOS64_DISK_FIRST ||
       volume.first_sector == 0 || volume.first_sector + volume.sectors > disk.sectors || volume.locked)
        failed |= 1 << 1;

    // Reads: the MBR's signature, and C:'s boot sector is the disk's sector where C: starts.
    if(sectors(DOS64_DISK_FIRST, DOS64_IOCTL_READ_SECTORS, 0, disk_sector) != 0 || disk_sector[510] != 0x55 ||
       disk_sector[511] != 0xAA)
        failed |= 1 << 2;
    if(sectors(3, DOS64_IOCTL_READ_SECTORS, 0, volume_sector) != 0 ||
       sectors(DOS64_DISK_FIRST, DOS64_IOCTL_READ_SECTORS, volume.first_sector, again) != 0 ||
       !same(volume_sector, again))
        failed |= 1 << 3;

    // A volume is written only once locked.
    if(sectors(3, DOS64_IOCTL_WRITE_SECTORS, 0, volume_sector) != -DOS64_E_ACCESS_DENIED) failed |= 1 << 4;
    if(ioctl(3, DOS64_IOCTL_LOCK_VOLUME, 0) != 0) failed |= 1 << 5;

    // Locked, its files are out of reach, and its sectors are the program's.
    int64_t h = DOS64_CALL3(DOS64_SYS_OPEN, "C:\\DOS64.SYS", DOS64_OPEN_READ, 0);

    if(h >= 0)
    {
        failed |= 1 << 6;
        DOS64_CALL1(DOS64_SYS_CLOSE, h);
    }

    if(ioctl(3, DOS64_IOCTL_DISK_INFO, &volume) != 0 || !volume.locked) failed |= 1 << 7;
    if(sectors(3, DOS64_IOCTL_WRITE_SECTORS, 0, volume_sector) != 0) failed |= 1 << 8;
    if(ioctl(3, DOS64_IOCTL_UNLOCK_VOLUME, 0) != 0) failed |= 1 << 9;

    // Unlocked, the volume is mounted again.
    h = DOS64_CALL3(DOS64_SYS_OPEN, "C:\\DOS64.SYS", DOS64_OPEN_READ, 0);

    if(h < 0) failed |= 1 << 10;

    DOS64_CALL1(DOS64_SYS_CLOSE, h);

    // A disk is written without a lock, and has none to take.
    if(sectors(DOS64_DISK_FIRST, DOS64_IOCTL_WRITE_SECTORS, 0, disk_sector) != 0) failed |= 1 << 11;
    if(ioctl(DOS64_DISK_FIRST, DOS64_IOCTL_LOCK_VOLUME, 0) != -DOS64_E_INVALID_FUNCTION) failed |= 1 << 12;

    // Drives and disks that are not there.
    if(ioctl(DOS64_DISK_FIRST + 40, DOS64_IOCTL_DISK_INFO, &disk) != -DOS64_E_INVALID_DRIVE) failed |= 1 << 13;
    if(ioctl(26, DOS64_IOCTL_DISK_INFO, &disk) != -DOS64_E_INVALID_DRIVE) failed |= 1 << 14;

    return test_report("DISKIO.EXE", failed);
}