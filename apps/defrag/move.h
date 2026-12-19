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
 * @file move.h
 * @brief DEFRAG's moves: a run of a file's or directory's clusters copied to free space, safely.
 */

#ifndef DOS64_DEFRAG_MOVE_H
#define DOS64_DEFRAG_MOVE_H

#include "volume.h"

#ifdef __cplusplus
extern "C"
{
#endif

    typedef enum
    {
        MOVE_OK,
        MOVE_INVALID,   ///< The run is not the object's, or the object is never moved.
        MOVE_NOT_FREE,  ///< A cluster of the destination is not free.
        MOVE_READ,      ///< A sector could not be read: nothing changed.
        MOVE_WRITE,     ///< A sector could not be written.
        MOVE_VERIFY,    ///< The copy read back differs: nothing changed, but the destination may be bad.
        MOVE_NO_MEMORY,
    } move_status;

    /**
     * Moves the clusters from @p from to @p from + @p count - 1 of object @p index, in its order, to the free
     * clusters from @p destination on, one after another.
     *
     * The data is copied first and, with @p verify, read back and compared. The new clusters are then chained in the
     * FAT and, on exFAT, marked in the bitmap; the file is relinked to them; and only then are the old ones freed. A
     * power cut leaves at worst the new clusters lost, never a file pointing at clusters that are not its own.
     *
     * The model follows: the object's clusters, its fragments, next[] and owner[]. Moving an object's first cluster
     * rewrites its entry, its "." and its subdirectories' "..", or the boot sector's root cluster.
     */
    move_status move_clusters(volume *v, uint32_t index, uint32_t from, uint32_t count, uint32_t destination,
                              bool verify);

    /**
     * Moves the whole of object @p index to the free clusters from @p destination on as move_clusters does, but
     * writes @p data there, as many bytes as its clusters hold, instead of its old contents: a directory rewritten
     * without a moment when it is half old and half new.
     */
    move_status move_rewrite(volume *v, uint32_t index, const uint8_t *data, uint32_t destination, bool verify);

    /** Whether the object can be moved: false for exFAT's bitmap and up-case table and FAT12's and FAT16's root. */
    bool move_possible(const volume *v, uint32_t index);

#ifdef __cplusplus
}
#endif

#endif  // DOS64_DEFRAG_MOVE_H