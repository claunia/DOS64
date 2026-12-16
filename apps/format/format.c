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
 * @file format.c
 * @brief FORMAT: writes an empty FAT12, FAT16, FAT32 or exFAT filesystem on a drive, through the drive IOCTLs.
 *
 * The volume is locked while it is formatted (D037). A full format reads every sector first, as MS-DOS's checked the
 * surface; /Q skips that. The filesystem follows the partition type and size, or /FS. Low-level formatting of
 * floppies waits for their drivers (M11).
 */

#include <ctype.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#include <dos64/dos64.h>
#include <fs/format.h>
#include <nls/dbcsfile.h>

#define CHUNK_SECTORS 2048

typedef enum
{
    FS_CHOICE_DEFAULT,
    FS_CHOICE_FAT,  ///< FAT12 or FAT16, by size.
    FS_CHOICE_FAT12,
    FS_CHOICE_FAT16,
    FS_CHOICE_FAT32,
    FS_CHOICE_EXFAT
} fs_choice;

typedef struct
{
    int             drive;  ///< 1 for A:.
    dos64_disk_info info;
    bool            quick, system, autotest, label_given;
    char            label[64];  ///< UTF-8, at most 11 bytes in the code page.
    fs_choice       filesystem;
    uint32_t        cluster_size;
} format_job;

// ----- Output

static void out(const char *format, ...) __attribute__((format(printf, 1, 2)));

static void out(const char *format, ...)
{
    va_list arguments;

    va_start(arguments, format);
    vprintf(format, arguments);
    va_end(arguments);
    fflush(stdout);
}

/** @p value with thousands separators. */
static const char *grouped(unsigned long long value, char *text, size_t size)
{
    char   digits[32];
    size_t length = (size_t)snprintf(digits, sizeof(digits), "%llu", value), n = 0;

    for(size_t i = 0; i < length && n + 2 < size; i++)
    {
        if(i && (length - i) % 3 == 0) text[n++] = ',';

        text[n++] = digits[i];
    }

    text[n] = '\0';
    return text;
}

static int read_key(void)
{
    int key = (int)(dos64_console_read(0) & 0xFF);

    if(!key) dos64_console_read(0);

    return key;
}

/** Reads a line of up to @p size - 1 characters, echoing it; false for Esc or Ctrl-C. */
static bool read_line(char *text, size_t size)
{
    size_t length = 0;

    for(;;)
    {
        int key = read_key();

        if(key == '\r')
        {
            out("\n");
            text[length] = '\0';
            return true;
        }

        if(key == 27 || key == 3)
        {
            out("\n");
            return false;
        }

        if(key == '\b' && length)
        {
            // A character typed comes as its UTF-8, and goes as a whole.
            do length--;
            while(length && ((unsigned char)text[length] & 0xC0) == 0x80);

            out("\b \b");
        }
        else if(key >= ' ' && length + 1 < size)
        {
            text[length++] = (char)key;
            out("%c", key);
        }
    }
}

static bool yes(void)
{
    char answer[4];

    return read_line(answer, sizeof(answer)) && toupper((unsigned char)answer[0]) == 'Y';
}

// ----- Sectors of the drive

static const char *program_path = "";  ///< argv[0], beside which DBCS.SYS is.

/** The active code page, which short names and labels are read and written in (D052); NULL leaves them in 437. */
static const nls_codepage *active_codepage(void)
{
    int64_t codepage = dos64_syscall(DOS64_SYS_NLS_GET_CODEPAGE, 0, 0, 0, 0, 0, 0);

    if(codepage <= 0) return NULL;

    // A double-byte code page's pairs, from the DBCS.SYS beside the program, as the kernel has them (D056).
    nls_dbcs_load_beside(program_path, (uint16_t)codepage);

    return nls_codepage_find((uint16_t)codepage);
}

static bool read_sectors(void *context, uint64_t sector, uint32_t count, void *buffer)
{
    const format_job    *job     = context;
    dos64_sector_request request = {.sector = sector, .count = count, .buffer = buffer};

    return dos64_ioctl(job->drive, DOS64_IOCTL_READ_SECTORS, (uint64_t)&request) >= 0;
}

static bool write_sectors(void *context, uint64_t sector, uint32_t count, const void *buffer)
{
    const format_job    *job     = context;
    dos64_sector_request request = {.sector = sector, .count = count, .buffer = (void *)buffer};

    return dos64_ioctl(job->drive, DOS64_IOCTL_WRITE_SECTORS, (uint64_t)&request) >= 0;
}

static void now(fs_time *time)
{
    dos64_time t;

    memset(time, 0, sizeof(*time));

    if(dos64_get_time(&t) >= 0) *time = (fs_time){t.year, t.month, t.day, t.hour, t.minute, t.second, t.hundredths};
}

// ----- Formatting

/** The filesystem: as asked, or as the partition type and the size say. */
static fs_choice choose(const format_job *job)
{
    uint64_t mib = job->info.sectors * job->info.sector_size / (1024 * 1024);

    if(job->filesystem == FS_CHOICE_FAT) return mib < 16 ? FS_CHOICE_FAT12 : FS_CHOICE_FAT16;
    if(job->filesystem != FS_CHOICE_DEFAULT) return job->filesystem;

    switch(job->info.partition_type)
    {
        case 0x01:
            return FS_CHOICE_FAT12;
        case 0x04:
        case 0x06:
        case 0x0E:
            return mib < 16 ? FS_CHOICE_FAT12 : FS_CHOICE_FAT16;
        case 0x0B:
        case 0x0C:
            return FS_CHOICE_FAT32;
        case 0x07:
            return FS_CHOICE_EXFAT;
        default:
            break;
    }

    // GPT partitions, the EFI System partition, and disks without partitions.
    if(mib < 16) return FS_CHOICE_FAT12;
    if(mib < 512) return FS_CHOICE_FAT16;
    if(mib <= 32 * 1024) return FS_CHOICE_FAT32;

    return FS_CHOICE_EXFAT;
}

static const char *choice_name(fs_choice choice)
{
    switch(choice)
    {
        case FS_CHOICE_FAT12:
            return "FAT12";
        case FS_CHOICE_FAT32:
            return "FAT32";
        case FS_CHOICE_EXFAT:
            return "exFAT";
        default:
            return "FAT16";
    }
}

/** Reads every sector, as a full format checks the surface. False when one cannot be read. */
static bool verify(format_job *job)
{
    static uint8_t buffer[CHUNK_SECTORS * 4096];
    uint32_t       per_read = CHUNK_SECTORS * 512 / job->info.sector_size;
    unsigned       shown    = 101;

    for(uint64_t sector = 0; sector < job->info.sectors; sector += per_read)
    {
        uint64_t left    = job->info.sectors - sector;
        uint32_t count   = left < per_read ? (uint32_t)left : per_read;
        unsigned percent = (unsigned)(sector * 100 / job->info.sectors);

        if(percent != shown)
        {
            out("\r%3u percent completed.", percent);
            shown = percent;
        }

        if(!read_sectors(job, sector, count, buffer))
        {
            // The sector that failed, one at a time.
            for(uint32_t i = 0; i < count; i++)
                if(!read_sectors(job, sector + i, 1, buffer))
                {
                    out("\nUnable to read sector %llu. Format terminated.\n", (unsigned long long)(sector + i));
                    return false;
                }
        }

        if(dos64_console_status() > 0 && read_key() == 3)
        {
            out("\nFormat terminated.\n");
            return false;
        }
    }

    out("\r100 percent completed.\n");
    return true;
}

static bool format_volume(format_job *job, fs_choice choice)
{
    fs_device device = {.sector_size = job->info.sector_size,
                        .sectors     = job->info.sectors,
                        .read        = read_sectors,
                        .write       = write_sectors,
                        .context     = job,
                        .allocate    = malloc,
                        .free        = free,
                        .codepage    = active_codepage(),
                        .now         = now};
    fs_status status;

    if(choice == FS_CHOICE_EXFAT)
    {
        fs_exfat_format_options options = {.cluster_size = job->cluster_size,
                                           .label        = job->label_given ? job->label : NULL,
                                           .hidden       = job->info.first_sector};

        status = fs_exfat_format(&device, &options);
    }
    else
    {
        fs_fat_format_options options = {.type              = choice == FS_CHOICE_FAT12   ? 12
                                                              : choice == FS_CHOICE_FAT16 ? 16
                                                                                          : 32,
                                         .cluster_size      = job->cluster_size,
                                         .label             = job->label_given ? job->label : NULL,
                                         .hidden            = job->info.first_sector,
                                         .sectors_per_track = 63,
                                         .heads             = 255,
                                         .media             = job->info.removable ? 0xF0 : 0xF8,
                                         .drive             = job->info.removable ? 0x00 : 0x80};

        status = fs_fat_format(&device, &options);
    }

    if(status == FS_UNSUPPORTED)
        out("%s cannot be used on a volume of this size, or with that cluster size.\n", choice_name(choice));
    else if(status != FS_OK)
        out("Error writing the volume. Format terminated.\n");

    return status == FS_OK;
}

/** FORMAT /S: SYS puts the system on the new volume. */
static bool transfer_system(const format_job *job)
{
    char path[64], line[16];

    snprintf(path, sizeof(path), "%c:\\DOS64\\SYS.EXE", 'A' + (int)dos64_get_drive());

    if(dos64_get_attributes(path) < 0) snprintf(path, sizeof(path), "C:\\DOS64\\SYS.EXE");

    snprintf(line, sizeof(line), "%c:", 'A' + job->drive - 1);

    int64_t code = dos64_exec(path, line, NULL, 0);

    if(code < 0 || (code & 0xFF))
    {
        out("System transfer failed\n");
        return false;
    }

    return true;
}

static void summary(const format_job *job)
{
    dos64_drive_info info;
    char             a[32], b[32];

    if(dos64_get_drive_info(job->drive, &info) < 0) return;

    unsigned long long cluster = info.cluster_size, total = info.clusters * cluster;

    out("\n%18s bytes total disk space\n", grouped(total, a, sizeof(a)));
    out("%18s bytes available on disk\n\n", grouped(info.free_clusters * cluster, a, sizeof(a)));
    out("%18s bytes in each allocation unit.\n", grouped(cluster, a, sizeof(a)));
    out("%18s allocation units available on disk.\n\n", grouped(info.free_clusters, b, sizeof(b)));
    out("Volume Serial Number is %04X-%04X\n", (unsigned)(info.serial >> 16), (unsigned)(info.serial & 0xFFFF));
}

/** True when @p drive (1 for A:) is a SUBST drive: a directory of another drive, not a volume. */
static bool substituted(int drive)
{
    dos64_drive_info info;

    return dos64_get_drive_info(drive, &info) >= 0 && (info.flags & DOS64_DRIVE_FLAG_SUBST);
}

/**
 * Cuts a label of UTF-8 short to the 11 bytes the volume keeps in the active code page, at a character's end: in a
 * double-byte code page a pair takes two, whatever its UTF-8 takes (D056).
 */
static void cut_label(char *label)
{
    const nls_codepage *codepage = active_codepage();
    size_t              length = strlen(label), bytes = 0;

    if(!codepage) codepage = nls_codepage_find(437);

    for(size_t i = 0; i < length;)
    {
        uint32_t character;
        char     out[2];
        size_t   used  = nls_utf8_decode(label + i, length - i, &character);
        size_t   count = used && codepage ? nls_codepage_encode(codepage, NULL, character, out) : 0;

        if(bytes + (count ? count : 1) > 11)
        {
            label[i] = '\0';
            return;
        }

        bytes += count ? count : 1;
        i += used ? used : 1;
    }
}

static int format_drive(format_job *job)
{
    char letter = (char)('A' + job->drive - 1);

    if(substituted(job->drive))
    {
        out("Cannot format an ASSIGNed or SUBSTed drive.\n");
        return 4;
    }

    if(dos64_ioctl(job->drive, DOS64_IOCTL_DISK_INFO, (uint64_t)&job->info) < 0)
    {
        out("Invalid drive specification\n");
        return 4;
    }

    if(job->info.kind == DOS64_DRIVE_CDROM || job->info.read_only)
    {
        out("Cannot format a read-only or CD-ROM drive.\n");
        return 4;
    }

    if(!job->autotest)
    {
        if(job->info.removable)
            out("Insert new diskette for drive %c:\nand press ENTER when ready...", letter);
        else
            out("\nWARNING, ALL DATA ON NON-REMOVABLE DISK\nDRIVE %c: WILL BE LOST!\nProceed with Format (Y/N)?",
                letter);

        if(job->info.removable ? !read_line((char[2]){0}, 2) : !yes()) return 5;
    }

    if(dos64_ioctl(job->drive, DOS64_IOCTL_LOCK_VOLUME, 0) < 0)
    {
        out("Drive %c: is in use: close the files open on it and try again.\n", letter);
        return 4;
    }

    fs_choice choice = choose(job);
    uint64_t  bytes  = job->info.sectors * job->info.sector_size;

    out("\n%s format of %llu.%02lluM as %s\n", job->quick ? "Quick" : "Full", bytes / (1024 * 1024),
        bytes % (1024 * 1024) * 100 / (1024 * 1024), choice_name(choice));

    bool done = (job->quick || verify(job)) && format_volume(job, choice);

    dos64_ioctl(job->drive, DOS64_IOCTL_UNLOCK_VOLUME, 0);

    if(!done) return 4;

    out("Format complete.\n");

    // SYS says "System transferred".
    if(job->system && !transfer_system(job)) return 4;

    // MS-DOS asked for the label once the volume was ready.
    if(!job->label_given && !job->autotest)
    {
        char label[64];

        out("\nVolume label (11 characters, ENTER for none)? ");

        if(read_line(label, sizeof(label)) && label[0])
        {
            cut_label(label);

            if(dos64_set_label(job->drive, label) < 0) out("Invalid volume label\n");
        }
    }

    summary(job);
    return 0;
}

// ----- The command line

static void usage(void)
{
    out("Formats a disk for use with DOS64.\n\n"
        "FORMAT drive: [/V[:label]] [/Q] [/U] [/S] [/FS:filesystem] [/A:size] [/AUTOTEST]\n\n"
        "  /V[:label]      The volume label; without it, FORMAT asks for one.\n"
        "  /Q              Quick format: writes the filesystem without reading every sector first.\n"
        "  /U              Unconditional: DOS64 never keeps the old volume's data for UNFORMAT.\n"
        "  /S              Copies the system files, as SYS does, to make the volume start DOS64.\n"
        "  /FS:filesystem  FAT (FAT12 or FAT16 by size), FAT12, FAT16, FAT32 or EXFAT; by the partition type and\n"
        "                  size when not given.\n"
        "  /A:size         The size of each allocation unit: 512, 1024, 2048, 4096, 8192, 16K, 32K, 64K and, for\n"
        "                  exFAT, up to 32M.\n"
        "  /AUTOTEST       Asks nothing.\n"
        "  /B /C           Accepted for MS-DOS's batch files; DOS64 needs neither.\n");
}

/** /A's size: a number of bytes, with K or M after it. 0 when it is not a power of two. */
static uint32_t cluster_size(const char *text)
{
    char    *end;
    uint64_t size = strtoull(text, &end, 10);

    if(toupper((unsigned char)*end) == 'K') size *= 1024;
    if(toupper((unsigned char)*end) == 'M') size *= 1024 * 1024;

    return size && size <= 32 * 1024 * 1024 && !(size & (size - 1)) ? (uint32_t)size : 0;
}

int main(int argc, char **argv)
{
    format_job job = {0};

    if(argc) program_path = argv[0];

    for(int i = 1; i < argc; i++)
    {
        const char *a = argv[i];

        if(isalpha((unsigned char)a[0]) && a[1] == ':' && !a[2])
        {
            job.drive = toupper((unsigned char)a[0]) - 'A' + 1;
            continue;
        }

        if(a[0] != '/')
        {
            out("Invalid parameter - %s\n", a);
            return 4;
        }

        const char *value = strchr(a, ':');
        char        name[16];

        snprintf(name, sizeof(name), "%.*s", (int)(value ? value - a - 1 : (long)strlen(a) - 1), a + 1);
        value = value ? value + 1 : NULL;

        if(!strcmp(name, "?"))
        {
            usage();
            return 0;
        }
        else if(!strcasecmp(name, "Q"))
            job.quick = true;
        else if(!strcasecmp(name, "S"))
            job.system = true;
        else if(!strcasecmp(name, "AUTOTEST"))
            job.autotest = true;
        else if(!strcasecmp(name, "U") || !strcasecmp(name, "B") || !strcasecmp(name, "C"))
            continue;
        else if(!strcasecmp(name, "V"))
        {
            job.label_given = value != NULL;

            if(value)
            {
                snprintf(job.label, sizeof(job.label), "%s", value);
                cut_label(job.label);
            }
        }
        else if(!strcasecmp(name, "FS") && value)
        {
            static const char *const names[] = {"", "FAT", "FAT12", "FAT16", "FAT32", "EXFAT"};

            job.filesystem = FS_CHOICE_DEFAULT;

            for(int n = 1; n <= FS_CHOICE_EXFAT; n++)
                if(!strcasecmp(value, names[n])) job.filesystem = (fs_choice)n;

            if(job.filesystem == FS_CHOICE_DEFAULT)
            {
                out("Invalid file system - %s\n", value);
                return 4;
            }
        }
        else if(!strcasecmp(name, "A") && value)
        {
            if(!(job.cluster_size = cluster_size(value)))
            {
                out("Invalid allocation unit size - %s\n", value);
                return 4;
            }
        }
        else if(!strcasecmp(name, "F") || !strcasecmp(name, "T") || !strcasecmp(name, "N") || !strcmp(name, "1") ||
                !strcmp(name, "4") || !strcmp(name, "8"))
        {
            out("Choosing a floppy format needs low-level formatting, which DOS64 does not have yet.\n");
            return 4;
        }
        else
        {
            out("Invalid switch - %s\n", a);
            return 4;
        }
    }

    if(!job.drive)
    {
        out("Required parameter missing - drive letter\n");
        return 4;
    }

    return format_drive(&job);
}