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
 * @file fs.c
 * @brief What MAXVIEW reads of the disks: the drives there are, a folder's items, and a folder's subfolders.
 *
 * Folders are searched with DOS64's own calls, which give long names; hidden and system files are left out, as DIR
 * leaves them, and so are the . and .. entries.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <dos64.h>
#include <ioctl.h>
#include <shell/listing.h>

#include "fs.h"
#include "mvstrings.h"
#include "password.h"

void fs_drives(item_list *out)
{
    items_clear(out);

    for(int drive = 1; drive <= 26; drive++)
    {
        dos64_disk_info  disk;
        dos64_drive_info info;
        drive_kind       kind;

        memset(&disk, 0, sizeof(disk));

        // A drive with a disk device under it, whether it holds media or not.
        if(dos64_ioctl(drive, DOS64_IOCTL_DISK_INFO, (uint64_t)(uintptr_t)&disk) >= 0)
            kind = disk.kind == DOS64_DRIVE_FLOPPY  ? DRIVE_DISKETTE
                   : disk.kind == DOS64_DRIVE_CDROM ? DRIVE_CDROM
                   : disk.kind == DOS64_DRIVE_RAM   ? DRIVE_RAM
                                                    : DRIVE_HARD_DISK;
        else if(dos64_get_drive_info(drive, &info) >= 0)
            kind = info.kind == DOS64_DRIVE_NETWORK ? DRIVE_NETWORK
                   : info.kind == DOS64_DRIVE_CDROM ? DRIVE_CDROM
                   : info.kind == DOS64_DRIVE_RAM   ? DRIVE_RAM
                                                    : DRIVE_HARD_DISK;
        else
            continue;

        char  name[4] = {(char)('A' + drive - 1), ':', '\0'};
        item *it      = items_add(out, ITEM_DRIVE, name);

        if(!it) break;

        it->drive      = (uint8_t)drive;
        it->drive_type = kind;
    }
}

static uint32_t packed(const dos64_time *t)
{
    if(!t->year) return 0;

    return (uint32_t)(t->year - 1980) << 25 | (uint32_t)t->month << 21 | (uint32_t)t->day << 16 |
           (uint32_t)t->hour << 11 | (uint32_t)t->minute << 5;
}

/** Joins @p path and @p name with one backslash. */
static void join(char *out, size_t size, const char *path, const char *name)
{
    size_t n = strlen(path);

    snprintf(out, size, "%s%s%s", path, n && path[n - 1] == '\\' ? "" : "\\", name);
}

bool fs_folder(const char *path, const char *wildcard, item_list *out)
{
    dos64_find_data data;
    char            pattern[1024];

    items_clear(out);
    items_add(out, ITEM_NEW_FOLDER, MV_STR(MV_STR_NEW_FOLDER));
    join(pattern, sizeof(pattern), path, "*");

    int64_t search =
        dos64_find_first(pw_apply(pattern), DOS64_ATTR_DIRECTORY | DOS64_ATTR_READ_ONLY | DOS64_ATTR_ARCHIVE, &data);

    // An empty folder has nothing to find; one that cannot be read gives another error.
    if(search < 0) return search == -DOS64_E_NO_MORE_FILES || search == -DOS64_E_FILE_NOT_FOUND;

    do
    {
        uint8_t attributes = data.info.attributes;

        if(!strcmp(data.name, ".") || !strcmp(data.name, "..")) continue;
        if(attributes & (DOS64_ATTR_HIDDEN | DOS64_ATTR_SYSTEM | DOS64_ATTR_VOLUME)) continue;

        // The wildcard picks files; every folder is shown.
        if(!(attributes & DOS64_ATTR_DIRECTORY) && !items_match(wildcard, data.name)) continue;

        item *it = items_add(out, items_kind_of(data.name, attributes), data.name);

        if(!it) break;

        // Shown by its alias where the code page does not spell its name.
        fs_screen_text(shell_list_entry(&data), it->shown, sizeof(it->shown));

        it->size       = data.info.size;
        it->when       = packed(&data.info.modified);
        it->attributes = attributes;
    } while(dos64_find_next(search, &data) >= 0);

    dos64_find_close(search);
    return true;
}

int fs_subfolders(void *context, const char *path, char (*names)[ITEM_NAME], int max)
{
    dos64_find_data data;
    char            pattern[1024];
    int             count = 0;

    (void)context;
    join(pattern, sizeof(pattern), path, "*");

    int64_t search = dos64_find_first(pw_apply(pattern), DOS64_ATTR_DIRECTORY, &data);

    if(search < 0) return 0;

    do
    {
        if(!(data.info.attributes & DOS64_ATTR_DIRECTORY) || !strcmp(data.name, ".") || !strcmp(data.name, ".."))
            continue;
        if(data.info.attributes & (DOS64_ATTR_HIDDEN | DOS64_ATTR_SYSTEM)) continue;

        if(count < max) snprintf(names[count], ITEM_NAME, "%s", data.name);

        count++;
    } while(count < max && dos64_find_next(search, &data) >= 0);

    dos64_find_close(search);
    return count;
}

void fs_screen_text(const char *text, char *out, size_t size)
{
    const nls_codepage *codepage = shell_listing_codepage();
    size_t              n = 0, length = strlen(text);

    if(!size) return;

    for(size_t i = 0; i < length;)
    {
        char   bytes[2];
        size_t count = 1, used = 1;

        if(text[i] & 0x80)
            used = nls_codepage_encode_utf8(codepage, NULL, text + i, length - i, bytes, &count);
        else
            bytes[0] = text[i];

        if(!used)
        {
            uint32_t ignored;

            used     = nls_utf8_decode(text + i, length - i, &ignored);
            used     = used ? used : 1;
            bytes[0] = '?';
            count    = 1;
        }

        if(n + count >= size) break;

        memcpy(out + n, bytes, count);
        n += count;
        i += used;
    }

    out[n] = '\0';
}

void fs_shown_folder(void *context, const char *path, const char *name, char *out, size_t size)
{
    char short_path[1040];

    (void)context;

    const char *alias = NULL;

    if(!nls_codepage_spells_utf8(shell_listing_codepage(), NULL, name, strlen(name)) &&
       dos64_short_name(path, short_path, sizeof(short_path)) >= 0)
    {
        const char *slash = strrchr(short_path, '\\');

        alias = slash ? slash + 1 : short_path;
    }

    fs_screen_text(alias ? alias : name, out, size);
}

void fs_shown_path(const char *path, char *out, size_t size)
{
    char listed[1040];

    if(nls_codepage_spells_utf8(shell_listing_codepage(), NULL, path, strlen(path)))
        fs_screen_text(path, out, size);
    else
        fs_screen_text(shell_list_full_path(path, listed, sizeof(listed)), out, size);
}

void fs_shown_name(const char *path, char *out, size_t size)
{
    char        listed[1040];
    const char *name = shell_list_path(path, listed, sizeof(listed));

    for(const char *p = listed; *p; p++)
        if(*p == '\\' || *p == ':') name = p + 1;

    // A root, as C:\, is shown whole.
    fs_screen_text(*name ? name : listed, out, size);
}

void fs_typed_text(const char *typed, char *out, size_t size)
{
    if(!size) return;

    out[0] = '\0';
    nls_codepage_to_utf8(shell_listing_codepage(), typed, strlen(typed), out, size);
}

void fs_field_name(const char *typed, const char *shown, const char *name, char *out, size_t size)
{
    if(!strcmp(typed, shown))
        snprintf(out, size, "%s", name);
    else
        fs_typed_text(typed, out, size);
}

void fs_current(int drive, char *out, size_t size)
{
    if(!drive) drive = (int)dos64_get_drive() + 1;

    if(dos64_getcwd(drive, out, size) < 0) snprintf(out, size, "%c:\\", 'A' + drive - 1);
}

/** Joins @p folder and @p name into @p out, and says whether a file is there. */
static bool file_in(const char *folder, size_t length, const char *name, char *out, size_t size)
{
    if(!length) return false;

    int n = snprintf(out, size, "%.*s%s%s", (int)length, folder, folder[length - 1] == '\\' ? "" : "\\", name);

    if(n < 0 || (size_t)n >= size) return false;

    dos64_file_info info;

    return dos64_get_info(out, &info) >= 0 && !(info.attributes & DOS64_ATTR_DIRECTORY);
}

bool fs_find_program(const char *folder, const char *name, char *out, size_t size)
{
    if(folder && file_in(folder, strlen(folder), name, out, size)) return true;

    const char *path = getenv("PATH");

    while(path && *path)
    {
        size_t length = strcspn(path, ";");

        if(file_in(path, length, name, out, size)) return true;

        path += length;

        if(*path == ';') path++;
    }

    return false;
}