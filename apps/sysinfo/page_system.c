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
 * @file page_system.c
 * @brief SYSINFO's pages of the system: the summary, DOS64, the drives, the drivers, the environment and the startup
 * files.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <dos64/dos64.h>

#include "sysinfo.h"

const char *sysinfo_size(uint64_t bytes, char *out, size_t size)
{
    static const char *const units[] = {"bytes", "KB", "MB", "GB", "TB", "PB"};
    unsigned                 unit    = 0;
    uint64_t                 whole = bytes, tenths = 0;

    while(whole >= 1024 && unit < 5)
    {
        tenths = (whole % 1024) * 10 / 1024;
        whole /= 1024;
        unit++;
    }

    if(unit && tenths && whole < 100)
        snprintf(out, size, "%llu.%llu %s", (unsigned long long)whole, (unsigned long long)tenths, units[unit]);
    else
        snprintf(out, size, "%llu %s", (unsigned long long)whole, units[unit]);

    return out;
}

char sysinfo_boot_drive(void)
{
    const char *program = dos64_get_pib()->program;

    return program && program[0] && program[1] == ':' ? program[0] : 'C';
}

static const char *drive_kind(uint8_t kind)
{
    switch(kind)
    {
        case DOS64_DRIVE_FLOPPY:
            return "Diskette";
        case DOS64_DRIVE_FIXED:
            return "Fixed";
        case DOS64_DRIVE_CDROM:
            return "CD-ROM";
        case DOS64_DRIVE_RAM:
            return "RAM";
        case DOS64_DRIVE_NETWORK:
            return "Network";
        default:
            return "Other";
    }
}

void page_summary(doc *d)
{
    const cpu_info   *c      = sysinfo_cpu();
    dos64_memory_info memory = {.size = sizeof(memory)};
    unsigned          dos;
    int64_t           version = dos64_version(&dos);
    char              a[32], b[32];
    dos64_time        now;

    doc_heading(d, "Computer");

    // What SMBIOS calls the computer, its board and its firmware.
    const char *maker = sysinfo_smbios_string(1, 4), *product = sysinfo_smbios_string(1, 5);

    if(maker[0] || product[0]) doc_pair(d, "Computer", "%s %s", maker, product);

    if(sysinfo_smbios_string(2, 5)[0])
        doc_pair(d, "Mainboard", "%s %s", sysinfo_smbios_string(2, 4), sysinfo_smbios_string(2, 5));

    if(sysinfo_smbios_string(0, 4)[0])
        doc_pair(d, "Firmware", "%s %s, %s", sysinfo_smbios_string(0, 4), sysinfo_smbios_string(0, 5),
                 sysinfo_smbios_string(0, 8));

    doc_pair(d, "Processor", "%s", c->brand[0] ? c->brand : c->vendor);

    if(sysinfo_cpu_mhz()) doc_pair(d, "Speed", "%u MHz", sysinfo_cpu_mhz());

    if(c->cores)
    {
        unsigned threads = c->logical ? c->logical : c->cores;

        doc_pair(d, "Cores", "%u, %u thread%s", c->cores, threads, threads == 1 ? "" : "s");
    }

    if(dos64_get_memory_info(&memory) >= 0)
    {
        doc_pair(d, "Memory", "%s installed, %s free", sysinfo_size(memory.installed, a, sizeof(a)),
                 sysinfo_size(memory.free, b, sizeof(b)));
    }

    if(c->hypervisor[0]) doc_pair(d, "Virtual machine", "Yes (%s)", sysinfo_hypervisor(c->hypervisor));

    doc_heading(d, "System");

    if(version >= 0)
        doc_pair(d, "DOS64", "%lld.%lld.%lld", (long long)(version >> 16 & 0xFF), (long long)(version >> 8 & 0xFF),
                 (long long)(version & 0xFF));

    doc_pair(d, "DOS version", "%u.%02u", dos >> 8, dos & 0xFF);
    doc_pair(d, "Started from", "%c:", sysinfo_boot_drive());

    if(dos64_get_time(&now) >= 0)
        doc_pair(d, "Date and time", "%04u-%02u-%02u %02u:%02u:%02u", now.year, now.month, now.day, now.hour,
                 now.minute, now.second);

    char letters[80] = "";

    for(int drive = 1; drive <= 26; drive++)
    {
        dos64_drive_info info;

        if(dos64_get_drive_info(drive, &info) >= 0)
            snprintf(letters + strlen(letters), sizeof(letters) - strlen(letters), "%s%c:", letters[0] ? " " : "",
                     'A' + drive - 1);
    }

    doc_pair(d, "Drives", "%s", letters[0] ? letters : "None");

    if(sysinfo_names)
        doc_pair(d, "Device names", "PCI %s, USB %s", ids_pci_version(sysinfo_names), ids_usb_version(sysinfo_names));
    else
        doc_pair(d, "Device names", "SYSINFO.IDS was not found");
}

void page_dos64(doc *d)
{
    unsigned          dos;
    int64_t           version = dos64_version(&dos);
    dos64_memory_info m       = {.size = sizeof(m)};
    char              s[32];

    doc_heading(d, "DOS64");

    if(version >= 0)
        doc_pair(d, "Version", "%lld.%lld.%lld", (long long)(version >> 16 & 0xFF), (long long)(version >> 8 & 0xFF),
                 (long long)(version & 0xFF));

    doc_pair(d, "DOS version", "%u.%02u, as DOS programs see it", dos >> 8, dos & 0xFF);
    doc_pair(d, "Started from", "%c:", sysinfo_boot_drive());
    doc_pair(d, "Program", "%s", dos64_get_pib()->program);

    if(dos64_get_memory_info(&m) < 0) return;

    doc_heading(d, "Memory");
    doc_pair(d, "Installed", "%s", sysinfo_size(m.installed, s, sizeof(s)));
    doc_pair(d, "Kept by the firmware", "%s", sysinfo_size(m.firmware, s, sizeof(s)));
    doc_pair(d, "Managed by DOS64", "%s", sysinfo_size(m.total, s, sizeof(s)));
    doc_pair(d, "Free", "%s", sysinfo_size(m.free, s, sizeof(s)));
    doc_pair(d, "Largest free run", "%s", sysinfo_size(m.largest_run, s, sizeof(s)));
    doc_pair(d, "Page size", "%u bytes", m.page_size);
    doc_bar(d, "In use", m.total - m.free, m.total, "%llu%%",
            (unsigned long long)(m.total ? (m.total - m.free) * 100 / m.total : 0));

    doc_heading(d, "Memory in use");
    doc_table(d, "Use\t>Size");
    doc_row(d, "Kernel\t%s", sysinfo_size(m.kernel, s, sizeof(s)));
    doc_row(d, "Kernel heap\t%s", sysinfo_size(m.kernel_heap, s, sizeof(s)));
    doc_row(d, "Drivers\t%s", sysinfo_size(m.drivers, s, sizeof(s)));
    doc_row(d, "Programs\t%s", sysinfo_size(m.programs, s, sizeof(s)));
    doc_row(d, "Resident programs\t%s", sysinfo_size(m.resident, s, sizeof(s)));
    doc_row(d, "System\t%s", sysinfo_size(m.system, s, sizeof(s)));
}

void page_drives(doc *d)
{
    char total[32], free_space[32];

    doc_heading(d, "Drives");
    doc_table(d, "Drive\tType\tFile system\tLabel\t>Size\t>Free\t>Cluster");

    for(int drive = 1; drive <= 26; drive++)
    {
        dos64_drive_info info;

        if(dos64_get_drive_info(drive, &info) < 0) continue;

        uint64_t bytes = info.clusters * info.cluster_size, left = info.free_clusters * info.cluster_size;
        char     cluster[32];

        doc_row(d, "%c:\t%s%s\t%s\t%s\t%s\t%s\t%s", 'A' + drive - 1, drive_kind(info.kind),
                info.flags & DOS64_DRIVE_FLAG_SUBST      ? " (SUBST)"
                : info.flags & DOS64_DRIVE_FLAG_ASSIGNED ? " (ASSIGN)"
                                                         : "",
                info.filesystem[0] ? info.filesystem : "-", info.label, bytes ? sysinfo_size(bytes, total, 32) : "-",
                bytes ? sysinfo_size(left, free_space, 32) : "-",
                info.cluster_size ? sysinfo_size(info.cluster_size, cluster, 32) : "-");
    }
}

static const char *module_kind(const dos64_module_info *m)
{
    switch(m->kind)
    {
        case DOS64_MODULE_KERNEL:
            return "Kernel";
        case DOS64_MODULE_DRIVER:
            return "Driver";
        case DOS64_MODULE_DEVICE:
            return m->flags & DOS64_MODULE_BLOCK_DEVICE ? "Block device" : "Character device";
        case DOS64_MODULE_RESIDENT:
            return "Resident";
        case DOS64_MODULE_PROGRAM:
            return "Program";
        case DOS64_MODULE_DLL:
            return "DLL";
        default:
            return "?";
    }
}

void page_drivers(doc *d)
{
    dos64_module_info m;
    char              size[32];

    doc_heading(d, "Kernel, drivers and programs");
    doc_table(d, "Name\tKind\t>Size\tFrom\tArguments");

    for(uint64_t i = 0; dos64_get_module_info(i, &m) >= 0; i++)
        doc_row(d, "%s\t%s\t%s\t%s\t%s", m.name, module_kind(&m), m.bytes ? sysinfo_size(m.bytes, size, 32) : "-",
                m.path, m.arguments);
}

void page_environment(doc *d)
{
    const dos64_pib *pib = dos64_get_pib();

    doc_heading(d, "Environment");
    doc_table(d, "Name\tValue");

    for(const char *e = pib->environment; e && *e; e += strlen(e) + 1)
    {
        const char *equals = strchr(e, '=');

        if(equals)
            doc_row(d, "%.*s\t%s", (int)(equals - e), e, equals + 1);
        else
            doc_row(d, "%s\t", e);
    }

    char cwd[260];

    doc_heading(d, "Current directory");

    if(dos64_getcwd(0, cwd, sizeof(cwd)) >= 0) doc_text(d, "%s", cwd);
}

/** A text file's lines as a table of its own. */
static void file_lines(doc *d, const char *title, const char *path)
{
    FILE *f = fopen(path, "r");
    char  line[512];

    doc_heading(d, title);

    if(!f)
    {
        doc_text(d, "%s was not found.", path);
        return;
    }

    doc_table(d, path);

    while(fgets(line, sizeof(line), f))
    {
        size_t n = strlen(line);

        while(n && (line[n - 1] == '\n' || line[n - 1] == '\r')) line[--n] = '\0';

        // Tabs would split the line into cells.
        for(char *t = line; *t; t++)
            if(*t == '\t') *t = ' ';

        doc_row(d, "%s", line);
    }

    fclose(f);
}

void page_startup(doc *d)
{
    char config[32], autoexec[32];

    snprintf(config, sizeof(config), "%c:\\CONFIG.SYS", sysinfo_boot_drive());
    snprintf(autoexec, sizeof(autoexec), "%c:\\AUTOEXEC.BAT", sysinfo_boot_drive());
    file_lines(d, "CONFIG.SYS", config);
    file_lines(d, "AUTOEXEC.BAT", autoexec);
}