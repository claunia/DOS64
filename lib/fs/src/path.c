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
 * @file path.c
 * @brief Resolving DOS paths to their canonical form, as TRUENAME shows it.
 */

#include <base/string.h>

#include <fs/path.h>

static bool separator(char c) { return c == '\\' || c == '/'; }

static fs_device_check extra_devices;

void fs_path_set_device_check(fs_device_check check) { extra_devices = check; }

bool fs_device_name(const char *name, char *device)
{
    static const char *const devices[] = {"CON",  "PRN",  "AUX",  "NUL",  "CLOCK$", "COM1",
                                          "COM2", "COM3", "COM4", "LPT1", "LPT2",   "LPT3"};
    char                     base[9];
    size_t                   n = 0;

    while(name[n] && name[n] != '.' && name[n] != ':')
    {
        if(n == 8) return false;

        base[n] = (char)base_toupper((unsigned char)name[n]);
        n++;
    }

    base[n] = '\0';

    // A trailing colon may only end the name: "NUL:" but not "NUL:X".
    if(name[n] == ':' && name[n + 1]) return false;

    bool found = n && extra_devices && extra_devices(base);

    for(size_t i = 0; !found && i < sizeof(devices) / sizeof(devices[0]); i++) found = !base_strcmp(base, devices[i]);

    if(found) base_strlcpy(device, base, 9);

    return found;
}

/** Characters no path component may hold. */
static bool forbidden(unsigned char c) { return c < 0x20 || c == '<' || c == '>' || c == '|' || c == '"' || c == ':'; }

/** Appends a component, or handles "." and "..". @p root is the length of the part ".." cannot go above. */
static fs_path_status push(char *out, size_t *length, size_t size, size_t root, const char *name, size_t name_length)
{
    if(name_length == 1 && name[0] == '.') return FS_PATH_OK;

    if(name_length == 2 && name[0] == '.' && name[1] == '.')
    {
        if(*length <= root) return FS_PATH_INVALID;

        while(*length > root && out[*length - 1] != '\\') (*length)--;

        // Drop the separator too, unless that leaves the bare root.
        if(*length > root) (*length)--;

        out[*length] = '\0';

        return FS_PATH_OK;
    }

    bool only_dots = true;

    for(size_t i = 0; i < name_length; i++)
    {
        if(forbidden((unsigned char)name[i])) return FS_PATH_INVALID;

        only_dots &= name[i] == '.';
    }

    if(only_dots) return FS_PATH_INVALID;

    bool   need_separator = out[*length - 1] != '\\';
    size_t needed         = (need_separator ? 1 : 0) + name_length;

    if(*length + needed + 1 > size) return FS_PATH_TOO_LONG;

    if(need_separator) out[(*length)++] = '\\';

    base_memcpy(out + *length, name, name_length);
    *length += name_length;
    out[*length] = '\0';

    return FS_PATH_OK;
}

/** Splits @p path into components and pushes each. */
static fs_path_status push_all(char *out, size_t *length, size_t size, size_t root, const char *path)
{
    while(*path)
    {
        while(separator(*path)) path++;

        const char *start = path;

        while(*path && !separator(*path)) path++;

        if(path > start)
        {
            fs_path_status status = push(out, length, size, root, start, (size_t)(path - start));

            if(status != FS_PATH_OK) return status;
        }
    }

    return FS_PATH_OK;
}

fs_path_status fs_path_resolve(const char *path, int current_drive, fs_current_directory current_directory,
                               void *context, char *out, size_t size, int *drive, fs_path_kind *kind)
{
    char   device[9];
    size_t length = 0;

    *drive = -1;
    *kind  = FS_PATH_FILE;

    if(size < 4) return FS_PATH_TOO_LONG;

    // A device anywhere: the last component, whatever directory precedes it.
    const char *last = path + base_strlen(path);

    while(last > path && !separator(last[-1]) && !(last - path == 2 && last[-1] == ':')) last--;

    if(*last && fs_device_name(last, device))
    {
        *kind = FS_PATH_DEVICE;
        base_strlcpy(out, device, size);
        return FS_PATH_OK;
    }

    // Network path: \\SERVER\SHARE\...; the server and share are the root.
    if(separator(path[0]) && separator(path[1]))
    {
        *kind  = FS_PATH_NETWORK;
        out[0] = out[1] = '\\';
        out[2]          = '\0';
        length          = 2;
        path += 2;

        const char *server = path;

        while(*path && !separator(*path)) path++;

        if(path == server) return FS_PATH_INVALID;

        if((size_t)(path - server) + length + 1 > size) return FS_PATH_TOO_LONG;

        base_memcpy(out + length, server, (size_t)(path - server));
        length += (size_t)(path - server);
        out[length] = '\0';

        while(separator(*path)) path++;

        const char *share = path;

        while(*path && !separator(*path)) path++;

        if(path == share) return FS_PATH_INVALID;

        fs_path_status status = push(out, &length, size, length, share, (size_t)(path - share));

        return status != FS_PATH_OK ? status : push_all(out, &length, size, length, path);
    }

    int d = current_drive;

    if(path[0] && path[1] == ':')
    {
        char letter = (char)base_toupper((unsigned char)path[0]);

        if(letter < 'A' || letter > 'Z') return FS_PATH_BAD_DRIVE;

        d = letter - 'A';
        path += 2;
    }

    if(d < 0 || d > 25) return FS_PATH_BAD_DRIVE;

    *drive = d;
    out[0] = (char)('A' + d);
    out[1] = ':';
    out[2] = '\\';
    out[3] = '\0';
    length = 3;

    if(!separator(path[0]))
    {
        const char    *cwd    = current_directory ? current_directory(context, d) : "\\";
        fs_path_status status = push_all(out, &length, size, 3, cwd ? cwd : "\\");

        if(status != FS_PATH_OK) return status;
    }

    return push_all(out, &length, size, 3, path);
}