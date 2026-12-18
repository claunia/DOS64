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
 * @file net.c
 * @brief NET: the network's commands, as Microsoft's Network Client for MS-DOS has them. NET USE for now.
 *
 * NET USE lists the network drives; NET USE drive: \\server\share [password | ?] [/USER:[domain\]name] connects one,
 * NET USE * takes the highest free letter, and NET USE drive: /DELETE [/YES] disconnects one. Errors are told as the
 * Network Client tells them, with their numbers.
 */

#include <dos64/dos64.h>
#include <stdbool.h>
#include <stdio.h>
#include <string.h>

static int error(int64_t code)
{
    const char *text;

    switch(-code)
    {
        case DOS64_E_BAD_NETWORK_PATH:
            text = "The computer name specified in the network path cannot be located.";
            break;
        case DOS64_E_NETWORK_ACCESS_DENIED:
            text = "Access denied: the server refused the user name or password.";
            break;
        case DOS64_E_BAD_NETWORK_NAME:
            text = "The network name cannot be found.";
            break;
        case DOS64_E_ALREADY_ASSIGNED:
            text = "The local device name is already in use.";
            break;
        case DOS64_E_INVALID_DRIVE:
            text = "The network connection could not be found.";
            break;
        case DOS64_E_SHARING_VIOLATION:
            text = "There are open files on the connection.";
            break;
        case DOS64_E_NOT_SUPPORTED:
            text = "The server asks for what this client does not do, such as signing.";
            break;
        default:
            text = "An error occurred.";
            break;
    }

    printf("Error %lld: %s\n", (long long)-code, text);
    return 1;
}

static bool option(const char *argument, const char *name)
{
    size_t length = strlen(name);

    return (argument[0] == '/' || argument[0] == '-') && !dos64_strnicmp(argument + 1, name, length) &&
           (argument[1 + length] == '\0' || argument[1 + length] == ':');
}

/** Reads a password without showing it. */
static void ask_password(char *password, size_t size)
{
    size_t n = 0;

    printf("Type the password for the share: ");

    for(;;)
    {
        int64_t key = dos64_console_read(0);

        if(key < 0) break;

        char c = (char)key;

        if(c == '\r' || c == '\n') break;

        if(c == '\b')
        {
            if(n) n--;

            continue;
        }

        if(n + 1 < size) password[n++] = c;
    }

    password[n] = '\0';
    puts("");
}

static int list(void)
{
    dos64_net_use_info info;
    unsigned           n = 0;

    for(;; n++)
    {
        info.size = sizeof(info);

        if(dos64_net_mapping(n, &info) < 0) break;

        if(n == 0)
            puts("\nStatus       Local name     Remote name\n"
                 "-------------------------------------------------------------------------------");

        printf("%-12s %c:             %s\n", info.connected ? "OK" : "Disconnected", 'A' + info.drive - 1, info.unc);
    }

    if(n == 0) puts("There are no entries in the list.");

    puts("The command completed successfully.");
    return 0;
}

static int use(int argc, char **argv)
{
    const char   *drive = NULL, *unc = NULL, *password = NULL, *user = NULL;
    bool          remove = false;
    dos64_net_use request;

    memset(&request, 0, sizeof(request));
    request.size = sizeof(request);

    for(int i = 0; i < argc; i++)
    {
        const char *a = argv[i];

        if(option(a, "DELETE") || option(a, "D"))
            remove = true;
        else if(option(a, "USER") || option(a, "U"))
            user = strchr(a, ':') ? strchr(a, ':') + 1 : "";
        else if(option(a, "YES") || option(a, "Y") || option(a, "NO") || option(a, "N") || option(a, "SAVEPW"))
            continue;
        else if(a[0] == '/' || a[0] == '-')
        {
            printf("Error: unknown option %s.\n", a);
            return 1;
        }
        else if(!drive && !unc && (!strcmp(a, "*") || (a[1] == ':' && a[2] == '\0')))
            drive = a;
        else if(!unc && a[0] == '\\')
            unc = a;
        else if(unc && !password)
            password = a;
        else
        {
            puts("Error: the syntax of this command is NET USE [drive: | *] [\\\\computer\\share [password | ?]]\n"
                 "       [/USER:[domain\\]name] | NET USE drive: /DELETE");
            return 1;
        }
    }

    if(!drive && !unc) return list();

    if(remove)
    {
        if(!drive || *drive == '*') return error(-DOS64_E_INVALID_DRIVE);

        int64_t r = dos64_net_unmap((unsigned)((drive[0] | 0x20) - 'a' + 1), 0);

        if(r < 0) return error(r);

        printf("%c: was deleted successfully.\n", drive[0] & ~0x20);
        return 0;
    }

    if(!unc) return error(-DOS64_E_BAD_NETWORK_PATH);

    request.drive = drive && *drive != '*' ? (uint8_t)((drive[0] | 0x20) - 'a' + 1) : 0;
    strncpy(request.unc, unc, sizeof(request.unc) - 1);

    if(user)
    {
        // DOMAIN\name, or name alone.
        const char *slash = strchr(user, '\\');

        if(slash)
        {
            size_t length = (size_t)(slash - user) < sizeof(request.domain) - 1 ? (size_t)(slash - user)
                                                                                : sizeof(request.domain) - 1;

            memcpy(request.domain, user, length);
            user = slash + 1;
        }

        strncpy(request.user, user, sizeof(request.user) - 1);
    }

    if(password && !strcmp(password, "?"))
        ask_password(request.password, sizeof(request.password));
    else if(password)
        strncpy(request.password, password, sizeof(request.password) - 1);

    int64_t r = dos64_net_map(&request);

    memset(request.password, 0, sizeof(request.password));

    if(r < 0) return error(r);

    if(!drive || *drive == '*') printf("Drive %c: is now connected to %s.\n\n", (int)('A' + r - 1), request.unc);

    puts("The command completed successfully.");
    return 0;
}

static void help(void)
{
    puts("NET commands:\n"
         "\n"
         "    NET USE [drive: | *] [\\\\computer\\share [password | ?]] [/USER:[domain\\]name]\n"
         "    NET USE drive: /DELETE\n"
         "\n"
         "NET USE alone lists the network drives.");
}

int main(int argc, char **argv)
{
    if(argc < 2 || !strcmp(argv[1], "/?") || !dos64_stricmp(argv[1], "HELP"))
    {
        help();
        return argc < 2 ? 1 : 0;
    }

    if(!dos64_stricmp(argv[1], "USE")) return use(argc - 2, argv + 2);

    printf("Error: %s is not a NET command. Type NET HELP for the commands.\n", argv[1]);
    return 1;
}