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
 * @brief NET: the network's commands, as Microsoft's Network Client for MS-DOS has them.
 *
 * NET USE lists the network drives; NET USE drive: \\server\share [password | ?] [/USER:[domain\]name] connects one,
 * NET USE * takes the highest free letter, and NET USE drive: /DELETE [/YES] disconnects one. NET LOGON gives the
 * user NET USE connects as when it names none, and NET LOGOFF disconnects everything. NET TIME shows a server's clock
 * and sets this one's; NET CONFIG shows the workstation; NET START and NET STOP start and stop the workstation, which
 * is the kernel's and always there. Errors are told as the Network Client tells them, with their numbers.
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

/** Splits [domain\]name into @p use's domain and user. */
static void user_of(const char *text, dos64_net_use *use)
{
    const char *slash = strchr(text, '\\');

    if(slash)
    {
        size_t length = (size_t)(slash - text);

        if(length >= sizeof(use->domain)) length = sizeof(use->domain) - 1;

        memcpy(use->domain, text, length);
        use->domain[length] = '\0';
        text                = slash + 1;
    }

    strncpy(use->user, text, sizeof(use->user) - 1);
}

/** Reads a password without showing it. */
static void ask_password(char *password, size_t size)
{
    size_t n = 0;

    printf("Type the password for the share: ");
    fflush(stdout);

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

    if(user) user_of(user, &request);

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

/** Asks a yes or no question, answered yes when /YES was given: true for yes. */
static bool confirm(const char *question, bool yes)
{
    if(yes) return true;

    printf("%s (Y/N) [Y]: ", question);
    fflush(stdout);

    int64_t key = dos64_console_read(DOS64_CONSOLE_ECHO);

    puts("");
    return key == '\r' || key == 'y' || key == 'Y';
}

static int logon(int argc, char **argv)
{
    dos64_net_use use;
    const char   *user = NULL, *password = NULL;

    memset(&use, 0, sizeof(use));
    use.size = sizeof(use);

    for(int i = 0; i < argc; i++)
    {
        if(option(argv[i], "DOMAIN"))
            strncpy(use.domain, strchr(argv[i], ':') ? strchr(argv[i], ':') + 1 : "", sizeof(use.domain) - 1);
        else if(option(argv[i], "YES") || option(argv[i], "Y") || option(argv[i], "SAVEPW"))
            continue;
        else if(!user)
            user = argv[i];
        else if(!password)
            password = argv[i];
    }

    if(!user)
    {
        char typed[64];

        printf("Type your user name: ");

        if(dos64_console_line(typed, sizeof(typed)) <= 0) return 1;

        typed[strcspn(typed, "\r\n")] = '\0';
        puts("");
        user_of(typed, &use);
    }
    else
        user_of(user, &use);

    if(!password || !strcmp(password, "?"))
        ask_password(use.password, sizeof(use.password));
    else
        strncpy(use.password, password, sizeof(use.password) - 1);

    int64_t r = dos64_net_logon(&use);

    memset(use.password, 0, sizeof(use.password));

    if(r < 0) return error(r);

    printf("You are logged on as %s%s%s.\n", use.domain, use.domain[0] ? "\\" : "", use.user);
    puts("The command completed successfully.");
    return 0;
}

static int logoff(int argc, char **argv)
{
    bool               yes  = argc > 0 && (option(argv[0], "YES") || option(argv[0], "Y"));
    dos64_net_use_info info = {.size = sizeof(info)};

    if(dos64_net_mapping(0, &info) == 0 && !confirm("Network connections will be broken. Continue?", yes)) return 1;

    int64_t r = dos64_net_logoff(0);

    if(r == -DOS64_E_SHARING_VIOLATION && confirm("There are open files on the connections. Close them?", yes))
        r = dos64_net_logoff(1);

    if(r < 0) return error(r);

    puts("You were logged off successfully.");
    return 0;
}

/** A FILETIME as a date and time. */
static void date_of(uint64_t filetime, dos64_time *t)
{
    uint64_t seconds = filetime / 10000000ULL;
    uint64_t rest    = seconds % 86400;

    // Days from 1601-01-01, the FILETIME's start, counted from 0000-03-01 as the civil calendar's arithmetic wants.
    int64_t  z   = (int64_t)(seconds / 86400) + 584694;
    int64_t  era = z / 146097;
    unsigned doe = (unsigned)(z - era * 146097);
    unsigned yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
    unsigned doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
    unsigned mp  = (5 * doy + 2) / 153;

    memset(t, 0, sizeof(*t));
    t->day        = (uint8_t)(doy - (153 * mp + 2) / 5 + 1);
    t->month      = (uint8_t)(mp < 10 ? mp + 3 : mp - 9);
    t->year       = (uint16_t)(yoe + era * 400 + (t->month <= 2));
    t->hour       = (uint8_t)(rest / 3600);
    t->minute     = (uint8_t)(rest / 60 % 60);
    t->second     = (uint8_t)(rest % 60);
    t->hundredths = (uint8_t)(filetime / 100000 % 100);
}

static int net_time(int argc, char **argv)
{
    const char *server = NULL;
    bool        set = false, yes = false;
    char        first[260];

    for(int i = 0; i < argc; i++)
    {
        if(option(argv[i], "SET"))
            set = true;
        else if(option(argv[i], "YES") || option(argv[i], "Y"))
            yes = true;
        else if(argv[i][0] == '\\')
            server = argv[i];
    }

    // Without a server, that of the first network drive.
    if(!server)
    {
        dos64_net_use_info info = {.size = sizeof(info)};

        if(dos64_net_mapping(0, &info) < 0)
        {
            puts("Error: name a computer, as NET TIME \\\\computer, or connect a drive to one first.");
            return 1;
        }

        strncpy(first, info.unc, sizeof(first) - 1);
        first[sizeof(first) - 1] = '\0';

        char *share = strchr(first + 2, '\\');

        if(share) *share = '\0';

        server = first;
    }

    uint64_t filetime;
    int64_t  r = dos64_net_server_time(server, &filetime);

    if(r < 0) return error(r);

    dos64_time t;

    date_of(filetime, &t);
    printf("Current time at %s%s is %02u-%02u-%04u %02u:%02u:%02u\n", server[0] == '\\' ? "" : "\\\\", server, t.month,
           t.day, t.year, t.hour, t.minute, t.second);

    if(set)
    {
        char question[320];

        snprintf(question, sizeof(question), "Do you want to set the local computer's time to match the time at %s?",
                 server);

        if(!confirm(question, yes)) return 0;

        if((r = dos64_set_time(&t)) < 0) return error(r);
    }

    puts("The command completed successfully.");
    return 0;
}

static int config(void)
{
    dos64_net_use       who  = {.size = sizeof(who)};
    dos64_net_interface card = {.size = sizeof(card)};

    dos64_net_who(&who);

    // The computer's name is NET.CFG's HOST_NAME, which IPCONFIG /ALL shows.
    bool has_card = dos64_net_interface_info(0, &card) == 0;

    printf("Computer name               \\\\%s\n", has_card && card.host_name[0] ? card.host_name : "DOS64");
    printf("User name                   %s\n", who.user[0] ? who.user : "(none)");
    printf("Workgroup                   %s\n", who.domain[0] ? who.domain : "WORKGROUP");
    puts("Workstation root directory  C:\\DOS64\n"
         "Redirector                  SMB2 and SMB3 (2.0.2 to 3.0.2), in the kernel\n"
         "The command completed successfully.");
    return 0;
}

static int start(int argc, char **argv)
{
    if(argc > 0 && dos64_stricmp(argv[0], "WORKSTATION") && dos64_stricmp(argv[0], "BASIC") &&
       dos64_stricmp(argv[0], "FULL"))
    {
        printf("Error: %s is not a service DOS64 has.\n", argv[0]);
        return 1;
    }

    puts("The workstation service is already running: it is part of DOS64's kernel.");
    return 0;
}

static int stop(int argc, char **argv)
{
    bool yes = argc > 0 && (option(argv[argc - 1], "YES") || option(argv[argc - 1], "Y"));

    dos64_net_use_info info = {.size = sizeof(info)};

    if(dos64_net_mapping(0, &info) == 0 && !confirm("This disconnects every network drive. Continue?", yes)) return 1;

    // As NET LOGOFF, keeping the user logged on.
    dos64_net_use who = {.size = sizeof(who)};

    dos64_net_who(&who);

    int64_t r = dos64_net_logoff(0);

    if(r < 0) return error(r);

    if(who.user[0]) dos64_net_logon(&who);

    puts("The workstation's connections were stopped successfully.");
    return 0;
}

static void help(const char *command)
{
    if(command && !dos64_stricmp(command, "USE"))
        puts("NET USE [drive: | *] [\\\\computer\\share [password | ?]] [/USER:[domain\\]name]\n"
             "NET USE drive: /DELETE\n"
             "\n"
             "Connects a share to a drive letter, disconnects one, or alone lists them.\n"
             "Without /USER:, the user NET LOGON gave is used.");
    else if(command && !dos64_stricmp(command, "LOGON"))
        puts("NET LOGON [[domain\\]user [password | ?]] [/DOMAIN:name]\n"
             "\n"
             "Gives the user NET USE connects as.");
    else if(command && !dos64_stricmp(command, "TIME"))
        puts("NET TIME [\\\\computer] [/SET [/YES]]\n"
             "\n"
             "Shows a computer's clock, that of the first network drive's by default,\n"
             "and with /SET sets this one's.");
    else
        puts("NET commands:\n"
             "\n"
             "    NET CONFIG    Shows the workstation's settings.\n"
             "    NET HELP      Shows the commands, or one: NET HELP USE.\n"
             "    NET LOGOFF    Disconnects every network drive, and forgets the user.\n"
             "    NET LOGON     Gives the user NET USE connects as.\n"
             "    NET START     Starts the workstation, which DOS64 always runs.\n"
             "    NET STOP      Disconnects every network drive.\n"
             "    NET TIME      Shows a computer's clock, and sets this one's.\n"
             "    NET USE       Connects shares to drive letters, and lists them.");
}

int main(int argc, char **argv)
{
    if(argc < 2 || !strcmp(argv[1], "/?") || !dos64_stricmp(argv[1], "HELP"))
    {
        help(argc > 2 ? argv[2] : NULL);
        return argc < 2 ? 1 : 0;
    }

    if(argc > 2 && !strcmp(argv[2], "/?"))
    {
        help(argv[1]);
        return 0;
    }

    if(!dos64_stricmp(argv[1], "USE")) return use(argc - 2, argv + 2);

    if(!dos64_stricmp(argv[1], "LOGON")) return logon(argc - 2, argv + 2);

    if(!dos64_stricmp(argv[1], "LOGOFF")) return logoff(argc - 2, argv + 2);

    if(!dos64_stricmp(argv[1], "TIME")) return net_time(argc - 2, argv + 2);

    if(!dos64_stricmp(argv[1], "CONFIG")) return config();

    if(!dos64_stricmp(argv[1], "START")) return start(argc - 2, argv + 2);

    if(!dos64_stricmp(argv[1], "STOP")) return stop(argc - 2, argv + 2);

    printf("Error: %s is not a NET command. Type NET HELP for the commands.\n", argv[1]);
    return 1;
}