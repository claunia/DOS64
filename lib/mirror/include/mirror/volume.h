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
 * @file volume.h
 * @brief Saving and finding the unformat image on a DOS64 drive (D196), for MIRROR, FORMAT and UNFORMAT; these parts
 * use DOS64's calls, and the programs build them.
 */

#ifndef DOS64_MIRROR_VOLUME_H
#define DOS64_MIRROR_VOLUME_H

#include <mirror/mirror.h>

#ifdef __cplusplus
extern "C"
{
#endif

    /** Why saving or finding an image failed. */
    typedef enum
    {
        MIRROR_OK,
        MIRROR_E_DRIVE,    ///< The drive cannot be read, or is no FAT or exFAT volume.
        MIRROR_E_SPACE,    ///< No room on the drive for the image.
        MIRROR_E_FILE,     ///< MIRROR.FIL could not be made, written or placed.
        MIRROR_E_NONE,     ///< No image was found.
        MIRROR_E_DAMAGED,  ///< The image found is damaged.
    } mirror_status;

    /** A drive (1 for A:): its sector size and sectors, from the drive IOCTLs. */
    typedef struct
    {
        int      drive;
        uint32_t sector_size;
        uint64_t sectors;
    } mirror_drive;

    bool mirror_drive_open(int drive, mirror_drive *d);

    /** Reads or writes sectors of the drive, any number; writes need the volume locked. */
    bool mirror_drive_read(const mirror_drive *d, uint64_t sector, uint64_t count, void *buffer);
    bool mirror_drive_write(const mirror_drive *d, uint64_t sector, uint64_t count, const void *buffer);

    /**
     * Saves @p count ranges of the drive's sectors as they are now into \MIRROR.FIL: hidden, system and read-only,
     * MIRROR.BAK keeping the last one with @p keep_last. Its data stays out of the @p avoid ranges, which a format is
     * about to write. The image's runs, at most @p max, go to @p runs and how many to @p run_count.
     */
    mirror_status mirror_save_image(const mirror_drive *d, uint8_t by, const mirror_range *ranges, uint32_t count,
                                    const mirror_range *avoid, uint32_t avoid_count, bool keep_last, mirror_range *runs,
                                    uint32_t max, uint32_t *run_count);

    /** Writes \MIRORSAV.FIL, naming the image's runs: hidden, system and read-only. */
    bool mirror_write_save_file(const mirror_drive *d, const mirror_range *runs, uint32_t count);

    /**
     * Finds the image through \MIRORSAV.FIL, reads its header and tables, and checks its data's checksum: its ranges,
     * at most MIRROR_RANGES_MAX, and its runs, at most MIRROR_RUNS_MAX, come back allocated, for free().
     */
    mirror_status mirror_find_image(const mirror_drive *d, mirror_info *info, mirror_range **ranges,
                                    mirror_range **runs);

    /** Finds the image in a file of the drive's root, such as MIRROR.BAK, through its runs, as mirror_find_image(). */
    mirror_status mirror_find_file_image(const mirror_drive *d, const char *name, mirror_info *info,
                                         mirror_range **ranges, mirror_range **runs);

    /** Reads the image from the runs @p saved, as mirror_find_image() does once it has them. */
    mirror_status mirror_open_image(const mirror_drive *d, const mirror_range *saved, uint32_t saved_count,
                                    mirror_info *info, mirror_range **ranges, mirror_range **runs);

    /**
     * Searches the whole drive for an image's header when MIRORSAV.FIL is gone: each sector, as an image starts a
     * cluster of the volume it was saved in. The newest image that checks out comes back, as mirror_find_image()
     * gives one; @p progress, when not NULL, hears how far the search is, in percent.
     */
    mirror_status mirror_search_image(const mirror_drive *d, mirror_info *info, mirror_range **ranges,
                                      mirror_range **runs, void (*progress)(void *context, unsigned percent),
                                      void          *context);

    /**
     * Calls @p each with the image's data, range after range, a piece at a time: @p sector of the drive the piece
     * was saved from, @p count sectors of it in @p data. Stops when it returns false. False when the image cannot be
     * read.
     */
    bool mirror_read_data(const mirror_drive *d, const mirror_info *info, const mirror_range *ranges,
                          const mirror_range *runs,
                          bool (*each)(void *context, uint64_t sector, uint64_t count, const void *data),
                          void *context);

#ifdef __cplusplus
}
#endif

#endif  // DOS64_MIRROR_VOLUME_H