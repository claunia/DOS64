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
 * @file setup.c
 * @brief SETUP: installs DOS64 on a disk, from the drive it runs from, through its screens or its switches.
 *
 * The partitions are written through the disk's sector IOCTLs and the files through lib/fs, so that SETUP needs no
 * drive letter for them: a new partition gets one only when DOS64 starts again. Drives on the disk whose sectors
 * SETUP writes are locked first, which dismounts them.
 */

#include <ctype.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <efiboot/efiboot.h>
#include <fs/format.h>
#include <fs/fs.h>
#include <nls/dbcsfile.h>

#include "cache.h"
#include "setup.h"

static void out(const char *format, ...) __attribute__((format(printf, 1, 2)));

static void out(const char *format, ...)
{
    va_list arguments;

    va_start(arguments, format);
    vprintf(format, arguments);
    va_end(arguments);
    fflush(stdout);
}

static void error(setup_state *s, const char *format, ...) __attribute__((format(printf, 2, 3)));

static void error(setup_state *s, const char *format, ...)
{
    va_list arguments;

    va_start(arguments, format);
    vsnprintf(s->error, sizeof(s->error), format, arguments);
    va_end(arguments);
}

// ----- The source: the drive SETUP runs from, through the system calls

/** Whether drive @p d holds DOS64's files: \DOS64.SYS, and \PACKAGES too when @p packages. */
static bool holds_dos64(char d, bool packages)
{
    char path[16];

    snprintf(path, sizeof(path), "%c:\\DOS64.SYS", d);

    if(dos64_get_attributes(path) < 0) return false;

    snprintf(path, sizeof(path), "%c:\\" INSTALL_REPOSITORY, d);

    int64_t attributes = dos64_get_attributes(path);

    return !packages || (attributes >= 0 && (attributes & FS_ATTR_DIRECTORY));
}

/** A drive letter that starts @p path, as C: does; 0 when none does. */
static char drive_of(const char *path)
{ return path && isalpha((unsigned char)path[0]) && path[1] == ':' ? (char)toupper((unsigned char)path[0]) : 0; }

/**
 * The drive DOS64's files come from: the one SETUP runs from, else COMSPEC's, else the first, that holds \DOS64.SYS
 * and \PACKAGES; else the first that holds \DOS64.SYS, which install_read() then finds has no packages.
 */
static char source_drive(const char *program)
{
    char tried[2] = {drive_of(program), drive_of(getenv("COMSPEC"))};

    for(int i = 0; i < 2; i++)
        if(tried[i] && holds_dos64(tried[i], true)) return tried[i];

    for(char d = 'C'; d <= 'Z'; d++)
        if(holds_dos64(d, true)) return d;

    for(char d = 'C'; d <= 'Z'; d++)
        if(holds_dos64(d, false)) return d;

    return 0;
}

static fs_time time_of(const dos64_time *t)
{ return (fs_time){t->year, t->month, t->day, t->hour, t->minute, t->second, t->hundredths}; }

static void item_of(const dos64_find_data *found, install_item *item)
{
    memset(item, 0, sizeof(*item));
    snprintf(item->name, sizeof(item->name), "%s", found->name);
    item->directory  = found->info.attributes & FS_ATTR_DIRECTORY;
    item->size       = found->info.size;
    item->attributes = found->info.attributes;
    item->created    = time_of(&found->info.created);
    item->modified   = time_of(&found->info.modified);
    item->accessed   = time_of(&found->info.accessed);
}

/** The full path of @p path on the source drive. */
static void full_path(char *out, size_t size, const void *context, const char *path)
{ snprintf(out, size, "%c:\\%s", *(const char *)context, path); }

static bool source_list(void *context, const char *path, install_found found, void *argument)
{
    char             pattern[FS_PATH_MAX + 8];
    dos64_find_data *data = malloc(sizeof(*data));

    if(!data) return false;

    snprintf(pattern, sizeof(pattern), "%c:\\%s%s*", *(char *)context, path, path[0] ? "\\" : "");

    int64_t search = dos64_find_first(pattern, FS_ATTR_HIDDEN | FS_ATTR_SYSTEM | FS_ATTR_DIRECTORY, data);

    // An empty directory has no match, and is still there.
    if(search < 0)
    {
        free(data);
        return search == -DOS64_E_FILE_NOT_FOUND || search == -DOS64_E_NO_MORE_FILES;
    }

    bool going = true;

    do
    {
        if(!strcmp(data->name, ".") || !strcmp(data->name, "..") || (data->info.attributes & FS_ATTR_VOLUME)) continue;

        install_item item;

        item_of(data, &item);
        going = found(argument, &item);
    } while(going && dos64_find_next(search, data) >= 0);

    dos64_find_close(search);
    free(data);
    return true;
}

static bool source_stat(void *context, const char *path, install_item *item)
{
    char             full[FS_PATH_MAX + 4];
    dos64_find_data *data = malloc(sizeof(*data));

    if(!data) return false;

    full_path(full, sizeof(full), context, path);

    int64_t search = dos64_find_first(full, FS_ATTR_HIDDEN | FS_ATTR_SYSTEM | FS_ATTR_DIRECTORY, data);

    if(search >= 0)
    {
        item_of(data, item);
        dos64_find_close(search);
    }

    free(data);
    return search >= 0;
}

static void *source_open(void *context, const char *path)
{
    char full[FS_PATH_MAX + 4];

    full_path(full, sizeof(full), context, path);
    return fopen(full, "rb");
}

static bool source_read(void *file, void *buffer, size_t size, size_t *done)
{
    *done = fread(buffer, 1, size, file);
    return !ferror((FILE *)file);
}

static bool source_read_at(void *file, uint64_t offset, void *buffer, size_t size)
{ return fseek(file, (long)offset, SEEK_SET) == 0 && fread(buffer, 1, size, file) == size; }

static void source_close(void *file) { fclose(file); }

// ----- Disks, through the drive IOCTLs

typedef struct
{
    uint8_t  disk;   ///< DOS64_DISK_FIRST and up.
    uint64_t first;  ///< Where the area starts on it.
    uint32_t sector_size;
} disk_area;

/** Reads or writes sectors, in pieces of the 1 MiB that one IOCTL moves. */
static bool transfer(const disk_area *a, uint64_t sector, uint32_t count, void *buffer, bool write)
{
    uint32_t most = 1024 * 1024 / a->sector_size;

    while(count)
    {
        uint32_t             n       = count < most ? count : most;
        dos64_sector_request request = {.sector = a->first + sector, .count = n, .buffer = buffer};

        if(dos64_ioctl(a->disk, write ? DOS64_IOCTL_WRITE_SECTORS : DOS64_IOCTL_READ_SECTORS, (uint64_t)&request) < 0)
            return false;

        sector += n;
        count -= n;
        buffer = (uint8_t *)buffer + (size_t)n * a->sector_size;
    }

    return true;
}

static bool read_disk(void *context, uint64_t sector, uint32_t count, void *buffer)
{ return transfer(context, sector, count, buffer, false); }

static bool write_disk(void *context, uint64_t sector, uint32_t count, const void *buffer)
{ return transfer(context, sector, count, (void *)buffer, true); }

static void now(fs_time *time)
{
    dos64_time t;

    memset(time, 0, sizeof(*time));

    if(dos64_get_time(&t) >= 0) *time = time_of(&t);
}

static const char *program_path = "";  ///< argv[0], beside which DBCS.SYS is.

/** The active code page, which short names are written in (D052); NULL leaves them in 437. */
static const nls_codepage *active_codepage(void)
{
    int64_t codepage = dos64_syscall(DOS64_SYS_NLS_GET_CODEPAGE, 0, 0, 0, 0, 0, 0);

    if(codepage <= 0) return NULL;

    // A double-byte code page's pairs, from the DBCS.SYS beside the program, as the kernel has them (D056).
    nls_dbcs_load_beside(program_path, (uint16_t)codepage);

    return nls_codepage_find((uint16_t)codepage);
}

/// The bytes SETUP's write cache keeps of a volume before it writes them.
#define CACHE_BYTES (8u * 1024u * 1024u)

/** A volume of @p sectors at @p area, written through a write cache; false without memory. */
static bool open_volume(disk_area *area, uint64_t sectors, write_cache **cache, fs_device *device)
{
    *cache = cache_open(read_disk, write_disk, area, area->sector_size, CACHE_BYTES);

    if(!*cache) return false;

    *device = (fs_device){.sector_size = area->sector_size,
                          .sectors     = sectors,
                          .read        = cache_read,
                          .write       = cache_write,
                          .context     = *cache,
                          .allocate    = malloc,
                          .free        = free,
                          .now         = now,
                          .codepage    = active_codepage()};
    return true;
}

/** Unmounts @p volume, if any, and writes and frees its cache; false when the writes failed. */
static bool close_volume(fs_volume *volume, write_cache *cache)
{
    if(volume) fs_unmount(volume);

    bool ok = cache_flush(cache);

    cache_close(cache);
    return ok;
}

/** Finds the disks DOS64 can go on, as FDISK numbers them: fixed and removable ones, not CDs nor RAM disks. */
static void find_disks(setup_state *s)
{
    dos64_disk_info source;
    bool            known = dos64_ioctl(s->source - 'A' + 1, DOS64_IOCTL_DISK_INFO, (uint64_t)&source) >= 0;

    for(int n = 0; n < 64 && s->disk_count < SETUP_MAX_DISKS; n++)
    {
        setup_disk *d = &s->disks[s->disk_count];

        if(dos64_ioctl(DOS64_DISK_FIRST + n, DOS64_IOCTL_DISK_INFO, (uint64_t)&d->info) < 0) break;

        if(d->info.kind == DOS64_DRIVE_CDROM || d->info.kind == DOS64_DRIVE_RAM || !d->info.media_present) continue;

        d->number = (uint8_t)(DOS64_DISK_FIRST + n);
        d->source = known && source.disk == d->number;

        if(dos64_get_disk_model(d->number, d->model, sizeof(d->model)) < 0) d->model[0] = '\0';
        d->table = malloc(sizeof(layout_disk));

        disk_area area = {d->number, 0, d->info.sector_size};

        if(!d->table || layout_read(read_disk, &area, d->info.sector_size, d->info.sectors, d->table) != LAYOUT_OK)
        {
            free(d->table);
            continue;
        }

        s->disk_count++;
    }
}

const char *setup_disk_name(const setup_state *s, int index)
{
    static char name[16 + DOS64_DISK_MODEL_SIZE];
    const char *model = s->disks[index].model;

    snprintf(name, sizeof(name), "disk %d%s%s%s", index + 1, model[0] ? " (" : "", model, model[0] ? ")" : "");
    return name;
}

void setup_scan_disk(setup_state *s)
{
    const setup_disk *d = &s->disks[s->disk];
    dos64_disk_info   source;
    bool              known = dos64_ioctl(s->source - 'A' + 1, DOS64_IOCTL_DISK_INFO, (uint64_t)&source) >= 0;

    s->region_count    = layout_free(d->table, s->regions, LAYOUT_MAX_REGIONS);
    s->partition_count = 0;

    for(uint32_t i = 0; i < d->table->count; i++)
    {
        const part_entry *e = &d->table->entries[i];
        setup_partition  *p = &s->partitions[s->partition_count++];

        memset(p, 0, sizeof(*p));
        p->entry  = e;
        p->source = known && source.disk == d->number && source.first_sector == e->first;

        // Its drive letter, and what is on it.
        for(int drive = 1; drive <= 26 && !p->letter; drive++)
        {
            dos64_disk_info  info;
            dos64_drive_info volume;

            if(dos64_ioctl(drive, DOS64_IOCTL_DISK_INFO, (uint64_t)&info) < 0 || info.disk != d->number ||
               info.first_sector != e->first)
                continue;

            p->letter = (char)('A' + drive - 1);

            if(dos64_get_drive_info(drive, &volume) >= 0)
            {
                snprintf(p->filesystem, sizeof(p->filesystem), "%s", volume.filesystem);
                snprintf(p->label, sizeof(p->label), "%s", volume.label);
            }
        }
    }
}

const setup_partition *setup_partition_numbered(const setup_state *s, uint32_t number)
{
    for(uint32_t i = 0; i < s->partition_count; i++)
        if(s->partitions[i].entry->number == number) return &s->partitions[i];

    return NULL;
}

/** Random bytes for GUIDs and the MBR signature, from the time and a counter mixed. */
static void random_bytes(void *context, uint8_t *bytes, size_t count)
{
    static uint64_t state;
    dos64_time      t;

    (void)context;
    dos64_get_time(&t);
    state ^= (uint64_t)dos64_ticks() * 0x9E3779B97F4A7C15ull ^ ((uint64_t)t.second << 40 | t.minute << 20 | t.hour);

    for(size_t i = 0; i < count; i++)
    {
        state ^= state << 13;
        state ^= state >> 7;
        state ^= state << 17;
        bytes[i] = (uint8_t)(state >> 24);
    }
}

uint64_t setup_target_sectors(const setup_state *s)
{
    const setup_disk *d = &s->disks[s->disk];

    if(s->choice.where == LAYOUT_PARTITION)
    {
        const setup_partition *p = setup_partition_numbered(s, s->choice.partition);

        return p ? p->entry->sectors : 0;
    }

    // The room exFAT, which takes any size, would have.
    layout_choice choice  = s->choice;
    layout_plan  *plan    = malloc(sizeof(*plan));
    uint64_t      sectors = 0;

    choice.fs      = LAYOUT_EXFAT;
    choice.sectors = 0;

    if(plan && layout_make(d->table, &choice, random_bytes, NULL, plan) == LAYOUT_OK) sectors = plan->system.sectors;

    free(plan);
    return sectors;
}

layout_fs setup_default_fs(const setup_state *s, uint64_t sectors)
{
    uint64_t min, max;

    layout_fs_limits(LAYOUT_FAT32, s->disks[s->disk].info.sector_size, &min, &max);
    return sectors >= min ? LAYOUT_FAT32 : LAYOUT_FAT16;
}

const char *setup_layout_message(layout_status status)
{
    switch(status)
    {
        case LAYOUT_OK:
            return "";
        case LAYOUT_IO_ERROR:
            return "The disk could not be read or written.";
        case LAYOUT_NO_SPACE:
            return "There is not enough room on the disk.";
        case LAYOUT_NO_SLOT:
            return "The partition table has no room for another partition.";
        case LAYOUT_TOO_SMALL:
            return "The partition is too small for the file system chosen.";
        case LAYOUT_TOO_BIG:
            return "FAT16 takes 2 GB at most: choose a smaller size, or FAT32 or exFAT.";
        case LAYOUT_NOT_FOUND:
            return "There is no such partition or free space on the disk.";
        case LAYOUT_WRONG_KIND:
            return "DOS64 cannot go on an EFI System partition.";
        case LAYOUT_NO_ESP:
            return "exFAT needs an EFI System partition on its disk for the loader, and Setup can make one only from "
                   "a primary partition it formats, when the partition table has room for one more: choose FAT32.";
        default:
            return "The disk's partition table is damaged: only erasing the whole disk is possible.";
    }
}

bool setup_possible(const setup_state *s, layout_fs fs, bool keep)
{
    layout_choice choice = s->choice;
    layout_plan  *plan   = malloc(sizeof(*plan));

    choice.fs   = fs;
    choice.keep = keep;

    bool possible = plan && layout_make(s->disks[s->disk].table, &choice, random_bytes, NULL, plan) == LAYOUT_OK;

    free(plan);
    return possible;
}

/** The bytes a volume of @p sectors keeps for its files, roughly: less its FATs or its bitmap, and a MiB. */
static uint64_t room_of(layout_fs fs, uint32_t sector_size, uint64_t sectors)
{
    uint64_t bytes    = sectors * sector_size;
    uint64_t clusters = bytes / install_cluster_size(fs, sector_size, sectors);
    uint64_t tables   = fs == LAYOUT_FAT16   ? clusters * 4
                        : fs == LAYOUT_FAT32 ? clusters * 8
                                             : clusters * 4 + clusters / 8;

    return bytes > tables + LAYOUT_ALIGN ? bytes - tables - LAYOUT_ALIGN : 0;
}

/**
 * Whether a drive that keeps its files has room for the components: what it has of them already is written over, so
 * only the rest needs its free space.
 */
static bool room_to_keep(setup_state *s, const setup_partition *p)
{
    dos64_drive_info info;
    char             letter = p->letter;

    if(dos64_get_drive_info(letter - 'A' + 1, &info) < 0 || !info.cluster_size) return true;

    install_source target = {&letter, source_list, source_stat, source_open, source_read, source_read_at, source_close};

    uint64_t needed = install_needed(&s->packages, info.cluster_size);
    uint64_t have   = install_present(&s->packages, &target, info.cluster_size);
    uint64_t free   = info.free_clusters * info.cluster_size;

    if(needed <= have + free) return true;

    error(s, "DOS64 and the components chosen need %llu MB more than drive %c: has free.",
          (unsigned long long)((needed - have - free + 1048575) >> 20), letter);
    return false;
}

bool setup_plan(setup_state *s)
{
    const setup_disk *d = &s->disks[s->disk];

    s->error[0] = '\0';

    // Neither its drive nor the rest of its disk: DOS64's USB stick stays as it was written.
    if(d->source)
    {
        error(s, "Setup cannot install DOS64 on the disk it runs from.");
        return false;
    }

    const setup_partition *p =
        s->choice.where == LAYOUT_PARTITION ? setup_partition_numbered(s, s->choice.partition) : NULL;

    if(s->choice.keep && (!p || (!strstr(p->filesystem, "FAT") && dos64_stricmp(p->filesystem, "exFAT"))))
    {
        error(s, "Only a FAT or exFAT drive keeps its files: this partition must be formatted.");
        return false;
    }

    layout_status status = layout_make(d->table, &s->choice, random_bytes, NULL, &s->plan);

    if(status != LAYOUT_OK)
    {
        error(s, "%s", setup_layout_message(status));
        return false;
    }

    if(s->choice.keep) return room_to_keep(s, p);

    uint64_t room = room_of(s->choice.fs, d->info.sector_size, s->plan.system.sectors);
    uint64_t needed =
        install_needed(&s->packages, install_cluster_size(s->choice.fs, d->info.sector_size, s->plan.system.sectors));

    if(needed > room)
    {
        error(s, "DOS64 and the components chosen need %llu MB, and the partition holds %llu MB.",
              (unsigned long long)((needed + 1048575) >> 20), (unsigned long long)(room >> 20));
        return false;
    }

    return true;
}

// ----- Installing

typedef struct
{
    setup_progress progress;
    void          *context;
    const char    *step;
    bool           stopped;
} progress_state;

static bool step(progress_state *p, const char *what)
{
    p->step = what;

    if(p->progress && !p->progress(p->context, what, "", 0, 0)) p->stopped = true;

    return !p->stopped;
}

static bool copying(void *context, const char *path, uint64_t done, uint64_t total)
{
    progress_state *p = context;

    if(p->progress && !p->progress(p->context, p->step, path, done, total)) p->stopped = true;

    return !p->stopped;
}

/** Locks the drives on the disk that the plan writes over: all of them when it is erased, else the system's. */
static bool lock_drives(setup_state *s)
{
    const setup_disk *d = &s->disks[s->disk];

    for(int drive = 1; drive <= 26; drive++)
    {
        dos64_disk_info info;

        if(dos64_ioctl(drive, DOS64_IOCTL_DISK_INFO, (uint64_t)&info) < 0 || info.disk != d->number || info.locked)
            continue;

        bool over = s->plan.erase || (info.first_sector < s->plan.system.first + s->plan.system.sectors &&
                                      s->plan.system.first < info.first_sector + info.sectors);

        if(over && dos64_ioctl(drive, DOS64_IOCTL_LOCK_VOLUME, 0) < 0)
        {
            error(s, "Drive %c: is in use: close the files open on it, and run Setup again.", 'A' + drive - 1);
            return false;
        }
    }

    return true;
}

static fs_volume *mount(fs_device *device)
{
    fs_volume *volume = NULL;

    return fs_mount(device, (const fs_driver *const[]){&fs_fat_driver, &fs_exfat_driver, NULL}, &volume) == FS_OK
               ? volume
               : NULL;
}

/** The EFI System partition's volume: formatted when it is new or holds no file system. */
static fs_volume *open_esp(const layout_plan *plan, fs_device *device)
{
    fs_volume *volume = plan->new_esp ? NULL : mount(device);

    if(volume) return volume;

    fs_fat_format_options options = {.label = "EFI", .hidden = plan->esp.first, .media = 0xF8, .drive = 0x80};

    return fs_fat_format(device, &options) == FS_OK ? mount(device) : NULL;
}

static bool copy_failed(setup_state *s, install_status status, const install_job *job)
{
    if(job->failed[0])
        error(s, "%s (%s)", install_message(status), job->failed);
    else
        error(s, "%s", install_message(status));

    return false;
}

/** Formats the system volume unless its files are kept, and installs DOS64's packages on it. */
static bool install_system(setup_state *s, progress_state *state, const install_source *source)
{
    const setup_disk  *d    = &s->disks[s->disk];
    const layout_plan *plan = &s->plan;
    disk_area          area = {d->number, plan->system.first, d->info.sector_size};
    write_cache       *cache;
    fs_device          device;

    if(!open_volume(&area, plan->system.sectors, &cache, &device))
    {
        error(s, "%s", install_message(INSTALL_NO_MEMORY));
        return false;
    }

    if(!s->choice.keep)
    {
        fs_status status =
            step(state, "Formatting") ? install_format(&device, s->choice.fs, "DOS64", plan->system.first) : FS_OK;

        if(status != FS_OK || !cache_flush(cache))
            error(s, status == FS_UNSUPPORTED ? "The partition does not fit the file system chosen."
                                              : "The partition could not be formatted.");

        if(status != FS_OK || state->stopped || s->error[0])
        {
            cache_close(cache);
            return false;
        }
    }

    fs_volume *volume = mount(&device);

    if(!volume)
    {
        error(s, s->choice.keep ? "The partition holds no FAT or exFAT file system."
                                : "The new file system cannot be read.");
        cache_close(cache);
        return false;
    }

    // The room there is, now that the clusters are known.
    fs_volume_info info;

    if(!s->choice.keep && volume->driver->info(volume, &info) == FS_OK &&
       install_needed(&s->packages, info.cluster_size) > info.free_clusters * info.cluster_size)
    {
        close_volume(volume, cache);
        error(s, "There is not enough room on the partition for DOS64 and the components chosen.");
        return false;
    }

    install_job job = {.source = source, .volume = volume, .progress = copying, .context = state};

    state->step = "Installing the packages";

    install_status status = install_packages(&job, &s->packages);

    // The first start runs CONFIGURE, from AUTOEXEC.BAT, while \1STBOOT is there.
    if(status == INSTALL_OK) status = install_first_boot(&job);

    // The file systems' drivers, which DOS64 loads only when CONFIG.SYS names them.
    if(status == INSTALL_OK) status = install_file_systems(&job);

    // What was copied is written, even when Setup stops.
    if(!close_volume(volume, cache) && status == INSTALL_OK) status = INSTALL_WRITE_ERROR;

    if(status == INSTALL_STOPPED || state->stopped)
    {
        state->stopped = true;
        return false;
    }

    return status == INSTALL_OK || copy_failed(s, status, &job);
}

/** Whether the EFI System partition's \EFI\BOOT holds a loader that is not DOS64's, another system's. */
static bool foreign_loader(fs_volume *esp)
{
    const fs_driver *d = esp->driver;
    fs_entry         entry;
    fs_file         *file;
    size_t           done;

    if(fs_walk(esp, EFIBOOT_LOADER_PATH, &entry) != FS_OK || (entry.attributes & FS_ATTR_DIRECTORY)) return false;

    uint8_t *data    = malloc(entry.size ? entry.size : 1);
    bool     foreign = false;

    if(data && d->file_open(esp, &entry, &file) == FS_OK)
    {
        // One that cannot be read is left alone too.
        foreign = d->file_read(file, 0, data, entry.size, &done) != FS_OK || done != entry.size ||
                  !efiboot_is_dos64_loader(data, done);
        d->file_close(file);
    }

    free(data);
    return foreign;
}

/**
 * Writes the loader on the EFI System partition, formatted when it is new or empty: in \EFI\BOOT, or in \EFI\DOS64
 * when \EFI\BOOT holds another system's loader, which the firmware may start of its own accord for that system.
 */
static bool install_loader(setup_state *s, progress_state *state, const install_source *source)
{
    const setup_disk  *d    = &s->disks[s->disk];
    const layout_plan *plan = &s->plan;
    disk_area          area = {d->number, plan->esp.first, d->info.sector_size};
    write_cache       *cache;
    fs_device          device;

    if(!step(state, "Writing the loader")) return false;

    if(!open_volume(&area, plan->esp.sectors, &cache, &device))
    {
        error(s, "%s", install_message(INSTALL_NO_MEMORY));
        return false;
    }

    fs_volume *esp = open_esp(plan, &device);

    if(!esp)
    {
        close_volume(NULL, cache);
        error(s, "The EFI System partition could not be written.");
        return false;
    }

    s->loader_own = foreign_loader(esp);

    install_job    job    = {.source = source, .volume = esp, .progress = copying, .context = state};
    install_status status = install_file(&job, INSTALL_LOADER, s->loader_own ? INSTALL_OWN_LOADER : INSTALL_LOADER);

    if(!close_volume(esp, cache) && status == INSTALL_OK) status = INSTALL_WRITE_ERROR;

    return status == INSTALL_OK || copy_failed(s, status, &job);
}

bool setup_install(setup_state *s, setup_progress progress, void *context, bool *stopped)
{
    const setup_disk  *d      = &s->disks[s->disk];
    const layout_plan *plan   = &s->plan;
    progress_state     state  = {progress, context, "", false};
    disk_area          whole  = {d->number, 0, d->info.sector_size};
    install_source     source = {&s->source,  source_list,    source_stat, source_open,
                                 source_read, source_read_at, source_close};

    *stopped             = false;
    s->error[0]          = '\0';
    s->boot_entry_failed = false;
    s->loader_own        = false;

    if(!lock_drives(s)) return false;

    if(plan->write_table)
    {
        if(!step(&state, "Writing the partition table")) return *stopped = true, false;

        if(layout_write(read_disk, write_disk, &whole, plan) != LAYOUT_OK)
        {
            error(s, "The partition table could not be written.");
            return false;
        }
    }

    // The loader goes on the EFI System partition; without one it is on the system volume, in \EFI\BOOT, already.
    if(!install_system(s, &state, &source) || (plan->has_esp && !install_loader(s, &state, &source)))
    {
        *stopped = state.stopped;
        return false;
    }

    if(!s->boot_entry) return true;

    // The firmware's entry for it, on the partition with the loader. Without one, the firmware still starts the
    // loader from \EFI\BOOT, as it starts removable media.
    step(&state, "Making the UEFI boot entry");

    const layout_partition *where = plan->has_esp ? &plan->esp : &plan->system;
    efiboot_partition       place = {.number        = where->number,
                                     .first         = where->first,
                                     .sectors       = where->sectors,
                                     .gpt           = where->gpt,
                                     .own_directory = plan->has_esp && s->loader_own};
    uint16_t                number;

    memcpy(place.signature, where->signature, 16);
    s->boot_entry_failed = !efiboot_install(&place, "DOS64", s->make_default, &number);
    return true;
}

// ----- The switches

static void usage(void)
{
    out("Installs DOS64 on a hard disk, from the drive Setup runs from.\n\n"
        "SETUP [/B] [/M]\n"
        "SETUP /DISK:n [/FREE[:r] | /PART:p [/KEEP]] [options]\n"
        "SETUP drive: [/KEEP] [options]\n\n"
        "  /B          Uses a monochrome screen.\n"
        "  /M          Installs only DOS64, without the other components.\n"
        "  /DISK:n     Installs on disk n, as FDISK numbers them, without the screens:\n"
        "              on the whole disk, which is erased, unless /FREE or /PART says.\n"
        "  /FREE[:r]   On the disk's free space r, 1 the first and when not given.\n"
        "  /PART:p     On the disk's partition p, as FDISK numbers them, formatted.\n"
        "  drive:      On the drive's partition, formatted.\n"
        "  /KEEP       Keeps the partition's files, writing DOS64's over them.\n\n"
        "Options:\n"
        "  /FS:fs      The file system: FAT16, FAT32 or EXFAT.\n"
        "  /GPT /MBR   The partition table of an erased disk; GPT when not given.\n"
        "  /SIZE:mb    The size of a new partition, in megabytes; all the room when\n"
        "              not given.\n"
        "  /WITH:c     Installs component c, or the components c lists with commas.\n"
        "  /WITHOUT:c  Leaves component c out, or those c lists.\n"
        "  /NOBOOT     Makes no UEFI boot entry.\n"
        "  /LAST       Puts the boot entry last, rather than first, in the firmware's\n"
        "              boot order.\n"
        "  /Y          Does not ask before erasing.\n");
}

static const char *text_step;      ///< The step text_progress shows.
static bool        text_counting;  ///< Its line, with its percentage, is still open.

/** Ends the line of a step with a percentage: at 100% when @p finished, as the last piece may not reach it. */
static void text_end(bool finished)
{
    if(text_counting && finished) out("\r%s: 100%%", text_step);

    if(text_counting) out("\n");

    text_counting = false;
}

/** Each step on a line of its own; the one that copies files with its percentage, updated on its line. */
static bool text_progress(void *context, const char *step, const char *path, uint64_t done, uint64_t total)
{
    static unsigned percent;

    (void)context;
    (void)path;

    if(step != text_step)
    {
        text_end(true);
        text_step     = step;
        text_counting = total > 0;
        percent       = 101;

        if(!text_counting) out("%s\n", step);
    }

    unsigned now = total ? (unsigned)(done * 100 / total) : 0;

    if(text_counting && now != percent) out("\r%s: %u%%", step, now);

    percent = now;
    return true;
}

/** The value of a switch after its colon, or NULL when @p a is not @p name. */
static const char *value_of(const char *a, const char *name)
{
    size_t n = strlen(name);

    if(dos64_strnicmp(a, name, n)) return NULL;

    return a[n] == ':' ? a + n + 1 : a[n] ? NULL : "";
}

/** Installs without the screens, as the switches say. */
static int unattended(setup_state *s, int disk, char drive, int free_region, int partition, const char *fs,
                      int64_t size, bool yes)
{
    if(drive)
    {
        dos64_disk_info info;

        if(dos64_ioctl(drive - 'A' + 1, DOS64_IOCTL_DISK_INFO, (uint64_t)&info) < 0 || !info.first_sector)
        {
            out("Drive %c: is not a partition of a disk\n", drive);
            return SETUP_SYNTAX;
        }

        for(int i = 0; i < s->disk_count; i++)
            if(s->disks[i].number == info.disk) disk = i + 1;

        s->choice.where     = LAYOUT_PARTITION;
        s->choice.partition = info.partition_number;
    }

    if(disk < 1 || disk > s->disk_count)
    {
        out("There is no disk %d: see FDISK /STATUS\n", disk);
        return SETUP_SYNTAX;
    }

    s->disk = disk - 1;
    setup_scan_disk(s);

    if(free_region) s->choice.region = (uint32_t)free_region - 1;

    if(partition) s->choice.partition = (uint32_t)partition;

    const setup_partition *p = setup_partition_numbered(s, s->choice.partition);

    if(s->choice.keep && p && !fs)
        s->choice.fs = !dos64_stricmp(p->filesystem, "exFAT") ? LAYOUT_EXFAT
                       : !dos64_stricmp(p->filesystem, "FAT16") || !dos64_stricmp(p->filesystem, "FAT12")
                           ? LAYOUT_FAT16
                           : LAYOUT_FAT32;
    else if(fs)
        s->choice.fs = !dos64_stricmp(fs, "FAT16")   ? LAYOUT_FAT16
                       : !dos64_stricmp(fs, "EXFAT") ? LAYOUT_EXFAT
                                                     : LAYOUT_FAT32;
    else
    {
        uint64_t sectors =
            size > 0 ? (uint64_t)size * (1024 * 1024 / s->disks[s->disk].info.sector_size) : setup_target_sectors(s);

        s->choice.fs = setup_default_fs(s, sectors);
    }

    if(size > 0) s->choice.sectors = (uint64_t)size * (1024 * 1024 / s->disks[s->disk].info.sector_size);

    if(!setup_plan(s))
    {
        out("%s\n", s->error);
        return SETUP_ERROR;
    }

    if(!yes && (s->plan.erase || !s->choice.keep))
    {
        if(s->plan.erase)
            out("All the data on %s will be lost. Proceed (Y/N)? ", setup_disk_name(s, s->disk));
        else if(s->choice.where == LAYOUT_PARTITION)
            out("All the data in partition %u of %s will be lost. Proceed (Y/N)? ", s->choice.partition,
                setup_disk_name(s, s->disk));
        else
            out("A new partition goes in the free space of %s. Proceed (Y/N)? ", setup_disk_name(s, s->disk));

        char answer[16];

        if(!fgets(answer, sizeof(answer), stdin) || toupper((unsigned char)answer[0]) != 'Y') return SETUP_STOPPED;
    }

    bool stopped;

    if(!setup_install(s, text_progress, NULL, &stopped))
    {
        text_end(false);
        out("%s\n", stopped ? "Setup was stopped." : s->error);
        return stopped ? SETUP_STOPPED : SETUP_ERROR;
    }

    text_end(true);
    out("DOS64 is installed on %s.\nRestart the computer to start it from there.\n", setup_disk_name(s, s->disk));

    if(s->boot_entry_failed && s->loader_own)
        out("The UEFI boot entry could not be made: the loader is in the disk's\n"
            "\\EFI\\DOS64, as \\EFI\\BOOT holds another system's: start it from the\n"
            "firmware's boot menu, choosing the file \\EFI\\DOS64\\BOOTX64.EFI.\n");
    else if(s->boot_entry_failed)
        out("The UEFI boot entry could not be made: the firmware starts the loader\n"
            "from the disk's \\EFI\\BOOT, as it starts removable media.\n");

    return SETUP_DONE;
}

int main(int argc, char **argv)
{
    static setup_state s;
    bool               yes = false, minimal = false, any = false;
    const char        *components[32];  // /WITH and /WITHOUT, in their order.
    bool               with[32];
    int                component_count = 0;
    int                disk = 0, free_region = 0, partition = 0;
    int64_t            size  = 0;
    char               drive = 0;
    const char        *fs    = NULL, *v;

    if(argc) program_path = argv[0];

    s.boot_entry   = true;
    s.make_default = true;
    s.choice       = (layout_choice){LAYOUT_ERASE, PART_SCHEME_GPT, 0, 0, LAYOUT_FAT32, 0};

    for(int i = 1; i < argc; i++)
    {
        const char *a = argv[i];

        if(!strcmp(a, "/?"))
        {
            usage();
            return SETUP_DONE;
        }

        if(!dos64_stricmp(a, "/B"))
            s.mono = true;
        else if(!dos64_stricmp(a, "/M"))
            minimal = true;
        else if(!dos64_stricmp(a, "/Y"))
            yes = true;
        else if(!dos64_stricmp(a, "/KEEP"))
            s.choice.keep = true;
        else if(!dos64_stricmp(a, "/GPT"))
            s.choice.scheme = PART_SCHEME_GPT;
        else if(!dos64_stricmp(a, "/MBR"))
            s.choice.scheme = PART_SCHEME_MBR;
        else if(((v = value_of(a, "/WITH")) || (v = value_of(a, "/WITHOUT"))) && *v && component_count < 32)
        {
            with[component_count]         = dos64_strnicmp(a, "/WITHOUT", 8) != 0;
            components[component_count++] = v;
        }
        else if(!dos64_stricmp(a, "/NOBOOT"))
            s.boot_entry = false;
        else if(!dos64_stricmp(a, "/LAST"))
            s.make_default = false;
        else if((v = value_of(a, "/DISK")) && atoi(v) > 0)
            disk = atoi(v), any = true;
        else if((v = value_of(a, "/FREE")) && (!*v || atoi(v) > 0))
            free_region = *v ? atoi(v) : 1, s.choice.where = LAYOUT_FREE;
        else if((v = value_of(a, "/PART")) && atoi(v) > 0)
            partition = atoi(v), s.choice.where = LAYOUT_PARTITION;
        else if((v = value_of(a, "/FS")) &&
                (!dos64_stricmp(v, "FAT16") || !dos64_stricmp(v, "FAT32") || !dos64_stricmp(v, "EXFAT")))
            fs = v;
        else if((v = value_of(a, "/SIZE")) && *v && atoll(v) > 0)
            size = atoll(v);
        else if(isalpha((unsigned char)a[0]) && a[1] == ':' && !a[2])
            drive = (char)toupper((unsigned char)a[0]), any = true;
        else
        {
            out("Invalid %s - %s\n", a[0] == '/' ? "switch" : "parameter", a);
            return SETUP_SYNTAX;
        }
    }

    if(!any && (free_region || partition || s.choice.keep || fs || size || yes))
    {
        out("Give the disk to install on, with /DISK:n, or the drive\n");
        return SETUP_SYNTAX;
    }

    if(s.choice.keep && partition == 0 && !drive)
    {
        out("/KEEP is for a partition there is: give /PART or a drive\n");
        return SETUP_SYNTAX;
    }

    s.source = source_drive(program_path);

    if(!s.source)
    {
        out("Setup cannot find DOS64's files: run it from the drive DOS64 started from\n");
        return SETUP_ERROR;
    }

    install_source source = {&s.source,   source_list,    source_stat, source_open,
                             source_read, source_read_at, source_close};
    char           failed[FS_PATH_MAX];
    install_status read = install_read(&source, &s.packages, failed, sizeof(failed));

    if(read != INSTALL_OK)
    {
        out("%s%s%s%s\n", install_message(read), failed[0] ? " (" : "", failed, failed[0] ? ")" : "");
        return SETUP_ERROR;
    }

    // The packages chosen at first, as SETUP.INI proposes them and the switches say: those a chosen one needs go
    // with it.
    install_set *set = &s.packages;

    for(int i = 0; i < set->count && minimal; i++) set->components[i].chosen = set->components[i].required;

    for(int i = 0; i < component_count; i++)
        for(const char *name = components[i]; *name;)
        {
            char   one[PKG_NAME_MAX];
            size_t length = strcspn(name, ",");

            snprintf(one, sizeof(one), "%.*s", (int)length, name);
            name += length + (name[length] == ',');

            install_component *c = install_find(set, one);

            if(!c)
            {
                out("There is no component %s in %c:\\PACKAGES\n", one, s.source);
                return SETUP_SYNTAX;
            }

            if(!with[i] && c->required)
            {
                out("%s is always installed\n", c->entry->name);
                return SETUP_SYNTAX;
            }

            install_choose(set, c, with[i]);
        }

    install_close(set);

    find_disks(&s);

    // The disk Setup runs from, as DOS64's USB stick, is never installed on, not even in its free space.
    bool other = false;

    for(int i = 0; i < s.disk_count; i++)
        if(!s.disks[i].source) other = true;

    if(!other)
    {
        out(s.disk_count ? "There is no hard disk to install DOS64 on but the one Setup runs from\n"
                         : "There is no hard disk to install DOS64 on\n");
        return SETUP_ERROR;
    }

    return any ? unattended(&s, disk, drive, free_region, partition, fs, size, yes) : setup_ui(&s);
}