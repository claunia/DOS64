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
 * @file dirs.c
 * @brief The directory and name syscalls: searches, directories, renaming, deleting, attributes and true names.
 *
 * Searches match a pattern against the long name and the 8.3 name of each entry, as DOS with long names did, and the
 * attributes as DOS's inclusive search: normal files always, hidden, system and directory entries only when asked
 * for. Each search stays open in the kernel until FIND_CLOSE or the end of its process.
 */

#include <base/format.h>
#include <base/string.h>
#include <fs/names.h>

#include "block/block.h"
#include "core/syscall.h"
#include "dev/random.h"
#include "fs/drives.h"
#include "fs/security.h"
#include "fs/vfs.h"
#include "mm/kheap.h"
#include "proc/append.h"
#include "proc/critical.h"
#include "proc/dirs.h"
#include "proc/process.h"
#include "proc/protect.h"

#define PATH_BYTES FS_PATH_MAX
#define SEARCHES   64

#define SEARCHED_ATTRIBUTES (FS_ATTR_HIDDEN | FS_ATTR_SYSTEM | FS_ATTR_DIRECTORY)

typedef struct
{
    uint64_t   owner;  ///< 0 when free.
    fs_volume *volume;
    fs_dir    *dir;
    int        drive;
    uint8_t    attributes;
    bool       hide_passwords;  ///< The volume keeps passwords in a file of each directory, which no search shows.
    bool       device;          ///< A search for a device, which found it and has no more.
    char       pattern[FS_NAME_MAX];
} search;

static search searches[SEARCHES];

static void time_out(const fs_time *in, dos64_time *out)
{ *out = (dos64_time){in->year, in->month, in->day, in->hour, in->minute, in->second, in->hundredths}; }

static void time_in(const dos64_time *in, fs_time *out)
{ *out = (fs_time){in->year, in->month, in->day, in->hour, in->minute, in->second, in->hundredths}; }

static void info_out(const fs_entry *e, int drive, dos64_file_info *info)
{
    base_memset(info, 0, sizeof(*info));
    info->size       = e->attributes & FS_ATTR_DIRECTORY ? 0 : e->size;
    info->attributes = e->attributes;
    info->drive      = (uint8_t)drive;
    time_out(&e->created, &info->created);
    time_out(&e->modified, &info->modified);
    time_out(&e->accessed, &info->accessed);
}

static bool matches(const search *s, const fs_entry *e)
{
    if((e->attributes & SEARCHED_ATTRIBUTES) & ~s->attributes) return false;

    if(s->hide_passwords && fs_password_is_file(e->name)) return false;

    return fs_wildcard_match(s->pattern, e->name) || (e->short_name[0] && fs_wildcard_match(s->pattern, e->short_name));
}

/** The next matching entry of a search, copied to the program. */
static int64_t search_next(search *s, dos64_find_data *out)
{
    fs_entry  e;
    fs_status status;

    if(s->device || !vfs_valid(s->volume)) return SYSCALL_ERROR(DOS64_E_NO_MORE_FILES);

    while((status = s->volume->driver->dir_read(s->dir, &e)) == FS_OK)
        if(matches(s, &e))
        {
            dos64_find_data data;

            info_out(&e, s->drive, &data.info);
            base_strlcpy(data.short_name, e.short_name, sizeof(data.short_name));
            base_strlcpy(data.name, e.name, sizeof(data.name));

            return user_write(out, &data, sizeof(data));
        }

    // A disk that fails while its directory is read asks the user, as DOS did: "Not ready reading drive A".
    if(status == FS_IO_ERROR) critical_note(s->drive, NULL, false, 0);

    return status == FS_END ? SYSCALL_ERROR(DOS64_E_NO_MORE_FILES) : syscall_fs_error(status);
}

static void search_close(search *s)
{
    if(!s->owner) return;

    if(!s->device)
    {
        s->volume->driver->dir_close(s->dir);
        vfs_release(s->volume);
    }

    s->owner = 0;
}

void dirs_process_ended(uint64_t process_id)
{
    for(int i = 0; i < SEARCHES; i++)
        if(searches[i].owner == process_id) search_close(&searches[i]);
}

/**
 * Opens a search on the directory of a pattern path, such as "C:\\DOS\\*.EXE", whose passwords were taken out into
 * @p given: its directory needs its password, to be read (D239).
 */
static int64_t search_open(const char *path, uint8_t attributes, const passwords_given *given, search **out)
{
    process *p = process_current();
    search  *s = NULL;

    for(int i = 0; i < SEARCHES && !s; i++)
        if(!searches[i].owner) s = &searches[i];

    if(!s || !p) return SYSCALL_ERROR(DOS64_E_TOO_MANY_OPEN);

    fs_entry  directory;
    fs_status status = vfs_check_passwords(path, 0, given, false, true);

    if(status == FS_OK) status = vfs_parent(path, &s->drive, &s->volume, &directory, s->pattern, sizeof(s->pattern));

    if(status == FS_OK) status = s->volume->driver->dir_open(s->volume, &directory, &s->dir);

    if(status != FS_OK)
        return status == FS_NOT_DIRECTORY ? SYSCALL_ERROR(DOS64_E_PATH_NOT_FOUND) : syscall_fs_error(status);

    s->owner          = p->id;
    s->device         = false;
    s->attributes     = attributes;
    s->hide_passwords = !fs_password_drdos_volume(s->volume);
    vfs_hold(s->volume);
    *out = s;

    return 0;
}

/** Copies a path from the program, taking the passwords given after its names out of it. */
static int64_t user_path(char *path, const char *from, passwords_given *given)
{
    int64_t status = user_string(path, from, PATH_BYTES);

    if(status >= 0 && !vfs_take_passwords(path, PATH_BYTES, given)) status = SYSCALL_ERROR(DOS64_E_PATH_NOT_FOUND);

    return status;
}

/**
 * Finds a device, as DOS did: in any directory that exists, whatever the attributes asked for, with its name and no
 * size or dates. "IF EXIST C:\TEMP\NUL" finds NUL while C:\TEMP is a directory.
 */
static int64_t find_device(const char *path, const char *device, dos64_find_data *out)
{
    process *p = process_current();
    search  *s = NULL;

    for(int i = 0; i < SEARCHES && !s; i++)
        if(!searches[i].owner) s = &searches[i];

    if(!s || !p) return SYSCALL_ERROR(DOS64_E_TOO_MANY_OPEN);

    dos64_find_data data;

    base_memset(&data, 0, sizeof(data));
    data.info.drive = (uint8_t)(path[0] && path[1] == ':' ? (path[0] | 0x20) - 'a' : vfs_current_drive());
    base_strlcpy(data.short_name, device, sizeof(data.short_name));
    base_strlcpy(data.name, device, sizeof(data.name));

    int64_t status = user_write(out, &data, sizeof(data));

    if(status < 0) return status;

    *s = (search){.owner = p->id, .device = true};

    return (int64_t)(s - searches) + 1;
}

static int64_t sys_find_first(syscall_frame *frame)
{
    char            path[PATH_BYTES], device[9];
    search         *s;
    passwords_given given;
    int64_t         status = user_path(path, (const char *)SYSCALL_ARG0(frame), &given);

    if(status >= 0)
    {
        fs_status named = vfs_device(path, device);

        if(named == FS_OK) return find_device(path, device, (dos64_find_data *)SYSCALL_ARG2(frame));

        if(named == FS_NOT_DIRECTORY) return SYSCALL_ERROR(DOS64_E_PATH_NOT_FOUND);

        status = search_open(path, (uint8_t)SYSCALL_ARG1(frame), &given, &s);
    }

    if(status < 0) return status;

    // Nothing found is "file not found" for the first match, as on DOS.
    status = search_next(s, (dos64_find_data *)SYSCALL_ARG2(frame));

    // With APPEND /X, what is not found is looked for in its directories too (D179).
    char appended[PATH_BYTES];

    if(status == SYSCALL_ERROR(DOS64_E_NO_MORE_FILES) && append_find(path, true, appended, sizeof(appended)))
    {
        search_close(s);

        if((status = search_open(appended, (uint8_t)SYSCALL_ARG1(frame), &given, &s)) < 0) return status;

        status = search_next(s, (dos64_find_data *)SYSCALL_ARG2(frame));
    }

    if(status < 0)
    {
        search_close(s);
        return status == SYSCALL_ERROR(DOS64_E_NO_MORE_FILES) ? SYSCALL_ERROR(DOS64_E_FILE_NOT_FOUND) : status;
    }

    return (int64_t)(s - searches) + 1;
}

static search *search_of(uint64_t handle)
{
    process *p = process_current();

    if(!handle || handle > SEARCHES || !p || searches[handle - 1].owner != p->id) return NULL;

    return &searches[handle - 1];
}

static int64_t sys_find_next(syscall_frame *frame)
{
    search *s = search_of(SYSCALL_ARG0(frame));

    return s ? search_next(s, (dos64_find_data *)SYSCALL_ARG1(frame)) : SYSCALL_ERROR(DOS64_E_INVALID_HANDLE);
}

static int64_t sys_find_close(syscall_frame *frame)
{
    search *s = search_of(SYSCALL_ARG0(frame));

    if(!s) return SYSCALL_ERROR(DOS64_E_INVALID_HANDLE);

    search_close(s);

    return 0;
}

/**
 * Copies a path from the program and finds what it names, which its passwords must let it use for @p needs
 * (FS_DRDOS_NEEDS_*; D239). @p given gets the passwords, when not NULL.
 */
static int64_t lookup(const char *from, char *path, uint16_t needs, passwords_given *given, fs_volume **volume,
                      fs_entry *entry)
{
    passwords_given taken;

    if(!given) given = &taken;

    int64_t status = user_path(path, from, given);

    if(status < 0) return status;

    fs_status found = vfs_check_passwords(path, needs, given, true, false);

    if(found == FS_OK) found = vfs_lookup(path, volume, entry);

    return found == FS_NOT_DIRECTORY ? SYSCALL_ERROR(DOS64_E_PATH_NOT_FOUND) : syscall_fs_error(found);
}

static int64_t sys_mkdir(syscall_frame *frame)
{
    char            path[PATH_BYTES], name[FS_NAME_MAX];
    int             drive;
    fs_volume      *volume;
    fs_entry        directory, made;
    passwords_given given;
    int64_t         status = user_path(path, (const char *)SYSCALL_ARG0(frame), &given);

    if(status < 0) return status;

    fs_status result = vfs_check_passwords(path, 0, &given, true, false);

    // No directory takes the name of the file passwords are kept in.
    if(result == FS_NOT_FOUND) return SYSCALL_ERROR(DOS64_E_ACCESS_DENIED);

    if(result == FS_OK) result = vfs_parent(path, &drive, &volume, &directory, name, sizeof(name));

    if(result == FS_OK && !volume->driver->create) result = FS_READ_ONLY;

    if(result == FS_OK) result = volume->driver->create(volume, &directory, name, FS_ATTR_DIRECTORY, &made);

    // DOS answers "access denied" when the name is taken.
    if(result == FS_EXISTS) return SYSCALL_ERROR(DOS64_E_ACCESS_DENIED);

    return result == FS_NOT_DIRECTORY ? SYSCALL_ERROR(DOS64_E_PATH_NOT_FOUND) : syscall_fs_error(result);
}

/** True when @p canonical is the current directory of its drive. */
static bool is_current_directory(const char *canonical)
{
    int drive = canonical[0] - 'A';

    // A SUBST drive's directory, or its current one, is in use as well.
    return drive >= 0 && drive < DRIVE_COUNT &&
           (!base_strcasecmp(vfs_current_directory(drive), canonical + 2) || vfs_subst_in_use(drive, canonical + 2));
}

/** Removes a directory's password file when it is all the directory holds, so that the directory can go (D239). */
static bool remove_passwords_only(fs_volume *volume, const fs_entry *directory)
{
    fs_dir   *dir;
    fs_entry  e, passwords;
    bool      found = false, other = false;
    fs_status status;

    if(volume->driver->dir_open(volume, directory, &dir) != FS_OK) return false;

    while(!other && (status = volume->driver->dir_read(dir, &e)) == FS_OK)
    {
        if(!base_strcmp(e.name, ".") || !base_strcmp(e.name, "..")) continue;

        if(fs_password_is_file(e.name))
        {
            passwords = e;
            found     = true;
        }
        else
            other = true;
    }

    volume->driver->dir_close(dir);

    return found && !other && volume->driver->remove(volume, &passwords) == FS_OK;
}

static int64_t sys_rmdir(syscall_frame *frame)
{
    char       path[PATH_BYTES], canonical[PATH_BYTES];
    int        drive;
    fs_volume *volume;
    fs_entry   entry;
    int64_t    status = lookup((const char *)SYSCALL_ARG0(frame), path, FS_DRDOS_NEEDS_DELETE, NULL, &volume, &entry);

    if(status < 0)
        return status == SYSCALL_ERROR(DOS64_E_FILE_NOT_FOUND) ? SYSCALL_ERROR(DOS64_E_PATH_NOT_FOUND) : status;

    if(!(entry.attributes & FS_ATTR_DIRECTORY)) return SYSCALL_ERROR(DOS64_E_PATH_NOT_FOUND);

    if(vfs_resolve(path, &drive, canonical, sizeof(canonical)) == FS_OK && is_current_directory(canonical))
        return SYSCALL_ERROR(DOS64_E_CURRENT_DIRECTORY);

    if(!volume->driver->remove) return SYSCALL_ERROR(DOS64_E_WRITE_PROTECT);

    fs_status result = volume->driver->remove(volume, &entry);

    if(result == FS_NOT_EMPTY && !fs_password_drdos_volume(volume) && remove_passwords_only(volume, &entry))
        result = volume->driver->remove(volume, &entry);

    // Its own password goes with it.
    fs_entry directory;
    char     name[FS_NAME_MAX];

    if(result == FS_OK && vfs_parent(path, &drive, &volume, &directory, name, sizeof(name)) == FS_OK)
        fs_password_forget(volume, &directory, entry.name);

    return syscall_fs_error(result);
}

static int64_t sys_chdir(syscall_frame *frame)
{
    char            path[PATH_BYTES];
    passwords_given given;
    int64_t         status = user_path(path, (const char *)SYSCALL_ARG0(frame), &given);

    if(status < 0) return status;

    // Going into a directory needs its password, and those of the directories on the way (D239).
    fs_status result = vfs_check_passwords(path, FS_DRDOS_NEEDS_READ, &given, true, false);

    if(result == FS_OK) result = vfs_change_directory(path);

    return result == FS_OK             ? 0
           : result == FS_BAD_PASSWORD ? SYSCALL_ERROR(DOS64_E_INVALID_PASSWORD)
                                       : SYSCALL_ERROR(DOS64_E_PATH_NOT_FOUND);
}

static int64_t sys_getcwd(syscall_frame *frame)
{
    int  drive = (int)SYSCALL_ARG0(frame) ? (int)SYSCALL_ARG0(frame) - 1 : vfs_current_drive();
    char path[PATH_BYTES + 2];

    // An assigned drive's directory is the current one of the drive it is assigned to, under its own letter (D177).
    int real = vfs_assigned(drive);

    if(drive < 0 || drive >= DRIVE_COUNT || !drives_get(real) || vfs_joined(real))
        return SYSCALL_ERROR(DOS64_E_INVALID_DRIVE);

    path[0] = (char)('A' + drive);
    path[1] = ':';
    base_strlcpy(path + 2, vfs_current_directory(real), sizeof(path) - 2);

    return user_put_string((char *)SYSCALL_ARG1(frame), SYSCALL_ARG2(frame), path);
}

static int64_t sys_rename(syscall_frame *frame)
{
    char            from[PATH_BYTES], to[PATH_BYTES], name[FS_NAME_MAX];
    int             drive, to_drive;
    char            canonical[PATH_BYTES];
    fs_volume      *volume, *to_volume;
    fs_entry        entry, directory, renamed;
    passwords_given given;

    // Renaming or moving needs the password that deleting needs, and making the new name those of its directories.
    int64_t status = lookup((const char *)SYSCALL_ARG0(frame), from, FS_DRDOS_NEEDS_DELETE, NULL, &volume, &entry);

    if(status < 0) return status;

    // An open file's handle writes its entry where it was when it closes (D261).
    if(sft_entry_open(volume, &entry)) return SYSCALL_ERROR(DOS64_E_SHARING_VIOLATION);

    if((status = user_path(to, (const char *)SYSCALL_ARG1(frame), &given)) < 0) return status;

    if(vfs_resolve(from, &drive, canonical, sizeof(canonical)) != FS_OK) return SYSCALL_ERROR(DOS64_E_PATH_NOT_FOUND);

    fs_status result = vfs_check_passwords(to, 0, &given, false, false);

    if(result == FS_NOT_FOUND) return SYSCALL_ERROR(DOS64_E_ACCESS_DENIED);

    if(result == FS_OK) result = vfs_parent(to, &to_drive, &to_volume, &directory, name, sizeof(name));

    if(result == FS_NOT_DIRECTORY) return SYSCALL_ERROR(DOS64_E_PATH_NOT_FOUND);

    if(result != FS_OK) return syscall_fs_error(result);

    if(to_drive != drive) return SYSCALL_ERROR(DOS64_E_NOT_SAME_DEVICE);

    if(!volume->driver->rename) return SYSCALL_ERROR(DOS64_E_WRITE_PROTECT);

    // The directory it was in, whose passwords may hold its own.
    fs_entry from_directory;
    char     from_name[FS_NAME_MAX];
    int      from_drive;
    bool     moved = vfs_parent(from, &from_drive, &volume, &from_directory, from_name, sizeof(from_name)) == FS_OK;

    // DOS answers "access denied" when the new name is taken.
    result = volume->driver->rename(volume, &entry, &directory, name, &renamed);

    if(result == FS_OK && moved) fs_password_move(volume, &from_directory, entry.name, &directory, renamed.name);

    return result == FS_EXISTS ? SYSCALL_ERROR(DOS64_E_ACCESS_DENIED) : syscall_fs_error(result);
}

/** The names of the files a delete pattern matches, gathered before any is deleted. */
typedef struct
{
    search *s;
    char   *names;  ///< FS_NAME_MAX bytes each.
    size_t  count, capacity;
} matches_list;

static int64_t sys_delete(syscall_frame *frame)
{
    char            path[PATH_BYTES];
    search         *s;
    passwords_given given;
    int64_t         status = user_path(path, (const char *)SYSCALL_ARG0(frame), &given);

    // Files only: no hidden, system or directory entries, as DEL leaves them.
    if(status >= 0) status = search_open(path, 0, &given, &s);

    if(status < 0) return status;

    if(!s->volume->driver->remove)
    {
        search_close(s);
        return SYSCALL_ERROR(DOS64_E_WRITE_PROTECT);
    }

    matches_list list = {s, NULL, 0, 0};
    fs_entry     e;
    fs_status    result;
    bool         read_only = false;

    while((result = s->volume->driver->dir_read(s->dir, &e)) == FS_OK && status >= 0)
    {
        if(!matches(s, &e)) continue;

        if(e.attributes & FS_ATTR_READ_ONLY)
        {
            read_only = true;
            continue;
        }

        if(list.count == list.capacity)
        {
            size_t capacity = list.capacity ? list.capacity * 2 : 16;
            char  *names    = kmalloc(capacity * FS_NAME_MAX);

            if(!names)
            {
                status = SYSCALL_ERROR(DOS64_E_NO_MEMORY);
                break;
            }

            if(list.names) base_memcpy(names, list.names, list.count * FS_NAME_MAX);

            kfree(list.names);
            list.names    = names;
            list.capacity = capacity;
        }

        base_strlcpy(list.names + list.count++ * FS_NAME_MAX, e.name, FS_NAME_MAX);
    }

    // The directory to delete from, found again now that the search is over.
    char       name[FS_NAME_MAX];
    int        drive;
    fs_volume *volume;
    fs_entry   directory;

    search_close(s);

    if(status >= 0 && !list.count) status = SYSCALL_ERROR(read_only ? DOS64_E_ACCESS_DENIED : DOS64_E_FILE_NOT_FOUND);

    if(status >= 0 && vfs_parent(path, &drive, &volume, &directory, name, sizeof(name)) != FS_OK)
        status = SYSCALL_ERROR(DOS64_E_PATH_NOT_FOUND);

    // The directory's canonical path, for delete protection's records.
    char canonical[PATH_BYTES], *slash = NULL;
    int  resolved_drive;

    if(status >= 0 && vfs_resolve(path, &resolved_drive, canonical, sizeof(canonical)) == FS_OK)
        slash = base_strrchr(canonical, '\\');

    if(slash) *slash = '\0';

    // Files whose password was not given stay, as read-only files do (D239), and so do open files (D261).
    size_t deleted = 0;
    bool   refused = false, open = false;

    for(size_t i = 0; i < list.count && status >= 0; i++)
    {
        fs_entry    victim;
        char        full[PATH_BYTES + FS_NAME_MAX];
        const char *name = list.names + i * FS_NAME_MAX;

        base_snprintf(full, sizeof(full), "%s\\%s", slash ? canonical : "?:", name);

        if(slash && vfs_check_passwords(full, FS_DRDOS_NEEDS_DELETE, &given, true, false) == FS_BAD_PASSWORD)
        {
            refused = true;
            continue;
        }

        result = fs_lookup(volume, &directory, name, &victim);

        if(result == FS_OK && sft_entry_open(volume, &victim))
        {
            open = true;
            continue;
        }

        if(result == FS_OK) result = protect_remove(drive, volume, &victim, full);
        if(result == FS_OK) fs_password_forget(volume, &directory, victim.name);

        if(result != FS_OK)
            status = syscall_fs_error(result);
        else
            deleted++;
    }

    kfree(list.names);

    if(status >= 0 && !deleted && open) status = SYSCALL_ERROR(DOS64_E_SHARING_VIOLATION);

    if(status >= 0 && !deleted && refused) status = SYSCALL_ERROR(DOS64_E_INVALID_PASSWORD);

    return status < 0 ? status : (int64_t)deleted;
}

static int64_t sys_get_attributes(syscall_frame *frame)
{
    char       path[PATH_BYTES];
    fs_volume *volume;
    fs_entry   entry;
    int64_t    status = lookup((const char *)SYSCALL_ARG0(frame), path, 0, NULL, &volume, &entry);

    return status < 0 ? status : entry.attributes;
}

static int64_t sys_set_attributes(syscall_frame *frame)
{
    char       path[PATH_BYTES];
    fs_volume *volume;
    fs_entry   entry;
    int64_t    status = lookup((const char *)SYSCALL_ARG0(frame), path, FS_DRDOS_NEEDS_DELETE, NULL, &volume, &entry);
    uint8_t    wanted = (uint8_t)SYSCALL_ARG1(frame);

    if(status < 0) return status;

    // Only the read-only, hidden, system and archive bits change; the directory bit does not.
    if(wanted & (FS_ATTR_VOLUME | FS_ATTR_DIRECTORY)) return SYSCALL_ERROR(DOS64_E_ACCESS_DENIED);

    if(!volume->driver->set_attributes) return SYSCALL_ERROR(DOS64_E_WRITE_PROTECT);

    return syscall_fs_error(volume->driver->set_attributes(volume, &entry, wanted));
}

static int64_t sys_get_info(syscall_frame *frame)
{
    char            path[PATH_BYTES], canonical[PATH_BYTES];
    fs_volume      *volume;
    fs_entry        entry;
    dos64_file_info info;
    int             drive  = 0;
    int64_t         status = lookup((const char *)SYSCALL_ARG0(frame), path, 0, NULL, &volume, &entry);

    if(status < 0) return status;

    vfs_resolve(path, &drive, canonical, sizeof(canonical));
    info_out(&entry, drive, &info);

    return user_write((void *)SYSCALL_ARG1(frame), &info, sizeof(info));
}

static int64_t sys_set_times(syscall_frame *frame)
{
    char       path[PATH_BYTES];
    fs_volume *volume;
    fs_entry   entry;
    dos64_time times[3];
    fs_time    converted[3];
    bool       given[3] = {SYSCALL_ARG1(frame) != 0, SYSCALL_ARG2(frame) != 0, SYSCALL_ARG3(frame) != 0};
    uint64_t   from[3]  = {SYSCALL_ARG1(frame), SYSCALL_ARG2(frame), SYSCALL_ARG3(frame)};
    int64_t    status   = lookup((const char *)SYSCALL_ARG0(frame), path, FS_DRDOS_NEEDS_WRITE, NULL, &volume, &entry);

    if(status < 0) return status;

    for(int i = 0; i < 3; i++)
        if(given[i])
        {
            if((status = user_read(&times[i], (const void *)from[i], sizeof(times[i]))) < 0) return status;

            time_in(&times[i], &converted[i]);
        }

    if(!volume->driver->set_times) return SYSCALL_ERROR(DOS64_E_WRITE_PROTECT);

    return syscall_fs_error(volume->driver->set_times(volume, &entry, given[0] ? &converted[0] : NULL,
                                                      given[1] ? &converted[1] : NULL,
                                                      given[2] ? &converted[2] : NULL));
}

/**
 * Writes "X:" and @p canonical, a path from the root of @p volume, to @p out with each name as the volume has it,
 * long or short. A last name that does not exist yet stays as given.
 */
static int64_t named_path(fs_volume *volume, char letter, char *canonical, bool short_names, char *out, size_t size)
{
    fs_entry directory;

    volume->driver->root(volume, &directory);

    if(size < 4) return SYSCALL_ERROR(DOS64_E_BUFFER_TOO_SMALL);

    out[0] = letter;
    out[1] = ':';
    out[2] = '\\';
    out[3] = '\0';

    for(char *name = canonical + 1; *name;)
    {
        char *end = base_strchr(name, '\\');

        if(end) *end = '\0';

        fs_entry    entry;
        fs_status   status = fs_lookup(volume, &directory, name, &entry);
        const char *shown  = name;

        if(status == FS_OK)
            shown = short_names && entry.short_name[0] ? entry.short_name : entry.name;
        else if(end)
            return SYSCALL_ERROR(DOS64_E_PATH_NOT_FOUND);

        if(out[base_strlen(out) - 1] != '\\') base_strlcat(out, "\\", size);

        if(base_strlcat(out, shown, size) >= size) return SYSCALL_ERROR(DOS64_E_BUFFER_TOO_SMALL);

        directory = entry;
        name      = end ? end + 1 : name + base_strlen(name);
    }

    return (int64_t)base_strlen(out);
}

/**
 * Builds the path as the volume has it: each name of a canonical path replaced by the entry's long or short name. A
 * last name that does not exist yet stays as given. On a joined drive, whose letter is no drive, the path goes through
 * its join directory, on the drive it is joined to (D178).
 */
int64_t dirs_true_path(const char *path, bool short_names, char *out, size_t size)
{
    char       canonical[PATH_BYTES], device[9];
    int        drive;
    fs_volume *volume;

    fs_status named = vfs_device(path, device);

    if(named == FS_OK) return (int64_t)base_strlcpy(out, device, size);

    if(named == FS_NOT_DIRECTORY) return SYSCALL_ERROR(DOS64_E_PATH_NOT_FOUND);

    if(vfs_resolve(path, &drive, canonical, sizeof(canonical)) != FS_OK) return SYSCALL_ERROR(DOS64_E_PATH_NOT_FOUND);

    if(vfs_volume(drive, &volume) != FS_OK) return SYSCALL_ERROR(DOS64_E_INVALID_DRIVE);

    int64_t     length = named_path(volume, canonical[0], canonical + 2, short_names, out, size);
    int         host;
    const char *at = vfs_join_path(drive, &host);

    if(length < 0 || !at) return length;

    // The join directory on its own drive's volume, then the path below the joined drive's root.
    char joined[PATH_BYTES], below[PATH_BYTES];

    base_strlcpy(joined, at, sizeof(joined));
    base_strlcpy(below, out + 2, sizeof(below));

    if(vfs_volume(host, &volume) != FS_OK) return SYSCALL_ERROR(DOS64_E_INVALID_DRIVE);

    if((length = named_path(volume, (char)('A' + host), joined, short_names, out, size)) < 0) return length;

    if(base_strcmp(below, "\\") && base_strlcat(out, below, size) >= size)
        return SYSCALL_ERROR(DOS64_E_BUFFER_TOO_SMALL);

    return (int64_t)base_strlen(out);
}

static int64_t name_of(syscall_frame *frame, bool short_names)
{
    char    path[PATH_BYTES], result[PATH_BYTES];
    int64_t status = user_string(path, (const char *)SYSCALL_ARG0(frame), sizeof(path));

    if(status >= 0) status = dirs_true_path(path, short_names, result, sizeof(result));

    return status < 0 ? status : user_put_string((char *)SYSCALL_ARG1(frame), SYSCALL_ARG2(frame), result);
}

static int64_t sys_truename(syscall_frame *frame) { return name_of(frame, false); }

static int64_t sys_short_name(syscall_frame *frame) { return name_of(frame, true); }

static int64_t sys_match_name(syscall_frame *frame)
{
    char    pattern[FS_PATH_MAX], name[FS_PATH_MAX];
    int64_t result;

    if((result = user_string(pattern, (const char *)SYSCALL_ARG0(frame), sizeof(pattern))) < 0) return result;

    if((result = user_string(name, (const char *)SYSCALL_ARG1(frame), sizeof(name))) < 0) return result;

    return fs_wildcard_match(pattern, name) ? 1 : 0;
}

static int64_t sys_password_get(syscall_frame *frame)
{
    char       path[PATH_BYTES];
    fs_volume *volume;
    fs_entry   entry, directory;
    char       name[FS_NAME_MAX];
    int        drive;
    int64_t    status = lookup((const char *)SYSCALL_ARG0(frame), path, 0, NULL, &volume, &entry);

    if(status < 0) return status;

    fs_password kept;
    fs_status   result = vfs_parent(path, &drive, &volume, &directory, name, sizeof(name));

    // The root has none.
    if(result == FS_NAME_INVALID) return 0;

    if(result == FS_OK) result = fs_password_get(volume, &directory, &entry, &kept);

    return result == FS_OK ? kept.rights : syscall_fs_error(result);
}

static int64_t sys_password_set(syscall_frame *frame)
{
    char            path[PATH_BYTES], password[FS_DRDOS_PASSWORD_LENGTH + 1] = "";
    fs_volume      *volume;
    fs_entry        entry, directory;
    char            name[FS_NAME_MAX];
    int             drive;
    uint64_t        level = SYSCALL_ARG2(frame);
    passwords_given given;

    if(level > 0xFFFF) return SYSCALL_ERROR(DOS64_E_INVALID_PARAMETER);

    // Only the first characters count: a longer one is cut, as DR-DOS cuts it. Without a password, a level changes the
    // one the entry has.
    bool keep = level && !SYSCALL_ARG1(frame);

    if(level && !keep)
    {
        char    typed[64];
        int64_t copied = user_string(typed, (const char *)SYSCALL_ARG1(frame), sizeof(typed));

        if(copied < 0 && copied != SYSCALL_ERROR(DOS64_E_INVALID_NAME)) return copied;

        typed[sizeof(typed) - 1] = '\0';
        base_strlcpy(password, typed, sizeof(password));
    }

    // A password already there is needed to change it.
    int64_t status =
        lookup((const char *)SYSCALL_ARG0(frame), path,
               FS_DRDOS_NEEDS_READ | FS_DRDOS_NEEDS_WRITE | FS_DRDOS_NEEDS_DELETE, &given, &volume, &entry);

    if(status < 0) return status;

    fs_status result = vfs_parent(path, &drive, &volume, &directory, name, sizeof(name));

    if(result != FS_OK) return syscall_fs_error(result == FS_NOT_DIRECTORY ? FS_NAME_INVALID : result);

    uint8_t salt[FS_PASSWORD_SALT];

    random_bytes(salt, sizeof(salt));

    if(keep)
    {
        result = fs_password_set_level(volume, &directory, &entry, (uint16_t)level);

        // DOS64_E_INVALID_DATA: it has no password to change.
        return result == FS_NOT_FOUND ? SYSCALL_ERROR(DOS64_E_INVALID_DATA) : syscall_fs_error(result);
    }

    return syscall_fs_error(fs_password_set(volume, &directory, &entry, (uint16_t)level, password, salt));
}

static int64_t sys_password_global(syscall_frame *frame)
{
    char typed[64] = "";

    if(SYSCALL_ARG0(frame))
    {
        int64_t copied = user_string(typed, (const char *)SYSCALL_ARG0(frame), sizeof(typed));

        if(copied < 0 && copied != SYSCALL_ERROR(DOS64_E_INVALID_NAME)) return copied;

        typed[sizeof(typed) - 1] = '\0';
    }

    vfs_set_global_password(typed);
    return 0;
}

static int64_t sys_security_get(syscall_frame *frame)
{
    dos64_security_info info;

    base_memset(&info, 0, sizeof(info));
    info.on     = security_on();
    info.closed = (uint8_t)security_closed_count();
    base_strlcpy(info.directory, security_directory(), sizeof(info.directory));

    return user_write((void *)SYSCALL_ARG0(frame), &info, sizeof(info));
}

/** Copies a key from the program; an empty one for NULL, false when it is too long to be one. */
static int64_t user_key(char *key, size_t size, uint64_t from)
{
    key[0] = '\0';

    return from ? user_string(key, (const char *)from, size) : 0;
}

static int64_t sys_security_key(syscall_frame *frame)
{
    char    key[64];
    int64_t status = user_key(key, sizeof(key), SYSCALL_ARG0(frame));

    if(status < 0)
        return status == SYSCALL_ERROR(DOS64_E_INVALID_NAME) ? SYSCALL_ERROR(DOS64_E_INVALID_PASSWORD) : status;

    int which = security_check(key);

    return which == SECURITY_USER     ? DOS64_SECURITY_USER
           : which == SECURITY_MASTER ? DOS64_SECURITY_MASTER
                                      : SYSCALL_ERROR(DOS64_E_INVALID_PASSWORD);
}

static int64_t sys_security_directory(syscall_frame *frame)
{
    char    path[PATH_BYTES];
    int64_t status = user_string(path, (const char *)SYSCALL_ARG0(frame), sizeof(path));

    if(status < 0) return status;

    return security_set_directory(path) ? 0 : SYSCALL_ERROR(DOS64_E_PATH_NOT_FOUND);
}

/** DOS64_SYS_LOADER_VOLUME: where the loader and LOADER.INI are (D262). */
static int64_t sys_loader_volume(syscall_frame *frame)
{
    block_device            *volume = drives_loader_volume();
    dos64_loader_volume_info info   = {0};

    if(!volume) return SYSCALL_ERROR(DOS64_E_FILE_NOT_FOUND);

    const block_device *disk = volume;

    while(disk->parent) disk = disk->parent;

    // Its letter, when a drive is the volume itself, not a SUBST or a share.
    for(int d = 0; d < 26 && !info.drive; d++)
    {
        const drive *letter = drives_get(d);

        if(letter && letter->device == volume && letter->kind != DRIVE_SUBST && letter->kind != DRIVE_NETWORK)
            info.drive = (uint8_t)(d + 1);
    }

    info.disk         = block_disk_number(disk);
    info.first_sector = volume->parent ? volume->first_sector : 0;
    info.sectors      = volume->sectors;
    return user_write((void *)SYSCALL_ARG0(frame), &info, sizeof(info));
}

static int64_t sys_security_set(syscall_frame *frame)
{
    char    master[64], new_master[64], new_user[64];
    int64_t status = user_key(master, sizeof(master), SYSCALL_ARG0(frame));

    if(status >= 0) status = user_key(new_master, sizeof(new_master), SYSCALL_ARG1(frame));
    if(status >= 0) status = user_key(new_user, sizeof(new_user), SYSCALL_ARG2(frame));

    if(status < 0) return status;

    return syscall_fs_error(
        security_set(master, SYSCALL_ARG1(frame) ? new_master : NULL, SYSCALL_ARG2(frame) ? new_user : NULL));
}

void dirs_init(void)
{
    syscall_register(DOS64_SYS_FIND_FIRST, sys_find_first);
    syscall_register(DOS64_SYS_FIND_NEXT, sys_find_next);
    syscall_register(DOS64_SYS_FIND_CLOSE, sys_find_close);
    syscall_register(DOS64_SYS_MKDIR, sys_mkdir);
    syscall_register(DOS64_SYS_RMDIR, sys_rmdir);
    syscall_register(DOS64_SYS_CHDIR, sys_chdir);
    syscall_register(DOS64_SYS_GETCWD, sys_getcwd);
    syscall_register(DOS64_SYS_RENAME, sys_rename);
    syscall_register(DOS64_SYS_DELETE, sys_delete);
    syscall_register(DOS64_SYS_GET_ATTRIBUTES, sys_get_attributes);
    syscall_register(DOS64_SYS_SET_ATTRIBUTES, sys_set_attributes);
    syscall_register(DOS64_SYS_GET_INFO, sys_get_info);
    syscall_register(DOS64_SYS_SET_TIMES, sys_set_times);
    syscall_register(DOS64_SYS_TRUENAME, sys_truename);
    syscall_register(DOS64_SYS_SHORT_NAME, sys_short_name);
    syscall_register(DOS64_SYS_MATCH_NAME, sys_match_name);
    syscall_register(DOS64_SYS_PASSWORD_GET, sys_password_get);
    syscall_register(DOS64_SYS_PASSWORD_SET, sys_password_set);
    syscall_register(DOS64_SYS_PASSWORD_GLOBAL, sys_password_global);
    syscall_register(DOS64_SYS_SECURITY_GET, sys_security_get);
    syscall_register(DOS64_SYS_SECURITY_KEY, sys_security_key);
    syscall_register(DOS64_SYS_SECURITY_DIRECTORY, sys_security_directory);
    syscall_register(DOS64_SYS_SECURITY_SET, sys_security_set);
    syscall_register(DOS64_SYS_LOADER_VOLUME, sys_loader_volume);
}