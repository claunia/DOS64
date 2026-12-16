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
 * @file scandisk.h
 * @brief SCANDISK: what its line output and its full-screen interface share.
 */

#ifndef DOS64_SCANDISK_SCANDISK_H
#define DOS64_SCANDISK_SCANDISK_H

#include <stdbool.h>
#include <stdint.h>

#include <dos64/dos64.h>
#include <fs/check.h>

#define MAX_LISTED 64

typedef struct
{
    bool surface;     ///< /SURFACE: scan the surface without asking.
    bool check_only;  ///< /CHECKONLY: no questions, no surface scan unless /SURFACE.
    bool summary;     ///< Not /NOSUMMARY.
    bool mono;        ///< /MONO.
} scan_options;

typedef struct
{
    int             drive;  ///< 1 for A:.
    char            letter;
    dos64_disk_info info;
    fs_device       device;
    fs_check_report report;
    char           *lines[FS_AREA_COUNT][MAX_LISTED];  ///< The problems of each area, from malloc.
    unsigned        listed[FS_AREA_COUNT];
    bool            surface_scanned;  ///< The surface scan ran to its end, with these.
    uint32_t        surface_clusters, surface_bad;
} scan_job;

extern const char *const area_names[FS_AREA_COUNT];

/** Sets a job up for @p drive; false, with the reason in @p why, when it cannot be checked. */
bool job_open(scan_job *job, int drive, const char **why);
void job_close(scan_job *job);

/** fs_check's problem callback: keeps the problem to list under its area. */
void job_problem(void *context, fs_check_area area, const char *path, const char *text);

/** @p value with thousands separators. */
const char *grouped(unsigned long long value, char *text, size_t size);

/** The log of a check: its lines, from malloc, each freed with the array by log_free(). */
char **log_lines(const scan_job *job, unsigned *count);
void   log_free(char **lines, unsigned count);

/** Writes the log to SCANDISK.LOG in the root of the drive DOS64 started from; its path goes to @p path. */
bool log_save(const scan_job *job, char *path, size_t size);

/** What a surface scan found, and how far it is. */
typedef struct
{
    fs_surface surface;
    uint32_t   examined, bad_found;
} surface_state;

/**
 * Reads clusters @p first to @p first + @p count - 1, retrying one at a time when a read fails: the unreadable ones
 * are counted bad. Returns how many were bad.
 */
uint32_t surface_read(scan_job *job, surface_state *state, uint32_t first, uint32_t count);

/** The full-screen interface: checks the drive, offers the surface scan, shows the results. As main's exit codes. */
int screen_scan(scan_job *job, const scan_options *options);

#endif  // DOS64_SCANDISK_SCANDISK_H