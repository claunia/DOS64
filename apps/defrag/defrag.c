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
 * @file defrag.c
 * @brief DEFRAG, MS-DOS's disk defragmenter with Norton Speed Disk's methods and tools: its switches, and the drive.
 *
 * The drive is read through DOS64_IOCTL_READ_SECTORS while DEFRAG shows it, and locked while it is optimized: the lock
 * dismounts the volume, so that no file is open on it and no cache holds its old structures, and the model is read
 * again under it.
 */

#include "defrag.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define IO_PIECE (1024u * 1024u)  ///< Bytes the IOCTLs take at a time.

static bool transfer(defrag_job *job, uint64_t sector, uint32_t count, void *buffer, bool write)
{
    uint32_t size = job->info.sector_size;
    uint32_t per  = size && size <= IO_PIECE ? IO_PIECE / size : 1;

    if(job->io) job->io(job->io_context, sector, count, write, false);

    bool ok = true;

    for(uint32_t done = 0; ok && done < count;)
    {
        uint32_t             n       = count - done < per ? count - done : per;
        dos64_sector_request request = {
            .sector = sector + done, .count = n, .buffer = (uint8_t *)buffer + (size_t)done * size};

        ok = dos64_ioctl(job->drive, write ? DOS64_IOCTL_WRITE_SECTORS : DOS64_IOCTL_READ_SECTORS,
                         (uint64_t)&request) >= 0;
        done += n;
    }

    if(job->io) job->io(job->io_context, sector, count, write, true);

    return ok;
}

static bool read_sectors(void *context, uint64_t sector, uint32_t count, void *buffer)
{ return transfer(context, sector, count, buffer, false); }

static bool write_sectors(void *context, uint64_t sector, uint32_t count, const void *buffer)
{
    defrag_job *job = context;

    return job->locked && transfer(job, sector, count, (void *)buffer, true);
}

bool job_open(defrag_job *job, int drive, const char **why)
{
    dos64_drive_info drive_info;

    memset(job, 0, sizeof(*job));
    job->drive  = drive;
    job->letter = (char)('A' + drive - 1);

    if(dos64_get_drive_info(drive, &drive_info) >= 0 &&
       (drive_info.flags & (DOS64_DRIVE_FLAG_SUBST | DOS64_DRIVE_FLAG_ASSIGNED)))
    {
        *why = "DEFRAG cannot optimize a SUBSTed or ASSIGNed drive.";
        return false;
    }

    if(dos64_ioctl(drive, DOS64_IOCTL_DISK_INFO, (uint64_t)&job->info) < 0)
    {
        *why = "Invalid drive specification.";
        return false;
    }

    if(job->info.kind == DOS64_DRIVE_CDROM || job->info.kind == DOS64_DRIVE_NETWORK)
    {
        *why = "DEFRAG cannot optimize a CD-ROM or network drive.";
        return false;
    }

    if(!job->info.media_present)
    {
        *why = "The drive has no disk in it.";
        return false;
    }

    job->device = (fs_device){.sector_size = job->info.sector_size,
                              .sectors     = job->info.sectors,
                              .read_only   = job->info.read_only != 0,
                              .read        = read_sectors,
                              .write       = write_sectors,
                              .context     = job,
                              .allocate    = malloc,
                              .free        = free};

    if(!volume_open(&job->device, &job->v))
    {
        *why = "The drive holds no FAT or exFAT volume, or it cannot be read.";
        return false;
    }

    job->open = true;
    return true;
}

void job_close(defrag_job *job)
{
    job_unlock(job);

    if(job->open) volume_close(&job->v);

    job->open = false;
}

bool job_lock(defrag_job *job)
{
    if(job->locked) return true;

    if(job->info.read_only || dos64_ioctl(job->drive, DOS64_IOCTL_LOCK_VOLUME, 0) < 0) return false;

    job->locked = true;

    // What the filesystem wrote before it was dismounted is on the disk now: the model is read again.
    if(job->open) volume_close(&job->v);

    job->open = volume_open(&job->device, &job->v);

    if(!job->open) job_unlock(job);

    return job->open;
}

void job_unlock(defrag_job *job)
{
    if(job->locked) dos64_ioctl(job->drive, DOS64_IOCTL_UNLOCK_VOLUME, 0);

    job->locked = false;
}

/** Cuts @p text into patterns, separated by blanks, commas or semicolons, into @p list. */
static size_t cut(const char *text, char *copy, const char **list)
{
    size_t n = 0;

    snprintf(copy, PATTERNS_TEXT, "%s", text);

    for(char *p = strtok(copy, " ,;"); p && n < PATTERNS_MAX; p = strtok(NULL, " ,;")) list[n++] = p;

    return n;
}

void settings_patterns(defrag_settings *s)
{
    s->optimize.first_count     = cut(s->first_text, s->first_copy, s->first);
    s->optimize.unmovable_count = cut(s->unmovable_text, s->unmovable_copy, s->unmovable);
    s->optimize.first           = s->first;
    s->optimize.unmovable       = s->unmovable;
    s->sort.verify              = s->optimize.verify;
}

static void usage(void)
{
    printf("Reorganizes the files on a disk so that each is in one piece.\n\n"
           "DEFRAG [drive:] [/F | /FD | /FF | /U | /Q] [/S[:]order] [/H] [/V] [/B]\n"
           "       [/SKIPHIGH] [/LCD | /BW | /G0]\n\n"
           "  drive:     The drive to optimize.\n"
           "  /F         Full optimization: every file in one piece, and no gaps.\n"
           "  /FD        Full optimization with the directories first.\n"
           "  /FF        Full optimization with the directories first and the\n"
           "             files after them, directory by directory.\n"
           "  /U         Unfragments files only, leaving gaps between them.\n"
           "  /Q         Unfragments the free space only, leaving files in pieces.\n"
           "  /S         Sorts the entries of every directory:\n"
           "  order        N by name, E by extension, D by date and time,\n"
           "               S by size; - after the letter sorts the other way.\n"
           "  /H         Moves hidden and system files too.\n"
           "  /V         Reads back everything it writes, to check it.\n"
           "  /B         Restarts the computer when done.\n"
           "  /SKIPHIGH  Accepted, and has no effect on DOS64.\n"
           "  /LCD, /BW  Uses the colours of a monochrome screen.\n"
           "  /G0        Does not use the mouse.\n\n"
           "With a drive and a method, DEFRAG optimizes at once, without asking, and ends\n"
           "saying how it went.\n");
}

/** /S's order, as N, E-, :D and the like; false for one it does not know. */
static bool sort_order(const char *order, sort_options *sort)
{
    if(*order == ':') order++;

    switch(*order == 0 ? 'N' : *order & ~0x20)
    {
        case 'N':
            sort->key = SORT_NAME;
            break;
        case 'E':
            sort->key = SORT_EXTENSION;
            break;
        case 'D':
            sort->key = SORT_DATE;
            break;
        case 'S':
            sort->key = SORT_SIZE;
            break;
        default:
            return false;
    }

    if(*order) order++;

    sort->descending = *order == '-';
    return !*order || (*order == '-' && !order[1]);
}

int main(int argc, char **argv)
{
    static defrag_settings s;
    bool                   method = false;

    s.optimize.method = METHOD_FULL;

    for(int i = 1; i < argc; i++)
    {
        const char *a = argv[i];

        if(!strcmp(a, "/?"))
        {
            usage();
            return 0;
        }

        if(a[0] && a[1] == ':' && !a[2] && ((a[0] | 0x20) >= 'a' && (a[0] | 0x20) <= 'z'))
            s.drive = (a[0] | 0x20) - 'a' + 1;
        else if(!dos64_stricmp(a, "/F"))
            s.optimize.method = METHOD_FULL, method = true;
        else if(!dos64_stricmp(a, "/FD"))
            s.optimize.method = METHOD_FULL_DIRECTORIES_FIRST, method = true;
        else if(!dos64_stricmp(a, "/FF"))
            s.optimize.method = METHOD_FULL_FILE_REORDER, method = true;
        else if(!dos64_stricmp(a, "/U"))
            s.optimize.method = METHOD_UNFRAGMENT_FILES, method = true;
        else if(!dos64_stricmp(a, "/Q"))
            s.optimize.method = METHOD_UNFRAGMENT_FREE, method = true;
        else if(!dos64_strnicmp(a, "/S", 2) && dos64_stricmp(a, "/SKIPHIGH"))
        {
            if(!sort_order(a + 2, &s.sort))
            {
                printf("Invalid sort order - %s\n", a);
                return 1;
            }
        }
        else if(!dos64_stricmp(a, "/H"))
            s.optimize.move_hidden = true;
        else if(!dos64_stricmp(a, "/V"))
            s.optimize.verify = true;
        else if(!dos64_stricmp(a, "/B"))
            s.reboot = true;
        else if(!dos64_stricmp(a, "/LCD") || !dos64_stricmp(a, "/BW"))
            s.mono = true;
        else if(!dos64_stricmp(a, "/G0"))
            s.no_mouse = true;
        else if(dos64_stricmp(a, "/SKIPHIGH"))
        {
            printf("Invalid switch - %s\n", a);
            return 1;
        }
    }

    s.at_once = s.drive && method;
    settings_patterns(&s);
    return defrag_ui(&s);
}