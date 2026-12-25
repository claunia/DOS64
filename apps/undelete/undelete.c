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
 * @file undelete.c
 * @brief UNDELETE: puts back deleted files, from the Delete Sentry, the Delete Tracker or the directory entries
 * alone, and sets each drive's delete protection (D198).
 *
 *     UNDELETE [[drive:][path]filename] [/DT | /DS | /DOS] [/LIST | /ALL]
 *     UNDELETE /LOAD | /UNLOAD | /STATUS | /S[drive] | /T[drive[-entries]] | /PURGE[drive]
 *
 * The settings are \DOS64\UNDELETE.INI, beside UNDELETE.EXE, which /LOAD gives the kernel. A file the Sentry kept is
 * moved back from \SENTRY. Otherwise its data is read where the Tracker, or its directory entry, says it was, while
 * those clusters are still free, and written as a new file of its name: the files chosen are all read before any is
 * written, so that putting one back does not take another's clusters first.
 */

#include <ctype.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <dos64.h>
#include <ioctl.h>
#include <shell/listing.h>
#include <undelete/undelete.h>

#include "disk.h"

#define DRIVES      26
#define FOUND_MAX   1024
#define PIECE_BYTES (1024 * 1024)

/** MS-DOS 6's default for the Sentry's files: all but the temporary and swap files programs make. */
#define DEFAULT_FILES "*.* -*.TMP -*.VM? -*.WOA -*.SWP -*.SPL -*.RMG -*.IMG -*.THM -*.DOV"

typedef enum
{
    FROM_SENTRY,
    FROM_TRACKER,
    FROM_DOS,
} method;

static const char *const method_names[]    = {"Delete Sentry", "Delete Tracker", "directory entries"};
static const char *const method_capitals[] = {"Delete Sentry", "Delete Tracker", "Directory entries"};

// ----- Settings

typedef struct
{
    uint32_t days, percent;
    char     files[DOS64_PROTECT_PATTERNS];
    uint8_t  mode[DRIVES];
    uint32_t entries[DRIVES];
} settings;

static char ini_path[512];

static void locate_ini(void)
{
    const char *program = dos64_get_pib()->program;
    const char *slash   = program ? strrchr(program, '\\') : NULL;

    snprintf(ini_path, sizeof(ini_path), "%.*sUNDELETE.INI", slash ? (int)(slash - program + 1) : 0,
             program ? program : "");
}

static void trim(char *s)
{
    size_t n = strlen(s);

    while(n && (s[n - 1] == '\n' || s[n - 1] == '\r' || s[n - 1] == ' ')) s[--n] = '\0';
}

/** Reads UNDELETE.INI: false when there is none. */
static bool read_settings(settings *s)
{
    memset(s, 0, sizeof(*s));
    s->days    = 7;
    s->percent = 20;
    strcpy(s->files, DEFAULT_FILES);

    FILE *f = fopen(ini_path, "r");

    if(!f) return false;

    char line[512], section[32] = "";

    while(fgets(line, sizeof(line), f))
    {
        trim(line);

        char *p = line;

        while(*p == ' ' || *p == '\t') p++;

        if(!*p || *p == ';') continue;

        if(*p == '[')
        {
            snprintf(section, sizeof(section), "%.*s", (int)strcspn(p + 1, "]"), p + 1);
            continue;
        }

        char *equals = strchr(p, '=');

        if(!dos64_stricmp(section, "sentry.files"))
        {
            snprintf(s->files, sizeof(s->files), "%s", p);
            continue;
        }

        if(!equals) continue;

        *equals = '\0';

        const char *value = equals + 1;
        int         drive = isalpha((unsigned char)p[0]) && !p[1] ? toupper((unsigned char)p[0]) - 'A' : -1;

        if(!dos64_stricmp(section, "configuration") && !dos64_stricmp(p, "days"))
            s->days = (uint32_t)strtoul(value, NULL, 10);
        else if(!dos64_stricmp(section, "configuration") && !dos64_stricmp(p, "percentage"))
            s->percent = (uint32_t)strtoul(value, NULL, 10);
        else if(!dos64_stricmp(section, "sentry.drives") && drive >= 0)
            s->mode[drive] = DOS64_PROTECT_SENTRY;
        else if(!dos64_stricmp(section, "mirror.drives") && drive >= 0)
        {
            s->mode[drive]    = DOS64_PROTECT_TRACKER;
            s->entries[drive] = (uint32_t)strtoul(value, NULL, 10);
        }
    }

    fclose(f);

    if(!s->percent || s->percent > 100) s->percent = 20;

    return true;
}

static bool write_settings(const settings *s)
{
    FILE *f = fopen(ini_path, "w");

    if(!f) return false;

    fprintf(f, "[configuration]\ndays=%u\npercentage=%u\n\n[sentry.drives]\n", s->days, s->percent);

    for(int d = 0; d < DRIVES; d++)
        if(s->mode[d] == DOS64_PROTECT_SENTRY) fprintf(f, "%c=\n", 'A' + d);

    fprintf(f, "\n[mirror.drives]\n");

    for(int d = 0; d < DRIVES; d++)
        if(s->mode[d] == DOS64_PROTECT_TRACKER)
        {
            if(s->entries[d])
                fprintf(f, "%c=%u\n", 'A' + d, s->entries[d]);
            else
                fprintf(f, "%c=\n", 'A' + d);
        }

    fprintf(f, "\n[sentry.files]\n%s\n", s->files);
    return fclose(f) == 0;
}

/** Gives the kernel the settings of every drive. */
static void apply(const settings *s)
{
    for(int d = 0; d < DRIVES; d++)
    {
        dos64_delete_protection p = {0};

        p.mode    = s->mode[d];
        p.days    = s->days;
        p.percent = s->percent;
        p.entries = s->entries[d];
        snprintf(p.patterns, sizeof(p.patterns), "%s", s->files);
        dos64_set_protection(d + 1, &p);
    }
}

static int status(void)
{
    bool any = false;

    for(int d = 0; d < DRIVES; d++)
    {
        dos64_delete_protection p;

        if(dos64_get_protection(d + 1, &p) < 0 || p.mode == DOS64_PROTECT_NONE) continue;

        any = true;

        if(p.mode == DOS64_PROTECT_SENTRY)
            printf("Drive %c: Delete Sentry, files kept %u days and in %u percent of the drive at most.\n", 'A' + d,
                   p.days, p.percent);
        else if(p.entries)
            printf("Drive %c: Delete Tracker, %u files remembered.\n", 'A' + d, p.entries);
        else
            printf("Drive %c: Delete Tracker, as many files remembered as the drive's size gives.\n", 'A' + d);
    }

    if(!any) printf("Delete protection is off on every drive.\n");

    return 0;
}

/** /S and /T: the drive's protection, saved and given to the kernel. */
static int protect(int drive, uint8_t mode, uint32_t entries)
{
    settings s;

    read_settings(&s);
    s.mode[drive]    = mode;
    s.entries[drive] = entries;

    if(!write_settings(&s))
    {
        printf("%s cannot be written.\n", ini_path);
        return 1;
    }

    apply(&s);
    printf("Drive %c: is protected by the %s.\n", 'A' + drive,
           mode == DOS64_PROTECT_SENTRY ? "Delete Sentry" : "Delete Tracker");
    return 0;
}

static int load(void)
{
    settings s;

    // Without settings, the Sentry protects the current drive, as MS-DOS's did.
    if(!read_settings(&s))
    {
        s.mode[dos64_get_drive()] = DOS64_PROTECT_SENTRY;
        write_settings(&s);
    }

    apply(&s);
    return status();
}

static int unload(void)
{
    for(int d = 0; d < DRIVES; d++)
    {
        dos64_delete_protection p = {0};

        dos64_set_protection(d + 1, &p);
    }

    printf("Delete protection is off on every drive.\n");
    return 0;
}

static int purge(int drive)
{
    int64_t n = dos64_purge_sentry(drive + 1);

    if(n < 0)
    {
        printf("Drive %c: cannot be purged.\n", 'A' + drive);
        return 1;
    }

    printf("%lld files purged from %c:\\SENTRY.\n", (long long)n, 'A' + drive);
    return 0;
}

// ----- What was deleted

/** A deleted file found, by one method. */
typedef struct
{
    method          from;
    char            name[DISK_NAME];  ///< In its directory.
    bool            known;
    uint64_t        size;
    uint8_t         attributes;
    fs_time         deleted, modified;  ///< Deleted: the Sentry's and the Tracker's; modified: the directory's.
    uint32_t        record;             ///< Its record in CONTROL.FIL or PCTRACKR.DEL.
    undelete_record tracked;            ///< The Sentry's or the Tracker's record.
    uint32_t        first;              ///< From the directory entry.
    disk_condition  condition;
    bool            chosen;
    uint8_t        *data;  ///< Read before any file is written.
} found;

static found    *files;
static size_t    file_count;
static disk      volume;
static bool      have_volume;
static fs_device device;
static int       drive_number;  ///< 1 for A:.

static bool drive_read(void *context, uint64_t sector, uint32_t count, void *buffer)
{
    uint8_t *p   = buffer;
    uint32_t per = PIECE_BYTES / device.sector_size;

    (void)context;

    while(count)
    {
        uint32_t             n       = count < per ? count : per;
        dos64_sector_request request = {.sector = sector, .count = n, .buffer = p};

        if(dos64_ioctl(drive_number, DOS64_IOCTL_READ_SECTORS, (uint64_t)&request) < 0) return false;

        sector += n;
        count -= n;
        p += (size_t)n * device.sector_size;
    }

    return true;
}

static found *add(method from, const char *name)
{
    if(file_count == FOUND_MAX) return NULL;

    found *f = &files[file_count++];

    memset(f, 0, sizeof(*f));
    f->from = from;
    snprintf(f->name, sizeof(f->name), "%s", name);
    f->known = true;
    return f;
}

/** Whether the first @p length bytes of a record's path are @p directory, as "\\DIR", "" for the root. */
static bool same_directory(const char *path, size_t length, const char *directory)
{
    if(length != strlen(directory)) return false;

    for(size_t i = 0; i < length; i++)
        if(toupper((unsigned char)path[i]) != toupper((unsigned char)directory[i])) return false;

    return true;
}

/** The records of PCTRACKR.DEL or CONTROL.FIL in @p directory that match @p pattern. */
static size_t read_records(const char *file, uint32_t kind, method from, const char *directory, const char *pattern)
{
    FILE *f = fopen(file, "rb");

    if(!f) return 0;

    uint8_t         head[UNDELETE_HEADER], bytes[UNDELETE_RECORD];
    undelete_header header;
    size_t          count = 0;

    if(fread(head, 1, sizeof(head), f) == sizeof(head) && undelete_header_read(head, kind, &header))
        for(uint32_t i = 0; i < header.capacity; i++)
        {
            undelete_record r;

            if(fseek(f, (long)undelete_record_offset(i), SEEK_SET) ||
               fread(bytes, 1, sizeof(bytes), f) != sizeof(bytes))
                break;

            if(!undelete_record_read(bytes, &r)) continue;

            const char *slash = strrchr(r.path, '\\');

            if(!slash || !same_directory(r.path, (size_t)(slash - r.path), directory)) continue;

            if(dos64_match_name(pattern, slash + 1) <= 0) continue;

            found *e = add(from, slash + 1);

            if(!e) break;

            e->size       = r.size;
            e->attributes = r.attributes;
            e->deleted    = r.deleted;
            e->record     = i;
            e->tracked    = r;
            count++;
        }

    fclose(f);
    return count;
}

/** The files deleted in the directory, from its entries: false when the drive cannot be read so. */
static size_t read_directory(const char *directory, const char *pattern)
{
    static disk_deleted deleted[FOUND_MAX];
    uint8_t            *data;
    size_t              bytes, count = 0;

    if(!have_volume || !disk_directory(&volume, *directory ? directory : "\\", &data, &bytes)) return 0;

    size_t n = disk_deleted_files(&volume, data, bytes, deleted, FOUND_MAX);

    free(data);

    for(size_t i = 0; i < n; i++)
    {
        // An 8.3 name that lost its first character matches when any character would do.
        char test[DISK_NAME];

        snprintf(test, sizeof(test), "%s", deleted[i].name);

        if(!deleted[i].known) test[0] = 'A';

        if(dos64_match_name(pattern, test) <= 0 &&
           (deleted[i].known || dos64_match_name(pattern, deleted[i].name) <= 0))
            continue;

        found *f = add(FROM_DOS, deleted[i].name);

        if(!f) break;

        f->known      = deleted[i].known;
        f->size       = deleted[i].size;
        f->attributes = deleted[i].attributes;
        f->modified   = deleted[i].modified;
        f->first      = deleted[i].first;
        f->condition  = disk_check(&volume, deleted[i].first, deleted[i].size);
        count++;
    }

    return count;
}

// ----- Putting back

static const char *condition_name(disk_condition c)
{ return c == DISK_INTACT ? "can be put back" : c == DISK_PARTIAL ? "is partly overwritten" : "is overwritten"; }

/**
 * The name shown of a file found in @p directory: one the code page does not spell by its alias, which a file not put
 * back yet has not, so by the one it will get when it is put back.
 */
static const char *listed(const char *directory, const found *f, char *out, size_t size)
{
    char path[1024], shown[1024];

    snprintf(path, sizeof(path), "%s\\%s", directory, f->name);
    shell_list_made_path(path, shown, sizeof(shown));

    const char *slash = strrchr(shown, '\\');

    snprintf(out, size, "%s", slash ? slash + 1 : shown);
    return out;
}

static void show(const found *f, const char *directory)
{
    char name[DISK_NAME];

    printf("\n%-24s %12llu  ", listed(directory, f, name, sizeof(name)), (unsigned long long)f->size);

    const fs_time *t = f->from == FROM_DOS ? &f->modified : &f->deleted;

    printf("%02u-%02u-%04u %2u:%02u  %c%c%c%c", t->month, t->day, t->year, t->hour, t->minute,
           f->attributes & 0x20 ? 'A' : '.', f->attributes & 0x04 ? 'S' : '.', f->attributes & 0x02 ? 'H' : '.',
           f->attributes & 0x01 ? 'R' : '.');

    if(f->from == FROM_SENTRY)
        printf("  deleted\n");
    else
        printf("\n    Its data %s%s.\n", condition_name(f->condition),
               f->from == FROM_TRACKER && f->tracked.more ? ", but only the start of where it was is known" : "");
}

static int read_key(void)
{
    int key = (int)(dos64_console_read(0) & 0xFF);

    if(!key) dos64_console_read(0);

    return toupper(key);
}

static bool ask_yes(const char *question)
{
    printf("%s", question);
    fflush(stdout);

    for(;;)
    {
        int key = read_key();

        if(key == 'Y' || key == 'N' || key == 27)
        {
            printf("%c\n", key == 27 ? 'N' : key);
            return key == 'Y';
        }
    }
}

/** The character a file whose 8.3 name lost its first one gets: asked, or with /ALL the first free of a list. */
static bool first_character(found *f, const char *directory_path, bool all)
{
    static const char tries[] = "#%&-0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZ";

    if(all)
    {
        for(const char *c = tries; *c; c++)
        {
            char path[1024];

            f->name[0] = *c;
            snprintf(path, sizeof(path), "%s\\%s", directory_path, f->name);

            if(dos64_get_attributes(path) < 0) return true;
        }

        return false;
    }

    printf("    Type the first character for %s: ", f->name);
    fflush(stdout);

    for(;;)
    {
        int key = read_key();

        if(key == 27)
        {
            printf("\n");
            return false;
        }

        if(key > ' ' && !strchr("\"*+,./:;<=>?[\\]|", key))
        {
            printf("%c\n", key);
            f->name[0] = (char)key;
            return true;
        }
    }
}

/** Reads a chosen file's data, before any is written. */
static bool read_data(found *f)
{
    if(f->from == FROM_SENTRY || !f->size) return true;

    f->data = malloc((size_t)f->size);

    if(!f->data) return false;

    bool ok = f->from == FROM_TRACKER
                  ? disk_read_runs(&volume, f->tracked.extents, f->tracked.extent_count, f->size, f->data)
                  : disk_read_file(&volume, f->first, f->size, f->data);

    if(!ok)
    {
        free(f->data);
        f->data = NULL;
    }

    return ok;
}

/** Clears a file's record in PCTRACKR.DEL or CONTROL.FIL once it is put back. */
static void clear_record(const char *file, uint32_t index)
{
    uint8_t bytes[UNDELETE_RECORD];
    FILE   *f = fopen(file, "r+b");

    if(!f) return;

    undelete_record_clear(bytes);

    if(!fseek(f, (long)undelete_record_offset(index), SEEK_SET)) fwrite(bytes, 1, sizeof(bytes), f);

    fclose(f);
}

static bool put_back(found *f, const char *directory_path, char letter)
{
    char path[1024], from[1024];

    snprintf(path, sizeof(path), "%s\\%s", directory_path, f->name);

    if(dos64_get_attributes(path) >= 0)
    {
        char shown[1024];

        printf("%s exists: it is left as it is.\n", shell_list_path(path, shown, sizeof(shown)));
        return false;
    }

    if(f->from == FROM_SENTRY)
    {
        snprintf(from, sizeof(from), "%c:\\SENTRY\\%s", letter, f->tracked.kept);

        if(dos64_rename(from, path) < 0) return false;

        snprintf(from, sizeof(from), "%c:\\SENTRY\\CONTROL.FIL", letter);
        clear_record(from, f->record);
        return true;
    }

    int64_t handle = dos64_open(path, DOS64_OPEN_WRITE | DOS64_OPEN_CREATE | DOS64_OPEN_EXCLUSIVE, 0);
    bool    ok     = handle >= 0 && (!f->size || dos64_write(handle, f->data, (size_t)f->size) == (int64_t)f->size);

    if(handle >= 0) ok = dos64_close(handle) >= 0 && ok;

    if(!ok) return false;

    dos64_set_attributes(path, f->attributes & 0x27);

    if(f->from == FROM_DOS)
    {
        dos64_time modified = {f->modified.year,
                               f->modified.month,
                               f->modified.day,
                               f->modified.hour,
                               f->modified.minute,
                               f->modified.second,
                               0};

        dos64_set_times(path, NULL, &modified, NULL);
    }
    else
    {
        snprintf(from, sizeof(from), "%c:\\PCTRACKR.DEL", letter);
        clear_record(from, f->record);
    }

    return true;
}

static int recover(const char *spec, int only, bool list, bool all)
{
    char full[1024];

    if(dos64_truename(spec && *spec ? spec : "*.*", full, sizeof(full)) < 0)
    {
        printf("Invalid path or file name - %s\n", spec ? spec : "");
        return 1;
    }

    // A directory given alone means all its files.
    int64_t attributes = dos64_get_attributes(full);

    if(spec && attributes >= 0 && (attributes & 0x10)) strncat(full, "\\*.*", sizeof(full) - strlen(full) - 1);

    char  letter = full[0], directory_path[1024], pattern[DISK_NAME];
    char *slash  = strrchr(full, '\\');

    snprintf(pattern, sizeof(pattern), "%s", slash + 1);
    *slash = '\0';
    snprintf(directory_path, sizeof(directory_path), "%s", full);

    const char *directory = directory_path + 2;  // Without the drive, "" for the root.

    drive_number = toupper((unsigned char)letter) - 'A' + 1;
    files        = calloc(FOUND_MAX, sizeof(found));

    if(!files) return 1;

    dos64_disk_info info;

    dos64_commit_buffers(0);

    if(dos64_ioctl(drive_number, DOS64_IOCTL_DISK_INFO, (uint64_t)&info) >= 0 && info.sector_size)
    {
        device      = (fs_device){.sector_size = info.sector_size, .sectors = info.sectors, .read = drive_read};
        have_volume = disk_open(&device, &volume);
    }

    char   path[64], shown[1024];
    size_t counts[3];

    printf("Directory: %s\\\nFile specifications: %s\n\n", shell_list_path(directory_path, shown, sizeof(shown)),
           pattern);

    snprintf(path, sizeof(path), "%c:\\SENTRY\\CONTROL.FIL", letter);
    counts[FROM_SENTRY] =
        only < 0 || only == FROM_SENTRY ? read_records(path, UNDELETE_SENTRY, FROM_SENTRY, directory, pattern) : 0;
    snprintf(path, sizeof(path), "%c:\\PCTRACKR.DEL", letter);

    size_t before = file_count;
    counts[FROM_TRACKER] =
        only < 0 || only == FROM_TRACKER ? read_records(path, UNDELETE_TRACKER, FROM_TRACKER, directory, pattern) : 0;

    for(size_t i = before; i < file_count; i++)
        files[i].condition =
            have_volume ? disk_check_runs(&volume, files[i].tracked.extents, files[i].tracked.extent_count) : DISK_LOST;

    counts[FROM_DOS] = only < 0 || only == FROM_DOS ? read_directory(directory, pattern) : 0;

    for(int m = 0; m < 3; m++)
        if(only < 0 || only == m)
            printf("    %s: %zu deleted file%s.\n", method_capitals[m], counts[m], counts[m] == 1 ? "" : "s");

    // The first method that has some, unless one was asked for.
    int use = only;

    for(int m = 0; use < 0 && m < 3; m++)
        if(counts[m]) use = m;

    if(use < 0 || !counts[use])
    {
        printf("\nNo deleted files were found.\n");
        return 0;
    }

    printf("\nUsing the %s.\n", method_names[use]);

    size_t chosen = 0;

    for(size_t i = 0; i < file_count; i++)
    {
        found *f = &files[i];

        if(f->from != (method)use) continue;

        show(f, directory_path);

        if(list) continue;

        if(f->from != FROM_SENTRY && f->condition == DISK_LOST)
        {
            printf("    It cannot be put back.\n");
            continue;
        }

        if(all ? f->from != FROM_SENTRY && f->condition != DISK_INTACT : !ask_yes("    Put it back (Y/N)? ")) continue;

        if(!f->known && !first_character(f, directory_path, all)) continue;

        f->chosen = true;
        chosen++;
    }

    if(list || !chosen) return 0;

    // Every file's data first, then the files.
    size_t put = 0;
    char   name[DISK_NAME];

    for(size_t i = 0; i < file_count; i++)
        if(files[i].chosen && !read_data(&files[i]))
        {
            printf("%s cannot be read.\n", listed(directory_path, &files[i], name, sizeof(name)));
            files[i].chosen = false;
        }

    for(size_t i = 0; i < file_count; i++)
    {
        if(!files[i].chosen) continue;

        if(put_back(&files[i], directory_path, letter))
        {
            printf("%s is put back.\n", listed(directory_path, &files[i], name, sizeof(name)));
            put++;
        }
        else
            printf("%s could not be put back.\n", listed(directory_path, &files[i], name, sizeof(name)));

        free(files[i].data);
    }

    printf("\n%zu file%s put back.\n", put, put == 1 ? "" : "s");

    if(have_volume) disk_close(&volume);

    return put == chosen ? 0 : 1;
}

static void usage(void)
{
    printf("Puts back deleted files, and sets each drive's delete protection.\n\n"
           "UNDELETE [[drive:][path]filename] [/DT | /DS | /DOS] [/LIST | /ALL]\n"
           "UNDELETE /LOAD | /UNLOAD | /STATUS | /S[drive] | /T[drive[-entries]]\n"
           "UNDELETE /PURGE[drive]\n\n"
           "  filename     The deleted files to put back; *.* when not given.\n"
           "  /DS          Only from the Delete Sentry, which keeps the files.\n"
           "  /DT          Only from the Delete Tracker, which recorded where they were.\n"
           "  /DOS         Only from the directory entries left.\n"
           "  /LIST        Lists the deleted files that can be found; puts none back.\n"
           "  /ALL         Puts every one back without asking.\n"
           "  /LOAD        Turns on the protection UNDELETE.INI sets.\n"
           "  /UNLOAD      Turns off delete protection on every drive.\n"
           "  /STATUS      Shows each drive's delete protection.\n"
           "  /S[drive]    Protects the drive with the Delete Sentry.\n"
           "  /T[drive[-entries]]  Protects the drive with the Delete Tracker,\n"
           "               remembering that many files.\n"
           "  /PURGE[drive]  Deletes the files the Delete Sentry keeps.\n");
}

/** The drive a switch names after its letters, as /SC or /TD-200; the current one when none. */
static int switch_drive(const char *rest)
{ return isalpha((unsigned char)rest[0]) ? toupper((unsigned char)rest[0]) - 'A' : (int)dos64_get_drive(); }

int main(int argc, char **argv)
{
    const char *spec = NULL;
    int         only = -1;
    bool        list = false, all = false;

    locate_ini();

    for(int i = 1; i < argc; i++)
    {
        const char *a = argv[i];

        if(a[0] != '/')
        {
            if(spec)
            {
                printf("Too many parameters - %s\n", a);
                return 1;
            }

            spec = a;
            continue;
        }

        if(!strcmp(a, "/?"))
        {
            usage();
            return 0;
        }
        else if(!dos64_stricmp(a, "/LIST"))
            list = true;
        else if(!dos64_stricmp(a, "/ALL"))
            all = true;
        else if(!dos64_stricmp(a, "/DS"))
            only = FROM_SENTRY;
        else if(!dos64_stricmp(a, "/DT"))
            only = FROM_TRACKER;
        else if(!dos64_stricmp(a, "/DOS"))
            only = FROM_DOS;
        else if(!dos64_stricmp(a, "/LOAD"))
            return load();
        else if(!dos64_stricmp(a, "/UNLOAD"))
            return unload();
        else if(!dos64_stricmp(a, "/STATUS"))
            return status();
        else if(!dos64_strnicmp(a, "/PURGE", 6))
            return purge(switch_drive(a + 6));
        else if(toupper((unsigned char)a[1]) == 'S' && (!a[2] || (isalpha((unsigned char)a[2]) && !a[3])))
            return protect(switch_drive(a + 2), DOS64_PROTECT_SENTRY, 0);
        else if(toupper((unsigned char)a[1]) == 'T' && (!a[2] || isalpha((unsigned char)a[2])))
        {
            const char *dash    = strchr(a, '-');
            uint32_t    entries = dash ? (uint32_t)strtoul(dash + 1, NULL, 10) : 0;

            if(dash && (entries < 1 || entries > 999))
            {
                printf("Invalid number of entries - %s\n", a);
                return 1;
            }

            return protect(switch_drive(a + 2), DOS64_PROTECT_TRACKER, entries);
        }
        else
        {
            printf("Invalid switch - %s\n", a);
            return 1;
        }
    }

    return recover(spec, only, list, all);
}