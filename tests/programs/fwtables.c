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
 * @file fwtables.c
 * @brief Checks DOS64_SYS_SMBIOS and DOS64_SYS_ACPI_TABLE (D200): the SMBIOS entry point and structure table, whose
 * structures must walk to the end-of-table one, and the ACPI tables, the root first, each whose checksum must add up,
 * with an FACP and a DSDT among them. The failure mask goes to AUX.
 */

#include <stdbool.h>

#include "dos64.h"

static uint8_t table[256 * 1024];

static int sum(const uint8_t *p, uint32_t length)
{
    uint8_t s = 0;

    for(uint32_t i = 0; i < length; i++) s += p[i];

    return s;
}

int main(dos64_pib *pib)
{
    int               failed = 0;
    dos64_smbios_info smbios;

    (void)pib;

    // SMBIOS: a version, an entry point, and structures to the type 127 that ends them.
    int64_t length = DOS64_CALL3(DOS64_SYS_SMBIOS, &smbios, table, sizeof(table));

    if(length <= 0 || length > (int64_t)sizeof(table) || !smbios.major || smbios.entry[0] != '_') failed |= 1 << 0;

    bool ended = false;

    for(int64_t at = 0; !failed && at + 4 <= length;)
    {
        uint8_t type = table[at], size = table[at + 1];

        if(size < 4)
        {
            failed |= 1 << 1;
            break;
        }

        if(type == 127)
        {
            ended = true;
            break;
        }

        // Its strings follow, ended by two NULs.
        at += size;

        while(at + 1 < length && (table[at] || table[at + 1])) at++;

        at += 2;
    }

    if(!ended) failed |= 1 << 2;

    // A buffer too small still gives the whole length.
    if(DOS64_CALL3(DOS64_SYS_SMBIOS, &smbios, table, 4) != length) failed |= 1 << 3;

    // ACPI: the root table, then the others, each adding up, an FACP and a DSDT among them.
    dos64_acpi_table_info info;
    bool                  facp = false, dsdt = false;
    unsigned              index;

    for(index = 0; (length = DOS64_CALL4(DOS64_SYS_ACPI_TABLE, index, &info, table, sizeof(table))) > 0; index++)
    {
        if(length != info.length || length > (int64_t)sizeof(table)) failed |= 1 << 4;

        bool facs = info.signature[0] == 'F' && info.signature[1] == 'A' && info.signature[2] == 'C' &&
                    info.signature[3] == 'S';

        // The FACS has no checksum.
        if(!facs && sum(table, (uint32_t)length)) failed |= 1 << 5;

        if(index == 0 && !(info.signature[1] == 'S' && info.signature[2] == 'D' && info.signature[3] == 'T'))
            failed |= 1 << 6;

        facp |= info.signature[0] == 'F' && info.signature[1] == 'A' && info.signature[2] == 'C' &&
                info.signature[3] == 'P';
        dsdt |= info.signature[0] == 'D' && info.signature[1] == 'S' && info.signature[2] == 'D' &&
                info.signature[3] == 'T';
    }

    if(index < 3 || !facp || !dsdt) failed |= 1 << 7;

    if(length != -DOS64_E_NO_MORE_FILES) failed |= 1 << 8;

    return test_report("FWTABLES", failed);
}