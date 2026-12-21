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
 * @file defrag.h
 * @brief DEFRAG: its settings, the drive it works on, and the screen that drives it.
 */

#ifndef DOS64_DEFRAG_DEFRAG_H
#define DOS64_DEFRAG_DEFRAG_H

#include <dos64.h>
#include <ioctl.h>

#include "map.h"
#include "sort.h"

#define PATTERNS_MAX  16
#define PATTERNS_TEXT 160

/** What DEFRAG does, from the switches and the Options menu. */
typedef struct
{
    optimize_options optimize;  ///< The method, /H, /V, and the patterns' lists below.
    sort_options     sort;      ///< /S
    bool             wipe;      ///< Clear unused space.
    bool             reboot;    ///< /B: restarts the computer when done.
    bool             mono;      ///< /BW, /LCD
    bool             no_mouse;  ///< /G0
    bool             at_once;   ///< A drive and a method were given: optimize at once, and end when done.
    int              drive;     ///< 1 for A:, 0 when none was given.

    char        first_text[PATTERNS_TEXT], unmovable_text[PATTERNS_TEXT];  ///< As typed, separated by blanks.
    char        first_copy[PATTERNS_TEXT], unmovable_copy[PATTERNS_TEXT];
    const char *first[PATTERNS_MAX], *unmovable[PATTERNS_MAX];
} defrag_settings;

/** A drive DEFRAG reads, and locks while it optimizes. */
typedef struct
{
    int             drive;
    char            letter;
    dos64_disk_info info;
    fs_device       device;
    volume          v;
    bool            open, locked;

    /** Called before each read or write of sectors, and with @p done after it. */
    void (*io)(void *context, uint64_t sector, uint32_t count, bool write, bool done);
    void *io_context;
} defrag_job;

/** The patterns' texts cut into the lists the options point at. */
void settings_patterns(defrag_settings *s);

/** Opens @p drive's volume and reads its model; false with @p why when it cannot be optimized. */
bool job_open(defrag_job *job, int drive, const char **why);
void job_close(defrag_job *job);

/** Locks the volume, which dismounts it, and reads its model again: false when files are open on it. */
bool job_lock(defrag_job *job);
void job_unlock(defrag_job *job);

/** The screen: returns the exit code. */
int defrag_ui(defrag_settings *settings);

#endif  // DOS64_DEFRAG_DEFRAG_H