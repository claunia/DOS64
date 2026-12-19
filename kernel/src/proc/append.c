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
 * @file append.c
 * @brief APPEND's directories: where a program finds a data file that is not where it opens it (D179).
 *
 * The list is the kernel's, as APPEND sets it, or with DOS64_APPEND_ENVIRONMENT the APPEND variable of the program
 * that asks. Opening an existing file that is not found tries its name in each directory in turn; with
 * DOS64_APPEND_SEARCH, searching for files and running programs do too. A name given with a drive or a directory
 * goes through the list only with DOS64_APPEND_PATH.
 */

#include <base/string.h>
#include <dos64/syscalls.h>

#include "core/syscall.h"
#include "fs/vfs.h"
#include "mm/kheap.h"
#include "proc/append.h"
#include "proc/process.h"

#define LIST_MAX        1024
#define ENVIRONMENT_MAX 32768

static char     list[LIST_MAX];
static uint32_t flags = DOS64_APPEND_PATH;  ///< MS-DOS's default is /PATH:ON and /X:OFF.

/** The current program's APPEND variable into @p out: false when it has none. */
static bool environment_list(char *out, size_t size)
{
    process *p = process_current();
    char    *block;

    if(!p || !p->pib || !(block = kmalloc(ENVIRONMENT_MAX))) return false;

    dos64_pib pib;
    bool      found = false;

    if(user_read(&pib, p->pib, sizeof(pib)) == 0 && pib.environment)
    {
        size_t length = pib.environment_size < ENVIRONMENT_MAX ? (size_t)pib.environment_size : ENVIRONMENT_MAX;

        if(user_read(block, pib.environment, length) == 0)
            for(size_t at = 0; at < length && block[at];)
            {
                size_t n = base_strnlen(block + at, length - at);

                if(n == length - at) break;

                if(!base_strncasecmp(block + at, "APPEND=", 7))
                {
                    base_strlcpy(out, block + at + 7, size);
                    found = true;
                    break;
                }

                at += n + 1;
            }
    }

    kfree(block);
    return found;
}

bool append_find(const char *path, bool searching, char *found, size_t size)
{
    char directories[LIST_MAX];

    if(searching && !(flags & DOS64_APPEND_SEARCH)) return false;

    // The name, after its drive and directories: a path goes through the list only with /PATH:ON.
    const char *name = path;

    for(const char *p = path; *p; p++)
        if(*p == '\\' || *p == '/' || *p == ':') name = p + 1;

    if(!*name || (name != path && !(flags & DOS64_APPEND_PATH))) return false;

    if(flags & DOS64_APPEND_ENVIRONMENT)
    {
        if(!environment_list(directories, sizeof(directories))) return false;
    }
    else
        base_strlcpy(directories, list, sizeof(directories));

    for(char *d = directories; *d;)
    {
        char *end = base_strchr(d, ';');

        if(end) *end = '\0';

        size_t n = base_strlen(d);

        if(n && n + base_strlen(name) + 2 <= size)
        {
            fs_volume *volume;
            fs_entry   entry;

            base_strlcpy(found, d, size);

            if(found[n - 1] != '\\' && found[n - 1] != ':') base_strlcat(found, "\\", size);

            base_strlcat(found, name, size);

            // A wildcard is searched for where it is; a name must be there.
            if(base_strchr(name, '*') || base_strchr(name, '?')) return true;

            if(vfs_lookup(found, &volume, &entry) == FS_OK && !(entry.attributes & FS_ATTR_DIRECTORY)) return true;
        }

        if(!end) break;

        d = end + 1;
    }

    return false;
}

static int64_t sys_set_append(syscall_frame *frame)
{
    const char *given = (const char *)SYSCALL_ARG0(frame);
    char        text[LIST_MAX];
    uint32_t    wanted = (uint32_t)SYSCALL_ARG1(frame);

    if(wanted & ~(uint32_t)(DOS64_APPEND_SEARCH | DOS64_APPEND_PATH | DOS64_APPEND_ENVIRONMENT))
        return SYSCALL_ERROR(DOS64_E_INVALID_PARAMETER);

    if(given)
    {
        int64_t status = user_string(text, given, sizeof(text));

        if(status < 0) return status;

        base_strlcpy(list, text, sizeof(list));
    }

    flags = wanted;
    return 0;
}

static int64_t sys_get_append(syscall_frame *frame)
{
    if(SYSCALL_ARG0(frame))
    {
        int64_t status = user_put_string((char *)SYSCALL_ARG0(frame), SYSCALL_ARG1(frame), list);

        if(status < 0) return status;
    }

    return flags;
}

void append_syscalls_init(void)
{
    syscall_register(DOS64_SYS_SET_APPEND, sys_set_append);
    syscall_register(DOS64_SYS_GET_APPEND, sys_get_append);
}