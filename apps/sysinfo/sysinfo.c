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
 * @file sysinfo.c
 * @brief SYSINFO: DOS64's MSD, telling all about the computer and the system, on screens or in a report.
 *
 *     SYSINFO [/B]
 *     SYSINFO /R[:file]
 *
 * The pages are documents (doc.c) that the screens (ui.c) show and the report writes, the same text in both. The PCI
 * and USB names come from SYSINFO.IDS beside SYSINFO.EXE (D199).
 */

#include <stdio.h>
#include <string.h>

#include <dos64/dos64.h>

#include "sysinfo.h"

#define REPORT_WIDTH 79

const page pages[] = {
    {               "Summary",     page_summary},
    {                 "DOS64",       page_dos64},
    {                "Drives",      page_drives},
    {  "Drivers and programs",     page_drivers},
    {           "Environment", page_environment},
    {         "Startup files",     page_startup},
    {             "Processor",   page_processor},
    {    "Processor features",    page_features},
    {                "Memory",      page_memory},
    {"Mainboard and firmware",       page_board},
    {                "SMBIOS",      page_smbios},
    {                  "ACPI",        page_acpi},
    {                   "PCI",         page_pci},
    {                   "USB",         page_usb},
    {               "Storage",     page_storage},
    {                 "Video",       page_video},
    {                 "Sound",       page_sound},
    {               "Network",     page_network},
    {                 "Ports",       page_ports},
    {    "Keyboard and mouse",       page_input},
    {   "Processor benchmark",   page_cpu_bench},
    {        "Disk benchmark",  page_disk_bench},
};

const unsigned page_count = sizeof(pages) / sizeof(pages[0]);

ids *sysinfo_names;

bool sysinfo_report(const char *path)
{
    FILE *f = fopen(path, "w");

    if(!f) return false;

    dos64_time now;

    fprintf(f, "SYSINFO report");

    if(dos64_get_time(&now) >= 0)
        fprintf(f, ", %04u-%02u-%02u %02u:%02u", now.year, now.month, now.day, now.hour, now.minute);

    fprintf(f, "\n");

    for(unsigned p = 0; p < page_count; p++)
    {
        doc       d;
        doc_lines lines;
        char      rule[REPORT_WIDTH + 1];

        memset(rule, '=', REPORT_WIDTH);
        rule[REPORT_WIDTH] = '\0';
        fprintf(f, "\n%s\n%s\n%s\n\n", rule, pages[p].name, rule);

        doc_init(&d);
        pages[p].collect(&d);
        doc_layout(&d, REPORT_WIDTH, &lines);

        for(size_t i = 0; i < lines.count; i++)
        {
            fprintf(f, "%s\n", lines.lines[i].text);

            // A heading underlined.
            if(lines.lines[i].kind == LINE_HEADING)
            {
                size_t n = strlen(lines.lines[i].text);

                for(size_t k = 0; k < n; k++) fputc('-', f);

                fputc('\n', f);
            }
        }

        doc_lines_free(&lines);
        doc_free(&d);
    }

    return fclose(f) == 0;
}

/** SYSINFO.IDS, beside SYSINFO.EXE. */
static void open_names(void)
{
    const char *program = dos64_get_pib()->program;
    const char *slash   = program ? strrchr(program, '\\') : NULL;
    char        path[512];

    snprintf(path, sizeof(path), "%.*sSYSINFO.IDS", slash ? (int)(slash - program + 1) : 0, program ? program : "");
    sysinfo_names = ids_open(path);
}

static void usage(void)
{
    printf("Tells all about the computer and DOS64.\n\n"
           "SYSINFO [/B]\n"
           "SYSINFO /R[:file]\n\n"
           "  /B        Uses the colours of a monochrome screen.\n"
           "  /R[:file] Writes every page into a report, SYSINFO.TXT when no file is\n"
           "            given, without showing the screens.\n");
}

int main(int argc, char **argv)
{
    bool        mono   = false;
    const char *report = NULL;

    for(int i = 1; i < argc; i++)
    {
        const char *a = argv[i];

        if(!strcmp(a, "/?"))
        {
            usage();
            return 0;
        }
        else if(!dos64_stricmp(a, "/B"))
            mono = true;
        else if(!dos64_strnicmp(a, "/R", 2) && (!a[2] || a[2] == ':'))
            report = a[2] == ':' && a[3] ? a + 3 : "SYSINFO.TXT";
        else
        {
            printf("Invalid switch - %s\n", a);
            return 1;
        }
    }

    open_names();

    int code;

    if(report)
    {
        printf("Writing the report...\n");
        code = sysinfo_report(report) ? 0 : 1;
        printf(code ? "%s cannot be written.\n" : "The report is written in %s.\n", report);
    }
    else
        code = sysinfo_ui(mono);

    ids_close(sysinfo_names);
    return code;
}