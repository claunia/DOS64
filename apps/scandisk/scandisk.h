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
#include <stdio.h>

#include <dos64.h>
#include <fs/check.h>
#include <ioctl.h>

#define MAX_LISTED 64

/** What SCANDISK.INI's [Custom] section says to do about a kind of problem. */
typedef enum
{
    ACTION_PROMPT,  ///< Ask.
    ACTION_FIX,     ///< Repair it the first way, without asking.
    ACTION_SKIP,    ///< Leave it.
    ACTION_QUIT,    ///< Stop ScanDisk.
    ACTION_SAVE,    ///< Lost clusters: save them as files.
    ACTION_DELETE,  ///< Lost clusters: free them; damaged entries: delete them.
} scan_action;

/** The kinds of problems SCANDISK.INI gives an action, by MS-DOS ScanDisk's names for them. */
typedef enum
{
    KIND_BOOT_SECTOR,    ///< Boot_Sector: the boot sector or region, its backup.
    KIND_FAT_MEDIA,      ///< FAT_Media: the FAT's media descriptor.
    KIND_MISMATCH_FAT,   ///< Mismatch_FAT: FAT copies, the dirty bits, what the FAT or bitmap says is in use.
    KIND_OKAY_ENTRIES,   ///< Okay_Entries: directory entries that can be corrected.
    KIND_BAD_ENTRIES,    ///< Bad_Entries: directory entries that can only be deleted.
    KIND_BAD_CHAIN,      ///< Bad_Chain: files whose chain or size is wrong, cut or corrected.
    KIND_CROSSLINKS,     ///< Crosslinks: files sharing clusters.
    KIND_LOST_CLUSTERS,  ///< LostClust: clusters in use in no file.
    KIND_BAD_CLUSTERS,   ///< Bad_Clusters: clusters the surface scan cannot read.
    KIND_COUNT
} problem_kind;

/** SCANDISK.INI: [Environment] always, [Custom] with /CUSTOM. */
typedef struct
{
    char        display;                     ///< 'A'uto, 'M'ono, 'C'olor or 'O'ff (no screens).
    unsigned    passes;                      ///< NumPasses: reads of each cluster in the surface scan.
    bool        label_check;                 ///< LabelCheck: check the volume label.
    bool        mouse;                       ///< Mouse: use the mouse on the screens.
    char        drive_summary, all_summary;  ///< 'A'uto (when there were problems), 'O'n or o'F'f.
    char        surface;                     ///< 'N'ever, 'A'lways or 'P'rompt.
    char        save_log;                    ///< 'F' off, 'A'ppend or 'O'verwrite.
    bool        undo;                        ///< Undo=Prompt: offer the undo file.
    scan_action actions[KIND_COUNT];
} scan_ini;

typedef struct
{
    bool     custom;  ///< /CUSTOM: [Custom]'s answers and settings.
    scan_ini ini;
    bool     surface;     ///< /SURFACE: scan the surface without asking.
    bool     check_only;  ///< /CHECKONLY: no questions, no repairs, no surface scan unless /SURFACE.
    bool     autofix;     ///< /AUTOFIX: repairs without asking, and no undo file.
    bool     nosave;      ///< /NOSAVE: lost clusters are freed rather than saved as files.
    bool     summary;     ///< Not /NOSUMMARY.
    bool     mono;        ///< /MONO.
} scan_options;

/** The undo file: in the root of a drive other than the one repaired. */
#define UNDO_NAME "SCANDISK.UND"

typedef struct
{
    int             drive;  ///< 1 for A:.
    char            letter;
    dos64_disk_info info;
    fs_device       device;
    fs_check_report report;
    char           *lines[FS_AREA_COUNT][MAX_LISTED];  ///< The problems of each area, from malloc.
    unsigned        listed[FS_AREA_COUNT];
    bool            last_listed;  ///< The last problem reported was kept in lines, to say whether it was fixed.
    fs_check_area   last_area;
    bool            surface_scanned;  ///< The surface scan ran to its end, with these.
    uint32_t        surface_clusters, surface_bad;
    uint8_t        *unreadable;  ///< The clusters the surface scan could not read, one bit each from cluster 2.

    const scan_options *options;
    bool                locked;  ///< The volume is locked, and repairs can be made.
    FILE               *undo;    ///< The undo file being written, or NULL.
    char                undo_path[16];
    bool                undo_asked;   ///< Whether to keep undo information has been decided.
    bool                undo_failed;  ///< Something could not be written to it: it cannot undo everything.
    bool                quit;         ///< An action said Quit: ScanDisk stops.
} scan_job;

extern const char *const area_names[FS_AREA_COUNT];

/** Sets a job up for @p drive; false, with the reason in @p why, when it cannot be checked. */
bool job_open(scan_job *job, int drive, const char **why);
void job_close(scan_job *job);

/** fs_check's problem callback: keeps the problem to list under its area. */
void job_problem(void *context, fs_check_area area, const char *path, const char *text);

/** The problem as the log says it: "C:\PATH text", or "The volume text". */
void job_describe(const scan_job *job, const char *path, const char *text, char *out, size_t size);

/** Notes in the log what became of the last problem reported. */
void job_fixed(scan_job *job, fs_fix_choice choice);

/** Locks the volume for repairs, unless /CHECKONLY: false when it is in use, and it is checked only. */
bool job_lock(scan_job *job);
void job_unlock(scan_job *job);

/** What /AUTOFIX does: repairs, freeing lost clusters with /NOSAVE rather than saving them as files. */
fs_fix_choice job_autofix(const scan_job *job, fs_check_area area, const char *other);

/** The callbacks of the check, with the job's own for the saving callback when the job writes an undo file. */
fs_status job_check(scan_job *job, fs_check_callbacks *callbacks);

/**
 * Checks the volume again with the clusters the surface scan could not read, to move what is in them and mark them
 * bad. Only those problems reach @p callbacks, whose fix callback decides; the counts join the job's report.
 */
fs_status job_mark_unreadable(scan_job *job, const fs_check_callbacks *callbacks);

/** Reads SCANDISK.INI from @p path into @p ini, which keeps its defaults where the file says nothing. */
void ini_defaults(scan_ini *ini);
bool ini_read(scan_ini *ini, const char *path);

/** Which of SCANDISK.INI's kinds a problem is, from where it is and how it would be fixed. */
problem_kind problem_kind_of(fs_check_area area, const char *problem, const char *fix);

/**
 * What /CUSTOM's [Custom] section answers for a problem: FS_FIX_SKIP, FS_FIX_REPAIR or FS_FIX_OTHER; -1 to ask.
 * Quit sets the job's quit, and answers FS_FIX_SKIP.
 */
int custom_answer(scan_job *job, fs_check_area area, const char *problem, const char *fix, const char *other);

/** Whether to offer the undo file before the first repair. */
bool undo_wanted(const scan_job *job);

/** The drives an undo file can go on: writable, with media, not the one checked. Up to @p max letters. */
int undo_drives(const scan_job *job, char *letters, int max);

/** Starts the undo file on drive @p letter. */
bool undo_open(scan_job *job, char letter);
void undo_close(scan_job *job);

/** @p value with thousands separators. */
const char *grouped(unsigned long long value, char *text, size_t size);

/** The log of a check: its lines, from malloc, each freed with the array by log_free(). */
char **log_lines(const scan_job *job, unsigned *count);
void   log_free(char **lines, unsigned count);

/** Writes the log to SCANDISK.LOG in the root of the drive DOS64 started from; its path goes to @p path. */
bool log_save(const scan_job *job, char *path, size_t size, bool append);

/** What a surface scan found, and how far it is. */
typedef struct
{
    fs_surface surface;
    uint32_t   examined, bad_found;
    uint8_t   *unreadable;  ///< One bit for each cluster that could not be read.
} surface_state;

/**
 * Reads clusters @p first to @p first + @p count - 1, retrying one at a time when a read fails: the unreadable ones
 * are counted bad. Returns how many were bad.
 */
uint32_t surface_read(scan_job *job, surface_state *state, uint32_t first, uint32_t count);

/** Keeps what the surface scan found for the repairs, and the log. */
void surface_done(scan_job *job, surface_state *state, bool finished);

/** The full-screen interface: checks the drive, offers the surface scan, shows the results. As main's exit codes. */
int screen_scan(scan_job *job, const scan_options *options);

/** Whether the screens use the mouse (SCANDISK.INI's Mouse). */
void screen_use_mouse(bool enabled);

/** A question on ScanDisk's screen, for /UNDO: true for the first of @p buttons. */
bool screen_ask(const char *title, const char *text, const char *buttons, bool mono);

#endif  // DOS64_SCANDISK_SCANDISK_H