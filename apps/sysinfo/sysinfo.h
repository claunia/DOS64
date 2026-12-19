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
 * @file sysinfo.h
 * @brief SYSINFO's pages and what they share.
 */

#ifndef DOS64_SYSINFO_SYSINFO_H
#define DOS64_SYSINFO_SYSINFO_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "cpuid.h"
#include "doc.h"
#include "ids.h"
#include "smbios.h"

/** A page: its name in the list, and what fills it. */
typedef struct
{
    const char *name;
    void (*collect)(doc *d);
} page;

extern const page     pages[];
extern const unsigned page_count;

/** The PCI and USB names, or NULL when SYSINFO.IDS cannot be read. */
extern ids *sysinfo_names;

/** The processor, decoded once. */
const cpu_info *sysinfo_cpu(void);

/** The processor's speed in MHz, measured once with its time stamp counter. */
uint32_t sysinfo_cpu_mhz(void);

/** The SMBIOS table, read once; NULL when the firmware gives none. */
const smbios_table *sysinfo_smbios(void);

/** A string field at @p offset of the first SMBIOS structure of @p type, or "". */
const char *sysinfo_smbios_string(uint8_t type, unsigned offset);

/** A hypervisor's name, from its CPUID signature, or the signature when it is not known. */
const char *sysinfo_hypervisor(const char *signature);

/** A size in bytes as people read it: "512 bytes", "4 KB", "1.5 MB", "16 GB". */
const char *sysinfo_size(uint64_t bytes, char *out, size_t size);

/** The drive DOS64 started from, as a letter: SYSINFO.EXE's own. */
char sysinfo_boot_drive(void);

void page_summary(doc *d);
void page_dos64(doc *d);
void page_drives(doc *d);
void page_drivers(doc *d);
void page_environment(doc *d);
void page_startup(doc *d);
void page_memory(doc *d);
void page_board(doc *d);
void page_smbios(doc *d);
void page_acpi(doc *d);
void page_pci(doc *d);
void page_usb(doc *d);
void page_storage(doc *d);
void page_video(doc *d);
void page_sound(doc *d);
void page_network(doc *d);
void page_ports(doc *d);
void page_input(doc *d);
void page_cpu_bench(doc *d);
void page_disk_bench(doc *d);
void page_processor(doc *d);
void page_features(doc *d);

/** Writes every page into @p path; false when it cannot be written. */
bool sysinfo_report(const char *path);

/** Runs the screens; @p mono for a monochrome screen's colours. */
int sysinfo_ui(bool mono);

#endif  // DOS64_SYSINFO_SYSINFO_H