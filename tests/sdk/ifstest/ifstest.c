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
 * @file ifstest.c
 * @brief IFSTEST.EXE: checks the installable file systems' system calls (D392).
 *
 *     IFSTEST drive: [\\server]
 *
 * On a drive of a built-in file system driver: FS_QUERY_ATTACH tells it a local drive of FAT, EXFAT or CDFS, the first
 * drive and the first device; FS_CTL sends OS/2's EA sizes function to the driver by its name, by the drive's root
 * and by an open file's handle, and refuses DOS64's own functions and ones the driver has not; FS_ATTACH finds no
 * remote driver to attach to. Twenty-four searches of the drive's root, left open as DOS programs leave theirs, each go
 * on where they were, though the kernel keeps only so many open in their driver. The network's FSCTL functions are
 * refused by a path, to a local driver and to none. With a server, which SMB.IFS reaches as NET LOGON's user, they go
 * to SMB.IFS by its name and answer as NET's own system calls do: the server's clock and shares, too many of them for
 * one share's room, and the logon never given back. Ends with "IFSTEST: passed", exit code 0, or "IFSTEST: FAILED",
 * exit code 1.
 */

#include <stdio.h>
#include <string.h>

#include <dos64.h>

static int failures;

/** Says what @p what gave, and counts it as a failure unless it is @p expected. */
static void check(const char *what, int64_t result, int64_t expected)
{
    printf("IFSTEST: %s: %lld%s\n", what, (long long)result, result == expected ? "" : " (wrong)");

    if(result != expected) failures++;
}

static void check_true(const char *what, int ok)
{
    printf("IFSTEST: %s%s\n", what, ok ? "" : " (wrong)");

    if(!ok) failures++;
}

/** Sends FSCTL function 2, the EA sizes, routed as @p method says: two unsigned shorts of 0 back. */
static void ea_sizes(const char *what, const char *route, int64_t handle, uint32_t method)
{
    unsigned short sizes[2] = {0xFFFF, 0xFFFF};
    uint32_t       length   = 0;

    check(what, dos64_fs_ctl(sizes, sizeof(sizes), &length, NULL, 0, NULL, 2, route, handle, method), 0);
    check_true("  four bytes of zeros", length == 4 && !sizes[0] && !sizes[1]);
}

/** The network's functions to SMB.IFS, by its name, beside NET's own system calls, as NET LOGON's user. */
static void network(const char *server)
{
    uint64_t time = 0, by_ctl = 0;
    uint32_t length = 0, given = (uint32_t)strlen(server) + 1;
    char     name[260];

    snprintf(name, sizeof(name), "%s", server);
    check("the server's clock by NET's call", dos64_net_server_time(server, &time), 0);
    check("the server's clock by FS_CTL",
          dos64_fs_ctl(&by_ctl, sizeof(by_ctl), &length, name, given, &given, DOS64_FSCTL_FUNC_NET_SERVER_TIME, "SMB",
                       0, DOS64_FSCTL_FSDNAME),
          0);

    // Read a moment apart: within a minute, in FILETIME's steps of 100 ns.
    check_true("  8 bytes, the same clock", length == 8 && time && by_ctl >= time && by_ctl - time < 600000000ull);

    static dos64_net_share shares[16];
    dos64_net_use          use = {.size = sizeof(use)};

    snprintf(use.unc, sizeof(use.unc), "%s", server);

    int64_t count = dos64_net_view(&use, shares, 16);

    check_true("the shares by NET's call", count >= 2);

    given  = sizeof(use);
    length = 0;
    check("the shares by FS_CTL",
          dos64_fs_ctl(shares, sizeof(shares), &length, &use, sizeof(use), &given, DOS64_FSCTL_FUNC_NET_VIEW, "SMB", 0,
                       DOS64_FSCTL_FSDNAME),
          0);
    check_true("  as many", count >= 0 && length == (uint64_t)count * sizeof(dos64_net_share));
    check_true("  the logon not given back", given == 0 && !use.user[0] && !use.password[0]);

    given  = sizeof(use);
    length = 0;
    check("the shares in one share's room",
          dos64_fs_ctl(shares, sizeof(shares[0]), &length, &use, sizeof(use), &given, DOS64_FSCTL_FUNC_NET_VIEW, "SMB",
                       0, DOS64_FSCTL_FSDNAME),
          -DOS64_E_BUFFER_TOO_SMALL);
    check_true("  the room all of them take", count >= 0 && length == (uint64_t)count * sizeof(dos64_net_share));
}

int main(int argc, char *argv[])
{
    dos64_fs_attach_info info;
    char                 root[4];

    if(argc < 2 || argc > 3 || strlen(argv[1]) != 2 || argv[1][1] != ':')
    {
        puts("IFSTEST drive: [\\\\server]");
        return 2;
    }

    snprintf(root, sizeof(root), "%c:\\", argv[1][0]);

    memset(&info, 0, sizeof(info));
    info.size = sizeof(info);
    check("query the drive", dos64_fs_query_attach(argv[1], 0, DOS64_FSAIL_QUERYNAME, &info), 0);
    printf("IFSTEST: %s is %s of %s\n", info.name, info.type == DOS64_FSAT_LOCALDRV ? "a local drive" : "another",
           info.fsd_name);
    check_true("  a local drive of a built-in driver",
               info.type == DOS64_FSAT_LOCALDRV && (!strcmp(info.fsd_name, "FAT") || !strcmp(info.fsd_name, "EXFAT") ||
                                                    !strcmp(info.fsd_name, "CDFS")));

    char fsd[16];

    strcpy(fsd, info.fsd_name);

    info.size = sizeof(info);
    check("query the first drive", dos64_fs_query_attach(NULL, 1, DOS64_FSAIL_DRVNUMBER, &info), 0);
    info.size = sizeof(info);
    check("query the first device", dos64_fs_query_attach(NULL, 1, DOS64_FSAIL_DEVNUMBER, &info), 0);
    check_true("  a character device", info.type == DOS64_FSAT_CHARDEV && !strncmp(info.name, "\\DEV\\", 5));
    info.size = sizeof(info);
    check("query NUL", dos64_fs_query_attach("NUL", 0, DOS64_FSAIL_QUERYNAME, &info), 0);
    info.size = sizeof(info);
    check("query past the last device", dos64_fs_query_attach(NULL, 1000, DOS64_FSAIL_DEVNUMBER, &info),
          -DOS64_E_NO_MORE_FILES);

    ea_sizes("EA sizes by the driver's name", fsd, 0, DOS64_FSCTL_FSDNAME);
    ea_sizes("EA sizes by the drive's root", root, 0, DOS64_FSCTL_PATHNAME);

    int64_t handle = dos64_open("IFSTEST.TMP", DOS64_OPEN_READ_WRITE | DOS64_OPEN_CREATE | DOS64_OPEN_TRUNCATE, 0);

    if(handle >= 0)
    {
        ea_sizes("EA sizes by a handle", NULL, handle, DOS64_FSCTL_HANDLE);
        dos64_close(handle);
        dos64_delete("IFSTEST.TMP");
    }

    check("a function of DOS64's", dos64_fs_ctl(NULL, 0, NULL, NULL, 0, NULL, 0x8000, fsd, 0, DOS64_FSCTL_FSDNAME),
          -DOS64_E_INVALID_FUNCTION);
    check("a function the driver has not",
          dos64_fs_ctl(NULL, 0, NULL, NULL, 0, NULL, 0x1234, fsd, 0, DOS64_FSCTL_FSDNAME), -DOS64_E_NOT_SUPPORTED);
    check("a driver there is not", dos64_fs_ctl(NULL, 0, NULL, NULL, 0, NULL, 2, "NOSUCH", 0, DOS64_FSCTL_FSDNAME),
          -DOS64_E_INVALID_DRIVE);
    check("attach to a local driver", dos64_fs_attach("Y:", fsd, NULL, 0, DOS64_FS_ATTACH), -DOS64_E_NO_REDIRECTOR);

    // The network's functions: by name, to a network client's driver alone.
    char server[] = "SERVER";

    check("a network function by a path",
          dos64_fs_ctl(NULL, 0, NULL, server, sizeof(server), NULL, DOS64_FSCTL_FUNC_NET_SERVER_TIME, root, 0,
                       DOS64_FSCTL_PATHNAME),
          -DOS64_E_INVALID_FUNCTION);
    check("a network function to a local driver",
          dos64_fs_ctl(NULL, 0, NULL, server, sizeof(server), NULL, DOS64_FSCTL_FUNC_NET_SERVER_TIME, fsd, 0,
                       DOS64_FSCTL_FSDNAME),
          -DOS64_E_NO_REDIRECTOR);
    check("a network function to no driver",
          dos64_fs_ctl(NULL, 0, NULL, server, sizeof(server), NULL, DOS64_FSCTL_FUNC_NET_VIEW, "NOSUCH", 0,
                       DOS64_FSCTL_FSDNAME),
          -DOS64_E_NO_REDIRECTOR);
    check("a function of DOS64's past the network's",
          dos64_fs_ctl(NULL, 0, NULL, NULL, 0, NULL, 0x8200, fsd, 0, DOS64_FSCTL_FSDNAME), -DOS64_E_INVALID_FUNCTION);

    if(argc == 3) network(argv[2]);

    // Searches left open: each goes on with the entries a search alone gives, in their order.
    enum
    {
        SEARCHES = 24
    };

    static dos64_find_data alone[3], data;
    int64_t                searches[SEARCHES];
    char                   pattern[8];
    int                    wrong = 0;

    snprintf(pattern, sizeof(pattern), "%c:\\*", argv[1][0]);

    int64_t one = dos64_find_first(pattern, DOS64_ATTR_DIRECTORY, &alone[0]);

    if(one >= 0 && dos64_find_next(one, &alone[1]) == 0 && dos64_find_next(one, &alone[2]) == 0)
    {
        dos64_find_close(one);

        for(int i = 0; i < SEARCHES; i++)
        {
            searches[i] = dos64_find_first(pattern, DOS64_ATTR_DIRECTORY, &data);

            if(searches[i] < 0 || strcmp(data.name, alone[0].name)) wrong++;
        }

        for(int step = 1; step < 3; step++)
            for(int i = 0; i < SEARCHES; i++)
                if(searches[i] >= 0 &&
                   (dos64_find_next(searches[i], &data) != 0 || strcmp(data.name, alone[step].name)))
                    wrong++;

        for(int i = 0; i < SEARCHES; i++)
            if(searches[i] >= 0) dos64_find_close(searches[i]);

        check("searches left open going on", wrong, 0);
    }
    else
        check_true("a root with three entries to search", 0);

    puts(failures ? "IFSTEST: FAILED" : "IFSTEST: passed");
    return failures ? 1 : 0;
}