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
 * @file rxutil.c
 * @brief PC-DOS 7's REXX utilities, RXCHDIR to RXWRSCR, as Regina's built-in functions, on DOS64's calls (D222).
 *
 * PC-DOS 7 had them as external functions in .RX files; here they are built in, found before external functions as
 * PC-DOS found them before its .BAT ones. Those that change something return 0 or DOS's error code; those that query
 * return the empty string when there is nothing to give. The screen functions write to the screen, not to standard
 * output, as PC-DOS's did.
 */

#include <ctype.h>
#include <dos.h>
#include <stdio.h>
#include <string.h>

#include <dos64.h>
#include <ioctl.h>

#include "rexx.h"
#include "rxutil.h"

/** Whether two words differ, whatever their case: 0 when they are the same, as strcmp() gives it. */
static int differ(const char *a, const char *b)
{
    while(*a && toupper((unsigned char)*a) == toupper((unsigned char)*b)) a++, b++;

    return toupper((unsigned char)*a) - toupper((unsigned char)*b);
}

/** The @p n-th argument, from 0, or NULL when it was left out. */
static const streng *argument(cparamboxptr parms, int n)
{
    while(n-- > 0 && parms) parms = parms->next;

    return parms ? parms->value : NULL;
}

/** The text of an argument as a C string, which the caller frees; "" when it was left out. */
static char *text(tsd_t *TSD, cparamboxptr parms, int n)
{
    const streng *value = argument(parms, n);

    if(value) return str_of(TSD, value);

    char *empty = MallocTSD(1);

    empty[0] = '\0';
    return empty;
}

/** A whole number argument, or @p otherwise when it was left out. */
static int number(tsd_t *TSD, cparamboxptr parms, int n, const char *bif, int otherwise)
{
    const streng *value = argument(parms, n);

    return value ? atozpos(TSD, value, bif, n + 1) : otherwise;
}

/** DOS's error code from a DOS64 call's result: 0 when it succeeded. */
static streng *code(tsd_t *TSD, int64_t result) { return int_to_streng(TSD, result < 0 ? (int)-result : 0); }

static streng *string(tsd_t *TSD, const char *value) { return Str_creTSD(value); }

/** The drive a "C:" or "C" argument names, 1 for A:; 0 for the current one when it was left out; -1 when bad. */
static int drive_of(tsd_t *TSD, cparamboxptr parms, int n)
{
    char *name   = text(TSD, parms, n);
    int   letter = (unsigned char)name[0];
    int   drive  = 0;

    if(letter >= 'a' && letter <= 'z') letter -= 'a' - 'A';

    if(name[0] && (letter < 'A' || letter > 'Z' || (name[1] && (name[1] != ':' || name[2]))))
        drive = -1;
    else if(name[0])
        drive = letter - 'A' + 1;

    FreeTSD(name);
    return drive;
}

/** Runs a DOS64 call on the path an argument holds, giving DOS's error code. */
static streng *on_path(tsd_t *TSD, cparamboxptr parms, const char *bif, int64_t (*call)(const char *path))
{
    checkparam(parms, 1, 1, bif);

    char   *path   = text(TSD, parms, 0);
    int64_t result = call(path);

    FreeTSD(path);
    return code(TSD, result);
}

streng *rx_chdir(tsd_t *TSD, cparamboxptr parms) { return on_path(TSD, parms, "RXCHDIR", dos64_chdir); }

streng *rx_mkdir(tsd_t *TSD, cparamboxptr parms) { return on_path(TSD, parms, "RXMKDIR", dos64_mkdir); }

streng *rx_rmdir(tsd_t *TSD, cparamboxptr parms) { return on_path(TSD, parms, "RXRMDIR", dos64_rmdir); }

streng *rx_delete(tsd_t *TSD, cparamboxptr parms) { return on_path(TSD, parms, "RXDELETE", dos64_delete); }

streng *rx_chdrv(tsd_t *TSD, cparamboxptr parms)
{
    checkparam(parms, 1, 1, "RXCHDRV");

    int drive = drive_of(TSD, parms, 0);

    if(drive <= 0) return int_to_streng(TSD, DOS64_E_INVALID_DRIVE);

    // Setting a drive that is not there leaves the current one, as DOS's AH=0Eh does.
    if(dos64_set_drive(drive - 1) < 0 || dos64_get_drive() != drive - 1)
        return int_to_streng(TSD, DOS64_E_INVALID_DRIVE);

    return int_to_streng(TSD, 0);
}

streng *rx_create(tsd_t *TSD, cparamboxptr parms)
{
    checkparam(parms, 1, 2, "RXCREATE");

    char    *path    = text(TSD, parms, 0);
    char    *option  = text(TSD, parms, 1);
    unsigned flags   = DOS64_OPEN_READ_WRITE | DOS64_OPEN_CREATE | DOS64_OPEN_TRUNCATE;
    int      only_if = option[0] != '\0';

    if(only_if && differ(option, "NEW") != 0) exiterror(ERR_INCORRECT_CALL, 28, "RXCREATE", 2, "NEW", option);

    if(only_if) flags = DOS64_OPEN_READ_WRITE | DOS64_OPEN_CREATE | DOS64_OPEN_EXCLUSIVE;

    int64_t handle = dos64_open(path, flags, 0);

    if(handle >= 0) dos64_close(handle);

    FreeTSD(path);
    FreeTSD(option);
    return code(TSD, handle);
}

streng *rx_getdrv(tsd_t *TSD, cparamboxptr parms)
{
    char name[3] = {(char)('A' + dos64_get_drive()), ':', '\0'};

    checkparam(parms, 0, 0, "RXGETDRV");
    return string(TSD, name);
}

streng *rx_getdir(tsd_t *TSD, cparamboxptr parms)
{
    char path[512];

    checkparam(parms, 0, 1, "RXGETDIR");

    int drive = drive_of(TSD, parms, 0);

    if(drive < 0 || dos64_getcwd(drive, path, sizeof(path)) < 0) return nullstringptr();

    // The directory without its drive, as DOS's AH=47h gives it with a backslash in front.
    return string(TSD, path[0] && path[1] == ':' ? path + 2 : path);
}

streng *rx_dinfo(tsd_t *TSD, cparamboxptr parms)
{
    dos64_drive_info info;
    char             line[128];

    checkparam(parms, 1, 1, "RXDINFO");

    int drive = drive_of(TSD, parms, 0);

    if(drive <= 0 || dos64_get_drive_info(drive, &info) < 0) return nullstringptr();

    int length = snprintf(line, sizeof(line), "%c:  %llu %llu", 'A' + drive - 1,
                          (unsigned long long)info.free_clusters * info.cluster_size,
                          (unsigned long long)info.clusters * info.cluster_size);

    if(info.label[0]) snprintf(line + length, sizeof(line) - (size_t)length, " %s", info.label);

    return string(TSD, line);
}

streng *rx_netdrv(tsd_t *TSD, cparamboxptr parms)
{
    dos64_drive_info info;

    checkparam(parms, 1, 1, "RXNETDRV");

    int drive = drive_of(TSD, parms, 0);

    if(drive <= 0 || dos64_get_drive_info(drive, &info) < 0) return nullstringptr();

    return int_to_streng(TSD, info.kind == DOS64_DRIVE_NETWORK);
}

streng *rx_dosver(tsd_t *TSD, cparamboxptr parms)
{
    char version[8];

    checkparam(parms, 0, 0, "RXDOSVER");
    snprintf(version, sizeof(version), "%u.%02u", _osmajor, _osminor);
    return string(TSD, version);
}

streng *rx_isdir(tsd_t *TSD, cparamboxptr parms)
{
    dos64_file_info info;

    checkparam(parms, 1, 1, "RXISDIR");

    char   *path   = text(TSD, parms, 0);
    int64_t result = dos64_get_info(path, &info);

    FreeTSD(path);

    if(result < 0) return nullstringptr();

    return int_to_streng(TSD, (info.attributes & _A_SUBDIR) != 0);
}

/// RXFINFO's search, which a call without a name goes on with.
static struct find_t search;
static int           searching;

streng *rx_finfo(tsd_t *TSD, cparamboxptr parms)
{
    // Directory, archive, hidden, read-only and system, a dash for each that is clear.
    static const struct
    {
        unsigned char bit;
        char          letter;
    } attributes[] = {
        {_A_SUBDIR, 'D'},
        {  _A_ARCH, 'A'},
        {_A_HIDDEN, 'H'},
        {_A_RDONLY, 'R'},
        {_A_SYSTEM, 'S'}
    };

    char line[96];

    checkparam(parms, 0, 1, "RXFINFO");

    if(argument(parms, 0))
    {
        char *pattern = text(TSD, parms, 0);

        if(searching) _dos_findclose(&search);

        searching = _dos_findfirst(pattern, _A_SUBDIR | _A_HIDDEN | _A_SYSTEM | _A_RDONLY | _A_ARCH, &search) == 0;
        FreeTSD(pattern);
    }
    else if(searching)
        searching = _dos_findnext(&search) == 0;

    if(!searching) return nullstringptr();

    int length = snprintf(line, sizeof(line), "%s %lu %02u/%02u/%02u %02u:%02u ", search.name, search.size,
                          (search.wr_date >> 5) & 0x0F, search.wr_date & 0x1F, (1980 + (search.wr_date >> 9)) % 100,
                          search.wr_time >> 11, (search.wr_time >> 5) & 0x3F);

    for(size_t i = 0; i < sizeof(attributes) / sizeof(attributes[0]); i++)
        line[length++] = search.attrib & attributes[i].bit ? attributes[i].letter : '-';

    line[length] = '\0';
    return string(TSD, line);
}

streng *rx_getmem(tsd_t *TSD, cparamboxptr parms)
{
    dos64_memory_info info = {.size = sizeof(info)};
    char              free[24];

    checkparam(parms, 0, 0, "RXGETMEM");

    if(dos64_get_memory_info(&info) < 0) return nullstringptr();

    snprintf(free, sizeof(free), "%llu", (unsigned long long)info.free);
    return string(TSD, free);
}

streng *rx_sleep(tsd_t *TSD, cparamboxptr parms)
{
    checkparam(parms, 1, 1, "RXSLEEP");
    dos64_sleep((uint64_t)number(TSD, parms, 0, "RXSLEEP", 0) * 1000);
    return nullstringptr();
}

// ----- The keyboard and the screen

streng *rx_getkey(tsd_t *TSD, cparamboxptr parms)
{
    checkparam(parms, 0, 1, "RXGETKEY");

    char *option = text(TSD, parms, 0);
    int   echo   = 1;

    if(!differ(option, "NOECHO"))
        echo = 0;
    else if(option[0] && differ(option, "ECHO"))
        exiterror(ERR_INCORRECT_CALL, 28, "RXGETKEY", 1, "ECHO NOECHO", option);

    FreeTSD(option);

    int64_t key = dos64_console_read(echo ? DOS64_CONSOLE_ECHO : 0);
    char    character[2];

    // A key that has no character, such as F1, is a zero byte, as DOS gives it; the next call gives its scan code.
    character[0] = (char)(key < 0 ? 0 : key);
    return Str_ncreTSD(character, 1);
}

/** The screen's rows and columns. */
static void screen_size(unsigned *rows, unsigned *columns)
{
    dos64_video_mode mode;

    *rows    = 25;
    *columns = 80;

    if(dos64_video_get_mode(&mode) >= 0 && mode.rows && mode.columns)
    {
        *rows    = mode.rows;
        *columns = mode.columns;
    }
}

streng *rx_scrsiz(tsd_t *TSD, cparamboxptr parms)
{
    unsigned rows, columns;
    char     size[24];

    checkparam(parms, 0, 0, "RXSCRSIZ");
    screen_size(&rows, &columns);
    snprintf(size, sizeof(size), "%u %u", rows, columns);
    return string(TSD, size);
}

streng *rx_getpos(tsd_t *TSD, cparamboxptr parms)
{
    unsigned row = 0, column = 0, shape;
    char     position[24];

    checkparam(parms, 0, 0, "RXGETPOS");
    dos64_video_get_cursor(0, &row, &column, &shape);
    snprintf(position, sizeof(position), "%u %u", row, column);
    return string(TSD, position);
}

streng *rx_setpos(tsd_t *TSD, cparamboxptr parms)
{
    unsigned rows, columns;

    checkparam(parms, 2, 2, "RXSETPOS");
    screen_size(&rows, &columns);

    int row    = number(TSD, parms, 0, "RXSETPOS", 0);
    int column = number(TSD, parms, 1, "RXSETPOS", 0);

    if((unsigned)row < rows && (unsigned)column < columns) dos64_video_set_cursor((unsigned)row, (unsigned)column, 0);

    return nullstringptr();
}

streng *rx_crstat(tsd_t *TSD, cparamboxptr parms)
{
    unsigned row, column, shape;

    checkparam(parms, 1, 1, "RXCRSTAT");

    char *state = text(TSD, parms, 0);
    int   on    = !differ(state, "ON");

    if(!on && differ(state, "OFF")) exiterror(ERR_INCORRECT_CALL, 28, "RXCRSTAT", 1, "ON OFF", state);

    FreeTSD(state);

    // The shape stays; bit 5 of its first line, as the CRTC's, hides it.
    dos64_video_get_cursor(0, &row, &column, &shape);
    dos64_video_cursor_shape((shape >> 8) & 0x1F, shape & 0x1F, !on);
    return nullstringptr();
}

streng *rx_cls(tsd_t *TSD, cparamboxptr parms)
{
    unsigned rows, columns;

    checkparam(parms, 0, 5, "RXCLS");
    screen_size(&rows, &columns);

    int attribute = number(TSD, parms, 0, "RXCLS", 7);
    int top       = number(TSD, parms, 1, "RXCLS", 0);
    int left      = number(TSD, parms, 2, "RXCLS", 0);
    int bottom    = number(TSD, parms, 3, "RXCLS", (int)rows - 1);
    int right     = number(TSD, parms, 4, "RXCLS", (int)columns - 1);

    if(bottom >= (int)rows) bottom = (int)rows - 1;

    if(right >= (int)columns) right = (int)columns - 1;

    if(top <= bottom && left <= right)
    {
        dos64_rect area = {(uint16_t)top, (uint16_t)left, (uint16_t)bottom, (uint16_t)right};

        dos64_video_scroll(&area, 0, (unsigned)attribute & 0xFF);
        dos64_video_set_cursor((unsigned)top, (unsigned)left, 0);
    }

    return nullstringptr();
}

streng *rx_wrscr(tsd_t *TSD, cparamboxptr parms)
{
    unsigned rows, columns, row = 0, column = 0, shape;

    checkparam(parms, 1, 3, "RXWRSCR");
    screen_size(&rows, &columns);
    dos64_video_get_cursor(0, &row, &column, &shape);

    const streng *string   = argument(parms, 0);
    int           colour   = number(TSD, parms, 1, "RXWRSCR", 7) & 0xFF;
    int           scrolls  = argument(parms, 2) != NULL;
    int           blank    = number(TSD, parms, 2, "RXWRSCR", 7) & 0xFF;
    int           full     = 0;  // The last cell is written, and the cursor cannot move on.
    int           unplaced = 0;
    dos64_rect    screen   = {0, 0, (uint16_t)(rows - 1), (uint16_t)(columns - 1)};

    for(int i = 0; i < string->len; i++)
    {
        unsigned char c = (unsigned char)string->value[i];

        if(c == '\a')
        {
            dos64_video_teletype('\a', 0);
            continue;
        }

        // A backspace moves back without erasing.
        if(c == '\b')
        {
            if(column) column--;

            full = 0;
            continue;
        }

        if(c == '\r')
        {
            column = 0;
            full   = 0;
            continue;
        }

        if(c != '\n' && full)
        {
            unplaced = string->len - i;
            break;
        }

        if(c != '\n')
        {
            dos64_video_set_cursor(row, column, 0);
            dos64_video_write_char(c, colour, 1);

            if(++column < columns) continue;

            column = 0;
        }

        // A new line, given or because the line is full.
        if(row + 1 < rows)
            row++;
        else if(scrolls)
            dos64_video_scroll(&screen, 1, (unsigned)blank);
        else if(c == '\n')
        {
            unplaced = string->len - i;
            break;
        }
        else
        {
            column = columns - 1;
            full   = 1;
        }
    }

    dos64_video_set_cursor(row, column, 0);
    return int_to_streng(TSD, unplaced);
}

// ----- RXQSYS

/** How many disks DOS64 found of a kind. */
static int disks(uint8_t kind)
{
    dos64_disk_info info;
    int             count = 0;

    for(unsigned n = 0; n < 128; n++)
    {
        if(dos64_ioctl(DOS64_DISK_FIRST + n, DOS64_IOCTL_DISK_INFO, (uint64_t)&info) < 0) break;

        if(info.kind == kind) count++;
    }

    return count;
}

/** How many ports DOS64 has of those from @p first on. */
static int ports(unsigned first, unsigned count)
{
    dos64_port_settings settings;
    int                 present = 0;

    for(unsigned i = 0; i < count; i++)
        if(dos64_port_get(first + i, &settings) >= 0 && settings.present) present++;

    return present;
}

streng *rx_qsys(tsd_t *TSD, cparamboxptr parms)
{
    checkparam(parms, 1, 1, "RXQSYS");

    char   *what   = text(TSD, parms, 0);
    streng *result = NULL;

    // DOS64 runs on x86-64 processors, whose family is the 80686's or later, with their FPU; its console is VGA's.
    if(!differ(what, "CPU"))
        result = string(TSD, "80686");
    else if(!differ(what, "FPU"))
        result = int_to_streng(TSD, 1);
    else if(!differ(what, "VIDEO"))
        result = string(TSD, "VGA");
    else if(!differ(what, "MONITOR"))
        result = string(TSD, "COLOR");
    else if(!differ(what, "KEYBOARD"))
        result = string(TSD, "ENHANCED");
    else if(!differ(what, "FLOPPY"))
        result = int_to_streng(TSD, disks(DOS64_DRIVE_FLOPPY));
    else if(!differ(what, "FIXED"))
        result = int_to_streng(TSD, disks(DOS64_DRIVE_FIXED));
    else if(!differ(what, "SERIAL"))
        result = int_to_streng(TSD, ports(DOS64_PORT_COM1, 4));
    else if(!differ(what, "PARALLEL"))
        result = int_to_streng(TSD, ports(DOS64_PORT_LPT1, 3));
    else
        exiterror(ERR_INCORRECT_CALL, 28, "RXQSYS", 1, "CPU FPU VIDEO MONITOR KEYBOARD FLOPPY FIXED SERIAL PARALLEL",
                  what);

    FreeTSD(what);
    return result;
}