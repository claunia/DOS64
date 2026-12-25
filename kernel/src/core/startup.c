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
 * CONFIG.SYS is read from the root of the boot drive with config.c. FILES and BUFFERS only ever raise DOS64's own
 * defaults, LASTDRIVE never takes away a drive that exists, and STACKS and DOS are accepted and ignored. Mistakes are
 * reported as MS-DOS reported them, with the line number, and the rest of the file still applies.
 */

#include <base/format.h>
#include <base/string.h>
#include "core/config.h"

#include "block/bcache.h"
#include "console/con.h"
#include "console/keyboard.h"
#include "console/screen.h"
#include "core/bootmenu.h"
#include "core/clock.h"
#include "core/drivers.h"
#include "core/log.h"
#include "core/nls.h"
#include "core/powersave.h"
#include "core/startup.h"
#include "core/syscall.h"
#include "core/tz.h"
#include "core/work.h"
#include "dev/mouse.h"
#include "dev/timer.h"
#include "fs/drives.h"
#include "fs/ifs.h"
#include "fs/vfs.h"
#include "mm/kheap.h"
#include "proc/break.h"
#include "proc/exec.h"
#include "proc/handles.h"
#include "proc/process.h"
#include "proc/syscalls.h"

#define CONFIG_MAX_BYTES (1U << 20)
#define FILES_MAXIMUM    4096
#define BUFFERS_MAXIMUM  BCACHE_MAX_BUFFERS

/** What CONFIG.SYS set, for DOS64_SYS_CONFIG_INFO. */
static dos64_config_info settings = {.size = sizeof(dos64_config_info), .country = 1, .numlock = 0xFF};

/** HOSTNAME=: the computer's name on networks, which the network's stack and drivers take (D390). */
static char host_name[CONFIG_HOST_NAME_MAX + 1] = "DOS64";

#define INSTALL_MAX 16

/**
 * INSTALL lines, run in order once CONFIG.SYS is read, as MS-DOS did, with the DEVICE lines that name a program
 * rather than a driver, such as HIMEM.EXE or EMM386.EXE.
 */
static struct
{
    char     line[260];
    unsigned number;
} installs[INSTALL_MAX];

static unsigned install_count;

#define CHAIN_DEPTH 8  ///< Files CHAIN goes through at most, so that a loop cannot hang start-up.

static char chained[FS_PATH_MAX];  ///< The file a CHAIN line goes on with, or empty.

/** True when @p path names a program, a .EXE or .COM file. */
static bool is_program(const char *path)
{
    const char *dot = NULL;

    for(const char *c = path; *c; c++)
        if(*c == '.')
            dot = c;
        else if(*c == '\\' || *c == '/' || *c == ':')
            dot = NULL;

    if(!dot) return false;

    return !base_strcasecmp(dot, ".EXE") || !base_strcasecmp(dot, ".COM");
}

/** Copies a value into a field of @p size bytes, cut short if needed. */
static void copy_value(char *field, size_t size, const char *value, size_t length)
{
    if(length >= size) length = size - 1;

    base_memcpy(field, value, length);
    field[length] = '\0';
}

/**
 * Loads time zone @p name, IANA's, as Europe/Madrid, from \\DOS64\\ZONEINFO on the boot drive, and makes it the
 * clock's: false when the name is not a zone of the database.
 */
static bool load_zone(const char *name, size_t length)
{
    char path[160];
    int n = base_snprintf(path, sizeof(path), "%c:\\DOS64\\ZONEINFO\\", 'A' + (drives_boot() >= 0 ? drives_boot() : 2));

    if(!length || length >= TZ_NAME || (size_t)n + length >= sizeof(path)) return false;

    // Letters, digits, "-", "+", "_" and "/" between the parts, which are directories; no ".." to leave ZONEINFO.
    for(size_t i = 0; i < length; i++)
    {
        char c  = name[i];
        bool ok = (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-' || c == '+' ||
                  c == '_' || (c == '/' && i && i + 1 < length && name[i + 1] != '/');

        if(!ok) return false;

        path[n++] = c == '/' ? '\\' : c;
    }

    path[n] = '\0';

    size_t   size = 64 * 1024, read = 0;
    uint8_t *data = kmalloc(size);
    tz_zone *zone = kmalloc(sizeof(*zone));
    char     text[TZ_NAME];
    bool     ok = false;

    copy_value(text, sizeof(text), name, length);

    if(data && zone && vfs_read_file(path, data, size, &read) == FS_OK && read < size &&
       tz_load(zone, text, data, read))
    {
        clock_set_zone(zone);
        ok = true;
    }
    else
        klog("clock", "TZ=%s: no such zone in %s", text, path);

    kfree(zone);
    kfree(data);
    return ok;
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
    con_print_utf8(text);
    con_print("\r\n");
}

static void error_at(const config_line *line) { say("Error in CONFIG.SYS line %u", line->number); }

/** SWITCHES=: /F, /N, /K, /E and /W, with or without blanks between them. False for anything else. */
static bool parse_switches(const config_line *line)
{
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
                return false;
        }
    }

    return true;
}

#define KEY_F5_SCAN      0x3F
#define KEY_F8_SCAN      0x42
#define ESCAPE_CHARACTER 0x1B
#define START_WAIT       2000  ///< Milliseconds "Starting DOS64..." waits for F5 or F8, as MS-DOS did.

/** F8 or a ? asks before lines; Esc answers yes to all the rest, and F5 bypasses the rest. */
static bool confirm_each;

static bool     country_given;  ///< A COUNTRY line was carried out.
static unsigned country_line;

/** The country selected before the lines are carried out (D062), to know whether the walk left it as it is. */
static struct
{
    bool     done;
    uint16_t country, code_page;
    char     file[sizeof(settings.country_file)];
} selected;

/** DR-DOS's TIMEOUT: seconds ? prompts and SWITCH wait before taking their default, or 0 to wait for ever. */
static unsigned timeout_seconds;

/** The next key, or 0 when TIMEOUT runs out first. */
static uint16_t read_key(void)
{
    uint64_t until = timeout_seconds ? timer_ticks() + timeout_seconds * 1000ULL : 0;
    uint16_t word;

    // A question about CONFIG.SYS's lines needs them seen (D271).
    screen_logo_hide();
    screen_flush();

    while(!keyboard_read(&word))
    {
        if(until && timer_ticks() >= until) return 0;

        kernel_wait();
    }

    return word;
}

typedef enum
{
    ANSWER_YES,
    ANSWER_NO,
    ANSWER_BYPASS
} answer;

/** Asks whether to carry out a line: "DEVICE=X.SYS [Y,N]?", or DR-DOS's own prompt text. */
static answer ask(const config_line *line)
{
    char text[200];

    if(line->prompt)
        base_snprintf(text, sizeof(text), "%.*s (Y/N)? ", (int)line->prompt_length, line->prompt);
    else
        base_snprintf(text, sizeof(text), "%.*s=%.*s [Y,N]? ", (int)line->name_length, line->name,
                      (int)line->value_length, line->value);

    con_print_utf8(text);

    for(;;)
    {
        // When TIMEOUT runs out, the line is carried out, as it was written to be.
        uint16_t word      = read_key();
        uint8_t  character = word ? (uint8_t)(word & ~0x20) : 'Y', scan = (uint8_t)(word >> 8);

        if(character == 'Y' || (uint8_t)word == ESCAPE_CHARACTER)
        {
            con_print("Y\r\n");

            if((uint8_t)word == ESCAPE_CHARACTER) confirm_each = false;

            return ANSWER_YES;
        }

        if(character == 'N')
        {
            con_print("N\r\n");
            return ANSWER_NO;
        }

        if(scan == KEY_F5_SCAN)
        {
            con_print("\r\n");
            return ANSWER_BYPASS;
        }
    }
}

/** "Starting DOS64...": waits for F5 or F8, unless SWITCHES=/N; with /F it only looks at what was already typed. */
static int wait_for_start_keys(void)
{
    if(settings.switches & DOS64_SWITCH_N) return DOS64_START_NORMAL;

    con_print("Starting DOS64...\r\n\r\n");

    uint64_t until = timer_ticks() + (settings.switches & DOS64_SWITCH_F ? 0 : START_WAIT);

    do
    {
        uint16_t word;

        while(keyboard_read(&word))
        {
            if((word >> 8) == KEY_F5_SCAN) return DOS64_START_BYPASS;
            if((word >> 8) == KEY_F8_SCAN) return DOS64_START_CONFIRM;
        }

        kernel_wait();
    } while(timer_ticks() < until);

    return DOS64_START_NORMAL;
}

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

    if(confirm_each || line->ask)
    {
        answer reply = ask(line);

        if(reply == ANSWER_BYPASS)
        {
            say("DOS64 is bypassing the rest of your CONFIG.SYS and AUTOEXEC.BAT files.");
            settings.start = DOS64_START_BYPASS;
            return false;
        }

        if(reply == ANSWER_NO) return true;
    }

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
            unsigned    country, code_page;
            const char *file;
            size_t      file_length;

            if(!config_parse_country(line, &country, &code_page, &file, &file_length))
            {
                error_at(line);
                break;
            }

            settings.country   = (uint16_t)country;
            settings.code_page = (uint16_t)code_page;
            country_given      = true;
            country_line       = line->number;
            copy_value(settings.country_file, sizeof(settings.country_file), file, file_length);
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
            if(!parse_switches(line)) error_at(line);

            break;
        case CONFIG_TZ:
            // A zone of IANA's database, from \\DOS64\\ZONEINFO (D255).
            if(!load_zone(line->value, line->value_length))
            {
                error_at(line);
                break;
            }

            copy_value(settings.time_zone, sizeof(settings.time_zone), line->value, line->value_length);

            // C programs find the zone's rules in TZ, as DOS's compilers' libraries looked for them.
            if(clock_zone()->footer_text[0] && !process_set_initial_variable("TZ", 2, clock_zone()->footer_text,
                                                                             base_strlen(clock_zone()->footer_text)))
                say("Out of environment space");

            break;
        case CONFIG_MOUSE:
        {
            // The mouse's speed, which a reset keeps (D272).
            config_mouse_settings settings;

            if(!config_mouse(line, &settings))
            {
                error_at(line);
                break;
            }

            mouse_state *m = mouse_begin();

            mouse_set_sensitivity(m, settings.across ? (int32_t)settings.across : m->sensitivity_x,
                                  settings.down ? (int32_t)settings.down : m->sensitivity_y,
                                  settings.threshold ? (int32_t)settings.threshold : m->sensitivity_double);

            if(settings.profile) mouse_select_profile(m, (int32_t)settings.profile);

            mouse_end();
            break;
        }
        case CONFIG_HOSTNAME:
        {
            char name[sizeof(host_name)];

            if(!config_host_name(line, name, sizeof(name)))
                error_at(line);
            else
                base_strlcpy(host_name, name, sizeof(host_name));

            break;
        }
        case CONFIG_POWERSAVE:
        {
            // The power timers, in minutes (D406).
            config_powersave_settings minutes;

            if(!config_powersave(line, &minutes))
            {
                error_at(line);
                break;
            }

            power_timer_settings seconds = {minutes.disk * 60, minutes.monitor * 60, minutes.sleep * 60,
                                            minutes.off * 60};

            if(!power_timers_configure(&seconds)) error_at(line);

            break;
        }
        case CONFIG_RTC:
            if(config_name_is(line->value, line->value_length, "UTC"))
                clock_set_rtc_utc(true);
            else if(config_name_is(line->value, line->value_length, "LOCAL"))
                clock_set_rtc_utc(false);
            else
                error_at(line);

            break;
        case CONFIG_DEVICE:
        case CONFIG_IFS:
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

            // A program, rather than a driver: DOS64's HIMEM, EMM386 and DPMS configure the VDM, and run with the
            // INSTALL lines.
            if(line->directive == CONFIG_DEVICE && is_program(path))
            {
                if(install_count == INSTALL_MAX)
                    error_at(line);
                else
                {
                    copy_value(installs[install_count].line, sizeof(installs[0].line), line->value, line->value_length);
                    installs[install_count++].number = line->number;
                }

                break;
            }

            // IFS= loads file system drivers, DEVICE= the others (D392).
            int64_t loaded = -DOS64_E_FILE_NOT_FOUND;

            if(path_length && vfs_resolve(path, &drive, canonical, sizeof(canonical)) == FS_OK)
                loaded = driver_load(canonical, arguments, line->directive == CONFIG_IFS ? DRIVER_FSD : DRIVER_DEVICE);

            // A driver that refused its command line: that is all that is said, with the line's number (D279).
            if(loaded == -DOS64_E_INVALID_PARAMETER)
            {
                klog("config", "CONFIG.SYS line %u: unknown or incorrect parameter in command line", line->number);
                say("Unknown or incorrect parameter in command line, CONFIG.SYS line %u", line->number);
            }
            else if(loaded != 0)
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
        case CONFIG_ECHO:
        {
            char text[256];

            copy_value(text, sizeof(text), line->value, line->value_length);
            con_print_utf8(text);
            con_print("\r\n");
            break;
        }
        case CONFIG_CLS:
            screen_clear(SCREEN_DEFAULT_ATTRIBUTE);
            break;
        case CONFIG_CPOS:
        {
            // CPOS row,column, from 1.
            unsigned row = 0, column = 0;
            size_t   i = 0;

            while(i < line->value_length && line->value[i] >= '0' && line->value[i] <= '9')
                row = row * 10 + (unsigned)(line->value[i++] - '0');

            while(i < line->value_length && (line->value[i] == ',' || line->value[i] == ' ')) i++;

            while(i < line->value_length && line->value[i] >= '0' && line->value[i] <= '9')
                column = column * 10 + (unsigned)(line->value[i++] - '0');

            if(!row || !column || row > screen_rows() || column > screen_columns())
                error_at(line);
            else
                screen_set_cursor(column - 1, row - 1);

            break;
        }
        case CONFIG_TIMEOUT:
            if(!config_number(line, &number) || number > 3600)
                error_at(line);
            else
                timeout_seconds = number;

            break;
        case CONFIG_LABEL:
        case CONFIG_GOTO:
        case CONFIG_GOSUB:
        case CONFIG_RETURN:
        case CONFIG_EXIT:
        case CONFIG_SWITCH:
            // Only the walk itself follows these; in an INCLUDEd block they are passed over.
            break;
        case CONFIG_CHAIN:
        {
            // DR-DOS's: the rest is another file's, when there is one; without it, this one goes on (D244).
            char     path[sizeof(chained)];
            fs_entry entry;

            copy_value(path, sizeof(path), line->value, line->value_length);

            if(!line->value_length)
                error_at(line);
            else if(vfs_lookup(path, &entry) == FS_OK && !(entry.attributes & FS_ATTR_DIRECTORY))
            {
                base_strlcpy(chained, path, sizeof(chained));
                return false;
            }
            else
                klog("config", "line %u: CHAIN to %s, which is not there", line->number, path);

            break;
        }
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

/** DR-DOS's SWITCH: a key from 1 to the number of labels; Enter, or TIMEOUT running out, picks the first. */
static unsigned choose(void *context, const config_line *line, unsigned options)
{
    (void)context;
    (void)line;

    for(;;)
    {
        uint16_t word      = read_key();
        uint8_t  character = (uint8_t)word;

        if(!word || character == '\r') return 1;

        if(character >= '1' && character <= '9' && (unsigned)(character - '0') <= options)
        {
            char echo[4] = {(char)character, '\r', '\n', '\0'};

            con_print(echo);
            return (unsigned)(character - '0');
        }
    }
}

static int64_t sys_host_name(syscall_frame *frame)
{
    size_t length = base_strlen(host_name);

    if(SYSCALL_ARG1(frame) <= length) return SYSCALL_ERROR(DOS64_E_INVALID_PARAMETER);

    int64_t r = user_write((void *)SYSCALL_ARG0(frame), host_name, length + 1);

    return r < 0 ? r : (int64_t)length;
}

/**
 * dos64_config_info's size before the call took the caller's (D389): a caller whose size is smaller, as COMMAND's 0
 * was, gets this much, which every program built before has room for. Growing the structure leaves this as it is.
 */
#define CONFIG_INFO_FIRST_SIZE 404

_Static_assert(sizeof(dos64_config_info) >= CONFIG_INFO_FIRST_SIZE, "dos64_config_info only grows");

static int64_t sys_config_info(syscall_frame *frame)
{
    uint32_t size;
    int64_t  r = user_read(&size, (const void *)SYSCALL_ARG0(frame), sizeof(size));

    if(r < 0) return r;

    settings.files      = (uint16_t)sft_size();
    settings.buffers    = (uint16_t)bcache_size();
    settings.last_drive = (uint8_t)drive_last();

    settings.break_on = break_is_on();

    // As much as the caller's structure holds, and never less than the first one's; its size field says the kernel's.
    if(size < CONFIG_INFO_FIRST_SIZE) size = CONFIG_INFO_FIRST_SIZE;

    return user_write((void *)SYSCALL_ARG0(frame), &settings, size < sizeof(settings) ? size : sizeof(settings));
}

/** Reads a CONFIG.SYS file, or gives NULL when there is none. */
static char *read_config_file(const char *path, size_t *length)
{
    fs_entry entry;

    if(vfs_lookup(path, &entry) != FS_OK || entry.size == 0 || entry.size > CONFIG_MAX_BYTES)
    {
        klog("config", "no %s", path);
        return NULL;
    }

    char *text = kmalloc((size_t)entry.size);

    if(!text || vfs_read_file(path, text, (size_t)entry.size, length) != FS_OK)
    {
        say("Cannot read %s", path);
        kfree(text);
        return NULL;
    }

    klog("config", "%s, %u bytes", path, (unsigned)*length);

    return text;
}

/** Reads \\CONFIG.SYS from the boot drive, or gives NULL when there is none. */
static char *read_config(size_t *length)
{
    int boot = drives_boot();

    if(boot < 0) return NULL;

    char path[] = "?:\\CONFIG.SYS";

    path[0] = (char)('A' + boot);
    return read_config_file(path, length);
}

/**
 * Selects the country of a COUNTRY line before any line is carried out, as MS-DOS carried COUNTRY out before loading
 * drivers, so that short names are read in its code page from the first DEVICE line (D052, D062); not when the line is
 * to be confirmed, when it is selected after the walk as before. Without a line, a country selected before goes back
 * to the United States.
 */
static void select_early(const config_line *line)
{
    unsigned    country = 0, code_page = 0;
    const char *file;
    size_t      file_length;
    char        path[sizeof(settings.country_file)];

    if(line && (confirm_each || line->ask || !config_parse_country(line, &country, &code_page, &file, &file_length)))
        return;

    if(!line)
    {
        if(selected.done) nls_startup(1, 0, NULL, false);

        selected.done = false;
        return;
    }

    copy_value(path, sizeof(path), file, file_length);

    if(selected.done && selected.country == country && selected.code_page == code_page &&
       !base_strcmp(selected.file, path))
        return;

    selected.done = nls_startup((uint16_t)country, (uint16_t)code_page, path, true);

    if(!selected.done)
    {
        // Tried again, and its error told, after the walk: the file may be on a drive a DEVICE line adds.
        nls_startup(1, 0, NULL, false);
        return;
    }

    selected.country   = (uint16_t)country;
    selected.code_page = (uint16_t)code_page;
    base_strlcpy(selected.file, path, sizeof(selected.file));
}

/**
 * CONFIG.SYS as UTF-8 (D062): its lines that are not UTF-8 are read in the code page of the COUNTRY line that applies
 * when @p chosen is the menu item picked, or NULL before the menu, found in @p search, which is CONFIG.SYS as it is or
 * as last read; 437 without one. That country is selected now, unless it is to be confirmed. NULL without memory.
 */
static char *read_lines(const char *raw, size_t raw_length, const char *search, size_t search_length,
                        const char *chosen, size_t *length)
{
    config_line line;
    uint16_t    code_page = 437;

    if(config_country(search, search_length, chosen, &line))
    {
        unsigned    country, given;
        const char *file;
        size_t      file_length;
        char        path[sizeof(settings.country_file)];

        select_early(&line);

        if(config_parse_country(&line, &country, &given, &file, &file_length))
        {
            copy_value(path, sizeof(path), file, file_length);
            code_page = nls_country_codepage((uint16_t)country, (uint16_t)given, path);
        }

        if(!code_page) code_page = 437;
    }
    else
        select_early(NULL);

    char *text = kmalloc(raw_length * 3 + 1);

    if(!text) return NULL;

    *length = config_to_utf8(raw, raw_length, nls_codepage_find(code_page), text);
    klog("config", "lines not in UTF-8 read in code page %u", code_page);

    return text;
}

void startup_config(void)
{
    syscall_register(DOS64_SYS_CONFIG_INFO, sys_config_info);
    syscall_register(DOS64_SYS_HOST_NAME, sys_host_name);

    size_t      raw_length = 0, length = 0;
    char       *raw  = read_config(&raw_length);
    char       *text = NULL;
    config_line line;

    // SWITCHES decides whether F5 and F8 work, so it is looked for first, in any block.
    if(raw && config_find(raw, raw_length, CONFIG_SWITCHES, &line)) parse_switches(&line);

    int start = wait_for_start_keys();

    if(start == DOS64_START_CONFIRM) say("DOS64 will prompt you to confirm each CONFIG.SYS command.");

    confirm_each = start == DOS64_START_CONFIRM;

    // The menu's texts are read in the code page of the COUNTRY line that applies whatever item is chosen.
    if(raw && start != DOS64_START_BYPASS) text = read_lines(raw, raw_length, raw, raw_length, NULL, &length);

    // With a menu, the item chosen picks the blocks that apply, and becomes %CONFIG%; F5 and F8 work there too.
    if(text && bootmenu_choose(text, length, settings.config, sizeof(settings.config),
                               !(settings.switches & DOS64_SWITCH_N), &start))
    {
        confirm_each = start == DOS64_START_CONFIRM;

        if(settings.config[0])
        {
            process_set_initial_variable("CONFIG", 6, settings.config, base_strlen(settings.config));

            // The other lines, in the code page of the COUNTRY line the item chosen brings.
            if(start != DOS64_START_BYPASS)
            {
                size_t chosen_length = 0;
                char  *chosen        = read_lines(raw, raw_length, text, length, settings.config, &chosen_length);

                kfree(text);
                text   = chosen;
                length = chosen_length;
            }
        }
    }

    kfree(raw);
    settings.start = (uint8_t)start;

    if(start == DOS64_START_BYPASS)
    {
        say("DOS64 is bypassing your CONFIG.SYS and AUTOEXEC.BAT files.");
        kfree(text);
        nls_startup(1, 0, NULL, false);
        return;
    }

    // The computer's name is known before the first DEVICE line, whose network card asks DHCP for an address with it.
    if(text && config_last(text, length, settings.config[0] ? settings.config : NULL, CONFIG_HOSTNAME, &line) &&
       !confirm_each && !line.ask)
    {
        char name[sizeof(host_name)];

        if(config_host_name(&line, name, sizeof(name))) base_strlcpy(host_name, name, sizeof(host_name));
    }

    if(text) config_walk_with(text, length, settings.config[0] ? settings.config : NULL, apply, choose, NULL);

    kfree(text);

    // CHAIN: another file's lines, with the menu item chosen, and those it chains to, a few deep (D244).
    for(int depth = 0; chained[0] && depth < CHAIN_DEPTH && settings.start != DOS64_START_BYPASS; depth++)
    {
        char path[sizeof(chained)];

        base_strlcpy(path, chained, sizeof(path));
        chained[0] = '\0';
        raw        = read_config_file(path, &raw_length);
        text = raw ? read_lines(raw, raw_length, raw, raw_length, settings.config[0] ? settings.config : NULL, &length)
                   : NULL;

        kfree(raw);

        if(text) config_walk_with(text, length, settings.config[0] ? settings.config : NULL, apply, choose, NULL);

        kfree(text);
    }

    // A country not selected before the lines, or another one, comes after the whole file, before INSTALL=NLSFUNC.
    bool same = selected.done && country_given && settings.country == selected.country &&
                settings.code_page == selected.code_page && !base_strcmp(settings.country_file, selected.file);

    if(!same && !nls_startup(settings.country, settings.code_page, settings.country_file, country_given))
    {
        say("Invalid country code or code page");
        say("Error in CONFIG.SYS line %u", country_line);
    }

    // The partitions of other systems are offered to the FSDs IFS= loaded, and the further instances of those FSDs are
    // polled with the volumes their earlier ones take, so that their drives have letters before the first program runs
    // (D392).
    vfs_mount_other_systems(NULL);

    if(ifs_any_further_instances()) vfs_mount_instances();

    // F5 during the confirmation bypasses what is left, INSTALL lines included.
    if(settings.start != DOS64_START_BYPASS) run_installs();
}

const char *startup_host_name(void) { return host_name; }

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
    // They can tell they run at start-up, as LOGIN must (D243).
    settings.starting = 1;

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

    settings.starting = 0;
}

/**
 * Asks for the command interpreter to start instead, as DOS did after "Bad or missing Command Interpreter", until a
 * line is typed: it takes SHELL='s place, a program and its switches.
 */
static void ask_shell(void)
{
    for(;;)
    {
        con_print("Type the command interpreter to start, such as C:\\COMMAND.COM /P:\r\n");

        int length = con_read_line(settings.shell, sizeof(settings.shell) - 1, true);

        con_print("\r\n");

        if(length <= 0) continue;

        settings.shell[length] = '\0';

        size_t blanks = 0;

        while(settings.shell[blanks] == ' ' || settings.shell[blanks] == '\t') blanks++;

        if(!settings.shell[blanks]) continue;

        base_memmove(settings.shell, settings.shell + blanks, (size_t)length - blanks + 1);
        klog("config", "shell typed: %s", settings.shell);

        return;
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

    for(;;)
    {
        const char *arguments = split_command(settings.shell, program, sizeof(program));

        klog("config", "shell: %s", settings.shell);

        int64_t result = exec_run(program, arguments, NULL);

        if(result < 0)
            say("Bad or missing Command Interpreter: %s", program);
        else
            say("The command interpreter ended");

        ask_shell();
    }
}