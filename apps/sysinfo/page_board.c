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
 * @file page_board.c
 * @brief SYSINFO's pages from SMBIOS: memory, the mainboard and firmware, and every structure decoded.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <dos64/dos64.h>

#include "smbios.h"
#include "sysinfo.h"

static dos64_smbios_info entry;
static uint8_t          *table;
static smbios_table      smbios;
static bool              loaded;

const smbios_table *sysinfo_smbios(void)
{
    if(loaded) return smbios.table ? &smbios : NULL;

    loaded = true;

    int64_t length = dos64_get_smbios(&entry, NULL, 0);

    if(length <= 0 || !(table = malloc((size_t)length))) return NULL;

    if(dos64_get_smbios(&entry, table, (size_t)length) != length)
    {
        free(table);
        table = NULL;
        return NULL;
    }

    smbios = (smbios_table){table, (size_t)length, entry.major, entry.minor};
    return &smbios;
}

/** A string of the first structure of @p type, or "" when there is none. */
const char *sysinfo_smbios_string(uint8_t type, unsigned offset)
{
    const smbios_table *t = sysinfo_smbios();
    smbios_structure    s;

    if(!t || !smbios_find(t, type, &s) || offset >= s.length) return "";

    return smbios_string(&s, s.data[offset]);
}

static const char *region_name(uint32_t type)
{
    static const char *const names[] = {"Free",
                                        "RAM",
                                        "Firmware, given back",
                                        "UEFI runtime code",
                                        "UEFI runtime data",
                                        "ACPI tables",
                                        "ACPI storage",
                                        "Device memory",
                                        "Reserved",
                                        "RAM with errors",
                                        "Persistent memory",
                                        "Kernel",
                                        "Kernel stack",
                                        "Boot information",
                                        "Page tables"};

    return type < sizeof(names) / sizeof(names[0]) ? names[type] : "Other";
}

void page_memory(doc *d)
{
    dos64_memory_info  m = {.size = sizeof(m)};
    dos64_memory_range r;
    char               size[32];

    if(dos64_get_memory_info(&m) >= 0)
    {
        doc_heading(d, "Memory");
        doc_pair(d, "Installed", "%s", sysinfo_size(m.installed, size, sizeof(size)));
        doc_pair(d, "Managed by DOS64", "%s", sysinfo_size(m.total, size, sizeof(size)));
        doc_pair(d, "Free", "%s, in %u runs", sysinfo_size(m.free, size, sizeof(size)), m.free_runs);
        doc_bar(d, "In use", m.total - m.free, m.total, "%llu%%",
                (unsigned long long)(m.total ? (m.total - m.free) * 100 / m.total : 0));
    }

    // The modules, as SMBIOS tells them.
    const smbios_table *t = sysinfo_smbios();

    if(t)
    {
        smbios_structure s;
        size_t           at    = 0;
        bool             first = true;

        while(smbios_next(t, &s, &at))
        {
            if(s.type != 17 || s.length < 0x15) continue;

            if(first)
            {
                doc_heading(d, "Memory modules");
                doc_table(d, "Slot\t>Size\tType\t>Speed\tManufacturer\tPart number");
                first = false;
            }

            uint16_t v = (uint16_t)(s.data[0x0C] | s.data[0x0D] << 8);
            uint64_t bytes =
                v == 0x7FFF && s.length >= 0x20
                    ? ((uint64_t)(s.data[0x1C] | s.data[0x1D] << 8 | s.data[0x1E] << 16 | (s.data[0x1F] & 0x7F) << 24)
                       << 20)
                    : (uint64_t)(v & 0x7FFF) << (v & 0x8000 ? 10 : 20);
            static const char *const types[] = {[0x0F] = "SDRAM",  [0x12] = "DDR",    [0x13] = "DDR2",
                                                [0x18] = "DDR3",   [0x1A] = "DDR4",   [0x1B] = "LPDDR",
                                                [0x1C] = "LPDDR2", [0x1D] = "LPDDR3", [0x1E] = "LPDDR4",
                                                [0x22] = "DDR5",   [0x23] = "LPDDR5", [0x07] = "RAM"};
            uint8_t                  type    = s.data[0x12];
            const char *type_name      = type < sizeof(types) / sizeof(types[0]) && types[type] ? types[type] : "-";
            unsigned    speed          = s.data[0x15] | s.data[0x16] << 8;
            char        speed_text[16] = "-";

            if(speed && speed != 0xFFFF) snprintf(speed_text, sizeof(speed_text), "%u MT/s", speed);

            doc_row(d, "%s\t%s\t%s\t%s\t%s\t%s", smbios_string(&s, s.data[0x10]),
                    !v            ? "Empty"
                    : v == 0xFFFF ? "?"
                                  : sysinfo_size(bytes, size, sizeof(size)),
                    v ? type_name : "-", v ? speed_text : "-", s.length > 0x17 ? smbios_string(&s, s.data[0x17]) : "",
                    s.length > 0x1A ? smbios_string(&s, s.data[0x1A]) : "");
        }
    }

    doc_heading(d, "Memory map");
    doc_table(d, "Start\tEnd\t>Size\tUse");

    for(uint64_t i = 0; dos64_get_memory_map(i, &r) >= 0; i++)
        doc_row(d, "%012llX\t%012llX\t%s\t%s", (unsigned long long)r.address,
                (unsigned long long)(r.address + r.bytes - 1), sysinfo_size(r.bytes, size, sizeof(size)),
                region_name(r.type));
}

void page_board(doc *d)
{
    const smbios_table *t = sysinfo_smbios();
    smbios_structure    s;

    if(!t)
    {
        doc_heading(d, "Mainboard and firmware");
        doc_text(d, "The firmware gives no SMBIOS table.");
        return;
    }

    static const uint8_t types[] = {1, 2, 3, 0};

    for(size_t i = 0; i < sizeof(types); i++)
    {
        size_t at = 0;

        while(smbios_next(t, &s, &at))
            if(s.type == types[i]) smbios_decode(t, &s, d);
    }

    // The firmware DOS64 started from.
    doc_heading(d, "UEFI");
    doc_pair(d, "SMBIOS", "%u.%u%s", entry.major, entry.minor, entry.entry[3] == '3' ? " (64-bit entry point)" : "");
}

void page_smbios(doc *d)
{
    const smbios_table *t = sysinfo_smbios();
    smbios_structure    s;
    size_t              at = 0, count = 0;

    doc_heading(d, "SMBIOS");

    if(!t)
    {
        doc_text(d, "The firmware gives no SMBIOS table.");
        return;
    }

    while(smbios_next(t, &s, &at)) count++;

    doc_pair(d, "Version", "%u.%u.%u", entry.major, entry.minor, entry.revision);
    doc_pair(d, "Entry point", "%.*s", entry.entry[3] == '3' ? 5 : 4, (const char *)entry.entry);
    doc_pair(d, "Table address", "%012llX", (unsigned long long)entry.table_address);
    doc_pair(d, "Table size", "%u bytes", entry.table_length);
    doc_pair(d, "Structures", "%zu", count);

    for(at = 0; smbios_next(t, &s, &at);) smbios_decode(t, &s, d);
}