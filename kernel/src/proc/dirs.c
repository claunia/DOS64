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
 * for. Each search stays open in the kernel until FIND_CLOSE or the end of its process. A process keeps at most
 * SEARCHES_OPEN of its searches open in their file system drivers, which DOS programs never close: the one it used
 * longest ago is closed there to make room, and started again where it was with FS_FINDFROMNAME when it goes on (D392).
 */

#include <base/format.h>
#include <base/string.h>
#include <fs/names.h>

#include "block/block.h"
#include "core/redirect.h"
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

#define PATH_BYTES    FS_PATH_MAX
#define SEARCHES      64
#define SEARCHES_OPEN 16  ///< Of a process's searches, those open in their FSDs at once.

#define SEARCHED_ATTRIBUTES (FS_ATTR_HIDDEN | FS_ATTR_SYSTEM | FS_ATTR_DIRECTORY)

typedef struct
{
    uint64_t   owner;  ///< 0 when free.
    ifs_search ifs;    ///< Open in its FSD while ifs.hvpb is not 0.
    int        drive;
    uint8_t    attributes;
    bool       hide_passwords;     ///< The volume keeps passwords in a file of each directory, which no search shows.
    bool       device;             ///< A search for a device, which found it and has no more.
    bool       label;              ///< A search for the volume label, attributes 08h alone, which has no more.
    bool       begun;              ///< Its FSD was asked for its first entry.
    bool       suspended;          ///< Closed in its FSD to make room: started again after its last entry.
    uint64_t   used;               ///< When it was used last, as uses are counted.
    uint64_t   position;           ///< Its last entry's position, for starting it again.
    char       last[FS_NAME_MAX];  ///< Its last entry's name.
    char       path[PATH_BYTES];   ///< The pattern, canonical.
} search;

static search   searches[SEARCHES];
static uint64_t uses;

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

    return !(s->hide_passwords && fs_password_is_file(e->name));
}

/** Closes a search in its FSD, keeping it in the kernel. */
static void search_suspend(search *s)
{
    unsigned short hvpb = s->ifs.hvpb;

    if(!hvpb) return;

    ifs_find_close(&s->ifs);
    vfs_release(hvpb);
    s->suspended = true;
}

/** Makes room for another of the process's searches in their FSDs: the one it used longest ago is suspended. */
static void search_room(uint64_t owner)
{
    search *oldest = NULL;
    int     open   = 0;

    for(int i = 0; i < SEARCHES; i++)
        if(searches[i].owner == owner && searches[i].ifs.hvpb)
        {
            open++;

            if(!oldest || searches[i].used < oldest->used) oldest = &searches[i];
        }

    if(open >= SEARCHES_OPEN) search_suspend(oldest);
}

/** The next entry of a search from its FSD: the first, the next, or the one after where a suspended one was. */
static fs_status search_entry(search *s, fs_entry *e)
{
    uint64_t  position = 0;
    fs_status status;

    if(s->begun && !s->suspended)
    {
        if(!vfs_valid(s->ifs.hvpb)) return FS_END;

        status = ifs_find_next(&s->ifs, e, &position);
    }
    else
    {
        ifs_target *t = kmalloc(sizeof(*t));

        if(!t) return FS_NO_MEMORY;

        search_room(s->owner);
        status = vfs_target_canonical(s->path, t);

        if(status == FS_OK)
            status = s->suspended ? ifs_find_resume(t, s->attributes, s->position, s->last, &s->ifs, e, &position)
                                  : ifs_find_first(t, s->attributes, &s->ifs, e, &position);

        kfree(t);
        s->begun     = true;
        s->suspended = false;
    }

    if(status == FS_OK)
    {
        s->position = position;
        base_strlcpy(s->last, e->name, sizeof(s->last));
    }

    return status;
}

/** The next matching entry of a search, copied to the program. */
static int64_t search_next(search *s, dos64_find_data *out)
{
    fs_entry       *e = kmalloc(sizeof(*e));
    fs_status       status;
    dos64_find_data data;

    if(s->device || s->label)
        status = FS_END;
    else if(!e)
        status = FS_NO_MEMORY;
    else
    {
        s->used = ++uses;

        while((status = search_entry(s, e)) == FS_OK && !matches(s, e)) {}
    }

    if(status == FS_OK)
    {
        info_out(e, s->drive, &data.info);
        base_strlcpy(data.short_name, e->short_name, sizeof(data.short_name));
        base_strlcpy(data.name, e->name, sizeof(data.name));
        kfree(e);
        return user_write(out, &data, sizeof(data));
    }

    kfree(e);

    // A disk that fails while its directory is read asks the user, as DOS did: "Not ready reading drive A".
    if(status == FS_IO_ERROR) critical_note(s->drive, NULL, false, 0);

    if(status == FS_END) return SYSCALL_ERROR(DOS64_E_NO_MORE_FILES);

    return status == FS_NOT_DIRECTORY ? SYSCALL_ERROR(DOS64_E_PATH_NOT_FOUND) : syscall_fs_error(status);
}

static void search_close(search *s)
{
    if(!s->owner) return;

    search_suspend(s);
    s->owner = 0;
}

void dirs_process_ended(uint64_t process_id)
{
    for(int i = 0; i < SEARCHES; i++)
        if(searches[i].owner == process_id) search_close(&searches[i]);

    // The FSDs hear of it after its searches closed, as OS/2's did.
    ifs_exit(process_id);
}

/** A free search of the running process, or NULL. */
static search *search_alloc(void)
{
    process *p = process_current();

    for(int i = 0; i < SEARCHES && p; i++)
        if(!searches[i].owner)
        {
            base_memset(&searches[i], 0, sizeof(searches[i]));
            searches[i].owner = p->id;
            return &searches[i];
        }

    return NULL;
}

/**
 * Opens a search on the directory of a pattern path, such as "C:\\DOS\\*.EXE", whose passwords were taken out into
 * @p given: its directory needs its password, to be read (D239). Its FSD is asked for its entries from the first
 * search_next().
 */
static int64_t search_open(const char *path, uint8_t attributes, const passwords_given *given, search **out)
{
    fs_status status = vfs_check_passwords(path, 0, given, false, true);
    int       drive;

    if(status != FS_OK) return syscall_fs_error(status);

    search *s = search_alloc();

    if(!s) return SYSCALL_ERROR(DOS64_E_TOO_MANY_OPEN);

    status = vfs_resolve_unc(path, &drive, s->path, sizeof(s->path));

    unsigned short hvpb = 0, root;

    // A UNC name's directory is on its share, attached as it is first named.
    if(status == FS_OK && drive == VFS_UNC)
        status = redirect_unc_share(s->path, &hvpb, &root);
    else if(status == FS_OK)
        status = vfs_volume(drive, &hvpb);

    if(status != FS_OK)
    {
        s->owner = 0;
        return status == FS_NOT_FOUND ? SYSCALL_ERROR(DOS64_E_PATH_NOT_FOUND) : syscall_fs_error(status);
    }

    vfs_passwords volume;

    vfs_passwords_of(drive, hvpb, &volume);
    s->drive          = drive;
    s->attributes     = attributes;
    s->hide_passwords = !volume.ops.drdos;

    // The volume's label, which no FSD returns: its FS_FSINFO tells it.
    if(attributes == FS_ATTR_VOLUME)
    {
        fs_volume_info info;

        s->label = true;

        if(ifs_volume_info(hvpb, &info) != FS_OK || !info.label[0])
        {
            s->owner = 0;
            return SYSCALL_ERROR(DOS64_E_NO_MORE_FILES);
        }

        base_strlcpy(s->last, info.label, sizeof(s->last));
    }

    *out = s;

    return 0;
}

/** The volume label a label search found, copied to the program. */
static int64_t label_found(search *s, dos64_find_data *out)
{
    dos64_find_data data;

    base_memset(&data, 0, sizeof(data));
    data.info.attributes = FS_ATTR_VOLUME;
    data.info.drive      = (uint8_t)s->drive;
    base_strlcpy(data.name, s->last, sizeof(data.name));
    base_strlcpy(data.short_name, s->last, sizeof(data.short_name));

    return user_write(out, &data, sizeof(data));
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
    search *s = search_alloc();

    if(!s) return SYSCALL_ERROR(DOS64_E_TOO_MANY_OPEN);

    dos64_find_data data;

    base_memset(&data, 0, sizeof(data));
    data.info.drive = (uint8_t)(path[0] && path[1] == ':' ? (path[0] | 0x20) - 'a' : vfs_current_drive());
    base_strlcpy(data.short_name, device, sizeof(data.short_name));
    base_strlcpy(data.name, device, sizeof(data.name));

    int64_t status = user_write(out, &data, sizeof(data));

    if(status < 0)
    {
        s->owner = 0;
        return status;
    }

    s->device = true;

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

    if(s->label)
    {
        if((status = label_found(s, (dos64_find_data *)SYSCALL_ARG2(frame))) < 0) search_close(s);

        return status < 0 ? status : (int64_t)(s - searches) + 1;
    }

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
 * (FS_DRDOS_NEEDS_*; D239), as a name for its FSD in @p t. @p given gets the passwords, when not NULL.
 */
static int64_t lookup(const char *from, char *path, uint16_t needs, passwords_given *given, ifs_target *t,
                      fs_entry *entry)
{
    passwords_given taken;

    if(!given) given = &taken;

    int64_t status = user_path(path, from, given);

    if(status < 0) return status;

    fs_status found = vfs_check_passwords(path, needs, given, true, false);

    if(found == FS_OK) found = vfs_target(path, t);
    if(found == FS_OK) found = ifs_info(t, entry);

    return found == FS_NOT_DIRECTORY ? SYSCALL_ERROR(DOS64_E_PATH_NOT_FOUND) : syscall_fs_error(found);
}

/** A name for an FSD and an entry, from the kernel's heap, as they are too large for its stack. */
typedef struct
{
    ifs_target target;
    ifs_target other;
    fs_entry   entry;
    char       path[PATH_BYTES];
    char       name[PATH_BYTES];
} scratch;

static scratch *scratch_new(void) { return kmalloc(sizeof(scratch)); }

/** The passwords' view of a target's volume, and @p path from its root, the directory @p dir its last name is in. */
static void passwords_at(const ifs_target *t, vfs_passwords *volume) { vfs_passwords_of(t->drive, t->hvpb, volume); }

/** The directory of a canonical path, from its volume's root, in @p dir; its last name is returned. */
static const char *parent_of(const char *canonical, char *dir, size_t size)
{
    const char *last = base_strrchr(canonical, '\\');

    if(!last) return canonical;

    size_t length = (size_t)(last - canonical - 2);

    if(!length) length = 1;

    if(length >= size) length = size - 1;

    base_memcpy(dir, canonical + 2, length);
    dir[length] = '\0';
    return last + 1;
}

/** The long name a canonical path's last entry has on its disk, which passwords are kept by; the one typed when none.
 */
static void disk_name(const vfs_passwords *volume, const char *canonical, char *out, size_t size)
{
    fs_entry   *e    = kmalloc(sizeof(*e));
    const char *last = base_strrchr(canonical, '\\');

    if(e && volume->ops.lookup(volume->ops.context, canonical + 2, e) == FS_OK)
        base_strlcpy(out, e->name, size);
    else
        base_strlcpy(out, last ? last + 1 : canonical, size);

    kfree(e);
}

static int64_t sys_mkdir(syscall_frame *frame)
{
    passwords_given given;
    scratch        *w = scratch_new();

    if(!w) return SYSCALL_ERROR(DOS64_E_NO_MEMORY);

    int64_t status = user_path(w->path, (const char *)SYSCALL_ARG0(frame), &given);

    if(status < 0)
    {
        kfree(w);
        return status;
    }

    fs_status result = vfs_check_passwords(w->path, 0, &given, true, false);

    // No directory takes the name of the file passwords are kept in.
    if(result == FS_NOT_FOUND)
    {
        kfree(w);
        return SYSCALL_ERROR(DOS64_E_ACCESS_DENIED);
    }

    if(result == FS_OK) result = vfs_target(w->path, &w->target);

    // "C:\\" names no directory to make.
    if(result == FS_OK && !base_strcmp(w->target.name + 2, "\\")) result = FS_EXISTS;

    if(result == FS_OK) result = ifs_mkdir(&w->target);

    kfree(w);

    // DOS answers "access denied" when the name is taken.
    if(result == FS_EXISTS) return SYSCALL_ERROR(DOS64_E_ACCESS_DENIED);

    return result == FS_NOT_DIRECTORY ? SYSCALL_ERROR(DOS64_E_PATH_NOT_FOUND) : syscall_fs_error(result);
}

static int64_t named_path(const char *canonical, bool short_names, char *out, size_t size);

/** True when @p canonical is the current directory of its drive, given by its long names or by its aliases. */
static bool is_current_directory(const char *canonical)
{
    char named[PATH_BYTES];
    int  drive = canonical[0] - 'A';

    // The current directories are kept by their long names (D392).
    if(named_path(canonical, false, named, sizeof(named)) >= 0) canonical = named;

    // A SUBST drive's directory, or its current one, is in use as well.
    return drive >= 0 && drive < DRIVE_COUNT &&
           (!base_strcasecmp(vfs_current_directory(drive), canonical + 2) || vfs_subst_in_use(drive, canonical + 2));
}

/** Removes a directory's password file when it is all the directory holds, so that the directory can go (D239). */
static bool remove_passwords_only(ifs_target *directory)
{
    char        pattern[PATH_BYTES];
    ifs_target *t     = kmalloc(sizeof(*t));
    fs_entry   *e     = kmalloc(sizeof(*e));
    bool        found = false, other = false;

    if(t && e && base_strlen(directory->name) + 3 < sizeof(pattern))
    {
        ifs_search search;
        uint64_t   position;

        base_strlcpy(pattern, directory->name, sizeof(pattern));
        base_strlcat(pattern, "\\*", sizeof(pattern));
        *t = *directory;
        base_strlcpy(t->name, pattern, sizeof(t->name));

        fs_status status = ifs_find_first(t, SEARCHED_ATTRIBUTES, &search, e, &position);

        for(; status == FS_OK && !other; status = ifs_find_next(&search, e, &position))
        {
            if(!base_strcmp(e->name, ".") || !base_strcmp(e->name, "..")) continue;

            if(fs_password_is_file(e->name))
                found = true;
            else
                other = true;
        }

        if(search.hvpb)
        {
            ifs_find_close(&search);
            vfs_release(directory->hvpb);
        }

        if(found && !other)
        {
            base_strlcpy(t->name, directory->name, sizeof(t->name));
            base_strlcat(t->name, "\\" FS_PASSWORD_FILE, sizeof(t->name));
            found = ifs_delete(t) == FS_OK;
        }
    }

    kfree(t);
    kfree(e);
    return found && !other;
}

static int64_t sys_rmdir(syscall_frame *frame)
{
    scratch *w = scratch_new();

    if(!w) return SYSCALL_ERROR(DOS64_E_NO_MEMORY);

    int64_t status =
        lookup((const char *)SYSCALL_ARG0(frame), w->path, FS_DRDOS_NEEDS_DELETE, NULL, &w->target, &w->entry);

    if(status >= 0 && !(w->entry.attributes & FS_ATTR_DIRECTORY)) status = SYSCALL_ERROR(DOS64_E_PATH_NOT_FOUND);

    if(status >= 0 && is_current_directory(w->target.name)) status = SYSCALL_ERROR(DOS64_E_CURRENT_DIRECTORY);

    if(status < 0)
    {
        kfree(w);
        return status == SYSCALL_ERROR(DOS64_E_FILE_NOT_FOUND) ? SYSCALL_ERROR(DOS64_E_PATH_NOT_FOUND) : status;
    }

    vfs_passwords volume;
    char          name[FS_NAME_MAX];

    passwords_at(&w->target, &volume);
    disk_name(&volume, w->target.name, name, sizeof(name));

    fs_status result = ifs_rmdir(&w->target);

    if(result == FS_NOT_EMPTY && !volume.ops.drdos && remove_passwords_only(&w->target)) result = ifs_rmdir(&w->target);

    // Its own password goes with it.
    if(result == FS_OK)
    {
        parent_of(w->target.name, w->name, sizeof(w->name));
        passwords_move(&volume.ops, w->name, name, NULL, NULL);
    }

    kfree(w);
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
    passwords_given given;
    scratch        *w = scratch_new();

    if(!w) return SYSCALL_ERROR(DOS64_E_NO_MEMORY);

    // Renaming or moving needs the password that deleting needs, and making the new name those of its directories.
    int64_t status =
        lookup((const char *)SYSCALL_ARG0(frame), w->path, FS_DRDOS_NEEDS_DELETE, NULL, &w->target, &w->entry);
    fs_status result = FS_OK;

    // An open file's handle writes its entry where it was when it closes (D261).
    if(status >= 0 && sft_entry_open(w->target.hvpb, w->entry.id)) status = SYSCALL_ERROR(DOS64_E_SHARING_VIOLATION);

    if(status >= 0) status = user_path(w->name, (const char *)SYSCALL_ARG1(frame), &given);

    if(status >= 0)
    {
        result = vfs_check_passwords(w->name, 0, &given, false, false);

        if(result == FS_NOT_FOUND) status = SYSCALL_ERROR(DOS64_E_ACCESS_DENIED);
    }

    if(status >= 0 && result == FS_OK) result = vfs_target(w->name, &w->other);

    // Two shares named by UNC names are two volumes, though neither has a drive.
    if(status >= 0 && result == FS_OK && (w->other.drive != w->target.drive || w->other.hvpb != w->target.hvpb))
        status = SYSCALL_ERROR(DOS64_E_NOT_SAME_DEVICE);

    if(status >= 0 && result != FS_OK)
        status = result == FS_NOT_DIRECTORY ? SYSCALL_ERROR(DOS64_E_PATH_NOT_FOUND) : syscall_fs_error(result);

    if(status < 0)
    {
        kfree(w);
        return status;
    }

    // The directory it was in, whose passwords may hold its own.
    vfs_passwords volume;
    char          name[FS_NAME_MAX], from_dir[PATH_BYTES];

    passwords_at(&w->target, &volume);
    disk_name(&volume, w->target.name, name, sizeof(name));
    parent_of(w->target.name, from_dir, sizeof(from_dir));

    // DOS answers "access denied" when the new name is taken.
    result = ifs_move(&w->target, &w->other);

    if(result == FS_OK)
    {
        char to_name[FS_NAME_MAX];

        disk_name(&volume, w->other.name, to_name, sizeof(to_name));
        parent_of(w->other.name, w->path, sizeof(w->path));
        passwords_move(&volume.ops, from_dir, name, w->path, to_name);
    }

    kfree(w);
    return result == FS_EXISTS ? SYSCALL_ERROR(DOS64_E_ACCESS_DENIED) : syscall_fs_error(result);
}

/** The names of the files a delete pattern matches, gathered before any is deleted. */
typedef struct
{
    char  *names;  ///< FS_NAME_MAX bytes each.
    size_t count, capacity;
} matches_list;

static bool list_add(matches_list *list, const char *name)
{
    if(list->count == list->capacity)
    {
        size_t capacity = list->capacity ? list->capacity * 2 : 16;
        char  *names    = kmalloc(capacity * FS_NAME_MAX);

        if(!names) return false;

        if(list->names) base_memcpy(names, list->names, list->count * FS_NAME_MAX);

        kfree(list->names);
        list->names    = names;
        list->capacity = capacity;
    }

    base_strlcpy(list->names + list->count++ * FS_NAME_MAX, name, FS_NAME_MAX);
    return true;
}

static int64_t sys_delete(syscall_frame *frame)
{
    char            path[PATH_BYTES];
    search         *s;
    passwords_given given;
    int64_t         status = user_path(path, (const char *)SYSCALL_ARG0(frame), &given);

    // Files only: no hidden, system or directory entries, as DEL leaves them.
    if(status >= 0) status = search_open(path, 0, &given, &s);

    if(status < 0) return status;

    matches_list list = {NULL, 0, 0};
    fs_entry    *e    = kmalloc(sizeof(*e));
    fs_status    result;
    bool         read_only = false;

    if(!e) status = SYSCALL_ERROR(DOS64_E_NO_MEMORY);

    while(status >= 0 && (result = search_entry(s, e)) == FS_OK)
    {
        if(!matches(s, e)) continue;

        if(e->attributes & FS_ATTR_READ_ONLY)
        {
            read_only = true;
            continue;
        }

        if(!list_add(&list, e->name)) status = SYSCALL_ERROR(DOS64_E_NO_MEMORY);
    }

    if(status >= 0 && result != FS_END && result != FS_OK)
        status = result == FS_NOT_DIRECTORY ? SYSCALL_ERROR(DOS64_E_PATH_NOT_FOUND) : syscall_fs_error(result);

    // The directory to delete from, canonical, for delete protection's records.
    char canonical[PATH_BYTES], *slash;
    int  drive = s->drive;

    base_strlcpy(canonical, s->path, sizeof(canonical));
    search_close(s);
    kfree(e);

    if(status >= 0 && !list.count) status = SYSCALL_ERROR(read_only ? DOS64_E_ACCESS_DENIED : DOS64_E_FILE_NOT_FOUND);

    slash = base_strrchr(canonical, '\\');

    if(slash) *slash = '\0';

    // Files whose password was not given stay, as read-only files do (D239), and so do open files (D261).
    size_t      deleted = 0;
    bool        refused = false, open = false;
    ifs_target *t      = status >= 0 ? kmalloc(sizeof(*t)) : NULL;
    fs_entry   *victim = status >= 0 ? kmalloc(sizeof(*victim)) : NULL;

    if(status >= 0 && (!t || !victim)) status = SYSCALL_ERROR(DOS64_E_NO_MEMORY);

    for(size_t i = 0; i < list.count && status >= 0; i++)
    {
        char        full[PATH_BYTES + FS_NAME_MAX];
        const char *name = list.names + i * FS_NAME_MAX;

        base_snprintf(full, sizeof(full), "%s\\%s", slash ? canonical : "?:", name);

        if(slash && vfs_check_passwords(full, FS_DRDOS_NEEDS_DELETE, &given, true, false) == FS_BAD_PASSWORD)
        {
            refused = true;
            continue;
        }

        result = vfs_target_canonical(full, t);

        if(result == FS_OK) result = ifs_info(t, victim);

        if(result == FS_OK && sft_entry_open(t->hvpb, victim->id))
        {
            open = true;
            continue;
        }

        if(result == FS_OK) result = protect_remove(drive, t, victim, full);

        if(result == FS_OK)
        {
            vfs_passwords volume;
            char          dir[PATH_BYTES];

            passwords_at(t, &volume);
            parent_of(t->name, dir, sizeof(dir));
            passwords_move(&volume.ops, dir, name, NULL, NULL);
        }

        if(result != FS_OK)
            status = syscall_fs_error(result);
        else
            deleted++;
    }

    kfree(t);
    kfree(victim);
    kfree(list.names);

    if(status >= 0 && !deleted && open) status = SYSCALL_ERROR(DOS64_E_SHARING_VIOLATION);

    if(status >= 0 && !deleted && refused) status = SYSCALL_ERROR(DOS64_E_INVALID_PASSWORD);

    return status < 0 ? status : (int64_t)deleted;
}

static int64_t sys_get_attributes(syscall_frame *frame)
{
    scratch *w = scratch_new();

    if(!w) return SYSCALL_ERROR(DOS64_E_NO_MEMORY);

    int64_t status = lookup((const char *)SYSCALL_ARG0(frame), w->path, 0, NULL, &w->target, &w->entry);

    if(status >= 0) status = w->entry.attributes;

    kfree(w);
    return status;
}

static int64_t sys_set_attributes(syscall_frame *frame)
{
    scratch *w      = scratch_new();
    uint8_t  wanted = (uint8_t)SYSCALL_ARG1(frame);

    if(!w) return SYSCALL_ERROR(DOS64_E_NO_MEMORY);

    int64_t status =
        lookup((const char *)SYSCALL_ARG0(frame), w->path, FS_DRDOS_NEEDS_DELETE, NULL, &w->target, &w->entry);

    // Only the read-only, hidden, system and archive bits change; the directory bit does not.
    if(status >= 0 && (wanted & (FS_ATTR_VOLUME | FS_ATTR_DIRECTORY))) status = SYSCALL_ERROR(DOS64_E_ACCESS_DENIED);

    if(status >= 0) status = syscall_fs_error(ifs_set_attributes(&w->target, wanted));

    kfree(w);
    return status;
}

static int64_t sys_get_info(syscall_frame *frame)
{
    dos64_file_info info;
    scratch        *w = scratch_new();

    if(!w) return SYSCALL_ERROR(DOS64_E_NO_MEMORY);

    int64_t status = lookup((const char *)SYSCALL_ARG0(frame), w->path, 0, NULL, &w->target, &w->entry);

    if(status >= 0)
    {
        info_out(&w->entry, w->target.drive, &info);
        status = user_write((void *)SYSCALL_ARG1(frame), &info, sizeof(info));
    }

    kfree(w);
    return status;
}

static int64_t sys_set_times(syscall_frame *frame)
{
    dos64_time times[3];
    fs_time    converted[3];
    bool       given[3] = {SYSCALL_ARG1(frame) != 0, SYSCALL_ARG2(frame) != 0, SYSCALL_ARG3(frame) != 0};
    uint64_t   from[3]  = {SYSCALL_ARG1(frame), SYSCALL_ARG2(frame), SYSCALL_ARG3(frame)};
    scratch   *w        = scratch_new();

    if(!w) return SYSCALL_ERROR(DOS64_E_NO_MEMORY);

    int64_t status =
        lookup((const char *)SYSCALL_ARG0(frame), w->path, FS_DRDOS_NEEDS_WRITE, NULL, &w->target, &w->entry);

    for(int i = 0; i < 3 && status >= 0; i++)
        if(given[i] && (status = user_read(&times[i], (const void *)from[i], sizeof(times[i]))) >= 0)
            time_in(&times[i], &converted[i]);

    if(status >= 0)
        status = syscall_fs_error(ifs_set_info(&w->target, given[0] ? &converted[0] : NULL,
                                               given[1] ? &converted[1] : NULL, given[2] ? &converted[2] : NULL, NULL));

    kfree(w);
    return status;
}

/**
 * Writes the path of drive @p drive's canonical @p canonical with each name as the volume has it, long or short, to
 * @p out: the FSD's own, through FS_PATHINFO's level 7 and the long names of the names given by their aliases for the
 * long names, and each name's alias for the short ones. A last name that does not exist yet stays as given.
 */
static int64_t named_path(const char *canonical, bool short_names, char *out, size_t size)
{
    ifs_target *t      = kmalloc(sizeof(*t));
    fs_entry   *e      = kmalloc(sizeof(*e));
    int64_t     result = 0;

    if(!t || !e)
    {
        kfree(t);
        kfree(e);
        return SYSCALL_ERROR(DOS64_E_NO_MEMORY);
    }

    if(size < 4)
        result = SYSCALL_ERROR(DOS64_E_BUFFER_TOO_SMALL);
    else if(vfs_target_canonical(canonical, t) != FS_OK)
        result = SYSCALL_ERROR(DOS64_E_INVALID_DRIVE);

    if(result < 0)
    {
        kfree(t);
        kfree(e);
        return result;
    }

    out[0] = canonical[0];
    out[1] = ':';
    out[2] = '\\';
    out[3] = '\0';

    // Each name of the path in turn, as far as it is there.
    char        so_far[PATH_BYTES];
    const char *name = canonical + 3;

    base_strlcpy(so_far, canonical, 3);
    so_far[2] = '\0';

    while(*name && result >= 0)
    {
        const char *end    = base_strchr(name, '\\');
        size_t      length = end ? (size_t)(end - name) : base_strlen(name);
        char        given[FS_NAME_MAX], shown[FS_NAME_MAX];

        if(length >= sizeof(given) || base_strlen(so_far) + length + 2 > sizeof(so_far))
        {
            result = SYSCALL_ERROR(DOS64_E_BUFFER_TOO_SMALL);
            break;
        }

        base_memcpy(given, name, length);
        given[length] = '\0';
        base_strlcat(so_far, "\\", sizeof(so_far));
        base_strlcat(so_far, given, sizeof(so_far));
        base_strlcpy(t->name, so_far, sizeof(t->name));

        fs_status status = ifs_named(t, shown, sizeof(shown));

        if(status == FS_OK)
        {
            const char *last = base_strrchr(shown, '\\');

            base_memmove(shown, last ? last + 1 : shown, base_strlen(last ? last + 1 : shown) + 1);

            // The alias where the name has one; a name that is an 8.3 one is its own.
            if(short_names && ifs_info(t, e) == FS_OK && e->short_name[0])
                base_strlcpy(shown, e->short_name, sizeof(shown));
        }
        else if(end)
            result = SYSCALL_ERROR(DOS64_E_PATH_NOT_FOUND);
        else
            base_strlcpy(shown, given, sizeof(shown));

        if(result < 0) break;

        if(out[base_strlen(out) - 1] != '\\') base_strlcat(out, "\\", size);

        if(base_strlcat(out, shown, size) >= size) result = SYSCALL_ERROR(DOS64_E_BUFFER_TOO_SMALL);

        name = end ? end + 1 : name + length;
    }

    // A name given by its alias is the entry's, whose long name is the true one (D392).
    if(result >= 0 && !short_names)
    {
        if(ifs_long_names(t, e, out, size) != FS_OK) result = SYSCALL_ERROR(DOS64_E_BUFFER_TOO_SMALL);

        vfs_release(t->hvpb);
    }

    kfree(t);
    kfree(e);
    return result < 0 ? result : (int64_t)base_strlen(out);
}

/**
 * Builds the path as the volume has it: each name of a canonical path replaced by the entry's long or short name. A
 * last name that does not exist yet stays as given. On a joined drive, whose letter is no drive, the path goes through
 * its join directory, on the drive it is joined to (D178).
 */
int64_t dirs_true_path(const char *path, bool short_names, char *out, size_t size)
{
    char canonical[PATH_BYTES], device[9];
    int  drive;

    fs_status named = vfs_device(path, device);

    if(named == FS_OK) return (int64_t)base_strlcpy(out, device, size);

    if(named == FS_NOT_DIRECTORY) return SYSCALL_ERROR(DOS64_E_PATH_NOT_FOUND);

    if(vfs_resolve_unc(path, &drive, canonical, sizeof(canonical)) != FS_OK)
        return SYSCALL_ERROR(DOS64_E_PATH_NOT_FOUND);

    // A UNC name is its server's to tell: it stays as it was written, resolved.
    if(drive == VFS_UNC)
        return base_strlcpy(out, canonical, size) < size ? (int64_t)base_strlen(out)
                                                         : SYSCALL_ERROR(DOS64_E_BUFFER_TOO_SMALL);

    int64_t     length = named_path(canonical, short_names, out, size);
    int         host;
    const char *at = vfs_join_path(drive, &host);

    if(length < 0 || !at) return length;

    // The join directory on its own drive's volume, then the path below the joined drive's root.
    char joined[PATH_BYTES], below[PATH_BYTES];

    joined[0] = (char)('A' + host);
    joined[1] = ':';
    base_strlcpy(joined + 2, at, sizeof(joined) - 2);
    base_strlcpy(below, out + 2, sizeof(below));

    if((length = named_path(joined, short_names, out, size)) < 0) return length;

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

    // The kernel's one matching, which FSH_WILDMATCH gives file system drivers too.
    return FSH_WILDMATCH(pattern, name) ? 0 : 1;
}

static int64_t sys_password_get(syscall_frame *frame)
{
    scratch *w = scratch_new();

    if(!w) return SYSCALL_ERROR(DOS64_E_NO_MEMORY);

    int64_t status = lookup((const char *)SYSCALL_ARG0(frame), w->path, 0, NULL, &w->target, &w->entry);

    if(status >= 0)
    {
        vfs_passwords volume;
        fs_password   kept;

        // The root has none.
        passwords_at(&w->target, &volume);

        fs_status result = passwords_get(&volume.ops, w->target.name + 2, &kept);

        status = result == FS_OK ? kept.rights : syscall_fs_error(result);
    }

    kfree(w);
    return status;
}

static int64_t sys_password_set(syscall_frame *frame)
{
    char            password[FS_DRDOS_PASSWORD_LENGTH + 1] = "";
    uint64_t        level                                  = SYSCALL_ARG2(frame);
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

    scratch *w = scratch_new();

    if(!w) return SYSCALL_ERROR(DOS64_E_NO_MEMORY);

    // A password already there is needed to change it.
    int64_t status =
        lookup((const char *)SYSCALL_ARG0(frame), w->path,
               FS_DRDOS_NEEDS_READ | FS_DRDOS_NEEDS_WRITE | FS_DRDOS_NEEDS_DELETE, &given, &w->target, &w->entry);

    if(status < 0)
    {
        kfree(w);
        return status;
    }

    vfs_passwords volume;
    uint8_t       salt[FS_PASSWORD_SALT];
    fs_status     result;

    passwords_at(&w->target, &volume);
    random_bytes(salt, sizeof(salt));

    if(keep)
    {
        result = passwords_set_level(&volume.ops, w->target.name + 2, (uint16_t)level);

        // DOS64_E_INVALID_DATA: it has no password to change.
        status = result == FS_NOT_FOUND ? SYSCALL_ERROR(DOS64_E_INVALID_DATA) : syscall_fs_error(result);
    }
    else
        status = syscall_fs_error(passwords_set(&volume.ops, w->target.name + 2, (uint16_t)level, password, salt));

    kfree(w);
    return status;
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