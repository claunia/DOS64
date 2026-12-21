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
 * @file fdisk.c
 * @brief FDISK: creates, deletes and shows the partitions of fixed disks, MBR and GPT, from menus or the command line.
 *
 * The menus are MS-DOS's: create primary and extended partitions and logical drives, set the active partition, delete
 * partitions and show them; DOS64 adds EFI System partitions and GPT disks. The command line takes FreeDOS FDISK's
 * switches, so that scripts and tests partition disks without the menus.
 */

#include <ctype.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "fdisk.h"

#define MAX_VIEWS (PART_GPT_ENTRIES + PART_MAX_LOGICAL + 4)

static fdisk_disk     disks[MAX_DISKS];
static int            disk_count, current;
static bool           fat32 = true, ask_fat32, no_restart;
static partition_view views[MAX_VIEWS];

// ----- The screen

static unsigned columns = 80, rows = 25;

static void out(const char *format, ...) __attribute__((format(printf, 1, 2)));

static void out(const char *format, ...)
{
    va_list arguments;

    va_start(arguments, format);
    vprintf(format, arguments);
    va_end(arguments);
    fflush(stdout);
}

static void at(unsigned row, unsigned column) { dos64_video_set_cursor(row, column, 0); }

static void clear(void)
{
    dos64_rect all = {0, 0, 0xFFFF, 0xFFFF};

    fflush(stdout);
    dos64_video_scroll(&all, 0, (unsigned)dos64_console_attribute(-1));
    at(0, 0);
}

/** A screen's title, centred, with the current disk under it. */
static void title(const char *text, bool disk)
{
    clear();
    at(1, (unsigned)(columns - strlen(text)) / 2);
    out("%s", text);

    if(disk)
    {
        at(3, 4);
        out("Current fixed disk drive: %d", current + 1);
    }
}

static int read_key(int *scan)
{
    int key = (int)(dos64_console_read(0) & 0xFF);

    *scan = key ? 0 : (int)(dos64_console_read(0) & 0xFF);
    return key;
}

/** Waits for Esc, with @p text on the bottom row. */
static void wait_escape(const char *text)
{
    int scan;

    at(rows - 2, 4);
    out("%-*s", (int)columns - 5, text);

    while(read_key(&scan) != 27) {}
}

/**
 * Reads up to @p size - 1 characters into @p out at the cursor, in brackets, starting with @p initial. False for Esc.
 */
static bool field(char *text, size_t size, const char *initial, const char *allowed)
{
    unsigned row, column, shape;
    size_t   length = strlen(initial);
    bool     fresh  = true;  ///< The first key typed replaces what was offered.

    snprintf(text, size, "%s", initial);
    dos64_video_get_cursor(0, &row, &column, &shape);

    for(;;)
    {
        at(row, column);
        out("[%-*s]", (int)size - 1, text);
        at(row, column + 1 + (unsigned)length);

        int scan, key = read_key(&scan);

        if(key == 27) return false;
        if(key == '\r') return true;

        if(key && key != '\b' && strchr(allowed, toupper(key)) && fresh) text[length = 0] = '\0';

        fresh = false;

        if(key == '\b' && length)
            text[--length] = '\0';
        else if(key && strchr(allowed, toupper(key)) && length + 1 < size)
        {
            text[length++] = (char)toupper(key);
            text[length]   = '\0';
        }
    }
}

/** A Y or N answer, @p yes the default. -1 for Esc. */
static int ask(bool yes)
{
    char answer[2];

    if(!field(answer, sizeof(answer), yes ? "Y" : "N", "YN")) return -1;

    return answer[0] == 'Y';
}

/** A number from 1 to @p max; 0 for Esc. */
static int choice(int initial, int max)
{
    char text[4], first[4] = "";

    if(initial) snprintf(first, sizeof(first), "%d", initial);

    for(;;)
    {
        if(!field(text, 2, first, "0123456789")) return 0;

        int n = atoi(text);

        if(n >= 1 && n <= max) return n;

        out("\a");
    }
}

/** A size: Mbytes, or with % a share of the disk. 0 for Esc. */
static uint64_t size_field(const fdisk_disk *d, uint64_t largest)
{
    char text[9], initial[16];

    snprintf(initial, sizeof(initial), "%llu", (unsigned long long)disk_mib(d, largest));

    for(;;)
    {
        if(!field(text, sizeof(text), initial, "0123456789%")) return 0;

        uint64_t value = strtoull(text, NULL, 10), sectors;

        if(strchr(text, '%'))
            sectors = value >= 100 ? d->info.sectors : d->info.sectors * value / 100;
        else
            sectors = disk_sectors_of(d, value);

        // Asking for all of it, or more than a rounding's worth over, takes what there is.
        if(sectors >= largest || disk_mib(d, sectors) == disk_mib(d, largest)) return largest;
        if(sectors) return sectors;

        out("\a");
    }
}

// ----- Showing partitions

static const char *kind_text(const partition_view *v)
{
    switch(v->kind)
    {
        case KIND_PRIMARY:
            return "PRI DOS";
        case KIND_EXTENDED:
            return "EXT DOS";
        case KIND_LOGICAL:
            return "LOG DOS";
        case KIND_EFI:
            return "EFI SYS";
        case KIND_GPT_DATA:
            return "DATA";
        case KIND_GPT_OTHER:
        case KIND_NON_DOS:
            return "Non-DOS";
    }

    return "";
}

/**
 * The partitions of the current disk from @p row on, primary and extended ones, or with @p logical the logical ones.
 * As in MS-DOS's FDISK, the partitions' table is indented as the rest of the screen, the logical drives' is not.
 */
static int show_partitions(unsigned row, bool logical)
{
    fdisk_disk *d     = &disks[current];
    int         count = disk_partitions(d, views, MAX_VIEWS), shown = 0;
    unsigned    left = logical ? 0 : 4;

    at(row, left);

    if(logical)
        out("Drv Volume Label  Mbytes  System  Usage");
    else
        out("Partition Status   Type    Volume Label  Mbytes   System   Usage");

    for(int i = 0; i < count && row + 2 + (unsigned)shown < rows - 4; i++)
    {
        const partition_view *v = &views[i];

        if((v->kind == KIND_LOGICAL) != logical) continue;

        uint64_t total = logical ? 0 : d->info.sectors;

        // Logical drives' usage is their share of the extended partition.
        if(logical)
            for(int e = 0; e < count; e++)
                if(views[e].kind == KIND_EXTENDED) total = views[e].sectors;

        unsigned usage     = total ? (unsigned)((v->sectors * 100 + total / 2) / total) : 0;
        char     letter[3] = "  ";

        if(v->letter) snprintf(letter, sizeof(letter), "%c:", v->letter);

        // Letters change only when DOS64 restarts: a disk changed since has none to show.
        if(d->changed) letter[0] = letter[1] = ' ';

        at(row + 2 + (unsigned)shown++, left);

        if(logical)
            out("%s  %-11s %7llu  %-7s %4u%%", letter, v->label, (unsigned long long)disk_mib(d, v->sectors),
                v->kind == KIND_EXTENDED ? "" : v->system, usage);
        else
            out(" %s %-3u      %c    %-7s  %-11s  %7llu   %-7s  %4u%%", letter, v->number, v->active ? 'A' : ' ',
                kind_text(v), v->label, (unsigned long long)disk_mib(d, v->sectors),
                v->kind == KIND_EXTENDED ? "" : v->system, usage);
    }

    if(!shown)
    {
        at(row + 2, 4);
        out(logical ? "No logical drives defined" : "No partitions defined");
    }

    at(row + 3 + (unsigned)shown, 4);

    if(!logical)
        out("Total disk space is %llu Mbytes (1 Mbyte = 1048576 bytes)",
            (unsigned long long)disk_mib(d, d->info.sectors));

    return shown;
}

static bool has_extended(void)
{
    int count = disk_partitions(&disks[current], views, MAX_VIEWS);

    for(int i = 0; i < count; i++)
        if(views[i].kind == KIND_EXTENDED) return true;

    return false;
}

/** Shows @p text, its lines split by \n, above the bottom row, with a beep for an error, and waits for Esc. */
static void notice(const char *text, bool error)
{
    unsigned row = rows - 3;

    for(const char *c = text; *c; c++)
        if(*c == '\n') row--;

    for(;;)
    {
        const char *end = strchr(text, '\n');

        at(row++, 4);
        out("%-*.*s", (int)columns - 5, end ? (int)(end - text) : (int)strlen(text), text);

        if(!end) break;

        text = end + 1;
    }

    if(error) out("\a");

    wait_escape("Press Esc to continue");
}

static void report(fdisk_status status, const char *done)
{ notice(status == FDISK_OK ? done : fdisk_message(status), status != FDISK_OK); }

// ----- The menus

/** Creates a partition of one kind, asking its size: 0 primary, 1 extended, 2 logical, 3 EFI System. */
static void create(int kind)
{
    static const char *const titles[] = {"Create Primary DOS Partition", "Create Extended DOS Partition",
                                         "Create Logical DOS Drive(s) in the Extended DOS Partition",
                                         "Create EFI System Partition"};
    fdisk_disk              *d        = &disks[current];
    fdisk_status             status;
    uint32_t                 number;

    for(;;)
    {
        title(titles[kind], kind != 2);

        uint64_t largest = disk_free(d, kind == 2);

        if(kind == 2 && !has_extended())
        {
            report(FDISK_NO_EXTENDED, "");
            return;
        }

        // As MS-DOS's FDISK, a disk or an extended partition with no room left says so with what it holds.
        if(!largest)
        {
            show_partitions(kind == 2 ? 3 : 6, kind == 2);
            notice(kind == 2   ? "All available space in the Extended DOS Partition\nis assigned to logical drives."
                   : kind == 3 ? "No space to create an EFI System Partition."
                               : "No space to create a DOS partition.",
                   true);
            return;
        }

        // The first partition of a disk: all of it, made active, unless the user says otherwise.
        bool empty = disk_partitions(d, views, MAX_VIEWS) == 0;

        if(kind == 0 && empty && d->scheme != PART_SCHEME_GPT)
        {
            at(5, 4);
            out("Do you wish to use the maximum available size for a Primary DOS Partition");
            at(6, 4);
            out("and make the partition active (Y/N).....................? ");

            int all = ask(true);

            if(all < 0) return;

            if(all)
            {
                status = disk_create_primary(d, 0, -1, fat32, &number);

                if(status == FDISK_OK) status = disk_activate(d, number);

                // The screen shows the partition it made, as MS-DOS's FDISK did.
                title(titles[kind], true);
                show_partitions(6, false);
                report(status, "Primary DOS Partition created and made active");
                return;
            }

            title(titles[kind], true);
        }

        // /FPRMT: FAT32 or FAT16, asked for each partition.
        if(ask_fat32 && (kind == 0 || kind == 2))
        {
            at(5, 4);
            out("Do you wish to use FAT32 for this partition (Y/N)...........? ");

            int answer = ask(fat32);

            if(answer < 0) return;

            fat32 = answer;
            title(titles[kind], kind != 2);
        }

        show_partitions(kind == 2 ? 3 : 6, kind == 2);
        at(rows - 7, 4);
        out("Maximum space available for %s is %llu Mbytes (%llu%%)", kind == 2 ? "logical drive" : "partition",
            (unsigned long long)disk_mib(d, largest), (unsigned long long)(largest * 100 / d->info.sectors));
        at(rows - 5, 4);
        out("Enter %s size in Mbytes or percent of disk space (%%) to", kind == 2 ? "logical drive" : "partition");
        at(rows - 4, 4);
        out("create %s...........: ", kind == 0   ? "a Primary DOS Partition"
                                      : kind == 1 ? "an Extended DOS Partition"
                                      : kind == 2 ? "a Logical DOS Drive"
                                                  : "an EFI System Partition");
        at(rows - 2, 4);
        out("Press Esc to return to FDISK Options");
        at(rows - 4, 60);

        uint64_t size = size_field(d, largest);

        if(!size) return;

        size = size >= largest ? 0 : size;

        switch(kind)
        {
            case 0:
                status = disk_create_primary(d, size, -1, fat32, &number);
                break;
            case 1:
                status = disk_create_extended(d, size, &number);
                break;
            case 2:
                status = disk_create_logical(d, size, -1, fat32, &number);
                break;
            default:
                status = disk_create_efi(d, size, &number);
                break;
        }

        // Logical drives are created one after another, until the extended partition is full.
        if(kind == 2 && status == FDISK_OK) continue;

        title(titles[kind], kind != 2);
        show_partitions(kind == 2 ? 3 : 6, kind == 2);
        report(status, kind == 0   ? "Primary DOS Partition created"
                       : kind == 1 ? "Extended DOS Partition created"
                                   : "EFI System Partition created");

        // As MS-DOS's FDISK, a new extended partition goes on to its logical drives.
        if(kind == 1 && status == FDISK_OK)
        {
            kind = 2;
            continue;
        }

        return;
    }
}

static void create_menu(void)
{
    fdisk_disk *d   = &disks[current];
    bool        gpt = d->scheme == PART_SCHEME_GPT;

    title("Create DOS Partition or Logical DOS Drive", true);
    at(5, 4);
    out("Choose one of the following:");

    if(gpt)
    {
        at(7, 4);
        out("1. Create DOS Partition");
        at(8, 4);
        out("2. Create EFI System Partition");
    }
    else
    {
        at(7, 4);
        out("1. Create Primary DOS Partition");
        at(8, 4);
        out("2. Create Extended DOS Partition");
        at(9, 4);
        out("3. Create Logical DOS Drive(s) in the Extended DOS Partition");
        at(10, 4);
        out("4. Create EFI System Partition");
    }

    at(rows - 2, 4);
    out("Press Esc to return to FDISK Options");
    at(13, 4);
    out("Enter choice: ");

    int n = choice(1, gpt ? 2 : 4);

    if(!n) return;

    create(gpt ? (n == 1 ? 0 : 3) : n - 1);
}

static void activate_menu(void)
{
    fdisk_disk *d = &disks[current];

    title("Set Active Partition", true);

    if(d->scheme == PART_SCHEME_GPT)
    {
        report(FDISK_MBR_ONLY, "");
        return;
    }

    show_partitions(6, false);
    at(rows - 5, 4);
    out("Enter the number of the partition you want to make active...........: ");

    int n = choice(0, 4);

    if(!n) return;

    fdisk_status status = disk_activate(d, (uint32_t)n);

    title("Set Active Partition", true);
    show_partitions(6, false);
    report(status, "The partition is now active");
}

/** Asks for the volume label of @p v, when it has one, and then whether to go on, as MS-DOS's FDISK did. */
static bool confirm(const partition_view *v, unsigned row)
{
    char label[12];

    if(v->label[0])
    {
        at(row, 4);
        out("Enter Volume Label..............................? ");

        if(!field(label, sizeof(label), "", "ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789 _-!#$%&'()@^`{}~") ||
           dos64_stricmp(label, v->label))
        {
            at(row + 1, 4);
            out("Volume label does not match.\a");
            wait_escape("Press Esc to continue");
            return false;
        }
    }

    at(row + 1, 4);
    out("Are you sure (Y/N)..............................? ");
    return ask(false) == 1;
}

static void delete_partition(bool logical)
{
    fdisk_disk *d = &disks[current];

    title(logical ? "Delete Logical DOS Drive(s) in the Extended DOS Partition" : "Delete Partition", !logical);
    show_partitions(logical ? 3 : 6, logical);
    at(rows - 6, 4);
    out(logical ? "What drive, or partition number, do you want to delete...? "
                : "What partition do you want to delete..? ");

    char text[3];

    if(!field(text, sizeof(text), "", "0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZ")) return;

    // A drive letter, or a partition number.
    int                   count = disk_partitions(d, views, MAX_VIEWS);
    const partition_view *v     = NULL;

    for(int i = 0; i < count; i++)
        if((isalpha((unsigned char)text[0]) && views[i].letter == text[0]) ||
           (isdigit((unsigned char)text[0]) && views[i].number == (uint32_t)atoi(text)))
            v = &views[i];

    if(!v || (v->kind == KIND_LOGICAL) != logical)
    {
        report(FDISK_NOT_FOUND, "");
        return;
    }

    partition_view chosen = *v;

    if(!confirm(&chosen, rows - 5)) return;

    fdisk_status status = disk_delete(d, chosen.number);

    // What is left, as MS-DOS's FDISK showed it.
    title(logical ? "Delete Logical DOS Drive(s) in the Extended DOS Partition" : "Delete Partition", !logical);
    show_partitions(logical ? 3 : 6, logical);
    report(status, logical ? "Logical drive deleted" : "Partition deleted");
}

static void delete_menu(void)
{
    fdisk_disk *d = &disks[current];

    if(d->scheme == PART_SCHEME_GPT)
    {
        delete_partition(false);
        return;
    }

    title("Delete DOS Partition or Logical DOS Drive", true);
    at(5, 4);
    out("Choose one of the following:");
    at(7, 4);
    out("1. Delete Primary DOS Partition");
    at(8, 4);
    out("2. Delete Extended DOS Partition");
    at(9, 4);
    out("3. Delete Logical DOS Drive(s) in the Extended DOS Partition");
    at(10, 4);
    out("4. Delete Non-DOS Partition");
    at(rows - 2, 4);
    out("Press Esc to return to FDISK Options");
    at(13, 4);
    out("Enter choice: ");

    int n = choice(0, 4);

    if(n) delete_partition(n == 3);
}

static void display_menu(void)
{
    fdisk_disk *d = &disks[current];

    title("Display Partition Information", true);
    show_partitions(6, false);

    if(d->scheme != PART_SCHEME_GPT && has_extended())
    {
        at(rows - 5, 4);
        out("The Extended DOS Partition contains Logical DOS Drives.");
        at(rows - 4, 4);
        out("Do you want to display the logical drive information (Y/N)......? ");

        if(ask(true) == 1)
        {
            title("Display Logical DOS Drive Information", false);
            show_partitions(3, true);
        }
    }

    wait_escape("Press Esc to continue");
}

static void change_disk_menu(void)
{
    title("Change Current Fixed Disk Drive", false);
    at(3, 0);
    out("Disk   Mbytes   Free   Usage    Table  Model");

    for(int i = 0; i < disk_count; i++)
    {
        fdisk_disk *d    = &disks[i];
        uint64_t    free = disk_free(d, false);

        // The model tells disks of the same size apart; it is cut at the screen's edge.
        at(5 + (unsigned)i, 0);
        out(" %-4d  %6llu  %6llu   %4llu%%   %-5s  %.*s", i + 1, (unsigned long long)disk_mib(d, d->info.sectors),
            (unsigned long long)disk_mib(d, free),
            (unsigned long long)(d->info.sectors ? (d->info.sectors - free) * 100 / d->info.sectors : 0),
            d->scheme == PART_SCHEME_GPT   ? "GPT"
            : d->scheme == PART_SCHEME_MBR ? "MBR"
                                           : "none",
            columns > 40 ? (int)columns - 40 : 0, d->model[0] ? d->model : "-");
    }

    at(rows - 5, 4);
    out("Enter Fixed Disk Drive Number (1-%d).......................: ", disk_count);

    int n = choice(current + 1, disk_count);

    if(n) current = n - 1;
}

static void table_menu(void)
{
    fdisk_disk *d = &disks[current];

    title("Change Partition Table Type", true);

    if(disk_partitions(d, views, MAX_VIEWS))
    {
        report(FDISK_WRONG_KIND, "");
        at(rows - 5, 4);
        return;
    }

    at(5, 4);
    out("The disk has no partitions. Its table can be MBR, which every DOS reads,");
    at(6, 4);
    out("or GPT, which takes larger disks and more partitions.");
    at(8, 4);
    out("1. MBR");
    at(9, 4);
    out("2. GPT");
    at(11, 4);
    out("Enter choice: ");

    int n = choice(d->scheme == PART_SCHEME_GPT ? 2 : 1, 2);

    if(n) report(disk_clear(d, n == 2), n == 2 ? "The disk now has an empty GPT" : "The disk now has an empty MBR");
}

static void interactive(void)
{
    dos64_video_mode mode;

    if(dos64_video_get_mode(&mode) >= 0 && mode.columns && mode.rows)
    {
        columns = mode.columns;
        rows    = mode.rows;
    }

    // MS-DOS 7.1 asked this once, for disks over 512 Mbytes; with /FPRMT it asks for each partition instead.
    if(!ask_fat32 && disk_mib(&disks[current], disks[current].info.sectors) > 512)
    {
        title("DOS64 Fixed Disk Setup Program", false);
        at(4, 4);
        out("Your computer has a disk larger than 512 MB. FAT32 makes better use of large");
        at(5, 4);
        out("disks, and every DOS64 program and Windows 95 OSR2 and later can read it.");
        at(7, 4);
        out("Do you wish to enable large disk support (Y/N).............? ");

        int answer = ask(true);

        if(answer < 0) return;

        fat32 = answer;
    }

    for(;;)
    {
        bool gpt = disks[current].scheme == PART_SCHEME_GPT;

        title("DOS64 Fixed Disk Setup Program", false);
        at(3, (columns - 13) / 2);
        out("FDISK Options");
        at(5, 4);
        out("Current fixed disk drive: %d (%s)", current + 1,
            gpt                                        ? "GPT"
            : disks[current].scheme == PART_SCHEME_MBR ? "MBR"
                                                       : "no partition table");
        at(7, 4);
        out("Choose one of the following:");
        at(9, 4);
        out("1. Create DOS partition or Logical DOS Drive");
        at(10, 4);
        out("2. Set active partition");
        at(11, 4);
        out("3. Delete partition or Logical DOS Drive");
        at(12, 4);
        out("4. Display partition information");
        // As MS-DOS's FDISK, changing the disk is offered only when there is another.
        if(disk_count > 1)
        {
            at(13, 4);
            out("5. Change current fixed disk drive");
        }

        at(14, 4);
        out("6. Change partition table type (MBR or GPT)");
        at(rows - 2, 4);
        out("Press Esc to exit FDISK");
        at(16, 4);
        out("Enter choice: ");

        int n;

        while((n = choice(1, 6)) == 5 && disk_count < 2) out("\a");

        switch(n)
        {
            case 0:
                return;
            case 1:
                create_menu();
                break;
            case 2:
                activate_menu();
                break;
            case 3:
                delete_menu();
                break;
            case 4:
                display_menu();
                break;
            case 5:
                change_disk_menu();
                break;
            default:
                table_menu();
                break;
        }
    }
}

// ----- The command line

static void usage(void)
{
    out("Sets up partitions on fixed disks.\n\n"
        "FDISK [/FPRMT] [/Q] [/X] [/ACTOK]\n"
        "FDISK [disk] [/STATUS | /INFO]\n"
        "FDISK [disk] /PRI[:size] | /EXT[:size] | /LOG[:size] | /ESP[:size]\n"
        "             [/SPEC:type]\n"
        "FDISK [disk] /DELETE /PRI[:n] | /EXT | /LOG:n | /NUM:n\n"
        "FDISK [disk] /ACTIVATE:n | /CLEAR | /GPT | /MBR\n\n"
        "  disk        The fixed disk, from 1; the first one when not given.\n"
        "  size        Mbytes, or a share of the disk with %%; all the free space when\n"
        "              not given.\n"
        "  /STATUS     Shows the partitions of every fixed disk.\n"
        "  /INFO       Shows the partitions of the disk.\n"
        "  /PRI /EXT /LOG /ESP\n"
        "              Create a primary partition, an extended one, a logical drive or\n"
        "              an EFI System partition.\n"
        "  /SPEC:type  The MBR partition type to give, in hexadecimal.\n"
        "  /DELETE     Deletes the primary partition n (the last one without n), the\n"
        "              extended partition, or the logical drive or partition numbered\n"
        "              n.\n"
        "  /ACTIVATE:n Makes primary partition n active.\n"
        "  /CLEAR      Deletes every partition and writes an empty MBR; with /GPT, an\n"
        "              empty GPT.\n"
        "  /MBR        Writes the boot code of the master boot record again, keeping\n"
        "              its table.\n"
        "  /CMBR:disk  Writes the boot code of that disk's master boot record again.\n"
        "  /FAT16      Gives FAT16 types to partitions up to 2 Gbytes, rather than FAT32\n"
        "              from 512 Mbytes.\n"
        "  /REBOOT     Restarts DOS64 afterwards, so that the changes take effect.\n\n"
        "With no switches but these, FDISK shows its menus:\n"
        "  /FPRMT      Asks whether to use FAT32 for each partition created.\n"
        "  /Q          Does not restart DOS64 when FDISK ends after changes.\n"
        "  /X          Gives partition types without LBA, as before MS-DOS 7.0.\n"
        "  /ACTOK      Accepted: DOS64's FDISK never checks the disk's surface.\n");
}

/** Lists the partitions of @p d, for /INFO and /STATUS. */
static void list_disk(int index)
{
    fdisk_disk *d     = &disks[index];
    int         count = disk_partitions(d, views, MAX_VIEWS);

    out("\nFixed disk %d: %s%s%llu Mbytes, %s, %llu Mbytes free\n", index + 1, d->model, d->model[0] ? ", " : "",
        (unsigned long long)disk_mib(d, d->info.sectors),
        d->scheme == PART_SCHEME_GPT   ? "GPT"
        : d->scheme == PART_SCHEME_MBR ? "MBR"
                                       : "no partition table",
        (unsigned long long)disk_mib(d, disk_free(d, false)));

    if(!count) return;

    out("Partition Drv Status Type     Volume Label    Mbytes  System\n");

    for(int i = 0; i < count; i++)
    {
        const partition_view *v         = &views[i];
        char                  letter[3] = "  ";

        if(v->letter) snprintf(letter, sizeof(letter), "%c:", v->letter);

        out("  %-7u %s    %c    %-7s  %-11s  %8llu  %s\n", v->number, letter, v->active ? 'A' : ' ', kind_text(v),
            v->label, (unsigned long long)disk_mib(d, v->sectors), v->kind == KIND_EXTENDED ? "" : v->system);
    }
}

/** The size after /PRI: and the like: Mbytes, or a share of the disk with %; 0 for all the free space. */
static uint64_t size_argument(const fdisk_disk *d, const char *text)
{
    if(!text || !*text) return 0;

    uint64_t value = strtoull(text, NULL, 10);

    if(strchr(text, '%')) return value >= 100 ? 0 : d->info.sectors * value / 100;

    return disk_sectors_of(d, value);
}

static int command_line(int argc, char **argv)
{
    const char *action = NULL, *value = NULL, *delete_what = NULL, *delete_value = NULL;
    int         type = -1, disk = 0;
    bool        deleting = false, reboot = false, gpt = false;

    for(int i = 1; i < argc; i++)
    {
        char *a = argv[i];

        if(isdigit((unsigned char)a[0]))
        {
            disk = atoi(a);
            continue;
        }

        if(a[0] != '/' && a[0] != '-')
        {
            usage();
            return 1;
        }

        char *colon = strchr(a, ':');
        char  name[16];

        snprintf(name, sizeof(name), "%.*s", (int)(colon ? colon - a - 1 : (long)strlen(a) - 1), a + 1);

        if(!dos64_stricmp(name, "?"))
        {
            usage();
            return 0;
        }
        else if(!dos64_stricmp(name, "DELETE"))
            deleting = true;
        else if(!dos64_stricmp(name, "SPEC"))
            type = colon ? (int)strtol(colon + 1, NULL, 16) : -1;
        else if(!dos64_stricmp(name, "REBOOT"))
            reboot = true;
        else if(!dos64_stricmp(name, "FAT16"))
            fat32 = false;
        else if(!dos64_stricmp(name, "X"))
            fdisk_no_lba = true;
        else if(!dos64_stricmp(name, "Q") || !dos64_stricmp(name, "FPRMT") || !dos64_stricmp(name, "ACTOK"))
            continue;
        else if(!dos64_stricmp(name, "CMBR"))
        {
            action = "MBR";
            disk   = colon ? atoi(colon + 1) : 0;

            if(!disk && i + 1 < argc) disk = atoi(argv[++i]);
        }
        else if(!dos64_stricmp(name, "GPT"))
            gpt = true;
        else if(deleting && (!dos64_stricmp(name, "PRI") || !dos64_stricmp(name, "EXT") ||
                             !dos64_stricmp(name, "LOG") || !dos64_stricmp(name, "NUM")))
        {
            delete_what  = a + 1;
            delete_value = colon ? colon + 1 : NULL;
        }
        else if(!dos64_stricmp(name, "STATUS") || !dos64_stricmp(name, "INFO") || !dos64_stricmp(name, "PRI") ||
                !dos64_stricmp(name, "EXT") || !dos64_stricmp(name, "LOG") || !dos64_stricmp(name, "ESP") ||
                !dos64_stricmp(name, "ACTIVATE") || !dos64_stricmp(name, "CLEAR") || !dos64_stricmp(name, "MBR"))
        {
            action = strdup(name);
            value  = colon ? colon + 1 : NULL;
        }
        else
        {
            out("Invalid switch - %s\n", a);
            return 1;
        }
    }

    // /GPT alone is /CLEAR /GPT.
    if(gpt && !action) action = "CLEAR";

    if(disk < 0 || disk > disk_count)
    {
        out("Fixed disk %d does not exist\n", disk);
        return 1;
    }

    if(disk) current = disk - 1;

    fdisk_disk  *d      = &disks[current];
    fdisk_status status = FDISK_OK;
    uint32_t     number = 0;
    char         done[80];

    done[0] = '\0';

    if(deleting)
    {
        if(!delete_what)
        {
            usage();
            return 1;
        }

        int count = disk_partitions(d, views, MAX_VIEWS);

        if(!dos64_strnicmp(delete_what, "EXT", 3))
        {
            for(int i = 0; i < count; i++)
                if(views[i].kind == KIND_EXTENDED) number = views[i].number;
        }
        else if(!dos64_strnicmp(delete_what, "PRI", 3) && !delete_value)
        {
            // The last primary partition.
            for(int i = 0; i < count; i++)
                if(views[i].kind != KIND_EXTENDED && views[i].kind != KIND_LOGICAL) number = views[i].number;
        }
        else
            number = delete_value ? (uint32_t)atoi(delete_value) : 0;

        status = number ? disk_delete(d, number) : FDISK_NOT_FOUND;
        snprintf(done, sizeof(done), "Partition %u deleted", number);
    }
    else if(!action || !dos64_stricmp(action, "INFO"))
    {
        list_disk(current);
        return 0;
    }
    else if(!dos64_stricmp(action, "STATUS"))
    {
        for(int i = 0; i < disk_count; i++) list_disk(i);

        return 0;
    }
    else if(!dos64_stricmp(action, "PRI"))
        status = disk_create_primary(d, size_argument(d, value), type, fat32, &number);
    else if(!dos64_stricmp(action, "EXT"))
        status = disk_create_extended(d, size_argument(d, value), &number);
    else if(!dos64_stricmp(action, "LOG"))
        status = disk_create_logical(d, size_argument(d, value), type, fat32, &number);
    else if(!dos64_stricmp(action, "ESP"))
        status = disk_create_efi(d, size_argument(d, value), &number);
    else if(!dos64_stricmp(action, "ACTIVATE"))
    {
        status = disk_activate(d, value ? (uint32_t)atoi(value) : 0);
        snprintf(done, sizeof(done), "Partition %s made active", value ? value : "0");
    }
    else if(!dos64_stricmp(action, "CLEAR"))
        status = disk_clear(d, gpt);
    else if(!dos64_stricmp(action, "MBR"))
    {
        status = disk_write_boot_code(d);
        snprintf(done, sizeof(done), "Master boot record written on fixed disk %d", current + 1);
    }

    if(status != FDISK_OK)
    {
        out("%s\n", fdisk_message(status));
        return 1;
    }

    if(!done[0])
    {
        if(number)
            snprintf(done, sizeof(done), "Partition %u created", number);
        else
            snprintf(done, sizeof(done), "Done");
    }

    out("%s\n", done);
    list_disk(current);

    if(reboot)
    {
        dos64_reboot();
        return 1;
    }

    out("\nRestart DOS64 for the changes to take effect.\n");
    return 0;
}

int main(int argc, char **argv)
{
    disk_count = disks_find(disks, MAX_DISKS);

    if(!disk_count)
    {
        out("No fixed disks present.\n");
        return 1;
    }

    // The switches of the menus; anything else is the command line's.
    bool menus = true;

    for(int i = 1; i < argc; i++)
        if(!dos64_stricmp(argv[i], "/FPRMT"))
            ask_fat32 = true;
        else if(!dos64_stricmp(argv[i], "/Q"))
            no_restart = true;
        else if(!dos64_stricmp(argv[i], "/X"))
            fdisk_no_lba = true;
        else if(dos64_stricmp(argv[i], "/ACTOK"))
            menus = false;

    if(!menus) return command_line(argc, argv);

    interactive();
    clear();

    bool changed = false;

    for(int i = 0; i < disk_count; i++) changed = changed || disks[i].changed;

    if(!changed) return 0;

    if(no_restart)
    {
        out("Restart DOS64 for the changes to take effect.\n");
        return 0;
    }

    // As with MS-DOS's FDISK, new partitions are seen once the system restarts.
    title("DOS64 Fixed Disk Setup Program", false);
    at(4, 4);
    out("You MUST restart your system for your changes to take effect.");
    at(5, 4);
    out("Any drives you have created or changed must be formatted AFTER you restart.");
    wait_escape("Press Esc to restart DOS64");
    dos64_reboot();
    return 0;
}