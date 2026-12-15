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
 * @file uefivar.c
 * @brief Checks the UEFI variable syscalls; the failure mask goes to AUX.
 */

#include "dos64.h"

static const dos64_guid test_guid = {
    0x6446F9D3, 0x3DB2, 0x4E14, {0x9C, 0x2A, 0x64, 0x6F, 0x73, 0x36, 0x34, 0x01}
};
static const dos64_guid global_guid = {
    0x8BE4DF61, 0x93CA, 0x11D2, {0xAA, 0x0D, 0x00, 0xE0, 0x98, 0x03, 0x2B, 0x8C}
};

static int same_guid(const dos64_guid *a, const dos64_guid *b)
{
    const uint8_t *x = (const uint8_t *)a, *y = (const uint8_t *)b;

    for(unsigned i = 0; i < sizeof(*a); i++)
        if(x[i] != y[i]) return 0;

    return 1;
}

int main(dos64_pib *pib)
{
    int     failed = 0;
    char    data[16];
    int64_t all = DOS64_UEFI_NON_VOLATILE | DOS64_UEFI_BOOT_SERVICE | DOS64_UEFI_RUNTIME;

    (void)pib;

    if(dos64_call(DOS64_SYS_UEFI_SET_VARIABLE, (uint64_t)"DOS64Test", (uint64_t)&test_guid, all, (uint64_t)"hello", 5,
                  0) != 0)
        failed |= 1 << 0;
    if(DOS64_CALL4(DOS64_SYS_UEFI_GET_VARIABLE, "DOS64Test", &test_guid, data, sizeof(data)) != 5 || data[0] != 'h' ||
       data[4] != 'o')
        failed |= 1 << 1;
    if(DOS64_CALL4(DOS64_SYS_UEFI_GET_VARIABLE, "DOS64Test", &test_guid, data, 2) != -DOS64_E_BUFFER_TOO_SMALL)
        failed |= 1 << 2;

    // Every variable, among them this one and the firmware's boot order.
    char       name[256] = "";
    dos64_guid guid      = {0, 0, 0, {0}};
    int        seen_test = 0, seen_order = 0, count = 0;

    while(DOS64_CALL3(DOS64_SYS_UEFI_NEXT_VARIABLE, name, sizeof(name), &guid) > 0 && count < 1000)
    {
        count++;

        if(!test_strcmp(name, "DOS64Test") && same_guid(&guid, &test_guid)) seen_test = 1;
        if(!test_strcmp(name, "BootOrder") && same_guid(&guid, &global_guid)) seen_order = 1;
    }

    if(!seen_test) failed |= 1 << 3;
    if(!seen_order) failed |= 1 << 4;

    // Deleting.
    if(dos64_call(DOS64_SYS_UEFI_SET_VARIABLE, (uint64_t)"DOS64Test", (uint64_t)&test_guid, all, 0, 0, 0) != 0)
        failed |= 1 << 5;
    if(DOS64_CALL4(DOS64_SYS_UEFI_GET_VARIABLE, "DOS64Test", &test_guid, data, sizeof(data)) != -DOS64_E_FILE_NOT_FOUND)
        failed |= 1 << 6;

    return test_report("UEFIVAR.EXE", failed);
}