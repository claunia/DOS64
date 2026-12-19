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
 * @file optimize.h
 * @brief DEFRAG's methods: MS-DOS DEFRAG's and Norton Speed Disk's ways of laying a volume out, and which files they
 * leave where they are.
 */

#ifndef DOS64_DEFRAG_OPTIMIZE_H
#define DOS64_DEFRAG_OPTIMIZE_H

#include "move.h"

#ifdef __cplusplus
extern "C"
{
#endif

    typedef enum
    {
        METHOD_FULL,                    ///< /F: everything packed from the start, in the order it is found.
        METHOD_FULL_DIRECTORIES_FIRST,  ///< /FD: the directories first, then the files as found.
        METHOD_FULL_FILE_REORDER,       ///< /FF: the directories first, then the files directory by directory.
        METHOD_UNFRAGMENT_FILES,        ///< /U: each file in one piece where free space holds it; free space stays.
        METHOD_UNFRAGMENT_FREE,         ///< /Q: the data packed from the start, pieces and all; free space at the end.
        METHOD_DIRECTORIES_ONLY,        ///< The directories first, in one piece each; files only moved out of the way.
    } optimize_method;

    typedef struct
    {
        optimize_method method;
        bool            move_hidden;  ///< /H: hidden and system files move too.
        bool            verify;       ///< Each copy read back.

        /** Patterns of names, such as "*.EXE", of files placed before the others, in the patterns' order. */
        const char *const *first;
        size_t             first_count;

        /** Patterns of names of files that never move. */
        const char *const *unmovable;
        size_t             unmovable_count;

        /**
         * Called before each object is placed and as clusters move, with the clusters done and the clusters to do
         * in all: false stops the optimization, which leaves the volume whole. May be NULL.
         */
        bool (*progress)(void *context, const volume *v, uint32_t object, uint64_t done, uint64_t total);
        void *context;
    } optimize_options;

    typedef struct
    {
        uint64_t    clusters_moved;
        uint32_t    objects_placed;
        move_status error;  ///< MOVE_OK, or the move that failed.
        uint32_t    error_object;
        bool        stopped;  ///< The progress callback asked to stop.
        bool        full;     ///< Too little free space to move something out of the way: what remains stays.
    } optimize_result;

    /** Whether the options let the object move: not when the filesystem, its attributes or a pattern keep it. */
    bool optimize_movable(const volume *v, const optimize_options *options, uint32_t index);

    /** Lays the volume out by the method. False when a move failed or the callback stopped it; see @p result. */
    bool optimize(volume *v, const optimize_options *options, optimize_result *result);

#ifdef __cplusplus
}
#endif

#endif  // DOS64_DEFRAG_OPTIMIZE_H