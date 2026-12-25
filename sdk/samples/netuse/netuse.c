// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
 * <https://llvm.org/LICENSE.txt> for the license and its exceptions.
 */
/**
 * @file netuse.c
 * @brief A server's share mapped to a drive letter by a program, as NET USE does: the network drives listed, the new
 * one used as any drive, with a file written, read back and deleted and its directory listed, and the drive dropped.
 *
 * NETUSE \\server\share [user [password [domain]]] maps the share to the highest free letter; without a user the
 * logon is anonymous, which the server may take as its guest's. The network client, SMB.IFS, must be loaded, by IFS=
 * in CONFIG.SYS or DEVLOAD.
 */

#include <stdio.h>
#include <string.h>

#include <dos64.h>

/** The network drives and printers, as NET USE lists them. */
static void list(void)
{
    printf("Status       Local  Remote\n");

    for(unsigned index = 0;; index++)
    {
        dos64_net_use_info info = {.size = sizeof(info)};

        if(dos64_net_mapping(index, &info) < 0) break;

        char local[8];

        if(info.drive)
            snprintf(local, sizeof(local), "%c:", 'A' + info.drive - 1);
        else
            snprintf(local, sizeof(local), "LPT%u:", info.printer);

        printf("%-12s %-6s %s, SMB %x.%x.%x%s%s%s\n", info.connected ? "OK" : "Disconnected", local, info.unc,
               info.dialect >> 8, info.dialect >> 4 & 15, info.dialect & 15, info.user[0] ? ", as " : "", info.user,
               info.guest ? " (guest)" : "");
    }
}

/** Uses the drive as any other: a file written, its directory listed, the file read back and deleted. */
static int use(char letter)
{
    char        path[64];
    const char *text = "Written on a network drive by NETUSE, a DOS64 SDK sample.\r\n";

    snprintf(path, sizeof(path), "%c:\\NETUSE sample file.txt", letter);

    int64_t file = dos64_create(path, 0);

    if(file < 0 || dos64_write(file, text, strlen(text)) != (int64_t)strlen(text))
    {
        printf("Cannot write %s (error %lld)\n", path, (long long)-file);
        return 1;
    }

    dos64_close(file);
    printf("\nWrote \"%s\"\n", path);

    // The share's root directory, with the long names the server keeps.
    char            pattern[8];
    dos64_find_data found;

    snprintf(pattern, sizeof(pattern), "%c:\\*", letter);

    int64_t search = dos64_find_first(pattern, DOS64_ATTR_DIRECTORY, &found);

    printf("Directory of %c:\\\n", letter);

    for(int64_t r = search; r >= 0; r = dos64_find_next(search, &found))
        printf("  %-5s %10llu  %s\n", found.info.attributes & DOS64_ATTR_DIRECTORY ? "<DIR>" : "",
               (unsigned long long)found.info.size, found.name);

    if(search >= 0) dos64_find_close(search);

    // The file read back, as the server keeps it.
    char    back[128] = "";
    int64_t got       = -1;

    file = dos64_open(path, DOS64_OPEN_READ, 0);

    if(file >= 0)
    {
        got = dos64_read(file, back, sizeof(back) - 1);
        dos64_close(file);
    }

    if(got >= 0) back[got] = 0;

    printf("Read back: %s", got > 0 ? back : "nothing\r\n");

    int same = got == (int64_t)strlen(text) && !memcmp(back, text, strlen(text));

    dos64_delete(path);
    printf("Deleted it: the text was %s\n\n", same ? "the same" : "NOT the same");

    return same ? 0 : 1;
}

int main(int argc, char **argv)
{
    if(argc < 2 || strncmp(argv[1], "\\\\", 2))
    {
        printf("NETUSE \\\\server\\share [user [password [domain]]]\n");
        return 1;
    }

    // Drive 0 asks for the highest free letter, as NET USE * does.
    dos64_net_use use_it = {.size = sizeof(use_it), .drive = 0};

    snprintf(use_it.unc, sizeof(use_it.unc), "%s", argv[1]);

    if(argc > 2) snprintf(use_it.user, sizeof(use_it.user), "%s", argv[2]);

    if(argc > 3) snprintf(use_it.password, sizeof(use_it.password), "%s", argv[3]);

    if(argc > 4) snprintf(use_it.domain, sizeof(use_it.domain), "%s", argv[4]);

    int64_t drive = dos64_net_map(&use_it);

    // The password is no longer needed: it does not stay in memory.
    memset(use_it.password, 0, sizeof(use_it.password));

    if(drive < 0)
    {
        printf("Cannot connect %s: %s (error %lld)\n", argv[1],
               drive == -DOS64_E_BAD_NETWORK_PATH        ? "the server cannot be reached"
               : drive == -DOS64_E_NETWORK_ACCESS_DENIED ? "the server refused the user"
               : drive == -DOS64_E_BAD_NETWORK_NAME      ? "the server has no such share"
                                                         : "it failed",
               (long long)-drive);
        return 1;
    }

    char letter = (char)('A' + drive - 1);

    printf("%s is drive %c:\n\n", argv[1], letter);
    list();

    int result = use(letter);

    // Dropped: with force 0 it would fail while a file is still open on the drive.
    int64_t r = dos64_net_unmap((unsigned)drive, 0);

    printf(r >= 0 ? "Drive %c: dropped\n" : "Drive %c: could not be dropped\n", letter);
    list();

    return result || r < 0;
}