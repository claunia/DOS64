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
 * @file main.c
 * @brief FILELINK: trades files with another computer over a null-modem cable, as DR DOS 6's FILELINK did (D245).
 *
 * FILELINK command [[@]src] [dest] [COMn[:baud]] [switches]. SLAVE answers the other computer's requests;
 * DIRECTORY lists its files, TRANSMIT sends it files, RECEIVE takes its files and QUIT ends its slave mode. SETUP keeps
 * the port in FILELINK.CFG. DUPLICATE, which copied DR DOS's FILELINK to a computer without it, is left out: every
 * DOS64 has FILELINK.
 */

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <dos64/dos64.h>

#include "filelink.h"
#include "port.h"
#include "rules.h"

#define CONNECT_TRIES 60
#define MAX_NAMES     2
#define LIST_NAME     128  ///< The longest name a file list gives.

enum
{
    DIRECTORY,
    DUPLICATE,
    QUIT,
    RECEIVE,
    SETUP,
    SLAVE,
    TRANSMIT
};

static const struct
{
    const char *name;
    const char *switches;  ///< The switches it takes.
    int         most;      ///< Names it takes at most.
    int         least;
} commands[] = {
    [DIRECTORY] = {"DIRECTORY",    "ADHPS", 1, 0},
      [DUPLICATE] = {"DUPLICATE",         "", 0, 0},
      [QUIT] = {     "QUIT",         "", 0, 0},
    [RECEIVE] = {  "RECEIVE", "ADHMPRSU", 2, 1},
      [SETUP] = {    "SETUP",         "", 0, 0},
      [SLAVE] = {    "SLAVE",        "X", 0, 0},
    [TRANSMIT] = { "TRANSMIT", "ADHMPRSU", 2, 1},
};

static fl_session session;

/** Whether @p a and @p b are the same, case aside, in their first @p n characters at most. */
static bool same(const char *a, const char *b, size_t n)
{
    for(size_t i = 0; i < n; i++, a++, b++)
    {
        if(toupper((unsigned char)*a) != toupper((unsigned char)*b)) return false;

        if(!*a) return true;
    }

    return true;
}

static void usage(void)
{
    printf("Transfers files between two computers joined by a null-modem cable.\n\n"
           "FILELINK command [[@]source] [destination] [COMn[:baud]] [switches]\n\n"
           "  SETUP [COMn:baud]        Keeps the port and speed used when none is given;\n"
           "                           without them, shows them.\n"
           "  SLAVE [/X]               Answers the other computer's requests; Ctrl-C ends.\n"
           "  DIRECTORY [filespec]     Lists the slave's files.\n"
           "  TRANSMIT source [dest]   Sends files to the slave.\n"
           "  RECEIVE source [dest]    Takes files from the slave.\n"
           "  QUIT                     Ends FILELINK on the slave.\n"
           "  Each command may be shortened to its first three letters.\n\n"
           "  @source   A file that lists the files to transfer.\n"
           "  COMn:baud The port, COM1 to COM4, and its speed: 110 to 115200.\n"
           "  /A        Only files with the archive attribute.\n"
           "  /D:date   Only files changed on that date or later.\n"
           "  /H        Hidden and system files too.\n"
           "  /M        As /A, and turns their archive attribute off once sent.\n"
           "  /P        Asks before each file; DIRECTORY pauses after each screen.\n"
           "  /R        Overwrites read-only files.\n"
           "  /S        The files of the subdirectories too.\n"
           "  /U        Only files the destination lacks, or has older.\n"
           "  /X        SLAVE: no file of this computer is overwritten.\n");
}

/** FILELINK.CFG: in the directory DRDOSCFG names, else beside FILELINK.EXE. */
static void config_path(const char *program, char *out, size_t size)
{
    const char *directory = getenv("DRDOSCFG");
    char        own[FL_PATH_BYTES];

    if(!directory || !*directory)
    {
        snprintf(own, sizeof(own), "%s", program);

        char *slash = strrchr(own, '\\');

        if(slash)
            slash[1] = '\0';
        else
            own[0] = '\0';

        directory = own;
    }

    size_t length = strlen(directory);

    snprintf(out, size, "%s%sFILELINK.CFG", directory, length && directory[length - 1] != '\\' ? "\\" : "");
}

/** Reads FILELINK.CFG's "COMn:baud"; false when there is none, and FILELINK ends when it is damaged. */
static bool read_config(const char *path, unsigned *port, unsigned long *baud)
{
    FILE *file     = fopen(path, "r");
    char  line[32] = "";

    if(!file) return false;

    if(!fgets(line, sizeof(line), file)) line[0] = '\0';

    fclose(file);
    line[strcspn(line, " \t\r\n\x1A")] = '\0';

    if(fl_parse_port(line, port, baud) != 1)
    {
        puts("Invalid configuration file. Use FILELINK SETUP.");
        exit(1);
    }

    return true;
}

/** The country's way of writing dates, times and numbers. */
static void read_country(fl_session *s)
{
    static dos64_country_info country;

    s->date_order     = FL_DATE_MDY;
    s->date_separator = '-';
    s->time_separator = ':';
    s->thousands      = ',';

    if(dos64_syscall(DOS64_SYS_NLS_COUNTRY_INFO, 0, 0, (uint64_t)&country, 0, 0, 0) < 0) return;

    s->date_order     = country.info.date_format;
    s->date_separator = country.info.date_separator[0] ? country.info.date_separator[0] : '-';
    s->time_separator = country.info.time_separator[0] ? country.info.time_separator[0] : ':';
    s->thousands      = country.info.thousands[0];
    s->clock24        = country.info.time_format & DOS64_TIME_24;
}

static const char *date_pattern(const fl_session *s)
{ return s->date_order == FL_DATE_DMY ? "dd-mm-yy" : s->date_order == FL_DATE_YMD ? "yy-mm-dd" : "mm-dd-yy"; }

/** The names a file list gives, one after another; false at its end. */
static bool next_listed(FILE *list, char *out, size_t size)
{
    size_t n = 0;
    int    c;

    while((c = fgetc(list)) != EOF && c != 0x1A)
    {
        if(c == '\r' || c == '\n' || c == ' ' || c == '\t' || c == ',')
        {
            if(n) break;

            continue;
        }

        if(n + 1 < size) out[n++] = (char)c;
    }

    out[n] = '\0';
    return n > 0;
}

/** Calls the slave, as long as a minute or two. */
static void connect(fl_session *s)
{
    for(int i = 0; i < CONNECT_TRIES; i++)
    {
        if(fl_connect(&s->link))
        {
            if(i) puts("");

            return;
        }

        if(fl_port_broken())
        {
            putchar('\n');
            fl_exit(s, 1);
        }

        if(i == 0)
        {
            fputs("Trying to connect to slave ...", stdout);
            fflush(stdout);
        }
    }

    puts(" failed.");
    fl_show(s, FL_ERROR_FATAL, FL_FATAL_LINK, 0, "");
    fl_exit(s, 1);
}

/** One request of TRANSMIT or RECEIVE. */
static void transfer(fl_session *s, int command, const char *source, const char *destination, bool list)
{
    fl_request request = {"", s->switches, s->date};
    uint8_t    bytes[FL_REQUEST_SIZE];

    snprintf(request.path, sizeof(request.path), "%s", command == TRANSMIT ? destination : source);
    fl_put_request(&request, bytes);

    if(command == TRANSMIT)
    {
        fl_put(s, FL_TRANSMIT, bytes, sizeof(bytes));
        fl_send_files(s, source);
    }
    else
    {
        fl_put(s, FL_RECEIVE, bytes, sizeof(bytes));
        fl_receive_files(s, destination, list);
    }
}

int main(int argc, char **argv)
{
    fl_session   *s                = &session;
    const char   *names[MAX_NAMES] = {NULL, NULL};
    int           named = 0, command = -1;
    unsigned      port       = 0;
    unsigned long baud       = 9600;
    bool          port_given = false;

    s->file = -1;
    read_country(s);

    if(argc < 2)
    {
        puts("Wrong number of parameters");
        usage();
        return 1;
    }

    if(!strcmp(argv[1], "/?") || same(argv[1], "/H", 3))
    {
        usage();
        return 0;
    }

    for(int c = 0; c < (int)(sizeof(commands) / sizeof(commands[0])); c++)
        if(same(argv[1], commands[c].name, SIZE_MAX) || (same(argv[1], commands[c].name, 3) && !argv[1][3]))
            command = c;

    if(command < 0)
    {
        printf("Invalid parameter \"%s\"\n", argv[1]);
        return 1;
    }

    for(int i = 2; i < argc; i++)
    {
        const char *arg = argv[i];
        int         is_port;

        if(arg[0] == '/')
        {
            for(const char *c = arg + 1; *c; c++)
            {
                char letter = (char)toupper((unsigned char)*c);

                if(letter == '?')
                {
                    usage();
                    return 0;
                }

                if(!strchr(commands[command].switches, letter))
                {
                    printf("Invalid option '%c' in parameter \"%s\"\n", *c, arg);
                    return 1;
                }

                if(letter == 'D')
                {
                    const char *date = c + 1 + (c[1] == ':');

                    if(!fl_parse_date(date, s->date_order, &s->date))
                    {
                        printf("Invalid date parameter (use /D:%s)\n", date_pattern(s));
                        return 1;
                    }

                    s->switches |= FL_SWITCH_D;
                    break;
                }

                static const char letters[] = "ADHRSUPM";

                if(letter == 'X')
                    s->keep = true;
                else
                    s->switches |= (uint16_t)(1u << (strchr(letters, letter) - letters));
            }
        }
        else if((is_port = fl_parse_port(arg, &port, &baud)) != 0)
        {
            if(is_port < 0)
            {
                printf("%s is not a valid baud rate. Use one of the following -\n"
                       "110, 150, 300, 600, 1200, 2400, 4800, 9600, 19200, 38400, 57600 or 115200\n",
                       strchr(arg, ':') + 1);
                return 1;
            }

            port_given = true;
        }
        else if(port_given || named == commands[command].most)
        {
            printf("Invalid parameter \"%s\"\n", arg);
            return 1;
        }
        else
            names[named++] = arg;
    }

    if(named < commands[command].least)
    {
        puts("Wrong number of parameters");
        return 1;
    }

    if(command == DUPLICATE)
    {
        puts("FILELINK DUPLICATE is not needed: every DOS64 computer has FILELINK in \\DOS64.");
        return 1;
    }

    char config[FL_PATH_BYTES];

    config_path(argv[0], config, sizeof(config));

    if(command == SETUP && !port_given)
    {
        if(!read_config(config, &port, &baud))
        {
            puts("FILELINK has not been set up: use FILELINK SETUP COMn:baud.");
            return 1;
        }

        printf("Current FILELINK is setup for: COM%u:%lu\n", port, baud);
        return 0;
    }

    if(!port_given && !read_config(config, &port, &baud))
    {
        puts("COM port number not selected. Either specify the COM port in the command\n"
             "line, or use the FILELINK SETUP command.");
        return 1;
    }

    if(!fl_port_open(port, baud))
    {
        printf("Can not attach to COM%u:\n", port);
        return 1;
    }

    if(command == SETUP)
    {
        FILE *file = fopen(config, "wb");

        fl_port_close();

        if(!file || fprintf(file, "COM%u:%lu\r\n", port, baud) < 0 || fclose(file))
        {
            printf("Unable to write \"%s\"\n", config);
            return 1;
        }

        printf("FILELINK configured for COM%u:%lu\n", port, baud);
        return 0;
    }

    s->slave = command == SLAVE;
    fl_init(&s->link, fl_port_io(), s->slave);

    if(command == SLAVE) fl_serve(s);

    connect(s);
    fl_probe(s);

    if(command == QUIT)
    {
        fl_put(s, FL_QUIT, NULL, 0);
        puts("Remote FILELINK terminated");
        fl_exit(s, 0);
    }

    if(command == DIRECTORY)
    {
        fl_show_files(s, names[0]);
        fl_exit(s, 0);
    }

    const char *source = names[0], *destination = names[1] ? names[1] : "";

    if(source[0] == '@')
    {
        FILE *list = fopen(source + 1, "r");
        char  name[LIST_NAME];

        if(!source[1] || fl_wild(source + 1) || !list)
        {
            printf("Unable to open file list \"%s\"\n", source + 1);
            fl_exit(s, 1);
        }

        while(next_listed(list, name, sizeof(name))) transfer(s, command, name, destination, true);

        fclose(list);
    }
    else
        transfer(s, command, source, destination, false);

    if(!s->found) printf("\"%s\" ...file not found\n", source);

    printf("%9ld File(s) transferred\n", s->transferred);
    fl_exit(s, 0);
}