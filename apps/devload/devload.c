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
 * @file devload.c
 * @brief DEVLOAD: loads a DOS64 driver from the command line, after start-up, as DEVICE= does in CONFIG.SYS.
 *
 * A file system driver, an .IFS file, loads too, as IFS= loads it (D392): the kernel tells it by its exports.
 * Written for DOS64: FreeDOS's DEVLOAD loads real-mode drivers and is 16-bit assembly, so there was nothing to port.
 * DEVLOAD [/Q] [/H] driver [arguments]: /Q says nothing when it worked, and /H, for loading high, is accepted and
 * ignored, as DOS64 has no upper memory. The exit code is 0 when the driver loaded, 1 otherwise.
 */

#include <stdio.h>
#include <string.h>

#include <dos64.h>

static void usage(void)
{
    puts("Loads a device driver, or a file system driver.\n"
         "\n"
         "DEVLOAD [/Q] [/H] [drive:][path]driver [arguments]\n"
         "\n"
         "  /Q          Says nothing when the driver loads.\n"
         "  /H          Loads it high; accepted, as DOS64 has no upper memory.\n"
         "  driver      A .SYS driver, or an .IFS file system driver.\n"
         "  arguments   What the driver is given, as after its name on a DEVICE= or\n"
         "              IFS= line.");
}

static const char *reason(int64_t error)
{
    switch(-error)
    {
        case DOS64_E_FILE_NOT_FOUND:
        case DOS64_E_PATH_NOT_FOUND:
            return "not found";
        case DOS64_E_BAD_FORMAT:
            return "not a DOS64 driver";
        case DOS64_E_PROC_NOT_FOUND:
            // The kernel says above which function it lacks, and its driver ABI.
            return "it needs a newer DOS64";
        case DOS64_E_NO_MEMORY:
            return "not enough memory";
        case DOS64_E_READ_FAULT:
            return "it cannot be read";
        case DOS64_E_FILE_EXISTS:
            // A file system driver of the same name, from another file.
            return "a driver of its name is loaded already";
        case DOS64_E_DLL_INIT_FAILED:
            // DriverEntry() refused to start; the driver says why itself, above.
            return "the driver did not start";
        default:
            return "it could not be loaded";
    }
}

int main(int argc, char **argv)
{
    int quiet = 0, first = 1;

    for(; first < argc && argv[first][0] == '/'; first++)
    {
        if(!strcmp(argv[first], "/?"))
        {
            usage();
            return 0;
        }

        char option = (char)(argv[first][1] & ~0x20);

        if(option == 'Q' && !argv[first][2])
            quiet = 1;
        else if(option != 'H' || argv[first][2])
        {
            printf("Invalid switch - %s\n", argv[first]);
            return 1;
        }
    }

    if(first == argc)
    {
        puts("Required parameter missing");
        return 1;
    }

    // The driver's arguments, as one line: the words after its name.
    char arguments[256] = "";

    for(int i = first + 1; i < argc; i++)
    {
        if(i > first + 1) strncat(arguments, " ", sizeof(arguments) - strlen(arguments) - 1);

        strncat(arguments, argv[i], sizeof(arguments) - strlen(arguments) - 1);
    }

    int64_t result = dos64_load_driver(argv[first], arguments);

    // A driver that refused its arguments: that is all that is said of it.
    if(result == -DOS64_E_INVALID_PARAMETER)
    {
        puts("Unknown or incorrect parameter in command line");
        return 1;
    }

    if(result < 0)
    {
        printf("Bad or missing %s: %s\n", argv[first], reason(result));
        return 1;
    }

    if(!quiet) printf("%s loaded.\n", argv[first]);

    return 0;
}