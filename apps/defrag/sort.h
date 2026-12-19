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
 * @file sort.h
 * @brief DEFRAG's directory sorting (/S) and the clearing of unused space.
 */

#ifndef DOS64_DEFRAG_SORT_H
#define DOS64_DEFRAG_SORT_H

#include "move.h"

#ifdef __cplusplus
extern "C"
{
#endif

    typedef enum
    {
        SORT_NONE,
        SORT_NAME,       ///< /SN
        SORT_EXTENSION,  ///< /SE, then by name.
        SORT_DATE,       ///< /SD: date and time of the last change.
        SORT_SIZE,       ///< /SS
    } sort_key;

    typedef struct
    {
        sort_key key;
        bool     descending;  ///< /SN- and the like.
        bool     verify;
    } sort_options;

    typedef enum
    {
        SORT_SORTED,     ///< Rewritten in the new order.
        SORT_UNCHANGED,  ///< Already in order.
        SORT_SKIPPED,    ///< Left as it is: entries it does not understand, or no free clusters to write it to.
        SORT_FAILED,     ///< A write failed; see the move status.
    } sort_outcome;

    /**
     * Sorts the entries of directory @p index: subdirectories before files, each by the key. "." and "..", the
     * volume label and exFAT's bitmap and up-case table stay first, deleted entries follow the others for UNDELETE,
     * and the unused entries after them are cleared. The sorted directory is written to free clusters and relinked as a
     * move would, except FAT12's and FAT16's root, which has its place and is written over.
     */
    sort_outcome sort_directory(volume *v, uint32_t index, const sort_options *options, move_status *error);

    /**
     * Writes zeros over every free cluster, so that nothing deleted can be read from them. Calls @p progress, if any,
     * with the clusters done and to do; it returns false to stop. False when a write failed or it was stopped.
     */
    bool wipe_free(volume *v, bool (*progress)(void *context, uint64_t done, uint64_t total), void *context);

#ifdef __cplusplus
}
#endif

#endif  // DOS64_DEFRAG_SORT_H