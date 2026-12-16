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
#include "console/keyboard.h"
#include "core/bootmenu.h"
#include "core/drivers.h"
#include "core/log.h"
#include "core/startup.h"
#include "core/syscall.h"
#include "fs/drives.h"
#include "fs/vfs.h"
#include "mm/kheap.h"
#include "proc/break.h"
#include "proc/exec.h"
#include "proc/handles.h"
#include "proc/process.h"
#include "proc/syscalls.h"

#define CONFIG_MAX_BYTES (1U << 20)
#define FILES_MAXIMUM    4096
#define BUFFERS_MAXIMUM  16384

/** What CONFIG.SYS set, for DOS64_SYS_CONFIG_INFO. */
static dos64_config_info settings = {.size = sizeof(dos64_config_info), .country = 1, .numlock = 0xFF};

#define INSTALL_MAX 16

/** INSTALL lines, run in order once CONFIG.SYS is read, as MS-DOS did. */
static struct
{
    char     line[260];
    unsigned number;
} installs[INSTALL_MAX];

static unsigned install_count;

/** Copies a value into a field of @p size bytes, cut short if needed. */
static void copy_value(char *field, size_t size, const char *value, size_t length)
{
    if(length >= size) length = size - 1;

    base_memcpy(field, value, length);
    field[length] = '\0';
}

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
        case CONFIG_SET:
        {
            size_t equals = 0;

            while(equals < line->value_length && line->value[equals] != '=') equals++;

            size_t name_length = equals;

            while(name_length && line->value[name_length - 1] == ' ') name_length--;

            if(!name_length || equals == line->value_length)
                error_at(line);
            else if(!process_set_initial_variable(line->value, name_length, line->value + equals + 1,
                                                  line->value_length - equals - 1))
                say("Out of environment space");

            break;
        }
        case CONFIG_COUNTRY:
        {
            // COUNTRY=country[,[code page][,file]]
            const char *v = line->value, *end = line->value + line->value_length;
            unsigned    fields[2] = {0, 0};
            int         field     = 0;
            bool        ok        = v < end;

            for(; v < end && field < 2; v++)
            {
                if(*v == ',')
                {
                    field++;
                    continue;
                }

                if(*v < '0' || *v > '9' || fields[field] > 9999)
                {
                    ok = false;
                    break;
                }

                fields[field] = fields[field] * 10 + (unsigned)(*v - '0');
            }

            if(!ok || fields[0] == 0 || fields[0] > 999)
            {
                error_at(line);
                break;
            }

            settings.country   = (uint16_t)fields[0];
            settings.code_page = (uint16_t)fields[1];

            if(v < end) copy_value(settings.country_file, sizeof(settings.country_file), v, (size_t)(end - v));

            break;
        }
        case CONFIG_NUMLOCK:
            if(!config_on_off(line, &on))
            {
                error_at(line);
                break;
            }

            settings.numlock = on;
            keyboard_set_locks((keyboard_shift_flags() & (KBD_SCROLL_LOCK | KBD_CAPS_LOCK)) | (on ? KBD_NUM_LOCK : 0));
            break;
        case CONFIG_SWITCHES:
            for(size_t i = 0; i < line->value_length; i++)
            {
                char c = line->value[i];

                if(c == ' ' || c == '/') continue;

                switch(c & ~0x20)
                {
                    case 'F':
                        settings.switches |= DOS64_SWITCH_F;
                        break;
                    case 'N':
                        settings.switches |= DOS64_SWITCH_N;
                        break;
                    case 'K':
                        settings.switches |= DOS64_SWITCH_K;
                        break;
                    case 'E':
                        settings.switches |= DOS64_SWITCH_E;
                        break;
                    case 'W':
                        settings.switches |= DOS64_SWITCH_W;
                        break;
                    default:
                        error_at(line);
                        return true;
                }
            }

            break;
        case CONFIG_DEVICE:
        {
            // The driver's path, then what it is given.
            size_t path_length = 0;

            while(path_length < line->value_length && line->value[path_length] != ' ' &&
                  line->value[path_length] != '\t')
                path_length++;

            size_t from = path_length;

            while(from < line->value_length && (line->value[from] == ' ' || line->value[from] == '\t')) from++;

            char path[260], arguments[256], canonical[260];
            int  drive;

            copy_value(path, sizeof(path), line->value, path_length);
            copy_value(arguments, sizeof(arguments), line->value + from, line->value_length - from);

            if(!path_length || vfs_resolve(path, &drive, canonical, sizeof(canonical)) != FS_OK ||
               driver_load(canonical, arguments) != 0)
            {
                say("Bad or missing %s", path);
                error_at(line);
            }

            break;
        }
        case CONFIG_INSTALL:
            if(!line->value_length || install_count == INSTALL_MAX)
                error_at(line);
            else
            {
                copy_value(installs[install_count].line, sizeof(installs[0].line), line->value, line->value_length);
                installs[install_count++].number = line->number;
            }

            break;
        case CONFIG_SHELL:
            if(!line->value_length)
                error_at(line);
            else
                copy_value(settings.shell, sizeof(settings.shell), line->value, line->value_length);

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

static void run_installs(void);

static int64_t sys_config_info(syscall_frame *frame)
{
    settings.files      = (uint16_t)sft_size();
    settings.buffers    = (uint16_t)bcache_size();
    settings.last_drive = (uint8_t)drive_last();

    settings.break_on = break_is_on();

    return user_write((void *)SYSCALL_ARG0(frame), &settings, sizeof(settings));
}

void startup_config(void)
{
    syscall_register(DOS64_SYS_CONFIG_INFO, sys_config_info);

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
    // With a menu, the item chosen picks the blocks that apply, and becomes %CONFIG%.
    if(bootmenu_choose(text, done, settings.config, sizeof(settings.config)) && settings.config[0])
        process_set_initial_variable("CONFIG", 6, settings.config, base_strlen(settings.config));

    config_walk(text, done, settings.config[0] ? settings.config : NULL, apply, NULL);
    kfree(text);
    run_installs();
}

/** Splits "program arguments" at the first blank: the program into @p program, and where the arguments start. */
static const char *split_command(const char *line, char *program, size_t size)
{
    size_t length = 0;

    while(line[length] && line[length] != ' ' && line[length] != '\t') length++;

    copy_value(program, size, line, length);

    while(line[length] == ' ' || line[length] == '\t') length++;

    return line + length;
}

static void run_installs(void)
{
    for(unsigned i = 0; i < install_count; i++)
    {
        char        program[260];
        const char *arguments = split_command(installs[i].line, program, sizeof(program));
        int64_t     result    = exec_run(program, arguments, NULL);

        if(result < 0)
        {
            say("Bad or missing %s", program);
            say("Error in CONFIG.SYS line %u", installs[i].number);
        }
    }
}

void startup_shell(void)
{
    char program[260];

    if(!settings.shell[0])
    {
        int boot = drives_boot();

        base_snprintf(settings.shell, sizeof(settings.shell), "%c:\\COMMAND.COM /P", 'A' + (boot >= 0 ? boot : 2));
    }

    const char *arguments = split_command(settings.shell, program, sizeof(program));

    klog("config", "shell: %s", settings.shell);

    int64_t result = exec_run(program, arguments, NULL);

    if(result < 0)
        say("Bad or missing Command Interpreter: %s", program);
    else
        say("The command interpreter ended");
}