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
 * @file startup.c
 * @brief The start-up sequence after the kernel is ready: CONFIG.SYS, then the shell.
 *
 * CONFIG.SYS is read from the root of the boot drive with lib/config. FILES and BUFFERS only ever raise DOS64's own
 * defaults, LASTDRIVE never takes away a drive that exists, and STACKS and DOS are accepted and ignored. Mistakes are
 * reported as MS-DOS reported them, with the line number, and the rest of the file still applies.
 */

#include <base/format.h>
#include <base/string.h>
#include <config/config.h>

#include "block/bcache.h"
#include "console/con.h"
#include "core/log.h"
#include "core/startup.h"
#include "fs/drives.h"
#include "fs/vfs.h"
#include "mm/kheap.h"
#include "proc/break.h"
#include "proc/handles.h"
#include "proc/syscalls.h"

#define CONFIG_MAX_BYTES (1U << 20)
#define FILES_MAXIMUM    4096
#define BUFFERS_MAXIMUM  16384

/** Says something on the console and in the log. */
static void say(const char *format, ...)
{
    char    text[160];
    va_list arguments;

    va_start(arguments, format);
    base_vsnprintf(text, sizeof(text), format, arguments);
    va_end(arguments);

    klog("config", "%s", text);
    con_print(text);
    con_print("\r\n");
}

static void error_at(const config_line *line) { say("Error in CONFIG.SYS line %u", line->number); }

/** The number before an optional comma, as in BUFFERS=20,8. */
static bool first_number(const config_line *line, unsigned *number)
{
    config_line part  = *line;
    size_t      comma = 0;

    while(comma < part.value_length && part.value[comma] != ',') comma++;

    part.value_length = comma;

    while(part.value_length && part.value[part.value_length - 1] == ' ') part.value_length--;

    return config_number(&part, number);
}

static bool apply(void *context, const config_line *line)
{
    (void)context;

    unsigned number;
    bool     on;

    switch(line->directive)
    {
        case CONFIG_FILES:
            if(!config_number(line, &number) || number < 8 || number > FILES_MAXIMUM)
                error_at(line);
            else if(!sft_set_size(number))
                say("Not enough memory for FILES=%u", number);

            break;
        case CONFIG_BUFFERS:
            if(!first_number(line, &number) || number < 1 || number > BUFFERS_MAXIMUM)
                error_at(line);
            else
                bcache_grow(number);

            break;
        case CONFIG_LASTDRIVE:
        {
            char letter = line->value_length == 1 || (line->value_length == 2 && line->value[1] == ':')
                              ? (char)(line->value[0] & ~0x20)
                              : 0;

            if(letter < 'A' || letter > 'Z')
                error_at(line);
            else
                drive_set_last(letter - 'A' + 1);

            break;
        }
        case CONFIG_BREAK:
            if(!config_on_off(line, &on))
                error_at(line);
            else
                break_set(on);

            break;
        case CONFIG_STACKS:
        case CONFIG_DOS:
            // Nothing to do in a 64-bit system: there are no interrupt stacks to give, nor memory below 1 MiB.
            break;
        case CONFIG_UNKNOWN:
            say("Unrecognized command in CONFIG.SYS");
            error_at(line);
            break;
        default:
            klog("config", "line %u: %.*s is not supported yet", line->number, (int)line->name_length, line->name);
            break;
    }

    return true;
}

void startup_config(void)
{
    int boot = drives_boot();

    if(boot < 0) return;

    char       path[] = "?:\\CONFIG.SYS";
    fs_volume *volume;
    fs_entry   entry;

    path[0] = (char)('A' + boot);

    if(vfs_lookup(path, &volume, &entry) != FS_OK || entry.size == 0 || entry.size > CONFIG_MAX_BYTES)
    {
        klog("config", "no %s", path);
        return;
    }

    char  *text = kmalloc((size_t)entry.size);
    size_t done = 0;

    if(!text || vfs_read_file(path, text, (size_t)entry.size, &done) != FS_OK)
    {
        say("Cannot read %s", path);
        kfree(text);
        return;
    }

    klog("config", "%s, %u bytes", path, (unsigned)done);
    config_walk(text, done, NULL, apply, NULL);
    kfree(text);
}