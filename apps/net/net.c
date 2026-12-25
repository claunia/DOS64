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
 * NET USE * takes the highest free letter, and NET USE drive: /DELETE [/YES] disconnects one: each a drive, or a
 * printer \DEV\LPTn, attached to SMB.IFS, the SMB client's file system driver, with OS/2's DosFSAttach, which the
 * kernel gives NET LOGON's logon. The name's form tells the client (netname.c): \\server\share and smb:// are
 * SMB.IFS's, server:/export and nfs:// NFS.IFS's, server:volume and afp:// AFP.IFS's, vboxsf://folder, a folder
 * VirtualBox's host shares, VBOXSF.IFS's, and .host:/share or vmware://share, a folder VMware shares, VMHGFS.IFS's;
 * /DELETE detaches a drive from the driver DosQueryFSAttach says has it. NET LOGON gives the user NET USE connects as
 * when it names none, and NET LOGOFF disconnects everything. NET VIEW lists a server's shares, exports or volumes, or
 * VirtualBox's or VMware's folders, NET PASSWORD changes a password on it, and NET TIME shows its clock and sets this
 * one's, each a function of the server's client sent with OS/2's DosFSCtl, given NET LOGON's logon too. NET CONFIG
 * shows the workstation; NET START and NET STOP start and stop the workstation, which is the kernel's and always there,
 * and NET START SERVER and NET STOP SERVER the SMB server, \DOS64\SERVER.EXE, a TSR that NET runs and asks to unload
 * through its multiplex service; NET SHARE lists, adds and removes the shares of that server, which keeps them in
 * SERVER.INI, and NET USER its accounts. NET SCAN, NET JOIN and NET LEAVE find, join and leave Wi-Fi networks
 * (wifi_cmd.c, wifi_ui.c). Errors are told as the Network Client tells them, with their numbers.
 */

#include <dos64/dos64.h>
#include <smb/service.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "net.h"
#include "netname.h"

void print_wrapped(const char *line)
{
    enum
    {
        WIDTH = 79
    };

    while(strlen(line) > WIDTH)
    {
        size_t cut = WIDTH;

        while(cut && line[cut] != ' ') cut--;

        if(!cut) cut = WIDTH;

        printf("%.*s\n", (int)cut, line);
        line += cut;

        while(*line == ' ') line++;
    }

    printf("%s\n", line);
}

/** The network client a command needed, for the message that it is not loaded. */
static const char *client = "SMB.IFS";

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
        case DOS64_E_INVALID_PASSWORD:
            text = "The password is not correct.";
            break;
        case DOS64_E_NOT_SUPPORTED:
            text = "The server asks for what this client does not do, such as an SMB 1 dialect older than NT LM 0.12.";
            break;
        case DOS64_E_NO_REDIRECTOR:
            text = !strcmp(client, "NFS.IFS")   ? "The NFS client is not loaded: load NFS.IFS with IFS= in CONFIG.SYS, "
                                                  "or DEVLOAD."
                   : !strcmp(client, "AFP.IFS") ? "The AFP client is not loaded: load AFP.IFS with IFS= in CONFIG.SYS, "
                                                  "or DEVLOAD."
                   : !strcmp(client, "VBOXSF.IFS")
                       ? "VirtualBox's shared folders are not loaded: load VBOXSF.IFS with IFS= in CONFIG.SYS, or "
                         "DEVLOAD, in a VirtualBox virtual machine."
                   : !strcmp(client, "VMHGFS.IFS")
                       ? "The client of VMware's shared folders is not loaded: load VMHGFS.IFS with IFS= in "
                         "CONFIG.SYS, or DEVLOAD, in a VMware virtual machine."
                   : !strcmp(client, "SMB.IFS")
                       ? "The network client is not loaded: load SMB.IFS with IFS= in CONFIG.SYS, or DEVLOAD."
                       : "No network client is loaded: load SMB.IFS, NFS.IFS or AFP.IFS with IFS= in CONFIG.SYS, or "
                         "DEVLOAD.";
            break;
        default:
            text = "An error occurred.";
            break;
    }

    char line[256];

    snprintf(line, sizeof(line), "Error %lld: %s", (long long)-code, text);
    print_wrapped(line);

    return 1;
}

bool option(const char *argument, const char *name)
{
    size_t length = strlen(name);

    return (argument[0] == '/' || argument[0] == '-') && !dos64_strnicmp(argument + 1, name, length) &&
           (argument[1 + length] == '\0' || argument[1 + length] == ':');
}

/** Whether @p argument is a switch, /name or -name: //server/share is a name, refused as one, not a switch. */
static bool is_switch(const char *argument) { return argument[0] == '-' || (argument[0] == '/' && argument[1] != '/'); }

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

void ask_password(const char *prompt, char *password, size_t size)
{
    size_t n = 0;

    printf("%s: ", prompt);
    fflush(stdout);

    for(;;)
    {
        int64_t key = dos64_console_read(0);

        if(key < 0) break;

        // An extended key, such as an arrow, is not part of a password: its second half is read and dropped.
        if(key == 0)
        {
            dos64_console_read(0);
            continue;
        }

        char c = (char)key;

        if(c == '\r' || c == '\n') break;

        // Esc gives up: nothing typed is kept.
        if(c == 27)
        {
            memset(password, 0, size);
            n = 0;
            break;
        }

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

/** The printer LPTn or LPTn: names, 1 for LPT1, or 0 when it names none. */
static unsigned printer_of(const char *name)
{
    if(dos64_strnicmp(name, "LPT", 3) || name[3] < '1' || name[3] > '3') return 0;

    return name[4] == '\0' || (name[4] == ':' && name[5] == '\0') ? (unsigned)(name[3] - '0') : 0;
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

        char local[8];

        if(info.printer)
            snprintf(local, sizeof(local), "LPT%u:", info.printer);
        else
            snprintf(local, sizeof(local), "%c:", 'A' + info.drive - 1);

        printf("%-12s %-14s %s\n", info.connected ? "OK" : "Disconnected", local, info.unc);
    }

    if(n == 0) puts("There are no entries in the list.");

    puts("The command completed successfully.");
    return 0;
}

/**
 * The volume an AFP name names, as typed, for the question that asks for its password: what follows the colon of
 * server:volume, or the URL's server, up to the next slash.
 */
static void volume_of(const char *name, char *out, size_t size)
{
    const char *at = !dos64_strnicmp(name, "afp://", 6) ? strchr(name + 6, '/') : NULL;

    if(!at)
    {
        at = name[0] == '[' && strchr(name, ']') ? strchr(name, ']') : name;
        at = strchr(at, ':');
    }

    at = at ? at + 1 : name;

    size_t length = strcspn(at, "/");

    if(length >= size) length = size - 1;

    memcpy(out, at, length);
    out[length] = '\0';
}

/**
 * Attaches @p device to @p fsd with @p request: for NET USE *, the highest letter free, the letters in use and those
 * past LASTDRIVE passed over, @p device then the letter tried last. The drive's number, 0, or a negated error.
 */
static int64_t attach(char *device, size_t size, const char *fsd, dos64_net_use *request, bool any)
{
    if(!any) return dos64_fs_attach(device, fsd, request, sizeof(*request), DOS64_FS_ATTACH);

    for(char letter = 'Z'; letter >= 'C'; letter--)
    {
        snprintf(device, size, "%c:", letter);

        int64_t tried = dos64_fs_attach(device, fsd, request, sizeof(*request), DOS64_FS_ATTACH);

        if(tried == -DOS64_E_ALREADY_ASSIGNED || tried == -DOS64_E_INVALID_DRIVE) continue;

        return tried < 0 ? tried : letter - 'A' + 1;
    }

    return -DOS64_E_NO_MORE_FILES;
}

static int use(int argc, char **argv)
{
    const char   *drive = NULL, *unc = NULL, *password = NULL, *user = NULL;
    bool          remove = false;
    dos64_net_use request;
    netname       name;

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
        else if(is_switch(a))
        {
            printf("Error: unknown option %s.\n", a);
            return 1;
        }
        else if(!drive && !unc && (!strcmp(a, "*") || (a[1] == ':' && a[2] == '\0') || printer_of(a)))
            drive = a;
        else if(!unc)
        {
            // One of the six forms, which tells the client; any other is refused, saying why.
            netname_status status = netname_parse(a, &name);

            if(status != NETNAME_OK)
            {
                char line[512];

                print_wrapped(netname_message(status, a, false, line, sizeof(line)));
                return 1;
            }

            unc = a;
        }
        else if(unc && !password)
            password = a;
        else
        {
            puts("Error: the syntax of this command is\n"
                 "NET USE [drive: | * | LPTn:] [name [password | ?]] [/USER:[domain\\]name]\n"
                 "NET USE drive: | LPTn: /DELETE\n"
                 "name: \\\\server\\share or smb://server/share (SMB), server:/export or\n"
                 "nfs://server/export (NFS), server:volume or afp://server/volume (AFP),\n"
                 "vboxsf://folder (VirtualBox's shared folders), .host:/share or\n"
                 "vmware://share (VMware's)");
            return 1;
        }
    }

    if(!drive && !unc) return list();

    unsigned printer = drive ? printer_of(drive) : 0;
    char     device[16];

    // What is attached: the drive "X:", or the printer's device "\DEV\LPTn".
    if(printer)
        snprintf(device, sizeof(device), "\\DEV\\LPT%u", printer);
    else if(drive && *drive != '*')
        snprintf(device, sizeof(device), "%c:", drive[0] & ~0x20);

    if(remove)
    {
        if(!drive || *drive == '*') return error(-DOS64_E_INVALID_DRIVE);

        // The driver that has the drive or the printer, which may be SMB.IFS's or NFS.IFS's.
        dos64_fs_attach_info attached = {.size = sizeof(attached)};

        if(dos64_fs_query_attach(device, 0, DOS64_FSAIL_QUERYNAME, &attached) < 0 || !attached.fsd_name[0] ||
           (attached.type != DOS64_FSAT_REMOTEDRV && attached.type != DOS64_FSAT_PSEUDODEV))
            return error(-DOS64_E_INVALID_DRIVE);

        int64_t r = dos64_fs_attach(device, attached.fsd_name, NULL, 0, DOS64_FS_DETACH);

        if(r < 0) return error(r);

        printf("%s%s was deleted successfully.\n", printer ? device + 5 : device, printer ? ":" : "");
        return 0;
    }

    if(!unc) return error(-DOS64_E_BAD_NETWORK_PATH);

    // The name's form tells its client: SMB.IFS, NFS.IFS, AFP.IFS or VBOXSF.IFS.
    const char *fsd = netname_fsd(name.client);

    client = netname_driver(name.client);

    if(name.client != NETNAME_SMB && printer)
    {
        printf("Error: a%s %s name cannot be a printer: only SMB's printer shares are.\n",
               name.client == NETNAME_VBOXSF ? "" : "n", fsd);
        return 1;
    }

    request.drive   = drive && *drive != '*' && !printer ? (uint8_t)((drive[0] | 0x20) - 'a' + 1) : 0;
    request.printer = (uint8_t)printer;
    strncpy(request.unc, name.name, sizeof(request.unc) - 1);

    if(user) user_of(user, &request);

    if(password && !strcmp(password, "?"))
        ask_password("Type the password for the share", request.password, sizeof(request.password));
    else if(password)
        strncpy(request.password, password, sizeof(request.password) - 1);

    bool    any = !drive || *drive == '*';
    int64_t r   = attach(device, sizeof(device), fsd, &request, any);

    // An AppleShare volume with a password of its own: AFP.IFS asks for it, which NET USE asks the user and gives
    // after the name's terminating zero, up to eight characters.
    size_t length = strlen(request.unc);

    if(r == -DOS64_E_INVALID_PASSWORD && name.client == NETNAME_AFP && length + 10 <= sizeof(request.unc))
    {
        char volume[64], prompt[96];

        volume_of(request.unc, volume, sizeof(volume));
        snprintf(prompt, sizeof(prompt), "Password for volume %s", volume);
        ask_password(prompt, request.unc + length + 1, 9);
        r = attach(device, sizeof(device), fsd, &request, false);
        memset(request.unc + length + 1, 0, sizeof(request.unc) - length - 1);

        if(r == -DOS64_E_INVALID_PASSWORD)
        {
            memset(request.password, 0, sizeof(request.password));
            puts("Error 86: The volume's password is not correct.");
            return 1;
        }

        if(r == 0 && any) r = device[0] - 'A' + 1;
    }

    memset(request.password, 0, sizeof(request.password));

    if(r == -DOS64_E_NO_MORE_FILES)
    {
        puts("Error 18: There are no more drive letters available up to the LASTDRIVE letter.");
        return 1;
    }

    if(r == -DOS64_E_INVALID_DRIVE)
    {
        print_wrapped("Error 15: The drive letter is not valid: it must be from C: to the LASTDRIVE letter.");
        return 1;
    }

    if(r < 0) return error(r);

    if(!printer && (!drive || *drive == '*'))
        printf("Drive %c: is now connected to %s.\n\n", (int)('A' + r - 1), request.unc);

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
        ask_password("Type your password", use.password, sizeof(use.password));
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

/**
 * Sends one of DOS64's network functions to the network client @p fsd by its name, as OS/2's DosFSCtl, which the kernel
 * gives NET LOGON's logon; @p *data_length, when given, gets the bytes the answer takes.
 */
static int64_t fsd_fsctl(const char *fsd, uint32_t function, void *parameters, uint32_t parameters_size, void *data,
                         uint32_t data_size, uint32_t *data_length)
{
    uint32_t given = parameters_size;

    if(data_length) *data_length = 0;

    return dos64_fs_ctl(data, data_size, data_length, parameters, parameters_size, &given, function, fsd, 0,
                        DOS64_FSCTL_FSDNAME);
}

/** Whether the network client @p fsd is loaded: DosFSCtl finds a redirector of its name. */
static bool client_loaded(const char *fsd)
{ return fsd_fsctl(fsd, DOS64_FSCTL_FUNC_NET_SERVER_TIME, NULL, 0, NULL, 0, NULL) != -DOS64_E_NO_REDIRECTOR; }

/**
 * Reads @p text as a server for NET VIEW, NET TIME or NET PASSWORD into @p server: false, with the reason told, when
 * it is not one; and when it is one of a client in @p refused's, which has no such function, said with @p what.
 */
static bool server_of(const char *text, netname *server, netname_client refused, const char *what)
{
    char           line[512];
    netname_status status = netname_server(text, server);

    if(status != NETNAME_OK)
    {
        print_wrapped(netname_message(status, text, true, line, sizeof(line)));
        return false;
    }

    // VMware's shared folders have neither a clock nor passwords.
    if(refused != NETNAME_NONE && server->client == NETNAME_VMHGFS)
    {
        snprintf(line, sizeof(line), "Error: %s names VMware's shared folders, which have no %s.", text, what);
        print_wrapped(line);
        return false;
    }

    // VirtualBox's host has no clock or passwords to ask, as an NFS server has none.
    if(server->client == refused || (refused != NETNAME_NONE && server->client == NETNAME_VBOXSF))
    {
        if(server->client == NETNAME_VBOXSF)
            snprintf(line, sizeof(line), "Error: %s is VirtualBox's host, which has no %s.", text, what);
        else
            snprintf(line, sizeof(line), "Error: %s is an %s server's name, and %s has no %s.", text,
                     netname_fsd(server->client), netname_fsd(server->client), what);
        print_wrapped(line);
        return false;
    }

    return true;
}

/** Whether @p text names a server rather than being a user or a password: \\server, or one of the URLs. */
static bool names_server(const char *text)
{
    return text[0] == '\\' || !dos64_strnicmp(text, "smb://", 6) || !dos64_strnicmp(text, "nfs://", 6) ||
           !dos64_strnicmp(text, "afp://", 6) || !dos64_strnicmp(text, "vboxsf://", 9);
}

/** The server of the first SMB network drive, as "\\\\server" in @p out: NULL when there is none. */
static const char *first_server(char *out, size_t size)
{
    dos64_net_use_info info = {.size = sizeof(info)};

    // An SMB server's, "\\server\share": an NFS export, server:/export, has no clock or password to ask.
    for(unsigned n = 0;; n++)
    {
        info.size = sizeof(info);

        if(dos64_net_mapping(n, &info) < 0) return NULL;

        if(info.unc[0] == '\\') break;
    }

    strncpy(out, info.unc, size - 1);
    out[size - 1] = '\0';

    char *share = strchr(out + 2, '\\');

    if(share) *share = '\0';

    return out;
}

static int net_time(int argc, char **argv)
{
    const char *server = NULL;
    bool        set = false, yes = false;
    char        first[260];
    netname     named = {.client = NETNAME_SMB};

    for(int i = 0; i < argc; i++)
    {
        if(option(argv[i], "SET"))
            set = true;
        else if(option(argv[i], "YES") || option(argv[i], "Y"))
            yes = true;
        else if(is_switch(argv[i]))
        {
            printf("Error: unknown option %s.\n", argv[i]);
            return 1;
        }
        else if(!server_of(argv[i], &named, NETNAME_NFS, "clock NET can read"))
            return 1;
        else
            server = argv[i];
    }

    // Without a server, that of the first network drive.
    if(!server && !(server = first_server(first, sizeof(first))))
    {
        print_wrapped("Error: name a computer, as NET TIME \\\\computer, or connect a drive to one first.");
        return 1;
    }

    char     name[260];
    uint64_t filetime;

    // \\server and smb://server go to SMB.IFS as \\server, afp://server to AFP.IFS as it was typed.
    snprintf(name, sizeof(name), "%s", named.name[0] ? named.name : server);
    client = netname_driver(named.client);

    int64_t r = fsd_fsctl(netname_fsd(named.client), DOS64_FSCTL_FUNC_NET_SERVER_TIME, name, (uint32_t)strlen(name) + 1,
                          &filetime, sizeof(filetime), NULL);

    if(r < 0) return error(r);

    dos64_time t;

    date_of(filetime, &t);
    printf("Current time at %s is %02u-%02u-%04u %02u:%02u:%02u\n", server, t.month, t.day, t.year, t.hour, t.minute,
           t.second);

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

static int view(int argc, char **argv)
{
    dos64_net_use request;
    const char   *server = NULL;
    netname       named;

    memset(&request, 0, sizeof(request));
    request.size = sizeof(request);

    for(int i = 0; i < argc; i++)
        if(option(argv[i], "USER"))
            user_of(strchr(argv[i], ':') ? strchr(argv[i], ':') + 1 : "", &request);
        else if(option(argv[i], "YES") || option(argv[i], "Y"))
            continue;
        else if(is_switch(argv[i]) || server)
        {
            puts("Error: the syntax of this command is\n"
                 "NET VIEW \\\\computer | smb://computer [/USER:[domain\\]name]\n"
                 "NET VIEW server: | nfs://server\n"
                 "NET VIEW afp://server [/USER:name]\n"
                 "NET VIEW vboxsf://\n"
                 "NET VIEW .host: | vmware://");
            return 1;
        }
        else if(!server_of(argv[i], &named, NETNAME_NONE, ""))
            return 1;
        else
            server = argv[i];

    // DOS64 has no browser to list the workgroup's computers: only a computer's shares.
    if(!server)
    {
        print_wrapped("Error: name a computer, as NET VIEW \\\\computer: DOS64 does not browse the workgroup.");
        return 1;
    }

    // \\computer and smb://computer go to SMB.IFS as \\computer; NFS's and AFP's names as they were typed.
    snprintf(request.unc, sizeof(request.unc), "%s", named.name);

    // 256 shares at first, and all of them when the server has more.
    static dos64_net_share first_shares[256];
    dos64_net_share       *shares = first_shares;
    uint32_t               length = 0;

    // The name's form tells the client: NFS.IFS lists an NFS server's exports, AFP.IFS an AFP server's volumes, and
    // VBOXSF.IFS the folders VirtualBox's host shares.
    const char *fsd = netname_fsd(named.client);

    client = netname_driver(named.client);

    int64_t r =
        fsd_fsctl(fsd, DOS64_FSCTL_FUNC_NET_VIEW, &request, sizeof(request), shares, sizeof(first_shares), &length);

    if(r == -DOS64_E_BUFFER_TOO_SMALL && length > sizeof(first_shares))
    {
        uint32_t size = length;

        r = (shares = malloc(size))
                ? fsd_fsctl(fsd, DOS64_FSCTL_FUNC_NET_VIEW, &request, sizeof(request), shares, size, &length)
                : -DOS64_E_NO_MEMORY;
    }

    memset(request.password, 0, sizeof(request.password));

    if(r < 0)
    {
        if(shares != first_shares) free(shares);

        return error(r);
    }

    size_t count = length / sizeof(dos64_net_share);

    printf("Shared resources at %s\n\n"
           "Sharename    Type    Comment\n"
           "-------------------------------------------------------------------------------\n",
           server);

    for(size_t i = 0; i < count; i++)
    {
        static const char *const types[] = {"Disk", "Print", "Comm", "IPC"};
        const dos64_net_share   *share   = &shares[i];

        // The administrative shares, C$ and IPC$, are left out, as Windows does.
        if(share->type & DOS64_SHARE_SPECIAL) continue;

        uint32_t type = share->type & 0xFF;

        printf("%-12s %-7s %s\n", share->name, type < 4 ? types[type] : "", share->remark);
    }

    if(shares != first_shares) free(shares);

    puts("The command completed successfully.");
    return 0;
}

static int password(int argc, char **argv)
{
    static dos64_net_password change;
    const char               *words[3] = {NULL, NULL, NULL};
    int                       n        = 0;
    bool                      named    = false;

    memset(&change, 0, sizeof(change));
    change.size = sizeof(change);

    netname server = {.client = NETNAME_SMB};

    for(int i = 0; i < argc; i++)
        if(names_server(argv[i]))
        {
            if(named || !server_of(argv[i], &server, NETNAME_NFS, "passwords NET can change"))
            {
                if(named) puts("Error: name one computer.");

                memset(&change, 0, sizeof(change));
                return 1;
            }

            strncpy(change.server, server.name, sizeof(change.server) - 1);
            named = true;
        }
        else if(option(argv[i], "DOMAIN"))
        {
            print_wrapped("Error: DOS64 does not find domain controllers: name the computer, as "
                          "NET PASSWORD \\\\computer.");
            return 1;
        }
        else if(n < 3)
            words[n++] = argv[i];

    // With a computer: user, old and new password; without one, the logon's user's on the first drive's server.
    const char *user = named ? words[0] : NULL, *old = words[named ? 1 : 0], *new_password = words[named ? 2 : 1];

    if(!named && !first_server(change.server, sizeof(change.server)))
    {
        print_wrapped("Error: name a computer, as NET PASSWORD \\\\computer, or connect a drive to one first.");
        return 1;
    }

    if(user)
    {
        dos64_net_use who;

        memset(&who, 0, sizeof(who));
        user_of(user, &who);
        strncpy(change.user, who.user, sizeof(change.user) - 1);
        strncpy(change.domain, who.domain, sizeof(change.domain) - 1);
    }

    if(old)
        strncpy(change.old_password, old, sizeof(change.old_password) - 1);
    else
        ask_password("Type your old password", change.old_password, sizeof(change.old_password));

    if(new_password)
        strncpy(change.new_password, new_password, sizeof(change.new_password) - 1);
    else
    {
        char again[sizeof(change.new_password)];

        ask_password("Type your new password", change.new_password, sizeof(change.new_password));
        ask_password("Type your new password again", again, sizeof(again));

        bool same = !strcmp(again, change.new_password);

        memset(again, 0, sizeof(again));

        if(!same)
        {
            memset(&change, 0, sizeof(change));
            puts("Error: the passwords do not match.");
            return 1;
        }
    }

    // \\computer and smb://computer to SMB.IFS, afp://server to AFP.IFS.
    client = netname_driver(server.client);

    int64_t r =
        fsd_fsctl(netname_fsd(server.client), DOS64_FSCTL_FUNC_NET_PASSWORD, &change, sizeof(change), NULL, 0, NULL);

    memset(&change, 0, sizeof(change));

    if(r < 0) return error(r);

    puts("The command completed successfully.");
    return 0;
}

static int config(void)
{
    dos64_net_use who = {.size = sizeof(who)};

    // Without a redirector, NET's system calls fail with DOS64_E_NO_REDIRECTOR.
    bool has_redirector = dos64_net_who(&who) != -DOS64_E_NO_REDIRECTOR;

    // The computer's name is CONFIG.SYS's HOSTNAME, with or without a card (D390).
    char name[64];

    if(dos64_get_host_name(name, sizeof(name)) < 0) strcpy(name, "DOS64");

    printf("Computer name               \\\\%s\n", name);
    printf("User name                   %s\n", who.user[0] ? who.user : "(none)");
    printf("Workgroup                   %s\n", who.domain[0] ? who.domain : "WORKGROUP");
    puts("Workstation root directory  C:\\DOS64");
    bool smb = has_redirector && client_loaded(SMB_FSD), nfs = has_redirector && client_loaded(NFS_FSD);
    bool afp = has_redirector && client_loaded(AFP_FSD), vboxsf = has_redirector && client_loaded(VBOXSF_FSD);
    bool vmhgfs = has_redirector && client_loaded(VMHGFS_FSD);

    if(smb) puts("Redirector                  SMB.IFS: SMB1, SMB2 and SMB3 (to 3.1.1)");

    if(nfs)
        printf("%s NFS.IFS: NFSv3, NFSv4.0 and 4.1\n",
               smb ? "                           " : "Redirector                 ");

    if(afp)
        printf("%s AFP.IFS: AFP 2.1 to 3.3, over TCP\n",
               smb || nfs ? "                           " : "Redirector                 ");

    if(vboxsf)
        printf("%s VBOXSF.IFS: VirtualBox's shared folders\n",
               smb || nfs || afp ? "                           " : "Redirector                 ");

    if(vmhgfs)
        printf("%s VMHGFS.IFS: VMware's shared folders, HGFS\n",
               smb || nfs || afp || vboxsf ? "                           " : "Redirector                 ");

    if(!smb && !nfs && !afp && !vboxsf && !vmhgfs)
        puts("Redirector                  None: neither SMB.IFS, NFS.IFS, AFP.IFS, VBOXSF.IFS nor VMHGFS.IFS is "
             "loaded");

    puts("The command completed successfully.");
    return 0;
}

static bool server_running(void) { return dos64_service_call(SMB_SERVICE, SMB_SERVICE_RUNNING, 0) > 0; }

/** NET START SERVER: runs \DOS64\SERVER.EXE of the boot drive, which stays resident. */
static int start_server(void)
{
    if(server_running())
    {
        puts("The Server service has already been started.");
        return 2;
    }

    const char *comspec = getenv("COMSPEC");
    char        path[64];

    snprintf(path, sizeof(path), "%c:\\DOS64\\SERVER.EXE", comspec && comspec[1] == ':' ? comspec[0] : 'C');
    puts("The Server service is starting.");

    // SERVER.EXE says why when it cannot start: SERVER.INI, the network, memory.
    int64_t code = dos64_exec(path, "/Q", NULL, 0);

    if(code < 0) return error(code);

    if(!server_running())
    {
        puts("The Server service could not be started.");
        return 2;
    }

    puts("The Server service was started successfully.");
    return 0;
}

/** NET STOP SERVER: asks SERVER.EXE to end its connections and unload. */
static int stop_server(void)
{
    if(!server_running())
    {
        puts("The Server service is not started.");
        return 2;
    }

    puts("The Server service is stopping.");

    int64_t r = dos64_service_call(SMB_SERVICE, SMB_SERVICE_STOP, 0);

    if(r < 0) return error(r);

    puts("The Server service was stopped successfully.");
    return 0;
}

#define SHARES_MAX 64

/** A share error, with its number, as LAN Manager's NET SHARE tells them. */
static int share_error(int64_t code)
{
    switch(-code)
    {
        case DOS64_E_FILE_EXISTS:
            puts("Error 2118: The share name entered may already be in use on this server.");
            return 2;
        case DOS64_E_PATH_NOT_FOUND:
            puts("Error 2116: The device or directory does not exist.");
            return 2;
        case DOS64_E_FILE_NOT_FOUND:
            puts("Error 2310: This shared resource does not exist.");
            return 2;
        case DOS64_E_INVALID_NAME:
            puts("Error 1215: The format of the specified network name is not valid.");
            return 2;
        case DOS64_E_NO_MEMORY:
            puts("Error 2121: The server cannot share more resources.");
            return 2;
        default:
            return error(code);
    }
}

static void show_share(const smb_service_share *s)
{
    printf("Share name        %s\nPath              %s\nRemark            %s\nEncrypted         %s\n", s->name, s->path,
           s->remark, s->encrypt ? "Yes" : "No");
}

/**
 * NET SHARE lists the server's shares; NET SHARE name shows one; NET SHARE name=path [/REMARK:text] [/ENCRYPT] shares
 * a directory; NET SHARE name /DELETE stops sharing it. The running server does it, and keeps it in SERVER.INI.
 */
static int share(int argc, char **argv)
{
    static smb_service_share shares[SHARES_MAX];
    smb_service_share_list   list = {SHARES_MAX, 0, shares};

    if(!server_running())
    {
        puts("The Server service is not started: NET START SERVER starts it.");
        return 2;
    }

    if(!argc)
    {
        int64_t total = dos64_service_call(SMB_SERVICE, SMB_SERVICE_SHARE_LIST, (uint64_t)(uintptr_t)&list);

        if(total < 0) return error(total);

        printf("\nShare name   Resource                        Remark\n\n"
               "-------------------------------------------------------------------------------\n"
               "%-12s %-31s %s\n",
               "IPC$", "", "Remote IPC");

        for(uint32_t i = 0; i < list.count; i++)
            printf("%-12s %-31s %s\n", shares[i].name, shares[i].path, shares[i].remark);

        puts("The command completed successfully.");
        return 0;
    }

    const char *equals = strchr(argv[0], '=');
    bool        remove = false, encrypt = false;
    const char *remark = "";

    for(int i = 1; i < argc; i++)
        if(option(argv[i], "DELETE") || option(argv[i], "D"))
            remove = true;
        else if(option(argv[i], "ENCRYPT"))
            encrypt = true;
        else if(option(argv[i], "REMARK") && argv[i][7] == ':')
            remark = argv[i] + 8;
        else if(option(argv[i], "UNLIMITED"))
            continue;
        else
        {
            printf("Error: %s is not an option of NET SHARE.\n", argv[i]);
            return 1;
        }

    if(equals)
    {
        smb_service_share s = {0};
        size_t            n = (size_t)(equals - argv[0]);

        if(remove || !n || n >= sizeof(s.name) || !equals[1]) return share_error(-DOS64_E_INVALID_NAME);

        memcpy(s.name, argv[0], n);
        snprintf(s.path, sizeof(s.path), "%s", equals + 1);
        snprintf(s.remark, sizeof(s.remark), "%s", remark);
        s.encrypt = encrypt;

        int64_t r = dos64_service_call(SMB_SERVICE, SMB_SERVICE_SHARE_ADD, (uint64_t)(uintptr_t)&s);

        if(r < 0) return share_error(r);

        printf("%s was shared successfully.\n", s.name);
        return 0;
    }

    if(remove)
    {
        int64_t r = dos64_service_call(SMB_SERVICE, SMB_SERVICE_SHARE_DELETE, (uint64_t)(uintptr_t)argv[0]);

        if(r < 0) return share_error(r);

        printf("%s was deleted successfully.\n", argv[0]);
        return 0;
    }

    // One share's details.
    int64_t total = dos64_service_call(SMB_SERVICE, SMB_SERVICE_SHARE_LIST, (uint64_t)(uintptr_t)&list);

    if(total < 0) return error(total);

    for(uint32_t i = 0; i < list.count; i++)
        if(!dos64_stricmp(shares[i].name, argv[0]))
        {
            show_share(&shares[i]);
            puts("The command completed successfully.");
            return 0;
        }

    return share_error(-DOS64_E_FILE_NOT_FOUND);
}

#define USERS_MAX 64

/** An account error, with its number, as LAN Manager's NET USER tells them. */
static int user_error(int64_t code)
{
    switch(-code)
    {
        case DOS64_E_FILE_EXISTS:
            puts("Error 2224: The account already exists.");
            return 2;
        case DOS64_E_FILE_NOT_FOUND:
            puts("Error 2221: The user name could not be found.");
            return 2;
        case DOS64_E_INVALID_NAME:
            puts("Error 1315: The name provided is not a properly formed account name.");
            return 2;
        default:
            return error(code);
    }
}

/**
 * NET USER lists the server's accounts; NET USER name shows one; NET USER name [password | *] /ADD adds one; NET USER
 * name password | * changes its password; NET USER name /DELETE removes it. The running server keeps them in
 * SERVER.INI, as the NT hashes of their passwords.
 */
static int user(int argc, char **argv)
{
    static char           names[USERS_MAX][64];
    smb_service_user_list list = {USERS_MAX, 0, names};

    if(!server_running())
    {
        puts("The Server service is not started: NET START SERVER starts it.");
        return 2;
    }

    if(!argc)
    {
        int64_t total = dos64_service_call(SMB_SERVICE, SMB_SERVICE_USER_LIST, (uint64_t)(uintptr_t)&list);

        if(total < 0) return error(total);

        printf("\nUser accounts of the Server service\n\n"
               "-------------------------------------------------------------------------------\n");

        for(uint32_t i = 0; i < list.count; i++)
            printf("%-25s%s", names[i], i % 3 == 2 || i + 1 == list.count ? "\n" : "");

        puts("The command completed successfully.");
        return 0;
    }

    bool        add = false, remove = false;
    const char *password = NULL;

    for(int i = 1; i < argc; i++)
        if(option(argv[i], "ADD"))
            add = true;
        else if(option(argv[i], "DELETE") || option(argv[i], "DEL"))
            remove = true;
        else if(argv[i][0] != '/' && !password)
            password = argv[i];
        else
        {
            printf("Error: %s is not an option of NET USER.\n", argv[i]);
            return 1;
        }

    if(remove)
    {
        int64_t r = dos64_service_call(SMB_SERVICE, SMB_SERVICE_USER_DELETE, (uint64_t)(uintptr_t)argv[0]);

        if(r < 0) return user_error(r);

        puts("The command completed successfully.");
        return 0;
    }

    // NET USER name alone shows the account.
    if(!add && !password)
    {
        int64_t total = dos64_service_call(SMB_SERVICE, SMB_SERVICE_USER_LIST, (uint64_t)(uintptr_t)&list);

        if(total < 0) return error(total);

        for(uint32_t i = 0; i < list.count; i++)
            if(!dos64_stricmp(names[i], argv[0]))
            {
                printf("User name                    %s\nAccount active               Yes\n"
                       "Password kept as             its NT hash, in SERVER.INI\n",
                       names[i]);
                puts("The command completed successfully.");
                return 0;
            }

        return user_error(-DOS64_E_FILE_NOT_FOUND);
    }

    smb_service_user u = {.add = add};

    if(snprintf(u.name, sizeof(u.name), "%s", argv[0]) >= (int)sizeof(u.name)) return user_error(-DOS64_E_INVALID_NAME);

    // * asks for the password, twice, not shown.
    if(!password || !strcmp(password, "*"))
    {
        char again[sizeof(u.password)];

        ask_password("Type a password for the user", u.password, sizeof(u.password));
        ask_password("Retype the password to confirm", again, sizeof(again));

        bool same = !strcmp(u.password, again);

        memset(again, 0, sizeof(again));

        if(!same)
        {
            memset(u.password, 0, sizeof(u.password));
            puts("Error 2245: The passwords do not match.");
            return 2;
        }
    }
    else if(snprintf(u.password, sizeof(u.password), "%s", password) >= (int)sizeof(u.password))
    {
        puts("Error 2245: The password is too long.");
        return 2;
    }

    int64_t r = dos64_service_call(SMB_SERVICE, SMB_SERVICE_USER_SET, (uint64_t)(uintptr_t)&u);

    memset(u.password, 0, sizeof(u.password));

    if(r < 0) return user_error(r);

    puts("The command completed successfully.");
    return 0;
}

static int start(int argc, char **argv)
{
    if(argc > 0 && !dos64_stricmp(argv[0], "SERVER")) return start_server();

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
    if(argc > 0 && !dos64_stricmp(argv[0], "SERVER")) return stop_server();

    if(argc > 0 && argv[0][0] != '/' && dos64_stricmp(argv[0], "WORKSTATION") && dos64_stricmp(argv[0], "BASIC") &&
       dos64_stricmp(argv[0], "FULL"))
    {
        printf("Error: %s is not a service DOS64 has.\n", argv[0]);
        return 1;
    }

    bool yes = argc > 0 && (option(argv[argc - 1], "YES") || option(argv[argc - 1], "Y"));

    dos64_net_use_info info = {.size = sizeof(info)};

    if(dos64_net_mapping(0, &info) == 0 && !confirm("This disconnects every network drive and printer. Continue?", yes))
        return 1;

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
        puts("NET USE [drive: | * | LPTn:] [name [password | ?]] [/USER:[domain\\]name]\n"
             "NET USE drive: | LPTn: /DELETE\n"
             "\n"
             "Connects a share to a drive letter, or a printer share to LPT1: to LPT3:,\n"
             "disconnects one, or alone lists them. The name's form tells the network\n"
             "client that connects it:\n"
             "  \\\\server\\share or smb://server/share    an SMB share, through SMB.IFS\n"
             "  server:/export or nfs://server/export   an NFS export, through NFS.IFS\n"
             "  server:volume or afp://server/volume    an AFP volume, through AFP.IFS\n"
             "  vboxsf://folder                         a folder VirtualBox's host shares,\n"
             "                                          through VBOXSF.IFS\n"
             "  .host:/share or vmware://share          a VMware shared folder, through\n"
             "                                          VMHGFS.IFS\n"
             "A server's name has more than one letter. An afp:// name may give the user,\n"
             "the logon method and the port, never the password, as\n"
             "afp://user;AUTH=method@server:port/volume. Without /USER:, the user NET LOGON\n"
             "gave is used; NFS.IFS connects as the user NFS.INI gives. An AFP volume with a\n"
             "password of its own has it asked for.");
    else if(command && !dos64_stricmp(command, "LOGON"))
        puts("NET LOGON [[domain\\]user [password | ?]] [/DOMAIN:name]\n"
             "\n"
             "Gives the user NET USE connects as.");
    else if(command && (!dos64_stricmp(command, "START") || !dos64_stricmp(command, "STOP")))
        puts("NET START [WORKSTATION | SERVER]\n"
             "NET STOP [WORKSTATION [/YES] | SERVER]\n"
             "\n"
             "The workstation is part of DOS64: NET STOP disconnects every network drive\n"
             "and printer. SERVER is the SMB server, \\DOS64\\SERVER.EXE, sharing what\n"
             "\\DOS64\\SERVER.INI names: NET START SERVER loads it, NET STOP SERVER ends its\n"
             "connections and unloads it.");
    else if(command && !dos64_stricmp(command, "USER"))
        puts("NET USER\n"
             "NET USER username\n"
             "NET USER username [password | *] /ADD\n"
             "NET USER username password | *\n"
             "NET USER username /DELETE\n"
             "\n"
             "Lists the server's accounts, shows one, adds one, changes its password, or\n"
             "removes it, ending its sessions. * asks for the password without showing it.\n"
             "The server must be running (NET START SERVER); it keeps the accounts in\n"
             "\\DOS64\\SERVER.INI, with their passwords' NT hashes only.");
    else if(command && !dos64_stricmp(command, "SHARE"))
        puts("NET SHARE\n"
             "NET SHARE sharename\n"
             "NET SHARE sharename=drive:path [/REMARK:\"text\"] [/ENCRYPT]\n"
             "NET SHARE sharename /DELETE\n"
             "\n"
             "Lists the server's shares, shows one, shares a directory, or stops sharing\n"
             "one. /ENCRYPT has clients encrypt what they send and receive. The server must\n"
             "be running (NET START SERVER); what changes is kept in \\DOS64\\SERVER.INI.");
    else if(command && !dos64_stricmp(command, "VIEW"))
        puts("NET VIEW \\\\computer | smb://computer [/USER:[domain\\]name]\n"
             "NET VIEW server: | nfs://server\n"
             "NET VIEW afp://server [/USER:name]\n"
             "NET VIEW vboxsf://\n"
             "NET VIEW .host: | vmware://\n"
             "\n"
             "Lists a computer's shares. Without /USER:, the user NET LOGON gave is used.\n"
             "server: or nfs://server lists an NFS server's exports, through NFS.IFS,\n"
             "afp://server an AFP server's volumes, through AFP.IFS, vboxsf:// the folders\n"
             "VirtualBox's host shares, through VBOXSF.IFS, and .host: the folders VMware\n"
             "shares, through VMHGFS.IFS.");
    else if(command && !dos64_stricmp(command, "PASSWORD"))
        puts("NET PASSWORD [oldpassword [newpassword]]\n"
             "NET PASSWORD \\\\computer [[domain\\]user [oldpassword [newpassword]]]\n"
             "\n"
             "Changes a password on a computer: by default, the user NET LOGON gave on the\n"
             "computer of the first network drive. Passwords not given are asked for.\n"
             "The computer may be named smb://computer too, or afp://server for an AFP\n"
             "server, through AFP.IFS.");
    else if(command && !dos64_stricmp(command, "SCAN"))
        puts("NET SCAN [interface] [/LIST]\n"
             "\n"
             "Scans for Wi-Fi networks with a Wi-Fi interface, the first by default, and\n"
             "lists them in a window to join one: Enter joins the network selected, asking\n"
             "for its passphrase, F5 scans again, Leave leaves the network joined, and Esc\n"
             "ends. /LIST, or output redirected, prints them as a table instead.\n"
             "interface is the Wi-Fi interface's name, as WLAN0, or its number from 0.");
    else if(command && !dos64_stricmp(command, "JOIN"))
        puts("NET JOIN network [/KEY:file | /PASSWORD:?] [/INTERFACE:n] [/SAVE]\n"
             "\n"
             "Joins a Wi-Fi network by its name, and waits for DHCP to give an address.\n"
             "/KEY:file reads the passphrase from the first line of a file; /PASSWORD:?,\n"
             "or nothing for a network that has security, asks for it without showing it.\n"
             "/INTERFACE:n names the Wi-Fi interface, the first by default. /SAVE saves\n"
             "the network once joined, with its passphrase, in \\DOS64\\NET.CFG, so that\n"
             "DOS64 joins it when it starts and when the card is added. Esc stops.\n"
             "Exit codes: 0 joined, 1 a wrong parameter or NET.CFG not written, 2 not\n"
             "joined, 3 a wrong passphrase, 4 a security DOS64 does not do yet, 5 joined\n"
             "without an address.");
    else if(command && !dos64_stricmp(command, "FORGET"))
        puts("NET FORGET network\n"
             "\n"
             "Takes a Wi-Fi network out of \\DOS64\\NET.CFG, from every Wi-Fi section, so\n"
             "that DOS64 no longer joins it by itself. A network joined stays joined.\n"
             "Exit codes: 0 forgotten, 1 NET.CFG not read or written, 2 not saved.");
    else if(command && !dos64_stricmp(command, "LEAVE"))
        puts("NET LEAVE [/INTERFACE:n]\n"
             "\n"
             "Leaves the Wi-Fi network joined. /INTERFACE:n names the Wi-Fi interface, the\n"
             "first by default.");
    else if(command && !dos64_stricmp(command, "TIME"))
        puts("NET TIME [\\\\computer | smb://computer | afp://server] [/SET [/YES]]\n"
             "\n"
             "Shows a computer's clock, that of the first network drive's by default,\n"
             "and with /SET sets this one's. afp://server asks an AFP server, through\n"
             "AFP.IFS.");
    else
        puts("NET commands:\n"
             "\n"
             "    NET CONFIG    Shows the workstation's settings.\n"
             "    NET FORGET    Takes a Wi-Fi network out of NET.CFG.\n"
             "    NET HELP      Shows the commands, or one: NET HELP USE.\n"
             "    NET JOIN      Joins a Wi-Fi network.\n"
             "    NET LEAVE     Leaves the Wi-Fi network joined.\n"
             "    NET LOGOFF    Disconnects every network drive and printer, and forgets\n"
             "                  the user.\n"
             "    NET LOGON     Gives the user NET USE connects as.\n"
             "    NET PASSWORD  Changes a password on a computer.\n"
             "    NET SCAN      Lists the Wi-Fi networks in range, to join one.\n"
             "    NET START     Starts the workstation, which DOS64 always runs, or the\n"
             "                  server.\n"
             "    NET SHARE     Lists, adds and removes the server's shares.\n"
             "    NET STOP      Disconnects every network drive and printer, or stops the\n"
             "                  server.\n"
             "    NET TIME      Shows a computer's clock, and sets this one's.\n"
             "    NET USE       Connects shares to drive letters and printers, and lists\n"
             "                  them.\n"
             "    NET USER      Lists, adds and removes the server's accounts.\n"
             "    NET VIEW      Lists a computer's shares.");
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

    if(!dos64_stricmp(argv[1], "VIEW")) return view(argc - 2, argv + 2);

    if(!dos64_stricmp(argv[1], "PASSWORD")) return password(argc - 2, argv + 2);

    if(!dos64_stricmp(argv[1], "CONFIG")) return config();

    if(!dos64_stricmp(argv[1], "START")) return start(argc - 2, argv + 2);

    if(!dos64_stricmp(argv[1], "STOP")) return stop(argc - 2, argv + 2);

    if(!dos64_stricmp(argv[1], "SHARE")) return share(argc - 2, argv + 2);

    if(!dos64_stricmp(argv[1], "USER")) return user(argc - 2, argv + 2);

    if(!dos64_stricmp(argv[1], "SCAN")) return net_scan(argc - 2, argv + 2);

    if(!dos64_stricmp(argv[1], "JOIN")) return net_join(argc - 2, argv + 2);

    if(!dos64_stricmp(argv[1], "LEAVE")) return net_leave(argc - 2, argv + 2);

    if(!dos64_stricmp(argv[1], "FORGET")) return net_forget(argc - 2, argv + 2);

    printf("Error: %s is not a NET command. Type NET HELP for the commands.\n", argv[1]);
    return 1;
}