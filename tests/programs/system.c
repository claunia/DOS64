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
 * @file system.c
 * @brief Checks the version, drive, memory and time syscalls; the failure mask goes to AUX.
 *
 * It leaves a block allocated, which the kernel must free when the program ends.
 */

#include "dos64.h"

int main(dos64_pib *pib)
{
    int failed = 0;

    (void)pib;

    if(DOS64_CALL0(DOS64_SYS_VERSION) != DOS64_RELEASE(0, 1, 0)) failed |= 1 << 0;

    // Drives.
    dos64_drive_info info;

    if(DOS64_CALL0(DOS64_SYS_GET_DRIVE) != 2) failed |= 1 << 1;
    if(DOS64_CALL1(DOS64_SYS_SET_DRIVE, 20) != 26 || DOS64_CALL0(DOS64_SYS_GET_DRIVE) != 2) failed |= 1 << 2;

    // The boot disk: the USB image's exFAT, or a FAT16 disk.
    if(DOS64_CALL2(DOS64_SYS_DRIVE_INFO, 0, &info) != 0 ||
       (test_strcmp(info.filesystem, "exFAT") && test_strcmp(info.filesystem, "FAT16")) ||
       test_strcmp(info.label, "DOS64") || info.free_clusters >= info.clusters || info.kind != DOS64_DRIVE_FIXED)
        failed |= 1 << 3;

    // FAT keeps labels in capitals, exFAT as they were written.
    int exfat = !test_strcmp(info.filesystem, "exFAT");

    if(DOS64_CALL2(DOS64_SYS_DRIVE_INFO, 26, &info) != -DOS64_E_INVALID_DRIVE) failed |= 1 << 4;
    if(DOS64_CALL2(DOS64_SYS_SET_LABEL, 3, "Test Label") != 0 || DOS64_CALL2(DOS64_SYS_DRIVE_INFO, 3, &info) != 0 ||
       test_strcmp(info.label, exfat ? "Test Label" : "TEST LABEL"))
        failed |= 1 << 5;
    if(DOS64_CALL2(DOS64_SYS_SET_LABEL, 0, "DOS64") != 0) failed |= 1 << 5;

    // Memory: blocks of whole pages, zeroed, resized in place.
    uint8_t *block = (uint8_t *)DOS64_CALL2(DOS64_SYS_ALLOCATE, 100000, 0);

    if((int64_t)block <= 0) return test_report("SYSTEM.EXE", failed | 1 << 6);

    for(int i = 0; i < 100000; i++)
        if(block[i]) failed |= 1 << 7;

    for(int i = 0; i < 100000; i++) block[i] = (uint8_t)i;

    if(DOS64_CALL1(DOS64_SYS_QUERY, block) != 102400) failed |= 1 << 8;
    if(DOS64_CALL2(DOS64_SYS_RESIZE, block, 200000) != 0 || DOS64_CALL1(DOS64_SYS_QUERY, block) != 200704)
        failed |= 1 << 9;

    block[199999] = 1;

    if(DOS64_CALL1(DOS64_SYS_FREE, block) != 0) failed |= 1 << 10;
    if(DOS64_CALL1(DOS64_SYS_FREE, block) != -DOS64_E_INVALID_BLOCK) failed |= 1 << 11;
    if(DOS64_CALL1(DOS64_SYS_QUERY, 0) < 1 << 20) failed |= 1 << 12;
    if(DOS64_CALL1(DOS64_SYS_FREE, pib) != -DOS64_E_INVALID_BLOCK) failed |= 1 << 13;

    // Executable memory runs code written into it.
    uint8_t *code = (uint8_t *)DOS64_CALL2(DOS64_SYS_ALLOCATE, 16, DOS64_MEMORY_EXECUTE);

    if((int64_t)code <= 0)
        failed |= 1 << 14;
    else
    {
        static const uint8_t answer[] = {0xB8, 0x2A, 0x00, 0x00, 0x00, 0xC3};  // mov eax, 42; ret

        for(unsigned i = 0; i < sizeof(answer); i++) code[i] = answer[i];

        if(((int (*)(void))(uintptr_t)code)() != 42) failed |= 1 << 15;
    }

    // Left allocated on purpose.
    DOS64_CALL2(DOS64_SYS_ALLOCATE, 1 << 20, 0);

    // Time.
    int64_t    start = DOS64_CALL0(DOS64_SYS_TICKS);
    dos64_time now;

    DOS64_CALL1(DOS64_SYS_SLEEP, 100);

    if(DOS64_CALL0(DOS64_SYS_TICKS) - start < 100) failed |= 1 << 16;
    if(DOS64_CALL1(DOS64_SYS_GET_TIME, &now) != 0 || now.year < 2026 || !now.month || !now.day) failed |= 1 << 17;

    now.month = 13;

    if(DOS64_CALL1(DOS64_SYS_SET_TIME, &now) != -DOS64_E_INVALID_DATA) failed |= 1 << 18;

    return test_report("SYSTEM.EXE", failed);
}