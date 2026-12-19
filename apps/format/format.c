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
 * surface; /Q skips that. The filesystem follows the partition type and size, or /FS.
 *
 * Floppies are formatted as MS-DOS 6 formatted them, through the floppy IOCTLs (D069): the format comes from /F, /T
 * and /N, /1, /4 and /8, or is the drive's own. A disk that already has that format is only verified, unless /U asks
 * for an unconditional format; any other is formatted track by track, and each track read back. The clusters of
 * sectors that cannot be read are marked bad, and a bad track 0 makes the disk unusable.
 */

#include <ctype.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <dos64/dos64.h>
#include <floppy/floppy.h>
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

    // Floppies
    bool              floppy;  ///< The drive takes the floppy IOCTLs.
    bool              unconditional;
    floppy_request    request;  ///< /F, /T, /N, /1, /4 and /8.
    dos64_floppy_info drive_info;
    uint64_t         *bad;  ///< Sectors that cannot be read.
    size_t            bad_count;
    uint32_t          bad_clusters;  ///< Marked bad in the FAT.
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

// ----- Floppies

/** A format's name as MS-DOS gave it: 360K, 1.2M, 1.44M. */
static const char *size_name(const floppy_format *f, char *text, size_t size)
{
    if(f->kib < 1000)
        snprintf(text, size, "%uK", f->kib);
    else if(f->kib % 100)
        snprintf(text, size, "%u.%02uM", f->kib / 1000, f->kib % 1000 / 10);
    else
        snprintf(text, size, "%u.%uM", f->kib / 1000, f->kib % 1000 / 100);

    return text;
}

static dos64_floppy_geometry geometry_of(const floppy_format *f)
{
    return (dos64_floppy_geometry){
        .cylinders = f->cylinders, .heads = f->heads, .sectors = f->sectors, .sector_size = 512};
}

static bool same_geometry(const dos64_floppy_geometry *a, const dos64_floppy_geometry *b)
{ return a->cylinders == b->cylinders && a->heads == b->heads && a->sectors == b->sectors; }

/** The format the switches ask for, which the drive can write; NULL after saying why not. */
static const floppy_format *floppy_target(const format_job *job)
{
    const dos64_floppy_info *info  = &job->drive_info;
    floppy_drive             drive = (floppy_drive)info->drive_type;

    // Drives of other kinds, such as USB ones, are taken as the controller's drive of the same capacity.
    if(!floppy_drive_kib(drive))
        for(int type = FLOPPY_DRIVE_360K; type <= FLOPPY_DRIVE_2880K; type++)
            if(floppy_drive_kib((floppy_drive)type) == info->drive_kib) drive = (floppy_drive)type;

    const floppy_format *f;

    switch(floppy_choose(drive, &job->request, &f))
    {
        case FLOPPY_CHOICE_OK:
            break;
        case FLOPPY_CHOICE_INCOMPATIBLE:
            out("Parameters not compatible\n");
            return NULL;
        default:
            out("Parameters not supported by drive\n");
            return NULL;
    }

    dos64_floppy_geometry wanted = geometry_of(f);

    for(uint32_t i = 0; i < info->count && i < 16; i++)
        if(same_geometry(&info->formats[i], &wanted)) return f;

    out("Parameters not supported by drive\n");
    return NULL;
}

static void note_bad(format_job *job, uint64_t sector)
{
    uint64_t *more = realloc(job->bad, (job->bad_count + 1) * sizeof(*job->bad));

    if(!more) return;

    job->bad                   = more;
    job->bad[job->bad_count++] = sector;
}

/** Says why a floppy command failed; true when the format must stop. */
static bool floppy_error(const format_job *job, int64_t error)
{
    switch(-error)
    {
        case DOS64_E_WRITE_PROTECT:
            out("\nWrite protect error\n");
            return true;
        case DOS64_E_NOT_READY:
            out("\nNot ready reading drive %c\n", 'A' + job->drive - 1);
            return true;
        case DOS64_E_NOT_SUPPORTED:
            out("\nParameters not supported by drive\n");
            return true;
        default:
            return false;
    }
}

/** Reads a track back, one sector at a time once the whole does not read, noting the sectors that do not. */
static bool check_track(format_job *job, const floppy_format *f, uint64_t first)
{
    static uint8_t       track[64 * 512];
    dos64_sector_request request = {.sector = first, .count = f->sectors, .buffer = track};
    int64_t              result  = dos64_ioctl(job->drive, DOS64_IOCTL_READ_SECTORS, (uint64_t)&request);

    if(result >= 0) return true;
    if(floppy_error(job, result)) return false;

    for(uint32_t i = 0; i < f->sectors; i++)
    {
        dos64_sector_request one = {.sector = first + i, .count = 1, .buffer = track};

        if(dos64_ioctl(job->drive, DOS64_IOCTL_READ_SECTORS, (uint64_t)&one) < 0) note_bad(job, first + i);
    }

    return true;
}

/**
 * Formats every track of the disk in @p f, or with @p low_level false only reads them back, as MS-DOS checked a disk
 * that already had the format. False when the format must stop.
 */
static bool floppy_tracks(format_job *job, const floppy_format *f, bool low_level)
{
    uint32_t tracks = (uint32_t)f->cylinders * f->heads;
    unsigned shown  = 101;

    for(uint32_t t = 0; t < tracks; t++)
    {
        unsigned percent = t * 100 / tracks;
        uint64_t first   = (uint64_t)t * f->sectors;

        if(percent != shown)
        {
            out("\r%3u percent completed.", percent);
            shown = percent;
        }

        if(low_level)
        {
            dos64_format_track track  = {.geometry = geometry_of(f),
                                         .cylinder = (uint16_t)(t / f->heads),
                                         .head     = (uint8_t)(t % f->heads),
                                         .flags    = DOS64_FORMAT_VERIFY};
            int64_t            result = dos64_ioctl(job->drive, DOS64_IOCTL_FORMAT_TRACK, (uint64_t)&track);

            if(result < 0 && floppy_error(job, result)) return false;

            // A track that does not read back has its sectors looked at one by one.
            if(result < 0 && !check_track(job, f, first)) return false;
        }
        else if(!check_track(job, f, first))
            return false;

        // Nothing can stand in for track 0, which holds the boot sector, the FATs and the root directory.
        if(job->bad_count && job->bad[0] < (uint64_t)f->sectors * f->heads)
        {
            out("\nInvalid media or Track 0 bad - disk unusable\n");
            return false;
        }

        if(dos64_console_status() > 0 && read_key() == 3)
        {
            out("\n");
            return false;
        }
    }

    out("\r100 percent completed.\n");
    return true;
}

/** The low-level part of a floppy's format; false when the format must stop. */
static bool format_floppy(format_job *job)
{
    const floppy_format *f = floppy_target(job);
    char                 name[16];

    if(!f) return false;

    size_name(f, name, sizeof(name));

    dos64_floppy_geometry wanted   = geometry_of(f);
    bool                  existing = job->drive_info.media.cylinders != 0;
    bool                  same     = existing && same_geometry(&job->drive_info.media, &wanted);
    bool                  low      = job->unconditional || !same;

    if(job->quick && !same)
    {
        out("Invalid existing format.\nThis disk cannot be QuickFormatted.\n");

        if(!job->autotest)
        {
            out("Proceed with Unconditional Format (Y/N)?");

            if(!yes()) return false;
        }

        job->quick = false;
        low        = true;
    }

    if(job->quick)
    {
        out("Checking existing disk format.\nQuickFormatting %s\n", name);
        return true;
    }

    if(existing && !same && !job->unconditional && !job->autotest)
    {
        out("Existing format differs from that specified.\nThis disk cannot be unformatted.\n"
            "Proceed with Format (Y/N)?");

        if(!yes()) return false;
    }

    if(!low) out("Checking existing disk format.\n");

    out("%s %s\n", low ? "Formatting" : "Verifying", name);

    if(!floppy_tracks(job, f, low))
    {
        out("Format terminated.\n");
        return false;
    }

    // The disk's size is the new format's now.
    dos64_ioctl(job->drive, DOS64_IOCTL_DISK_INFO, (uint64_t)&job->info);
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

        // A floppy gets the layout DOS gave its size: tracks, heads, media byte and root directory.
        if(job->floppy) options.sectors_per_track = options.heads = options.media = 0;

        status = fs_fat_format(&device, &options);

        if(status == FS_OK && job->bad_count)
        {
            uint32_t marked = 0;

            if((status = fs_fat_mark_bad(&device, job->bad, job->bad_count, &marked)) == FS_IO_ERROR)
            {
                out("Invalid media or Track 0 bad - disk unusable\n");
                return false;
            }

            job->bad_clusters = marked;
        }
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

    if(job->bad_clusters) out("%18s bytes in bad sectors\n", grouped(job->bad_clusters * cluster, a, sizeof(a)));

    out("%18s bytes available on disk\n\n", grouped(info.free_clusters * cluster, a, sizeof(a)));
    out("%18s bytes in each allocation unit.\n", grouped(cluster, a, sizeof(a)));
    out("%18s allocation units available on disk.\n\n", grouped(info.free_clusters, b, sizeof(b)));
    out("Volume Serial Number is %04X-%04X\n", (unsigned)(info.serial >> 16), (unsigned)(info.serial & 0xFFFF));
}

/** True when @p drive (1 for A:) is a SUBST drive: a directory of another drive, not a volume. */
static bool substituted(int drive)
{
    dos64_drive_info info;

    return dos64_get_drive_info(drive, &info) >= 0 &&
           (info.flags & (DOS64_DRIVE_FLAG_SUBST | DOS64_DRIVE_FLAG_ASSIGNED));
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

    job->floppy = dos64_ioctl(job->drive, DOS64_IOCTL_FLOPPY_INFO, (uint64_t)&job->drive_info) >= 0;

    if(job->info.kind == DOS64_DRIVE_CDROM || (job->info.read_only && !job->floppy))
    {
        out("Cannot format a read-only or CD-ROM drive.\n");
        return 4;
    }

    bool chosen = job->request.kib || job->request.tracks || job->request.sectors || job->request.one_side ||
                  job->request.four || job->request.eight;

    if(chosen && !job->floppy)
    {
        out("Parameters not supported by drive\n");
        return 4;
    }

    // The switches are checked before the diskette is asked for.
    if(job->floppy && !floppy_target(job)) return 4;

    if(!job->autotest)
    {
        if(job->info.removable)
            out("Insert new diskette for drive %c:\nand press ENTER when ready...", letter);
        else
            out("\nWARNING, ALL DATA ON NON-REMOVABLE DISK\nDRIVE %c: WILL BE LOST!\nProceed with Format (Y/N)?",
                letter);

        if(job->info.removable ? !read_line((char[2]){0}, 2) : !yes()) return 5;
    }

    // The disk asked for is in the drive now.
    if(job->floppy)
    {
        dos64_ioctl(job->drive, DOS64_IOCTL_FLOPPY_INFO, (uint64_t)&job->drive_info);
        dos64_ioctl(job->drive, DOS64_IOCTL_DISK_INFO, (uint64_t)&job->info);

        if(job->info.read_only)
        {
            out("\nWrite protect error\nFormat terminated.\n");
            return 4;
        }
    }

    if(dos64_ioctl(job->drive, DOS64_IOCTL_LOCK_VOLUME, 0) < 0)
    {
        out("Drive %c: is in use: close the files open on it and try again.\n", letter);
        return 4;
    }

    bool done;

    free(job->bad);
    job->bad          = NULL;
    job->bad_count    = 0;
    job->bad_clusters = 0;

    if(job->floppy)
    {
        out("\n");
        done = format_floppy(job) && format_volume(job, choose(job));
    }
    else
    {
        fs_choice choice = choose(job);
        uint64_t  bytes  = job->info.sectors * job->info.sector_size;

        out("\n%s format of %llu.%02lluM as %s\n", job->quick ? "Quick" : "Full", bytes / (1024 * 1024),
            bytes % (1024 * 1024) * 100 / (1024 * 1024), choice_name(choice));

        done = (job->quick || verify(job)) && format_volume(job, choice);
    }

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
        "FORMAT drive: [/V[:label]] [/Q] [/U] [/S] [/FS:filesystem] [/A:size]\n"
        "              [/AUTOTEST]\n"
        "FORMAT drive: [/V[:label]] [/Q] [/U] [/S] [/F:size]\n"
        "FORMAT drive: [/V[:label]] [/Q] [/U] [/S] [/T:tracks /N:sectors]\n"
        "FORMAT drive: [/V[:label]] [/Q] [/U] [/S] [/1] [/4] [/8]\n\n"
        "  /V[:label]      The volume label; without it, FORMAT asks for one.\n"
        "  /Q              Quick format: writes the filesystem without reading every\n"
        "                  sector first.\n"
        "  /U              Unconditional: formats a floppy track by track even when it\n"
        "                  already has the format.\n"
        "  /F:size         The size of the floppy: 160, 180, 320, 360, 720, 1.2, 1.44,\n"
        "                  1.68 or 2.88.\n"
        "  /T:tracks       The tracks of each side of the floppy, with /N.\n"
        "  /N:sectors      The sectors of each track, with /T.\n"
        "  /1              One side of the floppy.\n"
        "  /4              A 5.25\" 360K floppy in a 1.2M drive.\n"
        "  /8              Eight sectors a track.\n"
        "  /S              Copies the system files, as SYS does, to make the volume\n"
        "                  start DOS64.\n"
        "  /FS:filesystem  FAT (FAT12 or FAT16 by size), FAT12, FAT16, FAT32 or EXFAT;\n"
        "                  by the partition type and size when not given.\n"
        "  /A:size         The size of each allocation unit: 512, 1024, 2048, 4096,\n"
        "                  8192, 16K, 32K, 64K and, for exFAT, up to 32M.\n"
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
        else if(!dos64_stricmp(name, "Q"))
            job.quick = true;
        else if(!dos64_stricmp(name, "S"))
            job.system = true;
        else if(!dos64_stricmp(name, "AUTOTEST"))
            job.autotest = true;
        else if(!dos64_stricmp(name, "U"))
            job.unconditional = true;
        else if(!dos64_stricmp(name, "B") || !dos64_stricmp(name, "C"))
            continue;
        else if(!dos64_stricmp(name, "V"))
        {
            job.label_given = value != NULL;

            if(value)
            {
                snprintf(job.label, sizeof(job.label), "%s", value);
                cut_label(job.label);
            }
        }
        else if(!dos64_stricmp(name, "FS") && value)
        {
            static const char *const names[] = {"", "FAT", "FAT12", "FAT16", "FAT32", "EXFAT"};

            job.filesystem = FS_CHOICE_DEFAULT;

            for(int n = 1; n <= FS_CHOICE_EXFAT; n++)
                if(!dos64_stricmp(value, names[n])) job.filesystem = (fs_choice)n;

            if(job.filesystem == FS_CHOICE_DEFAULT)
            {
                out("Invalid file system - %s\n", value);
                return 4;
            }
        }
        else if(!dos64_stricmp(name, "A") && value)
        {
            if(!(job.cluster_size = cluster_size(value)))
            {
                out("Invalid allocation unit size - %s\n", value);
                return 4;
            }
        }
        else if(!dos64_stricmp(name, "F") && value)
        {
            if(!(job.request.kib = floppy_parse_size(value)))
            {
                out("Invalid media size - %s\n", value);
                return 4;
            }
        }
        else if((!dos64_stricmp(name, "T") || !dos64_stricmp(name, "N")) && value)
        {
            char         *end;
            unsigned long number = strtoul(value, &end, 10);

            if(*end || !number || number > 255)
            {
                out("Invalid parameter - %s\n", a);
                return 4;
            }

            if(toupper((unsigned char)name[0]) == 'T')
                job.request.tracks = (uint16_t)number;
            else
                job.request.sectors = (uint16_t)number;
        }
        else if(!strcmp(name, "1"))
            job.request.one_side = true;
        else if(!strcmp(name, "4"))
            job.request.four = true;
        else if(!strcmp(name, "8"))
            job.request.eight = true;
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

    int code;

    // MS-DOS offered to format the next diskette.
    for(;;)
    {
        code = format_drive(&job);

        if(code || !job.floppy || job.autotest) break;

        out("\nFormat another (Y/N)?");

        if(!yes()) break;

        out("\n");
    }

    free(job.bad);
    return code;
}