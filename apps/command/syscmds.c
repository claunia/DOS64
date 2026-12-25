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
 * @file syscmds.c
 * @brief COMMAND.COM's system commands: ?, BEEP, BREAK, CHCP, CLS, COLOR, CTTY, DATE, TIME, TIMER, DELAY, VERIFY, VOL,
 * FREE, MEMORY, TRUENAME, REBOOT and VER.
 *
 * BEEP sounds the PC speaker and waits as long as each beep lasts. CHCP changes the code page through the kernel, once
 * NLSFUNC is installed; DATE and TIME show and read dates the country's way.
 */

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <dos64.h>
#include <ioctl.h>
#include <shell/colors.h>
#include <shell/functions.h>

#include "command.h"

static const char *const day_names[]   = {"Sun", "Mon", "Tue", "Wed", "Thu", "Fri", "Sat"};
static const char *const month_names[] = {"Jan", "Feb", "Mar", "Apr", "May", "Jun",
                                          "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"};

/** Whether the switch /@p letter is among the arguments. */
static bool has_option(const char *arguments, char letter)
{
    for(const char *p = arguments; (p = strchr(p, '/')); p++)
        if(toupper((unsigned char)p[1]) == letter) return true;

    return false;
}

static const char *skip_blanks(const char *text)
{
    while(*text == ' ' || *text == '\t') text++;

    return text;
}

/** ON or OFF; -1 when neither. */
static int on_off(const char *text)
{
    text = skip_blanks(text);

    if(!dos64_strnicmp(text, "ON", 2) && !text[2 + strspn(text + 2, " \t")]) return 1;
    if(!dos64_strnicmp(text, "OFF", 3) && !text[3 + strspn(text + 3, " \t")]) return 0;

    return -1;
}

// ----- ?

static int by_name(const void *a, const void *b)
{ return dos64_stricmp(*(const char *const *)a, *(const char *const *)b); }

static int cmd_question(const char *arguments)
{
    arguments = skip_blanks(arguments);

    // ? "prompt" command: asks first.
    if(*arguments == '"')
    {
        const char *close = strchr(arguments + 1, '"');

        if(!close)
        {
            err_print("No closing quote\n");
            return 1;
        }

        char question[LINE_MAX_BYTES];

        snprintf(question, sizeof(question), "%.*s", (int)(close - arguments - 1), arguments + 1);

        return prompt_choice(question, "YN") == 'Y' ? run_expanded(skip_blanks(close + 1)) : 0;
    }

    const char *names[512];
    size_t      count = builtin_names(names, 512), width = 0;

    qsort(names, count, sizeof(names[0]), by_name);

    for(size_t i = 0; i < count; i++)
        if(strlen(names[i]) > width) width = strlen(names[i]);

    size_t columns = 80 / (width + 2), at = 0;

    for(size_t i = 0; i < count; i++)
    {
        out_print("%-*s", (int)(width + 2), names[i]);

        if(++at == columns || i + 1 == count)
        {
            out_print("\n");
            at = 0;
        }
    }

    return 0;
}

// ----- BEEP, BREAK, VERIFY, CHCP

static int cmd_beep(const char *arguments)
{
    long values[64];
    int  count = 0;

    for(const char *p = arguments; *p && count < 64;)
    {
        char *end;
        long  n = strtol(p, &end, 10);

        if(end == p)
        {
            if(*p == ' ' || *p == '\t' || *p == ',')
            {
                p++;
                continue;
            }

            err_print("Invalid parameter \"%s\"\n", p);
            return 1;
        }

        values[count++] = n;
        p               = end;
    }

    if(!count)
    {
        values[count++] = (long)shell.beep_frequency;
        values[count++] = (long)shell.beep_length;
    }

    // Each pair: a frequency, and a length in eighteenths of a second; below 20 Hz, a pause.
    for(int i = 0; i < count && !break_check(); i += 2)
    {
        long     length = i + 1 < count ? values[i + 1] : (long)shell.beep_length;
        uint64_t ms     = (uint64_t)(length > 0 ? length : 0) * 55;

        dos64_beep(values[i] >= 20 ? (unsigned)values[i] : 0, (unsigned)ms);
        dos64_sleep(ms);
    }

    dos64_beep(0, 0);

    return 0;
}

static int cmd_break(const char *arguments)
{
    int wanted = on_off(arguments);

    if(*skip_blanks(arguments) && wanted < 0)
    {
        err_print("Invalid parameter \"%s\"\n", arguments);
        return 1;
    }

    if(wanted >= 0)
        dos64_set_break(wanted);
    else
        out_print("BREAK is %s\n", dos64_set_break(-1) ? "ON" : "OFF");

    return 0;
}

static bool verify_on;

static int cmd_verify(const char *arguments)
{
    int wanted = on_off(arguments);

    if(*skip_blanks(arguments) && wanted < 0)
    {
        err_print("Invalid parameter \"%s\"\n", arguments);
        return 1;
    }

    if(wanted >= 0)
        verify_on = wanted;
    else
        out_print("VERIFY is %s\n", verify_on ? "ON" : "OFF");

    return 0;
}

static unsigned code_page(void)
{
    int64_t active = dos64_syscall(DOS64_SYS_NLS_GET_CODEPAGE, 0, 0, 0, 0, 0, 0);

    return active > 0 ? (unsigned)active : 437;
}

void nls_error(int64_t status, const char *what, unsigned number)
{
    switch(-status)
    {
        case DOS64_E_INVALID_FUNCTION:
            err_print("NLSFUNC not installed\n");
            break;
        case DOS64_E_FILE_NOT_FOUND:
        case DOS64_E_PATH_NOT_FOUND:
        case DOS64_E_BAD_FORMAT:
            err_print("Cannot open specified country information file\n");
            break;
        case DOS64_E_NOT_SUPPORTED:
            err_print("Code page %u not prepared for all devices\n", number);
            break;
        default:
            err_print("Invalid %s \"%u\"\n", what, number);
            break;
    }
}

static int cmd_chcp(const char *arguments)
{
    arguments = skip_blanks(arguments);

    if(!*arguments)
    {
        out_print("Active code page: %u\n", code_page());
        return 0;
    }

    char    *end;
    unsigned wanted = (unsigned)strtoul(arguments, &end, 10);

    if(*skip_blanks(end) || !wanted || wanted > 0xFFFF)
    {
        err_print("Invalid code page \"%s\"\n", arguments);
        return 1;
    }

    int64_t status = dos64_syscall(DOS64_SYS_NLS_SET_CODEPAGE, wanted, 0, 0, 0, 0, 0);

    if(status < 0)
    {
        nls_error(status, "code page", wanted);
        return 1;
    }

    return 0;
}

// ----- CLS and COLOR

static void border(const shell_colors *colors)
{
    // The border is the overscan of text modes, which DOS64's display has not got: nothing to colour.
    (void)colors;
}

static int cmd_cls(const char *arguments)
{
    arguments = skip_blanks(arguments);

    shell_colors colors;
    size_t       used;

    if(*arguments)
    {
        if(!shell_parse_colors(arguments, &colors, &used) || arguments[used])
        {
            err_print("Invalid color \"%s\"\n", arguments);
            return 1;
        }

        dos64_console_attribute(colors.attribute);
        border(&colors);
    }

    uint8_t    attribute = (uint8_t)dos64_console_attribute(-1);
    dos64_rect all       = {0, 0, 0xFFFF, 0xFFFF};

    dos64_video_scroll(&all, 0, attribute);
    dos64_video_set_cursor(0, 0, 0);

    return 0;
}

static int cmd_color(const char *arguments)
{
    shell_colors colors;
    size_t       used;

    arguments = skip_blanks(arguments);

    if(!shell_parse_colors(arguments, &colors, &used) || arguments[used])
    {
        err_print("Invalid color \"%s\"\n", arguments);
        return 1;
    }

    dos64_console_attribute(colors.attribute);
    border(&colors);

    // Without ANSI, COLOR colours what the screen shows too.
    dos64_video_mode mode;
    unsigned         columns = 80, rows = 25;

    if(dos64_video_get_mode(&mode) >= 0 && mode.columns && mode.rows)
    {
        columns = mode.columns;
        rows    = mode.rows;
    }

    uint16_t *cells = malloc(sizeof(uint16_t) * columns);

    for(unsigned r = 0; cells && r < rows; r++)
        if(dos64_video_read_cells(r, 0, cells, columns) >= 0)
        {
            for(unsigned c = 0; c < columns; c++) cells[c] = (uint16_t)((cells[c] & 0xFF) | colors.attribute << 8);

            dos64_video_write_cells(r, 0, cells, columns);
        }

    free(cells);
    return 0;
}

// ----- CTTY

static int cmd_ctty(const char *arguments)
{
    char  storage[PATH_BYTES];
    char *argv[1];

    if(!split_arguments(arguments, storage, sizeof(storage), argv, 1, true))
    {
        err_print("Required parameter missing\n");
        return 1;
    }

    int fd = dos64_open(argv[0], DOS64_OPEN_READ_WRITE, 0);

    if(fd < 0 || !(dos64_ioctl(fd, DOS64_IOCTL_GET_INFO, 0) & DOS64_DEVICE_CHAR))
    {
        if(fd >= 0) dos64_close(fd);

        err_print("Invalid device \"%s\"\n", argv[0]);
        return 1;
    }

    // The shell's standard input, output and errors all go to the device.
    dos64_redirect(fd, 0);
    dos64_redirect(fd, 1);
    dos64_redirect(fd, 2);
    dos64_close(fd);

    return 0;
}

// ----- DATE and TIME

static void show_date_time(const dos64_time *t)
{
    int  weekday = (int)((shell_days(t->year, t->month, t->day) % 7 + 11) % 7);
    char time[16];

    format_time(t->hour, t->minute, t->second, true, time, sizeof(time));
    out_print("%s  %s %u, %u  %s\n", day_names[weekday], month_names[(t->month + 11) % 12], t->day, t->year, time);
}

static bool set_date(const char *text)
{
    dos64_time t;
    int        year, month, day;

    // In the country's order, which country() gives the date functions.
    country();

    if(!shell_parse_date(text, &year, &month, &day) || dos64_get_time(&t) < 0)
    {
        err_print("Invalid date \"%s\"\n", text);
        return false;
    }

    t.year  = (uint16_t)year;
    t.month = (uint8_t)month;
    t.day   = (uint8_t)day;

    return dos64_set_time(&t) >= 0;
}

static bool set_time(const char *text)
{
    dos64_time  t;
    long        parts[3] = {0, 0, 0};
    int         n        = 0;
    const char *p        = skip_blanks(text);
    char        own      = country()->info.time_separator[0];

    while(n < 3 && isdigit((unsigned char)*p))
    {
        parts[n++] = strtol(p, (char **)&p, 10);

        if(*p != ':' && *p != '.' && (!own || *p != own)) break;

        p++;
    }

    p = skip_blanks(p);

    // a, am, p or pm: twelve-hour time.
    if(tolower((unsigned char)*p) == 'p' && parts[0] < 12) parts[0] += 12;
    if(tolower((unsigned char)*p) == 'a' && parts[0] == 12) parts[0] = 0;

    if(*p && tolower((unsigned char)*p) != 'a' && tolower((unsigned char)*p) != 'p') n = 0;

    if(!n || parts[0] > 23 || parts[1] > 59 || parts[2] > 59 || dos64_get_time(&t) < 0)
    {
        err_print("Invalid time \"%s\"\n", text);
        return false;
    }

    t.hour       = (uint8_t)parts[0];
    t.minute     = (uint8_t)parts[1];
    t.second     = (uint8_t)parts[2];
    t.hundredths = 0;

    return dos64_set_time(&t) >= 0;
}

/** DATE and TIME: with a value, sets it; without, shows the date and time and asks for a new one, unless /T. */
static int date_or_time(const char *arguments, bool date)
{
    dos64_time t;

    arguments = skip_blanks(arguments);

    bool show_only = !dos64_strnicmp(arguments, "/T", 2);

    if(show_only) arguments = skip_blanks(arguments + 2);

    if(*arguments) return (date ? set_date(arguments) : set_time(arguments)) ? 0 : 1;

    if(dos64_get_time(&t) >= 0) show_date_time(&t);

    if(show_only) return 0;

    char line[64], pattern[16];
    char separator = country()->info.time_separator[0] ? country()->info.time_separator[0] : ':';

    if(date)
        date_pattern(pattern, sizeof(pattern));
    else
        snprintf(pattern, sizeof(pattern), "hh%cmm%css", separator, separator);

    out_print(date ? "\nNew date (%s): " : "\nNew time (%s): ", pattern);

    if(!read_input_line("", line, sizeof(line)) || !*skip_blanks(line)) return 0;

    return (date ? set_date(line) : set_time(line)) ? 0 : 1;
}

static int cmd_date(const char *arguments) { return date_or_time(arguments, true); }

static int cmd_time(const char *arguments) { return date_or_time(arguments, false); }

// ----- TIMER and DELAY

typedef struct
{
    bool    running;
    int64_t started;
} stopwatch;

static stopwatch timers[3];

static void elapsed_text(int64_t milliseconds, char *out, size_t size)
{
    snprintf(out, size, "%lld:%02lld:%02lld.%02lld", (long long)(milliseconds / 3600000),
             (long long)(milliseconds / 60000 % 60), (long long)(milliseconds / 1000 % 60),
             (long long)(milliseconds / 10 % 100));
}

bool timer_split(int number, char *out, size_t size)
{
    if(number < 1 || number > 3) return false;

    elapsed_text(timers[number - 1].running ? dos64_ticks() - timers[number - 1].started : 0, out, size);
    return true;
}

static int cmd_timer(const char *arguments)
{
    int  number = 1;
    bool split = false, restart = false;

    for(const char *p = skip_blanks(arguments); *p; p = skip_blanks(p))
    {
        // Each argument is two characters, then a blank, the end or another switch.
        bool whole = p[1] && (!p[2] || p[2] == ' ' || p[2] == '\t' || p[2] == '/');

        if(whole && *p == '/' && p[1] >= '1' && p[1] <= '3')
            number = p[1] - '0';
        else if(whole && *p == '/' && toupper((unsigned char)p[1]) == 'S')
            split = true;
        else if(whole && !dos64_strnicmp(p, "ON", 2))
            restart = true;
        else
        {
            err_print("Invalid parameter \"%s\"\n", p);
            return 1;
        }

        p += 2;
    }

    dos64_time t;
    char       now[16] = "", elapsed[32];

    if(dos64_get_time(&t) >= 0) snprintf(now, sizeof(now), "%2u:%02u:%02u", t.hour, t.minute, t.second);

    stopwatch *timer = &timers[number - 1];

    if(split)
    {
        timer_split(number, elapsed, sizeof(elapsed));
        out_print("Timer %d  Elapsed: %s\n", number, elapsed);
        return 0;
    }

    if(timer->running && !restart)
    {
        timer_split(number, elapsed, sizeof(elapsed));
        timer->running = false;
        out_print("Timer %d off: %s  Elapsed: %s\n", number, now, elapsed);
        return 0;
    }

    timer->running = true;
    timer->started = dos64_ticks();
    out_print("Timer %d on: %s\n", number, now);

    return 0;
}

static int cmd_delay(const char *arguments)
{
    bool milliseconds = false, by_key = false;
    long amount = 1;

    for(const char *p = skip_blanks(arguments); *p; p = skip_blanks(p))
    {
        if(*p == '/' && toupper((unsigned char)p[1]) == 'M')
            milliseconds = true;
        else if(*p == '/' && toupper((unsigned char)p[1]) == 'B')
            by_key = true;
        else if(isdigit((unsigned char)*p))
        {
            amount = strtol(p, (char **)&p, 10);
            continue;
        }
        else
        {
            err_print("Invalid parameter \"%s\"\n", p);
            return 1;
        }

        p += 2;
    }

    int64_t until = dos64_ticks() + (milliseconds ? amount : amount * 1000);

    // Ctrl-C ends it, and with /B any key.
    while(dos64_ticks() < until && !break_check())
    {
        if(by_key && dos64_console_status())
        {
            dos64_console_read(0);
            break;
        }

        int64_t left = until - dos64_ticks();

        dos64_sleep((uint64_t)(left > 50 ? 50 : left > 0 ? left : 0));
    }

    return 0;
}

// ----- VOL, FREE, MEMORY, TRUENAME

static int drive_number(const char *text)
{
    text = skip_blanks(text);

    return isalpha((unsigned char)text[0]) && text[1] == ':' ? toupper((unsigned char)text[0]) - 'A' + 1
                                                             : (int)dos64_get_drive() + 1;
}

static bool show_volume(int drive, dos64_drive_info *info)
{
    if(dos64_get_drive_info(drive, info) < 0)
    {
        err_print("Invalid drive specification \"%c:\"\n", 'A' + drive - 1);
        return false;
    }

    out_print(" Volume in drive %c is %-12s   Serial number is %04X:%04X\n", 'A' + drive - 1,
              info->label[0] ? info->label : "unlabeled", (unsigned)(info->serial >> 16),
              (unsigned)(info->serial & 0xFFFF));
    return true;
}

/** VOL and FREE: each drive named, or the current one. */
static int each_drive(const char *arguments, bool space)
{
    char  storage[LINE_MAX_BYTES];
    char *argv[26];
    int   argc = split_arguments(arguments, storage, sizeof(storage), argv, 26, true), result = 0;

    for(int i = 0; i < (argc ? argc : 1); i++)
    {
        dos64_drive_info info;
        int              drive = argc ? drive_number(argv[i]) : drive_number("");

        if(i) out_print("\n");

        if(!show_volume(drive, &info))
        {
            result = 1;
            continue;
        }

        if(space)
        {
            char               total[32], used[32], free_bytes[32];
            unsigned long long all = info.clusters * info.cluster_size, left = info.free_clusters * info.cluster_size;

            out_print("%15s bytes total disk space\n%15s bytes used\n%15s bytes free\n",
                      grouped_number(all, total, sizeof(total)), grouped_number(all - left, used, sizeof(used)),
                      grouped_number(left, free_bytes, sizeof(free_bytes)));
        }
    }

    return result;
}

static int cmd_vol(const char *arguments) { return each_drive(arguments, false); }

static int cmd_free(const char *arguments) { return each_drive(arguments, true); }

static int cmd_memory(const char *arguments)
{
    (void)arguments;

    char    number[32];
    int64_t largest     = dos64_query(NULL);
    size_t  environment = 0;

    for(int i = 0; i < env_count(); i++) environment += strlen(env_entry(i)) + 1;

    out_print("\n%15s bytes in the largest free block\n",
              grouped_number(largest > 0 ? (unsigned long long)largest : 0, number, sizeof(number)));
    out_print("\n%15s bytes total environment\n", grouped_number(environment, number, sizeof(number)));
    out_print("\n%15s lines total history\n", grouped_number(command_history()->count, number, sizeof(number)));

    return 0;
}

static int cmd_truename(const char *arguments)
{
    char        storage[PATH_BYTES], name[PATH_BYTES], shown[LISTED_BYTES];
    char       *argv[1];
    const char *path = split_arguments(arguments, storage, sizeof(storage), argv, 1, true) ? argv[0] : ".";

    if(dos64_truename(path, name, sizeof(name)) < 0)
    {
        err_print("Invalid path \"%s\"\n", listed_given_path(path, shown, sizeof(shown)));
        return 1;
    }

    // As DIR lists it: each name the code page does not spell by its alias, which can be typed and finds it.
    out_print("%s\n", listed_given_path(name, shown, sizeof(shown)));
    return 0;
}

// ----- HELP

int system_help(const char *topic)
{
    char path[PATH_BYTES];

    // COMMAND.COM has no help of its own: the system's HELP covers it.
    if(!find_program("HELP", path, sizeof(path)))
    {
        err_print("HELP is not installed\n");
        return 1;
    }

    // The program found is run as it is, whatever blanks its path has.
    return run_program(path, topic);
}

static int cmd_help(const char *arguments) { return system_help(skip_blanks(arguments)); }

// ----- REBOOT and VER

static int cmd_reboot(const char *arguments)
{
    // /C, a cold start, is what DOS64 always does; /V asks first. /P powers off, as unattended tests end.
    bool off = has_option(arguments, 'P');

    if(has_option(arguments, 'V') && prompt_choice(off ? "Confirm power off" : "Confirm system reboot", "YN") != 'Y')
        return 0;

    if(off)
        dos64_power_off();
    else
        dos64_reboot();

    err_print("%s\n", off ? "Can't power off" : "Can't reboot");
    return 1;
}

static int cmd_ver(const char *arguments)
{
    unsigned dos;
    int64_t  version = dos64_version(&dos);

    unsigned major = (unsigned)(version >> 16) & 0xFF, minor = (unsigned)(version >> 8) & 0xFF,
             patch = (unsigned)version & 0xFF;

    out_print("\nDOS64 %u.%u.%u (DOS %u.%02u) with its 4DOS-compatible COMMAND.COM\n", major, minor, patch, dos >> 8,
              dos & 0xFF);

    // /R: the revisions of the shell and the system.
    if(has_option(arguments, 'R'))
        out_print("COMMAND.COM revision %u.%u.%u, compatible with 4DOS 8.00\nDOS64 kernel revision %u.%u.%u\n", major,
                  minor, patch, major, minor, patch);

    return 0;
}

const builtin system_builtins[] = {
    {       "?", cmd_question},
    {    "BEEP",     cmd_beep},
    {   "BREAK",    cmd_break},
    {    "CHCP",     cmd_chcp},
    {     "CLS",      cmd_cls},
    {   "COLOR",    cmd_color},
    {    "CTTY",     cmd_ctty},
    {    "DATE",     cmd_date},
    {   "DELAY",    cmd_delay},
    {    "FREE",     cmd_free},
    {    "HELP",     cmd_help},
    {  "MEMORY",   cmd_memory},
    {  "REBOOT",   cmd_reboot},
    {    "TIME",     cmd_time},
    {   "TIMER",    cmd_timer},
    {"TRUENAME", cmd_truename},
    {     "VER",      cmd_ver},
    {  "VERIFY",   cmd_verify},
    {     "VOL",      cmd_vol},
    {      NULL,         NULL},
};