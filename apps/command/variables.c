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
 * @file variables.c
 * @brief COMMAND.COM's internal variables: %_cwd, %_date and the rest of 4DOS's.
 *
 * They are worked out each time they are used. A variable of the environment with the same name comes first, as in
 * 4DOS. DOS64 answers for the hardware 4DOS asked DOS and the BIOS about: a 686 with a 387, VGA colour, no DESQview,
 * Windows or swapping. Dates and times are the system's, which keeps UTC.
 */

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <unistd.h>

#include <dos64/dos64.h>

#include "command.h"

static const char *const day_names[]   = {"Sunday", "Monday", "Tuesday", "Wednesday", "Thursday", "Friday", "Saturday"};
static const char *const month_names[] = {"January", "February", "March",     "April",   "May",      "June",
                                          "July",    "August",   "September", "October", "November", "December"};
static const char *const colour_names[] = {"black", "blue", "green", "cyan", "red", "magenta", "yellow", "white"};

/** Days from 1970-01-01 to the date: the civil calendar's day count. */
static long long days_since_epoch(int year, int month, int day)
{
    year -= month <= 2;

    long long era = (year >= 0 ? year : year - 399) / 400;
    long long yoe = year - era * 400;
    long long doy = (153 * (month + (month > 2 ? -3 : 9)) + 2) / 5 + day - 1;
    long long doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;

    return era * 146097 + doe - 719468;
}

static int day_of_week(const dos64_time *t)
{ return (int)((days_since_epoch(t->year, t->month, t->day) % 7 + 11) % 7); }

static int day_of_year(const dos64_time *t)
{ return (int)(days_since_epoch(t->year, t->month, t->day) - days_since_epoch(t->year, 1, 1)) + 1; }

/** The ISO 8601 week and its year. */
static void iso_week(const dos64_time *t, int *week, int *year)
{
    int weekday = (day_of_week(t) + 6) % 7;  // Monday 0.
    int ordinal = day_of_year(t);
    int w       = (ordinal - weekday + 9) / 7;

    *year = t->year;

    if(w < 1)
    {
        dos64_time last = {(uint16_t)(t->year - 1), 12, 31, 0, 0, 0, 0};

        iso_week(&last, &w, year);
    }
    else if(w == 53)
    {
        // Week 53 is week 1 of the next year when the year ends before Thursday.
        dos64_time end         = {t->year, 12, 31, 0, 0, 0, 0};
        int        end_weekday = (day_of_week(&end) + 6) % 7;

        if(end_weekday < 3)
        {
            w     = 1;
            *year = t->year + 1;
        }
    }

    *week = w;
}

static bool now(dos64_time *t) { return dos64_get_time(t) >= 0; }

static bool cursor(unsigned *row, unsigned *column)
{
    unsigned shape;

    return dos64_video_get_cursor(0, row, column, &shape) >= 0;
}

static void screen_size(unsigned *columns, unsigned *rows)
{
    dos64_video_mode mode;

    *columns = 80;
    *rows    = 25;

    if(dos64_video_get_mode(&mode) >= 0 && mode.columns && mode.rows)
    {
        *columns = mode.columns;
        *rows    = mode.rows;
    }
}

static int attribute_at_cursor(void)
{
    unsigned row, column;
    uint16_t cell;

    if(!cursor(&row, &column) || dos64_video_read_cells(row, column, &cell, 1) < 0) return 0x07;

    return cell >> 8;
}

/** The drive letters of the drives of @p kind (0 for any), in order. */
static void drive_list(int kind, char *out, size_t size)
{
    size_t n = 0;

    out[0] = '\0';

    for(int drive = 0; drive < 26; drive++)
    {
        dos64_drive_info info;

        if(dos64_get_drive_info(drive + 1, &info) < 0 || (kind && info.kind != kind)) continue;

        n += (size_t)snprintf(out + n, size > n ? size - n : 0, "%s%c:", n ? " " : "", 'A' + drive);
    }
}

static void current_directory(char *out, size_t size)
{
    if(!getcwd(out, size)) snprintf(out, size, "%c:\\", 'A' + (int)dos64_get_drive());
}

bool internal_variable(const char *name, size_t length, char *out, size_t size)
{
    char       text[PATH_BYTES], lower[32];
    dos64_time t;

    if(length >= sizeof(lower)) return false;

    for(size_t i = 0; i < length; i++) lower[i] = (char)tolower((unsigned char)name[i]);

    lower[length] = '\0';

#define IS(x)    (!strcmp(lower, x))
#define PUT(...) (snprintf(out, size, __VA_ARGS__), true)

    // Errors.
    if(IS("?")) return PUT("%d", shell.exit_code);
    if(IS("??")) return PUT("%d", shell.ending);
    if(IS("_?")) return PUT("%d", shell.internal_code);
    if(IS("_syserr")) return PUT("%d", shell.system_error);

    // Drives and directories.
    if(IS("_cwd") || IS("_cwds") || IS("_cwp") || IS("_cwps"))
    {
        current_directory(text, sizeof(text));

        const char *path    = lower[3] == 'p' ? text + 2 : text;
        size_t      n       = strlen(path);
        bool        slashed = lower[4] == 's' && n && path[n - 1] != '\\';

        return PUT("%s%s", path, slashed ? "\\" : "");
    }

    if(IS("_disk")) return PUT("%c", 'A' + (int)dos64_get_drive());
    if(IS("_boot")) return PUT("%c", shell.boot_drive);
    if(IS("_drives") || IS("_ready"))
    {
        drive_list(0, text, sizeof(text));
        return PUT("%s", text);
    }
    if(IS("_hdrives"))
    {
        drive_list(DOS64_DRIVE_FIXED, text, sizeof(text));
        return PUT("%s", text);
    }
    if(IS("_cdroms"))
    {
        drive_list(DOS64_DRIVE_CDROM, text, sizeof(text));
        return PUT("%s", text);
    }
    if(IS("_lastdisk"))
    {
        int last = 2;

        for(int drive = 0; drive < 26; drive++)
        {
            dos64_drive_info info;

            if(dos64_get_drive_info(drive + 1, &info) >= 0) last = drive;
        }

        return PUT("%c", 'A' + last);
    }

    // Dates and times.
    if(lower[0] == '_' && strchr("dhimstuy", lower[1]) && now(&t))
    {
        int week, week_year;

        if(IS("_date")) return PUT("%02u-%02u-%02u", t.month, t.day, t.year % 100);
        if(IS("_isodate") || IS("_utcisodate")) return PUT("%04u-%02u-%02u", t.year, t.month, t.day);
        if(IS("_utcdate")) return PUT("%02u-%02u-%02u", t.month, t.day, t.year % 100);
        if(IS("_time") || IS("_utctime")) return PUT("%02u:%02u:%02u", t.hour, t.minute, t.second);
        if(IS("_datetime") || IS("_utcdatetime"))
            return PUT("%04u%02u%02u%02u%02u%02u", t.year, t.month, t.day, t.hour, t.minute, t.second);
        if(IS("_day")) return PUT("%u", t.day);
        if(IS("_month")) return PUT("%u", t.month);
        if(IS("_monthf")) return PUT("%s", month_names[(t.month + 11) % 12]);
        if(IS("_year")) return PUT("%u", t.year);
        if(IS("_hour") || IS("_utchour")) return PUT("%u", t.hour);
        if(IS("_minute") || IS("_utcminute")) return PUT("%u", t.minute);
        if(IS("_second") || IS("_utcsecond")) return PUT("%u", t.second);
        if(IS("_dow")) return PUT("%.3s", day_names[day_of_week(&t)]);
        if(IS("_dowf")) return PUT("%s", day_names[day_of_week(&t)]);
        if(IS("_dowi")) return PUT("%d", day_of_week(&t) + 1);
        if(IS("_isodowi")) return PUT("%d", (day_of_week(&t) + 6) % 7 + 1);
        if(IS("_doy")) return PUT("%d", day_of_year(&t));
        if(IS("_isordate")) return PUT("%04u-%03d", t.year, day_of_year(&t));

        iso_week(&t, &week, &week_year);

        if(IS("_isoweek")) return PUT("%d", week);
        if(IS("_isowyear")) return PUT("%d", week_year);
        if(IS("_isowdate")) return PUT("%04d-W%02d-%d", week_year, week, (day_of_week(&t) + 6) % 7 + 1);

        long long days = days_since_epoch(t.year, t.month, t.day);

        if(IS("_unixtime")) return PUT("%lld", ((days * 24 + t.hour) * 60 + t.minute) * 60 + t.second);
        if(IS("_mjd")) return PUT("%lld", days + 40587);
    }

    if(IS("_tick") || IS("_winticks")) return PUT("%lld", (long long)dos64_ticks());

    // Screen, colour and cursor.
    unsigned row, column, columns, rows;

    screen_size(&columns, &rows);

    if(IS("_row") && cursor(&row, &column)) return PUT("%u", row);
    if(IS("_column") && cursor(&row, &column)) return PUT("%u", column);
    if(IS("_rows")) return PUT("%u", rows);
    if(IS("_columns")) return PUT("%u", columns);
    if(IS("_fg"))
    {
        int a = attribute_at_cursor();

        return PUT("%s%s", a & 8 ? "bright " : "", colour_names[a & 7]);
    }
    if(IS("_bg")) return PUT("%s", colour_names[(attribute_at_cursor() >> 4) & 7]);
    if(IS("_ci")) return PUT("%d", 12);
    if(IS("_co")) return PUT("%d", 100);
    if(IS("_video")) return PUT("vga");
    if(IS("_monitor")) return PUT("color");

    // The shell and the system.
    if(IS("_4ver") || IS("_version")) return PUT("8.00");
    if(IS("_vermajor")) return PUT("8");
    if(IS("_verminor")) return PUT("0");
    if(IS("_build")) return PUT("1");
    if(IS("_cmdproc")) return PUT("COMMAND");
    if(IS("_cmdspec") || IS("_startpath"))
    {
        const char *comspec = env_get("COMSPEC", 7);

        if(IS("_cmdspec")) return PUT("%s", comspec ? comspec : "");

        return PUT("%s", shell.start_directory);
    }
    if(IS("_cmdline")) return PUT("%s", shell.command_line);
    if(IS("_shell")) return PUT("%d", shell.permanent ? 0 : 1);
    if(IS("_batch")) return PUT("%d", batch_depth());
    if(IS("_batchline")) return PUT("%ld", batch_line());
    if(IS("_batchname"))
    {
        const char *path = batch_name();

        return PUT("%s", path ? path : "");
    }
    if(IS("_batchtype"))
    {
        const char *path = batch_name(), *dot = path ? strrchr(path, '.') : NULL;

        return PUT("%s", dot && !strcasecmp(dot, ".BTM") ? "btm" : path ? "bat" : "");
    }
    if(IS("_echo")) return PUT("%d", batch_echo() ? 1 : 0);
    if(IS("_dname")) return PUT("DESCRIPT.ION");
    if(IS("_dos")) return PUT("DOS");
    if(IS("_dosver"))
    {
        unsigned version = 0;

        dos64_version(&version);
        return PUT("%u.%02u", version >> 8, version & 0xFF);
    }
    if(IS("_codepage") || IS("_country"))
    {
        dos64_config_info info = {0};

        dos64_syscall(DOS64_SYS_CONFIG_INFO, (uint64_t)&info, 0, 0, 0, 0, 0);

        if(IS("_country")) return PUT("%u", info.country ? info.country : 1);

        return PUT("%u", info.code_page ? info.code_page : 437);
    }
    if(IS("_cpu")) return PUT("686");
    if(IS("_ndp")) return PUT("387");
    if(IS("_alias") || IS("_env")) return PUT("65535");
    if(IS("_swapping")) return PUT("None");
    if(IS("_pipe")) return PUT("%d", !isatty(0) && shell.in_pipe);
    if(IS("_stdin")) return PUT("%d", isatty(0));
    if(IS("_stdout")) return PUT("%d", isatty(1));
    if(IS("_stderr")) return PUT("%d", isatty(2));
    if(IS("_kbhit")) return PUT("%d", dos64_console_status() ? 1 : 0);
    if(IS("_ansi") || IS("_dv") || IS("_win") || IS("_mouse") || IS("_dpmi") || IS("_transient") || IS("_kstack"))
        return PUT("0");
    if(IS("_apmac") || IS("_apmbatt") || IS("_apmlife")) return PUT("unknown");
    if(IS("_hlogfile") || IS("_logfile") || IS("_wintitle")) return PUT("%s", "");
    if(IS("_ininame")) return PUT("%s", shell.ini_name);
    if(IS("_editmode")) return PUT("%d", shell.edit_mode == EDIT_INSERT || shell.edit_mode == EDIT_INIT_INSERT);

#undef IS
#undef PUT

    return false;
}