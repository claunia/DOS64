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
 * @file volume.c
 * @brief Saving the unformat image into \MIRROR.FIL, writing \MIRORSAV.FIL and finding the image again (D196).
 *
 * The image is written through the file, at the file's offsets of the runs it uses, so the volume's filesystem knows
 * its clusters as MIRROR.FIL's; its runs come from DOS64_IOCTL_FILE_EXTENTS (D195), and it is read back straight from
 * them, which a format leaves alone.
 */

#include <mirror/volume.h>

#include <base/crc32.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <dos64.h>
#include <ioctl.h>

#define PIECE_SECTORS 1024   ///< Sectors read or written at a time.
#define FILE_RUNS     65536  ///< Runs of MIRROR.FIL looked at.

/** A run the image uses: drive sectors, and where they are in the image and in the file. */
typedef struct
{
    uint64_t sector, count;  ///< On the drive.
    uint64_t image;          ///< The image's sector the run starts with.
    uint64_t file;           ///< The file's sector the run is.
} placed;

bool mirror_drive_open(int drive, mirror_drive *d)
{
    dos64_disk_info info;

    if(dos64_ioctl(drive, DOS64_IOCTL_DISK_INFO, (uint64_t)&info) < 0 || !info.sector_size) return false;

    d->drive       = drive;
    d->sector_size = info.sector_size;
    d->sectors     = info.sectors;
    return true;
}

static bool drive_io(const mirror_drive *d, uint64_t sector, uint64_t count, void *buffer, bool write)
{
    uint8_t *p = buffer;

    while(count)
    {
        uint32_t             n       = count < PIECE_SECTORS ? (uint32_t)count : PIECE_SECTORS;
        dos64_sector_request request = {.sector = sector, .count = n, .buffer = p};

        if(dos64_ioctl(d->drive, write ? DOS64_IOCTL_WRITE_SECTORS : DOS64_IOCTL_READ_SECTORS, (uint64_t)&request) < 0)
            return false;

        sector += n;
        count -= n;
        p += (size_t)n * d->sector_size;
    }

    return true;
}

bool mirror_drive_read(const mirror_drive *d, uint64_t sector, uint64_t count, void *buffer)
{ return drive_io(d, sector, count, buffer, false); }

bool mirror_drive_write(const mirror_drive *d, uint64_t sector, uint64_t count, const void *buffer)
{ return drive_io(d, sector, count, (void *)buffer, true); }

static void path_of(const mirror_drive *d, const char *name, char *out, size_t size)
{ snprintf(out, size, "%c:\\%s", 'A' + d->drive - 1, name); }

/** Reads or writes @p count sectors of the image from its sector @p first, through its runs on the drive. */
static bool image_io(const mirror_drive *d, const placed *runs, uint32_t run_count, uint64_t first, uint64_t count,
                     void *buffer, bool write)
{
    uint8_t *p = buffer;

    for(uint32_t r = 0; r < run_count && count; r++)
    {
        if(first >= runs[r].image + runs[r].count) continue;

        uint64_t within = first - runs[r].image, n = runs[r].count - within;

        if(n > count) n = count;

        if(!drive_io(d, runs[r].sector + within, n, p, write)) return false;

        first += n;
        count -= n;
        p += n * d->sector_size;
    }

    return count == 0;
}

/** Writes @p count sectors of the image from its sector @p first through the file, at the file's offsets. */
static bool image_write_file(int64_t handle, const mirror_drive *d, const placed *runs, uint32_t run_count,
                             uint64_t first, uint64_t count, const void *buffer)
{
    const uint8_t *p = buffer;

    for(uint32_t r = 0; r < run_count && count; r++)
    {
        if(first >= runs[r].image + runs[r].count) continue;

        uint64_t within = first - runs[r].image, n = runs[r].count - within;

        if(n > count) n = count;

        size_t bytes = (size_t)(n * d->sector_size);

        if(dos64_seek(handle, (int64_t)((runs[r].file + within) * d->sector_size), DOS64_SEEK_SET) < 0 ||
           dos64_write(handle, p, bytes) != (int64_t)bytes)
            return false;

        first += n;
        count -= n;
        p += bytes;
    }

    return count == 0;
}

/** The parts of the file's runs outside the avoided ranges, placed in the image one after another. */
static uint64_t usable_runs(const dos64_extent *file, size_t file_count, const mirror_range *avoid,
                            uint32_t avoid_count, placed *out, uint32_t max, uint32_t *count)
{
    mirror_range *runs = malloc(file_count * sizeof(mirror_range)), *parts = malloc(max * sizeof(mirror_range));
    uint64_t     *at = malloc(max * sizeof(uint64_t)), total = 0;

    *count = 0;

    if(runs && parts && at)
    {
        for(size_t i = 0; i < file_count; i++) runs[i] = (mirror_range){file[i].sector, file[i].count};

        *count = mirror_runs_outside(runs, file_count, avoid, avoid_count, parts, at, max, &total);

        for(uint64_t image = 0, r = 0; r < *count; image += parts[r].count, r++)
            out[r] = (placed){parts[r].sector, parts[r].count, image, at[r]};
    }

    free(runs);
    free(parts);
    free(at);
    return total;
}

/** Extends the open file with zeros to @p sectors sectors. */
static bool grow_file(int64_t handle, const mirror_drive *d, uint64_t sectors)
{
    static uint8_t zeros[64 * 1024];
    int64_t        end = dos64_seek(handle, 0, DOS64_SEEK_END);
    uint64_t       to  = sectors * d->sector_size;

    if(end < 0) return false;

    for(uint64_t at = (uint64_t)end; at < to;)
    {
        size_t n = to - at < sizeof(zeros) ? (size_t)(to - at) : sizeof(zeros);

        if(dos64_write(handle, zeros, n) != (int64_t)n) return false;

        at += n;
    }

    return dos64_flush(handle) >= 0;
}

/** Takes the old image away, or keeps it as MIRROR.BAK. */
static void put_away(const mirror_drive *d, bool keep_last)
{
    char image[16], backup[16];

    path_of(d, "MIRROR.FIL", image, sizeof(image));
    path_of(d, "MIRROR.BAK", backup, sizeof(backup));

    if(dos64_get_attributes(image) < 0) return;

    dos64_set_attributes(image, 0);

    if(keep_last)
    {
        if(dos64_get_attributes(backup) >= 0)
        {
            dos64_set_attributes(backup, 0);
            dos64_delete(backup);
        }

        if(dos64_rename(image, backup) >= 0)
        {
            dos64_set_attributes(backup, DOS64_ATTR_READ_ONLY | DOS64_ATTR_HIDDEN | DOS64_ATTR_SYSTEM);
            return;
        }
    }

    dos64_delete(image);
}

mirror_status mirror_save_image(const mirror_drive *d, uint8_t by, const mirror_range *ranges, uint32_t count,
                                const mirror_range *avoid, uint32_t avoid_count, bool keep_last, mirror_range *runs,
                                uint32_t max, uint32_t *run_count)
{
    mirror_info   info = {0};
    mirror_layout layout;
    uint8_t      *piece    = malloc((size_t)PIECE_SECTORS * d->sector_size);
    dos64_extent *file     = malloc(FILE_RUNS * sizeof(dos64_extent));
    placed       *used     = malloc(MIRROR_RUNS_MAX * sizeof(placed));
    char          path[16] = "";
    mirror_status status   = MIRROR_OK;
    int64_t       handle   = -1;

    if(!piece || !file || !used || !count || count > MIRROR_RANGES_MAX)
    {
        status = MIRROR_E_FILE;
        goto done;
    }

    // What the image says of the volume: from its boot sector.
    if(!mirror_drive_read(d, 0, 1, piece) || !mirror_layout_read(piece, d->sector_size, &layout))
    {
        status = MIRROR_E_DRIVE;
        goto done;
    }

    info.sector_size    = d->sector_size;
    info.volume_sectors = d->sectors;
    info.serial         = layout.serial;
    info.filesystem     = layout.filesystem;
    info.by             = by;
    info.range_count    = count;
    memcpy(info.label, layout.label, sizeof(info.label));

    for(uint32_t i = 0; i < count; i++) info.data_sectors += ranges[i].count;

    dos64_time now;

    if(dos64_get_time(&now) >= 0)
    {
        info.year   = now.year;
        info.month  = now.month;
        info.day    = now.day;
        info.hour   = now.hour;
        info.minute = now.minute;
        info.second = now.second;
    }

    // Room for the image with a runs table as long as it may be; more when parts of the file must be passed over.
    info.run_count        = MIRROR_RUNS_MAX;
    uint64_t needed       = mirror_image_sectors(&info);
    uint64_t size         = needed;
    uint32_t placed_count = 0;
    uint64_t usable       = 0;

    put_away(d, keep_last);
    path_of(d, "MIRROR.FIL", path, sizeof(path));

    if((handle = dos64_open(path, DOS64_OPEN_READ_WRITE | DOS64_OPEN_CREATE | DOS64_OPEN_TRUNCATE, 0)) < 0)
    {
        status = MIRROR_E_FILE;
        goto done;
    }

    for(int attempt = 0; attempt < 8 && usable < needed; attempt++)
    {
        if(!grow_file(handle, d, size))
        {
            status = MIRROR_E_SPACE;
            goto done;
        }

        size_t  file_count = 0;
        int64_t got;

        while(file_count < FILE_RUNS &&
              (got = dos64_get_file_extents(handle, file_count, file + file_count,
                                            (uint32_t)(FILE_RUNS - file_count > 256 ? 256 : FILE_RUNS - file_count))) >
                  0)
        {
            file_count += (size_t)got;

            if(got < 256) break;
        }

        if(got < 0 && !file_count)
        {
            status = MIRROR_E_FILE;
            goto done;
        }

        usable = usable_runs(file, file_count, avoid, avoid_count, used, MIRROR_RUNS_MAX, &placed_count);
        size += needed > usable ? needed - usable : 0;
    }

    if(usable < needed)
    {
        status = MIRROR_E_SPACE;
        goto done;
    }

    // The runs the image takes, its last one cut where it ends.
    uint32_t run_total = 0;
    uint64_t image     = 0;

    info.run_count = placed_count;
    needed         = mirror_image_sectors(&info);

    while(run_total < placed_count && image < needed)
    {
        if(image + used[run_total].count > needed) used[run_total].count = needed - image;

        image += used[run_total++].count;
    }

    info.run_count = run_total;

    // The file ends with its last run the image takes: what it grew past that goes, before the volume's sectors are
    // read, so that a saved FAT and directory show the file as it stays.
    // It is closed, for its directory entry to get its size, and opened again; hidden and system already, as it stays.
    bool closed = dos64_seek(handle, (int64_t)((used[run_total - 1].file + used[run_total - 1].count) * d->sector_size),
                             DOS64_SEEK_SET) >= 0 &&
                  dos64_truncate(handle) >= 0 && dos64_close(handle) >= 0;

    handle = -1;

    if(!closed || dos64_set_attributes(path, DOS64_ATTR_HIDDEN | DOS64_ATTR_SYSTEM) < 0 ||
       (handle = dos64_open(path, DOS64_OPEN_READ_WRITE, 0)) < 0 || dos64_commit_buffers(0) < 0)
    {
        status = MIRROR_E_FILE;
        goto done;
    }

    // The saved sectors, as they are now, range after range, and their checksum.
    uint64_t at = mirror_data_start(&info);

    for(uint32_t i = 0; i < count && status == MIRROR_OK; i++)
        for(uint64_t done = 0; done < ranges[i].count;)
        {
            uint64_t n = ranges[i].count - done < PIECE_SECTORS ? ranges[i].count - done : PIECE_SECTORS;

            if(!mirror_drive_read(d, ranges[i].sector + done, n, piece))
            {
                status = MIRROR_E_DRIVE;
                break;
            }

            info.data_crc = base_crc32(info.data_crc, piece, (size_t)(n * d->sector_size));

            if(!image_write_file(handle, d, used, run_total, at, n, piece))
            {
                status = MIRROR_E_FILE;
                break;
            }

            at += n;
            done += n;
        }

    if(status != MIRROR_OK) goto done;

    // The tables, then the header.
    mirror_range *run_list = malloc(run_total * sizeof(mirror_range));
    uint8_t      *bytes    = malloc((size_t)(mirror_table_sectors(MIRROR_RUNS_MAX, d->sector_size) * d->sector_size));

    if(!run_list || !bytes)
    {
        free(run_list);
        free(bytes);
        status = MIRROR_E_FILE;
        goto done;
    }

    for(uint32_t r = 0; r < run_total; r++) run_list[r] = (mirror_range){used[r].sector, used[r].count};

    uint64_t header_sectors = (MIRROR_HEADER + d->sector_size - 1) / d->sector_size;
    uint64_t range_sectors  = mirror_table_sectors(count, d->sector_size);
    uint64_t run_sectors    = mirror_table_sectors(run_total, d->sector_size);
    bool     written        = true;

    mirror_table_write(bytes, ranges, count, d->sector_size);
    written = image_write_file(handle, d, used, run_total, header_sectors, range_sectors, bytes);
    mirror_table_write(bytes, run_list, run_total, d->sector_size);
    written =
        written && image_write_file(handle, d, used, run_total, header_sectors + range_sectors, run_sectors, bytes);

    memset(piece, 0, (size_t)(header_sectors * d->sector_size));
    mirror_header_write(piece, &info);
    written = written && image_write_file(handle, d, used, run_total, 0, header_sectors, piece);

    for(uint32_t r = 0; r < run_total && r < max; r++) runs[r] = run_list[r];

    *run_count = run_total < max ? run_total : max;
    free(run_list);
    free(bytes);

    if(!written) status = MIRROR_E_FILE;

done:
    if(handle >= 0) dos64_close(handle);

    if(path[0] && status != MIRROR_OK)
    {
        dos64_set_attributes(path, 0);
        dos64_delete(path);
    }
    else if(path[0])
        dos64_set_attributes(path, DOS64_ATTR_READ_ONLY | DOS64_ATTR_HIDDEN | DOS64_ATTR_SYSTEM);

    free(piece);
    free(file);
    free(used);
    return status;
}

bool mirror_write_save_file(const mirror_drive *d, const mirror_range *runs, uint32_t count)
{
    uint8_t record[MIRROR_HEADER];
    char    path[16];

    if(!mirror_save_write(record, runs, count)) return false;

    path_of(d, "MIRORSAV.FIL", path, sizeof(path));

    if(dos64_get_attributes(path) >= 0) dos64_set_attributes(path, 0);

    int64_t handle = dos64_open(path, DOS64_OPEN_WRITE | DOS64_OPEN_CREATE | DOS64_OPEN_TRUNCATE, 0);
    bool    ok     = handle >= 0 && dos64_write(handle, record, sizeof(record)) == (int64_t)sizeof(record);

    if(handle >= 0) ok = dos64_close(handle) >= 0 && ok;

    if(ok) dos64_set_attributes(path, DOS64_ATTR_READ_ONLY | DOS64_ATTR_HIDDEN | DOS64_ATTR_SYSTEM);

    return ok;
}

/** The image's runs, placed one after another from its first sector. */
static void place(const mirror_range *runs, uint32_t count, placed *out)
{
    uint64_t image = 0;

    for(uint32_t r = 0; r < count; r++)
    {
        out[r] = (placed){runs[r].sector, runs[r].count, image, 0};
        image += runs[r].count;
    }
}

bool mirror_read_data(const mirror_drive *d, const mirror_info *info, const mirror_range *ranges,
                      const mirror_range *runs,
                      bool (*each)(void *context, uint64_t sector, uint64_t count, const void *data), void *context)
{
    placed  *where = malloc(info->run_count * sizeof(placed));
    uint8_t *piece = malloc((size_t)PIECE_SECTORS * d->sector_size);
    bool     ok    = where && piece;
    uint64_t at    = mirror_data_start(info);

    if(ok) place(runs, info->run_count, where);

    for(uint32_t i = 0; ok && i < info->range_count; i++)
        for(uint64_t done = 0; ok && done < ranges[i].count;)
        {
            uint64_t n = ranges[i].count - done < PIECE_SECTORS ? ranges[i].count - done : PIECE_SECTORS;

            ok = image_io(d, where, info->run_count, at, n, piece, false);

            if(ok && !each(context, ranges[i].sector + done, n, piece))
            {
                free(where);
                free(piece);
                return true;
            }

            at += n;
            done += n;
        }

    free(where);
    free(piece);
    return ok;
}

typedef struct
{
    uint32_t crc;
    uint32_t sector_size;
} checksum;

static bool add_to_checksum(void *context, uint64_t sector, uint64_t count, const void *data)
{
    checksum *c = context;

    (void)sector;
    c->crc = base_crc32(c->crc, data, (size_t)(count * c->sector_size));
    return true;
}

/**
 * Whether the image's runs table is the runs it is read from: the same runs, but that the file's last one may go on
 * past the image, and the file have runs after it.
 */
static bool runs_agree(const mirror_range *table, uint32_t count, const mirror_range *saved, uint32_t saved_count)
{
    if(!count || count > saved_count) return false;

    for(uint32_t i = 0; i < count; i++)
        if(table[i].sector != saved[i].sector || table[i].count > saved[i].count ||
           (i + 1 < count && table[i].count != saved[i].count))
            return false;

    return true;
}

mirror_status mirror_find_image(const mirror_drive *d, mirror_info *info, mirror_range **ranges, mirror_range **runs)
{
    uint8_t      record[MIRROR_HEADER];
    mirror_range saved[64];
    uint32_t     saved_count;
    char         path[16];

    *ranges = *runs = NULL;
    path_of(d, "MIRORSAV.FIL", path, sizeof(path));

    int64_t handle = dos64_open(path, DOS64_OPEN_READ, 0);
    bool    read   = handle >= 0 && dos64_read(handle, record, sizeof(record)) == (int64_t)sizeof(record);

    if(handle >= 0) dos64_close(handle);

    if(!read) return MIRROR_E_NONE;

    if(!mirror_save_read(record, saved, 64, &saved_count)) return MIRROR_E_DAMAGED;

    return mirror_open_image(d, saved, saved_count, info, ranges, runs);
}

mirror_status mirror_find_file_image(const mirror_drive *d, const char *name, mirror_info *info, mirror_range **ranges,
                                     mirror_range **runs)
{
    char path[16];

    *ranges = *runs = NULL;
    path_of(d, name, path, sizeof(path));

    int64_t handle = dos64_open(path, DOS64_OPEN_READ, 0);

    if(handle < 0) return MIRROR_E_NONE;

    dos64_extent extents[64];
    mirror_range saved[64];
    int64_t      got = dos64_get_file_extents(handle, 0, extents, 64);

    dos64_close(handle);

    if(got <= 0) return MIRROR_E_DAMAGED;

    for(int64_t i = 0; i < got; i++) saved[i] = (mirror_range){extents[i].sector, extents[i].count};

    return mirror_open_image(d, saved, (uint32_t)got, info, ranges, runs);
}

mirror_status mirror_open_image(const mirror_drive *d, const mirror_range *saved, uint32_t saved_count,
                                mirror_info *info, mirror_range **ranges, mirror_range **runs)
{
    *ranges = *runs = NULL;

    // The header, at the start of the first run, then the tables after it.
    placed  *where = malloc(saved_count * sizeof(placed));
    uint8_t *piece = malloc((size_t)PIECE_SECTORS * d->sector_size);

    if(!where || !piece)
    {
        free(where);
        free(piece);
        return MIRROR_E_DAMAGED;
    }

    place(saved, saved_count, where);

    mirror_status status = MIRROR_E_DAMAGED;

    if(image_io(d, where, saved_count, 0, 1, piece, false) && mirror_header_read(piece, info) &&
       info->sector_size == d->sector_size && info->run_count <= saved_count)
    {
        uint64_t header = (MIRROR_HEADER + d->sector_size - 1) / d->sector_size;
        uint64_t rs     = mirror_table_sectors(info->range_count, d->sector_size);
        uint64_t us     = mirror_table_sectors(info->run_count, d->sector_size);
        uint8_t *table  = malloc((size_t)((rs > us ? rs : us) * d->sector_size));

        *ranges = malloc(info->range_count * sizeof(mirror_range));
        *runs   = malloc(info->run_count * sizeof(mirror_range));

        if(table && *ranges && *runs && image_io(d, where, saved_count, header, rs, table, false))
        {
            mirror_table_read(table, *ranges, info->range_count);

            if(image_io(d, where, saved_count, header + rs, us, table, false))
            {
                mirror_table_read(table, *runs, info->run_count);

                checksum c = {0, d->sector_size};

                if(runs_agree(*runs, info->run_count, saved, saved_count) &&
                   mirror_read_data(d, info, *ranges, *runs, add_to_checksum, &c) && c.crc == info->data_crc)
                    status = MIRROR_OK;
            }
        }

        free(table);
    }

    if(status != MIRROR_OK)
    {
        free(*ranges);
        free(*runs);
        *ranges = *runs = NULL;
    }

    free(where);
    free(piece);
    return status;
}

/** A date as one number, to find the newest image. */
static uint64_t when(const mirror_info *info)
{
    return (uint64_t)info->year << 40 | (uint64_t)info->month << 32 | (uint64_t)info->day << 24 |
           (uint64_t)info->hour << 16 | (uint64_t)info->minute << 8 | info->second;
}

/**
 * Opens the image whose header is at @p sector: its tables follow it there, in the image's first run, whose runs
 * table must start at that sector.
 */
static mirror_status open_at(const mirror_drive *d, uint64_t sector, const uint8_t *head, mirror_info *info,
                             mirror_range **ranges, mirror_range **runs)
{
    mirror_info found;

    if(!mirror_header_read(head, &found) || found.sector_size != d->sector_size || !found.run_count ||
       found.run_count > MIRROR_RUNS_MAX)
        return MIRROR_E_DAMAGED;

    uint64_t      header = (MIRROR_HEADER + d->sector_size - 1) / d->sector_size;
    uint64_t      rs     = mirror_table_sectors(found.range_count, d->sector_size);
    uint64_t      us     = mirror_table_sectors(found.run_count, d->sector_size);
    uint8_t      *table  = malloc((size_t)(us * d->sector_size));
    mirror_range *list   = malloc(found.run_count * sizeof(mirror_range));
    mirror_status status = MIRROR_E_DAMAGED;

    if(table && list && sector + header + rs + us <= d->sectors &&
       mirror_drive_read(d, sector + header + rs, us, table))
    {
        mirror_table_read(table, list, found.run_count);

        if(list[0].sector == sector && list[0].count >= header + rs + us)
            status = mirror_open_image(d, list, found.run_count, info, ranges, runs);
    }

    free(table);
    free(list);
    return status;
}

mirror_status mirror_search_image(const mirror_drive *d, mirror_info *info, mirror_range **ranges, mirror_range **runs,
                                  void (*progress)(void *context, unsigned percent), void *context)
{
    uint8_t      *piece  = malloc((size_t)PIECE_SECTORS * d->sector_size);
    mirror_status status = MIRROR_E_NONE;
    unsigned      shown  = 101;

    *ranges = *runs = NULL;

    if(!piece) return MIRROR_E_NONE;

    for(uint64_t at = 0; at < d->sectors; at += PIECE_SECTORS)
    {
        uint64_t n       = d->sectors - at < PIECE_SECTORS ? d->sectors - at : PIECE_SECTORS;
        unsigned percent = (unsigned)(at * 100 / d->sectors);

        if(progress && percent != shown) progress(context, shown = percent);

        if(!mirror_drive_read(d, at, n, piece)) continue;

        for(uint64_t i = 0; i < n; i++)
        {
            const uint8_t *head = piece + i * d->sector_size;

            if(!mirror_is_header(head)) continue;

            mirror_info   found;
            mirror_range *found_ranges, *found_runs;

            // The newest of those that check out.
            if(open_at(d, at + i, head, &found, &found_ranges, &found_runs) != MIRROR_OK) continue;

            if(status == MIRROR_OK && when(&found) <= when(info))
            {
                free(found_ranges);
                free(found_runs);
                continue;
            }

            free(*ranges);
            free(*runs);
            *info   = found;
            *ranges = found_ranges;
            *runs   = found_runs;
            status  = MIRROR_OK;
        }
    }

    if(progress) progress(context, 100);

    free(piece);
    return status;
}