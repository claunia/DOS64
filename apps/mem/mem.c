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
 * @file mem.c
 * @brief MEM: shows how memory is used, and the kernel, drivers, devices, resident and running programs in it.
 *
 * DOS64's memory is flat, so its own rows of the summary are the RAM DOS64 manages ("Native") and the RAM the
 * firmware keeps (D045). DOS programs, in the VDM, have conventional, upper, extended and expanded memory: MEM starts
 * the VDM to measure it (D110) and shows it as MS-DOS's rows, in the summary, /CLASSIFY and /DEBUG. The switches are
 * MS-DOS 6's: /CLASSIFY lists the modules and their sizes, /DEBUG adds the firmware's memory map, the kernel's use and
 * every block of program memory, /FREE lists the free runs, /MODULE shows one module's blocks and /PAGE pauses after
 * each screen. Everything comes from the system information syscalls, group 0x0B.
 *
 * DR DOS 6's switches are taken too, where they do not clash with MS-DOS's: /B lists the memory blocks of the kernel,
 * drivers, firmware and programs, /S the disk buffers, /M without a module name draws a map of memory, /A shows all
 * of it, /P pauses as /PAGE does and /H is /?. DR DOS's /D, which listed the device drivers, is MS-DOS's /DEBUG, which
 * lists them too.
 *
 * Novell DOS 7 and OpenDOS 7.01 added /I, which lists the devices by their names, and /HELP; their /CLASSIFY, /DEBUG
 * and /PROGRAM are MS-DOS's. Their /F, the high memory area, is MS-DOS's /FREE here, and /U, upper memory, has nothing
 * to show in DOS64.
 */

#include <ctype.h>
#include <stdarg.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <unistd.h>

#include <dos64/dos64.h>

#define MAX_MODULES 256

static bool     paging;
static unsigned screen_rows = 25, lines_shown;

static dos64_module_info modules[MAX_MODULES];
static unsigned          module_count;

/** What DOS programs get in the VDM, as it measured it when MEM started it (D110). */
static dos64_vdm_memory vdm;
static bool             vdm_known;

// ----- Output

/** Prints like printf(), pausing after each screen with /PAGE. */
static void out(const char *format, ...)
{
    char    text[512];
    va_list arguments;

    va_start(arguments, format);
    vsnprintf(text, sizeof(text), format, arguments);
    va_end(arguments);

    for(const char *p = text; *p; p++)
    {
        putchar(*p);

        if(*p != '\n' || !paging || ++lines_shown < screen_rows - 1) continue;

        printf("Press any key to continue . . .");
        fflush(stdout);
        dos64_console_read(0);
        printf("\r                               \r");
        lines_shown = 0;
    }
}

/** @p value with thousands separators, in one of a few rotating buffers. */
static const char *grouped(uint64_t value)
{
    static char buffers[8][32];
    static int  next;
    char       *text = buffers[next++ % 8];
    char        digits[24];
    int         length = snprintf(digits, sizeof(digits), "%llu", (unsigned long long)value), at = 0;

    for(int i = 0; i < length; i++)
    {
        if(i && (length - i) % 3 == 0) text[at++] = ',';

        text[at++] = digits[i];
    }

    text[at] = '\0';

    return text;
}

/** Kilobytes, rounded to the nearest, as MEM shows them. */
static uint64_t kilobytes(uint64_t bytes) { return (bytes + 512) / 1024; }

/** "  1,234,567  (1,206K)": bytes and kilobytes in a column 25 characters wide. */
static const char *size_column(uint64_t bytes)
{
    static char buffers[4][48];
    static int  next;
    char       *text = buffers[next++ % 4];
    char        k[32];

    snprintf(k, sizeof(k), "(%sK)", grouped(kilobytes(bytes)));
    snprintf(text, 48, "%14s %10s", grouped(bytes), k);

    return text;
}

// ----- What the system says

static const char *kind_name(const dos64_module_info *m)
{
    switch(m->kind)
    {
        case DOS64_MODULE_KERNEL:
            return "Kernel";
        case DOS64_MODULE_DRIVER:
            return "Driver";
        case DOS64_MODULE_DEVICE:
            return m->flags & DOS64_MODULE_BLOCK_DEVICE ? "Disk device" : "Device";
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

static const char *use_name(unsigned use)
{
    static const char *const names[] = {"System", "Program", "Environment", "Stack", "DLL", "Data", "Mapped"};

    return use < sizeof(names) / sizeof(names[0]) ? names[use] : "?";
}

static const char *region_name(uint32_t type)
{
    static const char *const names[] = {"",
                                        "Usable",
                                        "Usable (boot)",
                                        "UEFI runtime code",
                                        "UEFI runtime data",
                                        "ACPI tables",
                                        "ACPI storage",
                                        "Device memory",
                                        "Reserved",
                                        "Unusable",
                                        "Persistent",
                                        "Kernel image",
                                        "Kernel stack",
                                        "Boot information",
                                        "Page tables"};

    return type < sizeof(names) / sizeof(names[0]) ? names[type] : "Unknown";
}

static bool load_modules(void)
{
    module_count = 0;

    while(module_count < MAX_MODULES && dos64_get_module_info(module_count, &modules[module_count]) >= 0)
        module_count++;

    return module_count > 0;
}

/** Whether @p typed names module @p m: its file name, with or without the extension, case aside. */
static bool name_matches(const dos64_module_info *m, const char *typed)
{
    if(!strcasecmp(m->name, typed)) return true;

    const char *dot = strrchr(m->name, '.');

    return dot && strlen(typed) == (size_t)(dot - m->name) && !strncasecmp(m->name, typed, strlen(typed));
}

/** The module that owns blocks of process @p id: the program itself, not its DLLs. */
static const dos64_module_info *process_module(uint64_t id)
{
    for(unsigned i = 0; i < module_count; i++)
        if((modules[i].kind == DOS64_MODULE_PROGRAM || modules[i].kind == DOS64_MODULE_RESIDENT) && modules[i].id == id)
            return &modules[i];

    return NULL;
}

/** The DLL a block of process @p id holds, or NULL. */
static const dos64_module_info *dll_at(uint64_t id, uint64_t address)
{
    for(unsigned i = 0; i < module_count; i++)
        if(modules[i].kind == DOS64_MODULE_DLL && modules[i].id == id && modules[i].address == address)
            return &modules[i];

    return NULL;
}

// ----- The VDM

/**
 * Starts the VDM to measure what DOS programs get (D110): it runs Z:\\VDMMEM.COM as it would a program, which gives
 * DOS64 the figures. VDM.EXE is in the VDM directory beside MEM.EXE, or in \\DOS64\\VDM on the start-up drive.
 */
static void measure_vdm(const char *program)
{
    char        path[260];
    const char *slash = strrchr(program, '\\');

    if(slash)
        snprintf(path, sizeof(path), "%.*s\\VDM\\VDM.EXE", (int)(slash - program), program);
    else
    {
        const char *comspec = getenv("COMSPEC");
        char        drive   = comspec && isalpha((unsigned char)comspec[0]) && comspec[1] == ':' ? comspec[0] : 'C';

        snprintf(path, sizeof(path), "%c:\\DOS64\\VDM\\VDM.EXE", drive);
    }

    if(access(path, F_OK) != 0) return;

    const int64_t code = dos64_exec(path, "Z:\\VDMMEM.COM", NULL, 0);

    vdm_known = code == 0 && dos64_get_vdm_memory(&vdm) >= 0;
}

/** The name of a kind of VDM memory block, as MS-DOS's MEM /DEBUG has it. */
static const char *vdm_kind_name(unsigned kind)
{
    static const char *const names[] = {"", "System Data", "Reserved", "Program", "Environment", "Data"};

    return kind < sizeof(names) / sizeof(names[0]) ? names[kind] : "";
}

/** A VDM block's name: DOS's blocks are MSDOS's, free ones FREE, as MS-DOS's MEM shows them. */
static const char *vdm_block_name(const dos64_vdm_block *block)
{
    switch(block->kind)
    {
        case DOS64_VDM_BLOCK_FREE:
            return "FREE";
        case DOS64_VDM_BLOCK_SYSTEM:
            return "MSDOS";
        case DOS64_VDM_BLOCK_RESERVED:
            return "SYSTEM";
        default:
            return block->name[0] ? block->name : "(unknown)";
    }
}

/** The VDM's rows of the summary: DOS programs' conventional, upper, extended and expanded memory. */
static void vdm_summary(void)
{
    if(!vdm_known) return;

    const uint32_t xms_free = vdm.flags & DOS64_VDM_XMS ? vdm.xms_free : 0;

    out("\nVDM Memory Type     Total   =    Used    +    Free\n");
    out("----------------  ----------  ----------  ----------\n");
    out("Conventional      %9sK  %9sK  %9sK\n", grouped(kilobytes(vdm.conventional_total)),
        grouped(kilobytes(vdm.conventional_total - vdm.conventional_free)), grouped(kilobytes(vdm.conventional_free)));

    if(vdm.flags & DOS64_VDM_UMB)
        out("Upper             %9sK  %9sK  %9sK\n", grouped(kilobytes(vdm.upper_total)),
            grouped(kilobytes(vdm.upper_total - vdm.upper_free)), grouped(kilobytes(vdm.upper_free)));

    out("Extended (XMS)    %9sK  %9sK  %9sK\n", grouped(kilobytes(vdm.extended)),
        grouped(kilobytes(vdm.extended - xms_free)), grouped(kilobytes(xms_free)));
    out("----------------  ----------  ----------  ----------\n");

    const uint32_t low_total = vdm.conventional_total + vdm.upper_total;
    const uint32_t low_free  = vdm.conventional_free + vdm.upper_free;

    out("Total memory      %9sK  %9sK  %9sK\n", grouped(kilobytes(low_total + vdm.extended)),
        grouped(kilobytes(low_total + vdm.extended - low_free - xms_free)), grouped(kilobytes(low_free + xms_free)));
    out("Total under 1 MB  %9sK  %9sK  %9sK\n", grouped(kilobytes(low_total)), grouped(kilobytes(low_total - low_free)),
        grouped(kilobytes(low_free)));
    out("\n");

    if(vdm.flags & DOS64_VDM_EMS)
    {
        out("Total Expanded (EMS)             %9sK (%s bytes)\n", grouped(kilobytes(vdm.ems_total)),
            grouped(vdm.ems_total));
        out("Free Expanded (EMS)              %9sK (%s bytes)\n", grouped(kilobytes(vdm.ems_free)),
            grouped(vdm.ems_free));
        out("\n");
    }

    out("Largest executable program size  %9sK (%s bytes)\n", grouped(kilobytes(vdm.conventional_largest)),
        grouped(vdm.conventional_largest));

    if(vdm.flags & DOS64_VDM_UMB)
        out("Largest free upper memory block  %9sK (%s bytes)\n", grouped(kilobytes(vdm.upper_largest)),
            grouped(vdm.upper_largest));

    if(vdm.flags & DOS64_VDM_HMA)
        out("The high memory area is available: %sK free.\n", grouped(kilobytes(vdm.hma_free)));

    out("VCPI is %s; DPMI programs run %s.\n", vdm.flags & DOS64_VDM_VCPI ? "available" : "not available",
        vdm.flags & DOS64_VDM_DPMI_HOST ? "on the native host" : "fully emulated");
}

/** /CLASSIFY's modules below 1 MB in the VDM: each name's blocks in conventional and upper memory, added up. */
static void vdm_classify(void)
{
    if(!vdm_known) return;

    struct
    {
        char     name[9];
        uint32_t conventional, upper;
    } rows[64];

    unsigned        row_count = 0;
    uint32_t        in_blocks = 0;
    dos64_vdm_block block;

    for(uint64_t i = 0; row_count < 64 && dos64_get_vdm_memory_block(i, &block) >= 0; i++)
    {
        const char *name = vdm_block_name(&block);
        unsigned    r    = 0;

        if(block.kind == DOS64_VDM_BLOCK_RESERVED) continue;

        while(r < row_count && strcasecmp(rows[r].name, name)) r++;

        if(r == row_count)
        {
            snprintf(rows[r].name, sizeof(rows[r].name), "%s", name);
            rows[r].conventional = rows[r].upper = 0;
            row_count++;
        }

        // Each block's memory control block is DOS's 16 bytes before it.
        if(block.upper)
            rows[r].upper += block.bytes + 16;
        else
        {
            rows[r].conventional += block.bytes + 16;
            in_blocks += block.bytes + 16;
        }
    }

    // DOS itself has what comes before the first block: the interrupt vectors, the BIOS's data and its own.
    if(in_blocks < vdm.conventional_total)
        for(unsigned r = 0; r < row_count; r++)
            if(!strcmp(rows[r].name, "MSDOS")) rows[r].conventional += vdm.conventional_total - in_blocks;

    out("\nModules using memory below 1 MB in the VDM:\n\n");
    out("  Name           Total       Conventional      Upper Memory\n");
    out("  --------  ----------------  ----------------  ----------------\n");

    for(unsigned r = 0; r < row_count; r++)
    {
        char total[32], conventional[32], upper[32];

        snprintf(total, sizeof(total), "%s", grouped(rows[r].conventional + rows[r].upper));
        snprintf(conventional, sizeof(conventional), "%s", grouped(rows[r].conventional));
        snprintf(upper, sizeof(upper), "%s", grouped(rows[r].upper));
        out("  %-8s  %9s (%3lluK)  %9s (%3lluK)  %9s (%3lluK)\n", rows[r].name, total,
            (unsigned long long)kilobytes(rows[r].conventional + rows[r].upper), conventional,
            (unsigned long long)kilobytes(rows[r].conventional), upper, (unsigned long long)kilobytes(rows[r].upper));
    }
}

/** /DEBUG's memory control blocks of the VDM's DOS, as MS-DOS's conventional and upper memory detail. */
static void vdm_debug(void)
{
    if(!vdm_known) return;

    dos64_vdm_block block;
    bool            upper = false;

    out("\nConventional Memory Detail in the VDM:\n\n");
    out("  Segment         Total            Name         Type\n");
    out("  -------  ----------------  -----------  ----------------\n");

    for(uint64_t i = 0; dos64_get_vdm_memory_block(i, &block) >= 0; i++)
    {
        if(block.upper && !upper)
        {
            upper = true;
            out("\nUpper Memory Detail in the VDM:\n\n");
            out("  Segment         Total            Name         Type\n");
            out("  -------  ----------------  -----------  ----------------\n");
        }

        char total[32];

        snprintf(total, sizeof(total), "%s", grouped(block.bytes));
        out("   %05X   %9s (%3lluK)  %-11s  %s\n", (unsigned)block.segment + 1, total,
            (unsigned long long)kilobytes(block.bytes), vdm_block_name(&block), vdm_kind_name(block.kind));
    }
}

// ----- The reports

static void summary(const dos64_memory_info *info)
{
    uint64_t used = info->total - info->free;

    out("\nMemory Type         Total   =    Used    +    Free\n");
    out("----------------  ----------  ----------  ----------\n");
    out("Native            %9sK  %9sK  %9sK\n", grouped(kilobytes(info->total)), grouped(kilobytes(used)),
        grouped(kilobytes(info->free)));
    out("Firmware          %9sK  %9sK  %9sK\n", grouped(kilobytes(info->firmware)), grouped(kilobytes(info->firmware)),
        grouped(0));
    out("----------------  ----------  ----------  ----------\n");
    out("Total memory      %9sK  %9sK  %9sK\n", grouped(kilobytes(info->total + info->firmware)),
        grouped(kilobytes(used + info->firmware)), grouped(kilobytes(info->free)));
    out("\n");
    out("Largest executable program size  %9sK (%s bytes)\n", grouped(kilobytes(info->free)), grouped(info->free));
    out("Largest contiguous free block    %9sK (%s bytes)\n", grouped(kilobytes(info->largest_run)),
        grouped(info->largest_run));
    out("DOS64 is resident in the kernel's half of the address space.\n");
    vdm_summary();
}

/** One line of /CLASSIFY. */
static void classify_line(const char *name, const char *type, uint64_t bytes)
{ out("  %-12.12s  %-12.12s %s\n", name, type, size_column(bytes)); }

static void classify(const dos64_memory_info *info)
{
    out("\nModules using memory:\n\n");
    out("  Name          Type                    Total\n");
    out("  ------------  ------------ -------------------------\n");

    for(unsigned i = 0; i < module_count; i++)
    {
        const dos64_module_info *m = &modules[i];

        // Devices hold no memory of their own, and a DLL's is part of its program's.
        if(m->kind == DOS64_MODULE_DEVICE || m->kind == DOS64_MODULE_DLL) continue;

        classify_line(m->name, kind_name(m), m->bytes);

        if(m->kind == DOS64_MODULE_KERNEL)
        {
            classify_line("Kernel heap", "Kernel", info->kernel_heap);
            classify_line("System", "Kernel", info->system);
        }
    }

    classify_line("Firmware", "Firmware", info->firmware);
    classify_line("Free", "", info->free);
    vdm_classify();
}

static void free_list(const dos64_memory_info *info)
{
    dos64_memory_range range;

    out("\nFree Memory:\n\n");
    out("  Address                       Total\n");
    out("  ----------------  -------------------------\n");

    for(uint64_t i = 0; dos64_get_free_memory(i, &range) >= 0; i++)
        out("  %016llX  %s\n", (unsigned long long)range.address, size_column(range.bytes));

    out("                    -------------------------\n");
    out("  Total free:       %s\n", size_column(info->free));
    out("  Largest block:    %s\n", size_column(info->largest_run));
}

/** One line of the module and block list of /DEBUG and /MODULE. */
static void block_line(uint64_t address, uint64_t bytes, const char *name, const char *type)
{
    if(address)
        out("  %016llX  %s  %-12.12s  %s\n", (unsigned long long)address, size_column(bytes), name, type);
    else
        out("  %16s  %25s  %-12.12s  %s\n", "", "", name, type);
}

static void block_header(void)
{
    out("  Address                       Total            Name          Type\n");
    out("  ----------------  -------------------------  ------------  ------------\n");
}

/** The blocks of program memory process @p id owns, or the kernel's with 0. */
static uint64_t owned_blocks(uint64_t id, const char *name)
{
    dos64_memory_block block;
    uint64_t           total = 0;

    for(uint64_t i = 0; dos64_get_memory_block(i, &block) >= 0; i++)
    {
        if(block.owner != id) continue;

        const dos64_module_info *dll = block.use == DOS64_BLOCK_DLL ? dll_at(id, block.address) : NULL;

        block_line(block.address, block.bytes, dll ? dll->name : name, use_name(block.use));

        if(block.use != DOS64_BLOCK_MAPPED) total += block.bytes;
    }

    return total;
}

/** The devices the module at @p address added, under it. */
static void devices_of(uint64_t address)
{
    for(unsigned i = 0; i < module_count; i++)
        if(modules[i].kind == DOS64_MODULE_DEVICE && modules[i].address == address)
            block_line(0, 0, modules[i].name, kind_name(&modules[i]));
}

static void debug(const dos64_memory_info *info)
{
    dos64_memory_range range;

    out("\nMemory Map from the Firmware:\n\n");
    out("  Address                       Total            Type\n");
    out("  ----------------  -------------------------  ------------------\n");

    for(uint64_t i = 0; dos64_get_memory_map(i, &range) >= 0; i++)
        out("  %016llX  %s  %s\n", (unsigned long long)range.address, size_column(range.bytes),
            region_name(range.type));

    out("\nKernel Memory:\n\n");
    out("  Kernel image            %s\n", size_column(info->kernel));
    out("  Kernel heap             %s, %s bytes in use\n", size_column(info->kernel_heap),
        grouped(info->kernel_heap_used));
    out("  Drivers                 %s\n", size_column(info->drivers));
    out("  System                  %s\n", size_column(info->system));
    out("  Firmware                %s\n", size_column(info->firmware));
    out("  Installed RAM           %s\n", size_column(info->installed));
    out("  Page size               %14s\n", grouped(info->page_size));

    out("\nModules and Memory Blocks:\n\n");
    block_header();

    for(unsigned i = 0; i < module_count; i++)
    {
        const dos64_module_info *m = &modules[i];

        switch(m->kind)
        {
            case DOS64_MODULE_KERNEL:
                block_line(m->address, m->bytes, m->name, "Kernel");
                devices_of(m->address);
                owned_blocks(0, "System");
                break;
            case DOS64_MODULE_DRIVER:
                block_line(m->address, m->bytes, m->name, "Driver");
                devices_of(m->address);
                break;
            case DOS64_MODULE_RESIDENT:
            case DOS64_MODULE_PROGRAM:
                owned_blocks(m->id, m->name);
                break;
            default:
                break;
        }
    }

    out("\n  Programs                %s\n", size_column(info->programs));
    out("  Resident programs       %s\n", size_column(info->resident));
    out("  Free                    %s in %s runs\n", size_column(info->free), grouped(info->free_runs));
    vdm_debug();
}

/** Novell DOS 7's /I: the devices by their names, which need not be those of their drivers' files. */
static void devices_report(void)
{
    out("\nInstalled Devices:\n\n");
    out("  Name          Type          Added by\n");
    out("  ------------  ------------  ------------\n");

    for(unsigned i = 0; i < module_count; i++)
        if(modules[i].kind == DOS64_MODULE_DEVICE)
            out("  %-12.12s  %-12.12s  %s\n", modules[i].name, kind_name(&modules[i]), modules[i].path);
}

/** /MODULE: the blocks of every module of that name. False when there is none. */
static bool module_report(const char *name)
{
    bool found = false;

    for(unsigned i = 0; i < module_count; i++)
    {
        const dos64_module_info *m = &modules[i];

        if(!name_matches(m, name)) continue;

        found = true;

        if(m->kind == DOS64_MODULE_DEVICE)
        {
            out("\n%s is a device of %s, and uses no memory of its own.\n", m->name, m->path);
            continue;
        }

        out("\n%s is using the following memory:\n\n", m->name);
        block_header();

        uint64_t total = m->bytes;

        if(m->kind == DOS64_MODULE_PROGRAM || m->kind == DOS64_MODULE_RESIDENT)
            total = owned_blocks(m->id, m->name);
        else if(m->kind == DOS64_MODULE_DLL)
        {
            const dos64_module_info *owner = process_module(m->id);

            block_line(m->address, m->bytes, m->name, owner ? owner->name : "DLL");
        }
        else
            block_line(m->address, m->bytes, m->name, kind_name(m));

        out("                    -------------------------\n");
        out("  Total size:       %s\n", size_column(total));

        if(m->kind == DOS64_MODULE_DRIVER && m->arguments[0]) out("  Loaded as %s %s\n", m->path, m->arguments);
    }

    return found;
}

/** DR DOS's /B: the memory blocks of the kernel, the drivers, the firmware and the programs, in place of MS-DOS's
 * chain of memory control blocks. */
static void blocks_report(void)
{
    dos64_memory_range range;

    out("\nMemory Blocks (the firmware's at physical addresses):\n\n");
    block_header();

    for(unsigned i = 0; i < module_count; i++)
    {
        const dos64_module_info *m = &modules[i];

        if(m->kind == DOS64_MODULE_KERNEL || m->kind == DOS64_MODULE_DRIVER)
            block_line(m->address, m->bytes, m->name, kind_name(m));
        else if(m->kind == DOS64_MODULE_RESIDENT || m->kind == DOS64_MODULE_PROGRAM)
            owned_blocks(m->id, m->name);
    }

    owned_blocks(0, "System");

    // What the firmware keeps stands for the BIOS's areas.
    for(uint64_t i = 0; dos64_get_memory_map(i, &range) >= 0; i++)
        if(range.type >= DOS64_REGION_RUNTIME_CODE && range.type <= DOS64_REGION_ACPI_NVS)
            block_line(range.address, range.bytes, "Firmware", region_name(range.type));
}

/** DR DOS's /S: the disk buffers, BUFFERS= in CONFIG.SYS, and what each disk has in them. */
static void buffers_report(void)
{
    dos64_buffer_info info = {0};
    dos64_buffer_disk disk;

    out("\nDisk Buffers:\n\n");

    if(dos64_get_buffer_info(&info) < 0)
    {
        out("  Disk buffer information is not available\n");
        return;
    }

    out("  %s buffers of %s bytes (%sK) at physical address %016llX\n", grouped(info.buffers),
        grouped(info.buffer_bytes), grouped(kilobytes((uint64_t)info.buffers * info.buffer_bytes)),
        (unsigned long long)info.address);
    out("  %s in use, %s of them waiting to be written\n\n", grouped(info.held), grouped(info.dirty));
    out("  Disk              Drives      Sector     Buffers     Waiting\n");
    out("  ----------------  ----------  ------  ----------  ----------\n");

    for(uint64_t i = 0; dos64_get_buffer_disk(i, &disk) >= 0; i++)
        out("  %-16.16s  %-10.10s  %6u  %10s  %10s\n", disk.name, disk.drives[0] ? disk.drives : "-",
            (unsigned)disk.sector_size, disk.sector_size > info.buffer_bytes ? "unbuffered" : grouped(disk.held),
            grouped(disk.dirty));

    out("\n  Sectors read from the buffers %s, from the disks %s, written %s\n", grouped(info.hits),
        grouped(info.misses), grouped(info.writes));
}

#define MAP_COLUMNS 48
#define MAP_ROWS    16
#define MAP_FREES   1024

/** What a cell of the map shows, from the most to the least telling. */
enum
{
    CELL_FREE,
    CELL_USED,
    CELL_KERNEL,
    CELL_FIRMWARE,
    CELL_ACPI,
    CELL_DEVICE,
    CELL_NONE,
    CELL_KINDS
};

static const char cell_marks[CELL_KINDS] = {'.', '#', 'K', 'F', 'A', 'R', ' '};

static int cell_kind(uint32_t type)
{
    switch(type)
    {
        case DOS64_REGION_USABLE:
        case DOS64_REGION_RECLAIMABLE:
        case DOS64_REGION_KERNEL_STACK:
        case DOS64_REGION_BOOT_INFO:
        case DOS64_REGION_PAGE_TABLES:
            return CELL_USED;
        case DOS64_REGION_KERNEL:
            return CELL_KERNEL;
        case DOS64_REGION_RUNTIME_CODE:
        case DOS64_REGION_RUNTIME_DATA:
        case DOS64_REGION_ACPI_NVS:
            return CELL_FIRMWARE;
        case DOS64_REGION_ACPI_RECLAIMABLE:
            return CELL_ACPI;
        default:
            return CELL_DEVICE;
    }
}

/** Bytes of [@p a, @p a + @p a_bytes) inside [@p b, @p b + @p b_bytes). */
static uint64_t overlap(uint64_t a, uint64_t a_bytes, uint64_t b, uint64_t b_bytes)
{
    uint64_t start = a > b ? a : b, end = a + a_bytes < b + b_bytes ? a + a_bytes : b + b_bytes;

    return end > start ? end - start : 0;
}

/**
 * DR DOS's /M drew where RAM, ROM and expanded memory were in the first megabyte; DOS64's draws the physical memory up
 * to the end of RAM, each character a cell of it marked with what holds most of it.
 */
static void map_report(void)
{
    static dos64_memory_range frees[MAP_FREES];
    dos64_memory_range        range;
    uint64_t                  top = 0, free_count = 0;

    for(uint64_t i = 0; dos64_get_memory_map(i, &range) >= 0; i++)
        if(cell_kind(range.type) != CELL_DEVICE && range.address + range.bytes > top) top = range.address + range.bytes;

    while(free_count < MAP_FREES && dos64_get_free_memory(free_count, &frees[free_count]) >= 0) free_count++;

    uint64_t cell = (top + MAP_COLUMNS * MAP_ROWS - 1) / (MAP_COLUMNS * MAP_ROWS);

    cell = (cell + 4095) / 4096 * 4096;

    if(!cell) return;

    out("\nMemory Map:\n\n");

    for(unsigned row = 0; row < MAP_ROWS && (uint64_t)row * MAP_COLUMNS * cell < top; row++)
    {
        char line[MAP_COLUMNS + 1];

        for(unsigned column = 0; column < MAP_COLUMNS; column++)
        {
            uint64_t start = ((uint64_t)row * MAP_COLUMNS + column) * cell, bytes[CELL_KINDS] = {0};

            for(uint64_t i = 0; dos64_get_memory_map(i, &range) >= 0; i++)
                bytes[cell_kind(range.type)] += overlap(start, cell, range.address, range.bytes);

            for(uint64_t i = 0; i < free_count; i++)
            {
                uint64_t free = overlap(start, cell, frees[i].address, frees[i].bytes);

                bytes[CELL_FREE] += free;
                bytes[CELL_USED] -= free < bytes[CELL_USED] ? free : bytes[CELL_USED];
            }

            uint64_t known = 0;
            int      most  = CELL_NONE;

            for(int kind = 0; kind < CELL_NONE; kind++)
            {
                known += bytes[kind];

                if(bytes[kind] && (most == CELL_NONE || bytes[kind] > bytes[most])) most = kind;
            }

            // A cell mostly outside the map is a hole.
            if(known * 2 < cell && most != CELL_KERNEL) most = CELL_NONE;

            line[column] = cell_marks[most];
        }

        line[MAP_COLUMNS] = '\0';
        out("  %016llX  %s\n", (unsigned long long)((uint64_t)row * MAP_COLUMNS * cell), line);
    }

    out("\n  Each character is %sK of physical memory:\n", grouped(cell / 1024));
    out("  . Free  # Used  K Kernel  F Firmware  A ACPI tables  R Reserved or devices\n");
}

// ----- Switches

static void help(void)
{
    printf("Displays the amount of used and free memory in your system.\n\n"
           "MEM [/CLASSIFY | /DEBUG | /FREE | /MODULE modulename] [/PAGE]\n"
           "MEM [/A] [/B] [/I] [/S] [/M] [/P]\n\n"
           "  /CLASSIFY or /C  Classifies programs by memory usage. Lists the size of\n"
           "                   the kernel, drivers, resident and running programs.\n"
           "  /DEBUG or /D     Displays the status of all modules in memory, the\n"
           "                   firmware's memory map and the kernel's memory.\n"
           "  /FREE or /F      Displays information about the free memory.\n"
           "  /MODULE or /M    Displays a detailed listing of a module's memory use.\n"
           "                   This option must be followed by the name of a module,\n"
           "                   optionally separated from /M by a colon.\n"
           "  /PAGE or /P      Pauses after each screenful of information.\n"
           "  /B               Displays the memory blocks of the kernel, drivers, firmware\n"
           "                   and programs.\n"
           "  /I               Displays the installed devices by name.\n"
           "  /S               Displays the disk buffers.\n"
           "  /M               Without a module name, displays a map of memory.\n"
           "  /A               Displays all of the information above.\n"
           "  /H or /HELP      Displays this help, as /? does.\n\n"
           "DOS64's memory is not divided into conventional, upper and extended memory;\n"
           "DOS programs' memory, in the VDM, is, and MEM shows it too.\n");
}

/** Whether @p switch_ is @p short_ or @p long_; @p value gets what follows a colon. */
static bool is_switch(const char *switch_, const char *short_, const char *long_, const char **value)
{
    size_t      length  = strcspn(switch_, ":");
    const char *names[] = {short_, long_};

    for(int i = 0; i < 2; i++)
        if(names[i] && strlen(names[i]) == length && !strncasecmp(switch_, names[i], length))
        {
            *value = switch_[length] == ':' ? switch_ + length + 1 : NULL;
            return true;
        }

    return false;
}

int main(int argc, char **argv)
{
    bool        want_classify = false, want_debug = false, want_free = false, want_blocks = false, want_buffers = false;
    bool        want_map = false, want_devices = false;
    const char *module_name = NULL;
    bool        want_module = false;
    char        words[64][128];
    int         count = 0;

    // Switches may run together, as in MEM /C/P: each slash starts one.
    for(int i = 1; i < argc; i++)
    {
        const char *a = argv[i];

        if(*a != '/')
        {
            if(count < 64) snprintf(words[count++], sizeof(words[0]), "%s", a);

            continue;
        }

        while(*a == '/')
        {
            const char *end    = strchr(a + 1, '/');
            size_t      length = end ? (size_t)(end - a) : strlen(a);

            if(count < 64) snprintf(words[count++], sizeof(words[0]), "%.*s", (int)length, a);

            a += length;
        }
    }

    for(int i = 0; i < count; i++)
    {
        const char *w = words[i];
        const char *value;

        if(w[0] != '/')
        {
            if(want_module && !module_name)
            {
                module_name = w;
                continue;
            }

            printf("Too many parameters - %s\n", w);
            return 1;
        }

        if(!strcmp(w, "/?") || !strcasecmp(w, "/H") || !strcasecmp(w, "/HELP"))
        {
            help();
            return 0;
        }

        if(is_switch(w + 1, "M", "MODULE", &value))
        {
            want_module = true;

            if(value && *value) module_name = value;

            continue;
        }

        // MS-DOS 5's /PROGRAM listed the programs, as /CLASSIFY does.
        bool known = true;

        if(is_switch(w + 1, "C", "CLASSIFY", &value) || is_switch(w + 1, NULL, "PROGRAM", &value))
            want_classify = true;
        else if(is_switch(w + 1, "D", "DEBUG", &value))
            want_debug = true;
        else if(is_switch(w + 1, "F", "FREE", &value))
            want_free = true;
        else if(is_switch(w + 1, "P", "PAGE", &value))
            paging = true;
        else if(is_switch(w + 1, "B", NULL, &value))
            want_blocks = true;
        else if(is_switch(w + 1, "S", NULL, &value))
            want_buffers = true;
        else if(is_switch(w + 1, "I", NULL, &value))
            want_devices = true;
        else if(is_switch(w + 1, "A", NULL, &value))
            want_debug = want_buffers = want_map = true;
        else
            known = false;

        if(!known || value)
        {
            printf("Invalid switch - %s\n", w);
            return 1;
        }
    }

    // DR DOS's /M, with no module name, is the map.
    if(want_module && !module_name)
    {
        want_module = false;
        want_map    = true;
    }

    if(paging)
    {
        dos64_video_mode mode;

        if(!isatty(1))
            paging = false;
        else if(dos64_video_get_mode(&mode) >= 0 && mode.rows > 2)
            screen_rows = mode.rows;
    }

    dos64_memory_info info;

    if(dos64_get_memory_info(&info) < 0 || !load_modules())
    {
        printf("Memory information is not available\n");
        return 1;
    }

    if(want_module)
    {
        if(!module_report(module_name))
        {
            for(char *p = (char *)module_name; *p; p++) *p = (char)toupper((unsigned char)*p);

            out("\n  %s is not currently in memory.\n", module_name);
        }

        return 0;
    }

    // The VDM is measured for the reports that show it: the summary, /CLASSIFY and /DEBUG.
    const bool summary_shown =
        !want_free || want_classify || want_debug || want_blocks || want_devices || want_buffers || want_map;

    if(summary_shown || want_classify || want_debug) measure_vdm(argc ? argv[0] : "");

    if(want_classify) classify(&info);

    if(want_debug) debug(&info);

    // /DEBUG lists the blocks already.
    if(want_blocks && !want_debug) blocks_report();

    if(want_devices) devices_report();

    if(want_buffers) buffers_report();

    if(want_map) map_report();

    if(want_free)
    {
        free_list(&info);

        if(!want_classify && !want_debug && !want_blocks && !want_devices && !want_buffers && !want_map) return 0;
    }

    summary(&info);

    return 0;
}