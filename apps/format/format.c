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
 *
 * Unless /U is given, the sectors the format writes are saved first for UNFORMAT (D196), into MIRROR.FIL on the volume
 * as it is, out of the format's way, and MIRORSAV.FIL on the new volume finds them.
 *
 * /XDF makes an XDF diskette (D597), in one of the floppy controller's drives: every track is formatted and its
 * sectors written and read back by their ID fields, through the raw floppy IOCTLs (D227), as lib/floppy's layouts
 * place them, and the volume, built in memory, goes on cylinder 0 last, with the clusters whose sectors did not read
 * back marked bad.
 */

#include <ctype.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <dos64.h>
#include <floppy/floppy.h>
#include <floppy/xdf.h>
#include <fs/format.h>
#include <ioctl.h>
#include <mirror/volume.h>
#include <nls/dbcsfile.h>

#include "xdfvolume.h"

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
    bool              unusable;      ///< Track 0 is bad.

    // XDF diskettes
    bool xdf;       ///< /XDF
    int  xdf_size;  ///< /XDF:size, the logical sectors a track of the format asked for; 0 for the drive's own.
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
/** Formats or verifies the diskette's tracks; @p checked when "Checking existing disk format" is said already. */
static bool format_floppy(format_job *job, bool checked)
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
        out("%sQuickFormatting %s\n", checked ? "" : "Checking existing disk format.\n", name);
        return true;
    }

    if(existing && !same && !job->unconditional && !job->autotest)
    {
        out("Existing format differs from that specified.\nThis disk cannot be unformatted.\n"
            "Proceed with Format (Y/N)?");

        if(!yes()) return false;
    }

    if(!low && !checked) out("Checking existing disk format.\n");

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

/** Writes the filesystem on @p device; the bad sectors found are marked when @p mark_bad. */
static fs_status write_filesystem(format_job *job, fs_choice choice, const fs_device *device, bool mark_bad)
{
    fs_status status;

    if(choice == FS_CHOICE_EXFAT)
    {
        fs_exfat_format_options options = {.cluster_size = job->cluster_size,
                                           .label        = job->label_given ? job->label : NULL,
                                           .hidden       = job->info.first_sector};

        status = fs_exfat_format(device, &options);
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

        status = fs_fat_format(device, &options);

        if(status == FS_OK && job->bad_count && mark_bad)
        {
            uint32_t marked = 0;

            if((status = fs_fat_mark_bad(device, job->bad, job->bad_count, &marked)) == FS_IO_ERROR)
            {
                job->unusable = true;
                return FS_IO_ERROR;
            }

            job->bad_clusters = marked;
        }
    }

    return status;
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
    fs_status status = write_filesystem(job, choice, &device, true);

    if(job->unusable)
    {
        out("Invalid media or Track 0 bad - disk unusable\n");
        return false;
    }

    if(status == FS_UNSUPPORTED)
        out("%s cannot be used on a volume of this size, or with that cluster size.\n", choice_name(choice));
    else if(status != FS_OK)
        out("Error writing the volume. Format terminated.\n");

    return status == FS_OK;
}

// ----- UNFORMAT information (D196)

#define MARGIN_CLUSTERS 16  ///< Clusters past the format's that MIRORSAV.FIL and a grown root directory may take.
#define WRITTEN_MAX     64  ///< Ranges of sectors a format writes, kept apart.
#define SAVE_RUNS_MAX   30  ///< Runs of MIRROR.FIL that MIRORSAV.FIL holds.

/**
 * The sectors a format writes, from a dry run on a device that only records them. The sectors written with anything
 * but zeros are kept, few as they are, for the formatter reads some back, as it does to write the label.
 */
typedef struct
{
    mirror_range written[WRITTEN_MAX];
    uint32_t     count;
    uint32_t     sector_size;
    uint64_t    *kept;  ///< The sectors kept, and their contents in @p data, in the same order.
    uint8_t     *data;
    size_t       kept_count, kept_max;
} recording;

static void forget(recording *r)
{
    free(r->kept);
    free(r->data);
    r->kept       = NULL;
    r->data       = NULL;
    r->kept_count = r->kept_max = 0;
}

/** The sector's contents kept, or NULL. */
static uint8_t *kept_sector(const recording *r, uint64_t sector)
{
    for(size_t i = 0; i < r->kept_count; i++)
        if(r->kept[i] == sector) return r->data + i * r->sector_size;

    return NULL;
}

static bool keep_sector(recording *r, uint64_t sector, const uint8_t *data)
{
    uint8_t *at   = kept_sector(r, sector);
    bool     zero = true;

    for(uint32_t i = 0; i < r->sector_size && zero; i++) zero = !data[i];

    if(at || !zero)
    {
        if(!at)
        {
            if(r->kept_count == r->kept_max)
            {
                size_t    max  = r->kept_max ? r->kept_max * 2 : 64;
                uint64_t *kept = realloc(r->kept, max * sizeof(uint64_t));

                if(kept) r->kept = kept;

                uint8_t *bytes = kept ? realloc(r->data, max * r->sector_size) : NULL;

                if(!bytes) return false;

                r->data     = bytes;
                r->kept_max = max;
            }

            r->kept[r->kept_count] = sector;
            at                     = r->data + r->kept_count++ * r->sector_size;
        }

        memcpy(at, data, r->sector_size);
    }

    return true;
}

static bool record_read(void *context, uint64_t sector, uint32_t count, void *buffer)
{
    const recording *r = context;
    uint8_t         *p = buffer;

    for(uint32_t i = 0; i < count; i++, p += r->sector_size)
    {
        const uint8_t *kept = kept_sector(r, sector + i);

        if(kept)
            memcpy(p, kept, r->sector_size);
        else
            memset(p, 0, r->sector_size);
    }

    return true;
}

static bool record_write(void *context, uint64_t sector, uint32_t count, const void *buffer)
{
    recording *r   = context;
    uint64_t   end = sector + count;

    for(uint32_t i = 0; i < count; i++)
        if(!keep_sector(r, sector + i, (const uint8_t *)buffer + (size_t)i * r->sector_size)) return false;

    // Joined to the ranges it touches; when there are too many, the last range takes in the rest.
    for(uint32_t i = 0; i < r->count; i++)
    {
        mirror_range *w = &r->written[i];

        if(sector <= w->sector + w->count && end >= w->sector)
        {
            uint64_t first = sector < w->sector ? sector : w->sector;
            uint64_t last  = end > w->sector + w->count ? end : w->sector + w->count;

            *w = (mirror_range){first, last - first};
            return true;
        }
    }

    if(r->count < WRITTEN_MAX)
        r->written[r->count++] = (mirror_range){sector, count};
    else
    {
        mirror_range *w     = &r->written[WRITTEN_MAX - 1];
        uint64_t      first = sector < w->sector ? sector : w->sector;
        uint64_t      last  = end > w->sector + w->count ? end : w->sector + w->count;

        *w = (mirror_range){first, last - first};
    }

    return true;
}

static int compare_ranges(const void *a, const void *b)
{
    const mirror_range *x = a, *y = b;

    return x->sector < y->sector ? -1 : x->sector > y->sector;
}

/** The size of a file, 0 when there is none. */
static uint64_t file_size(const char *path)
{
    int64_t handle = dos64_open(path, DOS64_OPEN_READ, 0);

    if(handle < 0) return 0;

    int64_t size = dos64_seek(handle, 0, DOS64_SEEK_END);

    dos64_close(handle);
    return size > 0 ? (uint64_t)size : 0;
}

/** Clusters that /S's system files take on a volume of @p cluster_bytes clusters, with their directories. */
static uint64_t system_clusters(uint64_t cluster_bytes)
{
    // The file system's mini and full drivers are about FAT's size for exFAT too.
    static const char *const files[] = {"DOS64.SYS", "COMMAND.COM", "EFI\\BOOT\\BOOTX64.EFI", "FAT.MFS",
                                        "DOS64\\FAT.IFS"};
    const char              *comspec = getenv("COMSPEC");
    char                     drive   = comspec && isalpha((unsigned char)comspec[0]) ? comspec[0] : 'C';
    uint64_t                 total   = 8;

    for(size_t i = 0; i < sizeof(files) / sizeof(files[0]); i++)
    {
        char     path[64];
        uint64_t size;

        snprintf(path, sizeof(path), "%c:\\%s", drive, files[i]);

        if(!(size = file_size(path))) size = 1024 * 1024;

        total += (size + cluster_bytes - 1) / cluster_bytes + 1;
    }

    return total;
}

typedef enum
{
    UNFORMAT_SAVED,    ///< The image is saved; MIRORSAV.FIL goes on the new volume.
    UNFORMAT_NONE,     ///< No image: the format goes on.
    UNFORMAT_STOPPED,  ///< No image, and the user stopped the format.
} unformat_save;

/**
 * Saves every sector the format is about to write, and the clusters past them that MIRORSAV.FIL and /S take, into
 * MIRROR.FIL on the volume as it is, out of their way. The format is tried first on a device that only records
 * where it writes.
 */
static unformat_save save_unformat(format_job *job, fs_choice choice, mirror_drive *d, mirror_range *runs,
                                   uint32_t *run_count)
{
    static recording r;

    forget(&r);
    mirror_layout old, fresh;
    uint8_t      *boot = malloc(job->info.sector_size);
    bool          have = false;

    dos64_commit_buffers(0);

    if(boot && mirror_drive_open(job->drive, d) && mirror_drive_read(d, 0, 1, boot))
        have = mirror_layout_read(boot, d->sector_size, &old);

    free(boot);

    // A volume with no FAT or exFAT filesystem has nothing to put back.
    if(!have) return UNFORMAT_NONE;

    memset(&r, 0, sizeof(r));
    r.sector_size = job->info.sector_size;

    fs_device device = {.sector_size = job->info.sector_size,
                        .sectors     = job->info.sectors,
                        .read        = record_read,
                        .write       = record_write,
                        .context     = &r,
                        .allocate    = malloc,
                        .free        = free,
                        .codepage    = active_codepage(),
                        .now         = now};

    // A format that cannot be written says so itself.
    uint8_t *written_boot = NULL;

    if(write_filesystem(job, choice, &device, false) != FS_OK || !r.count || !(written_boot = kept_sector(&r, 0)) ||
       !mirror_layout_read(written_boot, r.sector_size, &fresh))
    {
        forget(&r);
        return UNFORMAT_NONE;
    }

    forget(&r);

    uint64_t cluster_bytes = (uint64_t)fresh.cluster_sectors * fresh.sector_size;
    uint64_t margin = (MARGIN_CLUSTERS + (job->system ? system_clusters(cluster_bytes) : 0)) * fresh.cluster_sectors;

    // The volume's start, up to the last sector the format writes near it, and the margin; then any range further.
    mirror_range save[WRITTEN_MAX + 1];
    uint32_t     count = 1;

    qsort(r.written, r.count, sizeof(mirror_range), compare_ranges);
    save[0] = (mirror_range){0, 0};

    for(uint32_t i = 0; i < r.count; i++)
    {
        uint64_t end = r.written[i].sector + r.written[i].count;

        if(r.written[i].sector <= save[0].count + margin)
        {
            if(end > save[0].count) save[0].count = end;
        }
        else
            save[count++] = r.written[i];
    }

    save[0].count = save[0].count + margin < job->info.sectors ? save[0].count + margin : job->info.sectors;

    out("Saving UNFORMAT information.\n");

    mirror_status status =
        mirror_save_image(d, MIRROR_BY_FORMAT, save, count, save, count, false, runs, MIRROR_RUNS_MAX, run_count);

    if(status == MIRROR_OK && *run_count <= SAVE_RUNS_MAX) return UNFORMAT_SAVED;

    if(status == MIRROR_E_SPACE)
        out("There is not enough room on the drive for the UNFORMAT information.\n");
    else
        out("The UNFORMAT information cannot be written%s.\n",
            status == MIRROR_OK ? ": MIRROR.FIL is in too many pieces" : "");

    out("This disk cannot be unformatted.\n");

    if(job->autotest) return UNFORMAT_NONE;

    out("Proceed with Format (Y/N)?");
    return yes() ? UNFORMAT_NONE : UNFORMAT_STOPPED;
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

// ----- XDF diskettes (D597)

/** The XDF format of /XDF which the drive records; NULL after saying why not. */
static const xdf_format *xdf_target(const format_job *job)
{
    unsigned kib = job->floppy && job->drive_info.drive_type ? job->drive_info.drive_kib : 0;

    if(kib != 1200 && kib != 1440 && kib != 2880)
    {
        out("XDF diskettes are formatted only in the floppy controller's drives.\n");
        return NULL;
    }

    // The drive's own: its largest.
    int sectors = job->xdf_size ? job->xdf_size : kib == 1200 ? 19 : kib == 1440 ? 23 : 46;

    if(sectors == 19 ? kib != 1200 : sectors == 23 ? kib == 1200 : kib != 2880)
    {
        out("Parameters not supported by drive\n");
        return NULL;
    }

    for(size_t i = 0; xdf_format_at(i); i++)
        if(xdf_format_at(i)->sectors == sectors) return xdf_format_at(i);

    return NULL;
}

/** A sector by its ID: read, or written when @p write. */
static int64_t xdf_raw(const format_job *job, const xdf_format *f, bool write, uint8_t cylinder, uint8_t head,
                       xdf_sector sector, uint8_t *data)
{
    dos64_raw_sector request = {.cylinder  = cylinder,
                                .head      = head,
                                .id        = sector.id,
                                .size_code = sector.size_code,
                                .rate      = f->rate,
                                .buffer    = data};

    return dos64_ioctl(job->drive, write ? DOS64_IOCTL_FLOPPY_WRITE_RAW : DOS64_IOCTL_FLOPPY_READ_RAW,
                       (uint64_t)(uintptr_t)&request);
}

/**
 * Formats cylinder @p cylinder as XDF and writes its sectors from @p image, an image file's layout of the diskette,
 * reading each back. The logical sectors of those that do not read back are noted bad. False when the format must
 * stop, which it has said why.
 */
static bool xdf_cylinder(format_job *job, const xdf_format *f, uint8_t cylinder, const uint8_t *image)
{
    static uint8_t sector[XDF_MAX_SECTOR], again[XDF_MAX_SECTOR];
    uint32_t       per = 2u * f->sectors;

    for(uint8_t head = 0; head < XDF_HEADS; head++)
    {
        uint8_t          ids[XDF_MAX_SLOTS * 4];
        xdf_track_format command;
        size_t           count  = xdf_format_track(f, cylinder, head, ids, &command);
        dos64_raw_format track  = {.cylinder  = cylinder,
                                   .head      = head,
                                   .size_code = command.size_code,
                                   .sectors   = (uint8_t)count,
                                   .gap       = command.gap,
                                   .fill      = command.fill,
                                   .rate      = f->rate,
                                   .ids       = ids};
        int64_t          result = dos64_ioctl(job->drive, DOS64_IOCTL_FLOPPY_FORMAT_RAW, (uint64_t)(uintptr_t)&track);
        bool             formatted = result >= 0;

        if(!formatted && floppy_error(job, result)) return false;

        xdf_sector sectors[XDF_MAX_TRACK];
        size_t     n = xdf_track_sectors(f, cylinder, head, sectors, XDF_MAX_TRACK);

        for(size_t i = 0; i < n; i++)
        {
            uint32_t size = 128u << sectors[i].size_code;

            memset(sector, 0, size);

            // The sector from the logical sectors of the image it holds.
            for(uint32_t position = 0; position < per; position++)
            {
                xdf_place p;
                uint32_t  lba = cylinder * per + position;

                if(xdf_locate(f, lba, true, &p) && p.kind == XDF_SECTOR && p.head == head && p.id == sectors[i].id)
                    memcpy(sector + p.offset, image + (uint64_t)lba * 512, 512);
            }

            // A track that did not format has no sector that reads.
            result = 0;

            if(formatted && (result = xdf_raw(job, f, true, cylinder, head, sectors[i], sector)) >= 0 &&
               (result = xdf_raw(job, f, false, cylinder, head, sectors[i], again)) >= 0 &&
               !memcmp(sector, again, size))
                continue;

            if(result < 0 && floppy_error(job, result)) return false;

            // Its logical sectors as the volume has them, which the standard sectors are not in.
            for(uint32_t position = 0; position < per; position++)
            {
                xdf_place p;
                uint32_t  lba = cylinder * per + position;

                if(xdf_locate(f, lba, false, &p) && p.kind == XDF_SECTOR && p.head == head && p.id == sectors[i].id)
                    note_bad(job, lba);
            }

            if(cylinder == 0 || sectors[i].id < 0x81)
            {
                job->unusable = true;
                return true;
            }
        }
    }

    return true;
}

/** Formats the diskette in the drive as XDF; FORMAT's exit code. */
static int format_xdf(format_job *job, const xdf_format *f)
{
    uint64_t bytes  = (uint64_t)xdf_total(f) * 512;
    uint8_t *volume = malloc(bytes), *image = calloc(bytes, 1);
    int      code = 4;

    free(job->bad);
    job->bad       = NULL;
    job->bad_count = 0;
    job->unusable  = false;

    if(!volume || !image)
    {
        out("Insufficient memory.\n");
        goto done;
    }

    out("\nFormatting XDF %s\n", f->name);

    // Cylinder 0, which holds the volume, goes last: it says which sectors of the others did not read back.
    for(unsigned cylinder = XDF_CYLINDERS - 1; cylinder > 0; cylinder--)
    {
        out("\r%3u percent completed.", (XDF_CYLINDERS - 1 - cylinder) * 100 / XDF_CYLINDERS);

        if(!xdf_cylinder(job, f, (uint8_t)cylinder, image) || (dos64_console_status() > 0 && read_key() == 3))
        {
            out("\nFormat terminated.\n");
            goto done;
        }
    }

    // MS-DOS asked for the label once the disk was formatted; an XDF volume is made with it.
    if(!job->label_given && !job->autotest)
    {
        out("\r100 percent completed.\n\nVolume label (11 characters, ENTER for none)? ");

        if(!read_line(job->label, sizeof(job->label))) job->label[0] = 0;

        cut_label(job->label);
        out("\n");
    }

    if(!xdf_volume_build(f, job->label, active_codepage(), now, volume) ||
       !xdf_volume_mark_bad(f, volume, job->bad, job->bad_count) ||
       !xdf_volume_image(f, volume, active_codepage(), now, image))
    {
        out("Error writing the volume. Format terminated.\n");
        goto done;
    }

    job->bad_count = 0;

    if(!xdf_cylinder(job, f, 0, image))
    {
        out("Format terminated.\n");
        goto done;
    }

    if(job->unusable || job->bad_count)
    {
        out("\nInvalid media or Track 0 bad - disk unusable\n");
        goto done;
    }

    if(job->label_given || job->autotest) out("\r100 percent completed.\n");

    out("Format complete.\n");

    xdf_volume_info info;
    char            a[32], b[32];

    xdf_volume_get_info(f, volume, &info);

    unsigned long long cluster = info.cluster_size, free_clusters = info.clusters - info.bad;

    out("\n%18s bytes total disk space\n", grouped(info.clusters * cluster, a, sizeof(a)));
    out("%18s bytes in bad sectors\n", grouped(info.bad * cluster, a, sizeof(a)));
    out("%18s bytes available on disk\n\n", grouped(free_clusters * cluster, a, sizeof(a)));
    out("%18s bytes in each allocation unit.\n", grouped(cluster, a, sizeof(a)));
    out("%18s allocation units available on disk.\n\n", grouped(free_clusters, b, sizeof(b)));
    out("Volume Serial Number is %04X-%04X\n", (unsigned)(info.serial >> 16), (unsigned)(info.serial & 0xFFFF));

    if(dos64_xdf(-1) == 0) out("\nType XDF to use the files of XDF diskettes.\n");

    code = 0;

done:
    free(volume);
    free(image);
    return code;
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

    // An XDF diskette is a format of its own, a volume of its own kind, and is not a system disk.
    const xdf_format *xdf = NULL;

    if(job->xdf)
    {
        if(chosen || job->quick || job->system || job->filesystem != FS_CHOICE_DEFAULT || job->cluster_size)
        {
            out("Parameters not compatible\n");
            return 4;
        }

        if(!(xdf = xdf_target(job))) return 4;
    }

    // The switches are checked before the diskette is asked for.
    if(job->floppy && !xdf && !floppy_target(job)) return 4;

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

    // Every track of an XDF diskette is written: nothing is left to unformat.
    if(xdf)
    {
        if(dos64_ioctl(job->drive, DOS64_IOCTL_LOCK_VOLUME, 0) == -DOS64_E_ACCESS_DENIED)
        {
            out("Drive %c: is in use: close the files open on it and try again.\n", letter);
            return 4;
        }

        int code = format_xdf(job, xdf);

        dos64_ioctl(job->drive, DOS64_IOCTL_UNLOCK_VOLUME, 0);
        return code;
    }

    // Unless the format is unconditional or rewrites the tracks, what it overwrites is saved for UNFORMAT first.
    fs_choice            choice = choose(job);
    static mirror_drive  mirror;
    static mirror_range  runs[MIRROR_RUNS_MAX];
    uint32_t             run_count = 0;
    unformat_save        saved     = UNFORMAT_NONE;
    const floppy_format *f         = job->floppy ? floppy_target(job) : NULL;
    bool                 keeps     = !job->unconditional;

    if(job->floppy)
    {
        dos64_floppy_geometry wanted = f ? geometry_of(f) : (dos64_floppy_geometry){0};

        keeps = keeps && f && job->drive_info.media.cylinders && same_geometry(&job->drive_info.media, &wanted);
    }

    if(keeps)
    {
        if(job->floppy) out("\nChecking existing disk format.\n");

        if((saved = save_unformat(job, choice, &mirror, runs, &run_count)) == UNFORMAT_STOPPED) return 5;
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
        done = format_floppy(job, keeps) && format_volume(job, choice);
    }
    else
    {
        uint64_t bytes = job->info.sectors * job->info.sector_size;

        out("\n%s format of %llu.%02lluM as %s\n", job->quick ? "Quick" : "Full", bytes / (1024 * 1024),
            bytes % (1024 * 1024) * 100 / (1024 * 1024), choice_name(choice));

        done = (job->quick || verify(job)) && format_volume(job, choice);
    }

    dos64_ioctl(job->drive, DOS64_IOCTL_UNLOCK_VOLUME, 0);

    // MIRORSAV.FIL, on the new volume, finds the image; on a volume left as it was, too.
    if(saved == UNFORMAT_SAVED && !mirror_write_save_file(&mirror, runs, run_count))
        out("The UNFORMAT information cannot be written: this disk cannot be unformatted.\n");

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
        "FORMAT drive: [/V[:label]] [/Q] [/U] [/S] [/1] [/4] [/8]\n"
        "FORMAT drive: [/V[:label]] /XDF[:size]\n\n"
        "  /V[:label]      The volume label; without it, FORMAT asks for one.\n"
        "  /Q              Quick format: writes the filesystem without reading every\n"
        "                  sector first.\n"
        "  /U              Unconditional: saves no UNFORMAT information, and formats a\n"
        "                  floppy track by track even when it already has the format.\n"
        "  /F:size         The size of the floppy: 160, 180, 320, 360, 720, 1.2, 1.44,\n"
        "                  1.68 or 2.88.\n"
        "  /T:tracks       The tracks of each side of the floppy, with /N.\n"
        "  /N:sectors      The sectors of each track, with /T.\n"
        "  /1              One side of the floppy.\n"
        "  /4              A 5.25\" 360K floppy in a 1.2M drive.\n"
        "  /8              Eight sectors a track.\n"
        "  /XDF[:size]     An XDF diskette, in the floppy controller's drives: 1.52,\n"
        "                  1.86 or 3.68; the drive's largest when not given.\n"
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
        else if(!dos64_stricmp(name, "XDF"))
        {
            static const char *const sizes[]  = {"1.52", "1.86", "3.68"};
            static const int         tracks[] = {19, 23, 46};

            job.xdf      = true;
            job.xdf_size = 0;

            for(int n = 0; value && n < 3; n++)
                if(!strcmp(value, sizes[n])) job.xdf_size = tracks[n];

            if(value && !job.xdf_size)
            {
                out("Invalid media size - %s\n", value);
                return 4;
            }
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