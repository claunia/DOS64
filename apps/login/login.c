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
 * @file login.c
 * @brief LOGIN: DR-DOS 6's system security at start-up, and its security directory (D241, D242, D243).
 *
 * CONFIG.SYS runs LOGIN with INSTALL=, the security directory after it. There, while security is on, it shows
 * LOGIN.TXT from that directory and takes the User Key or the Master Key, showing LOGIN.ERR after a wrong one, until
 * one is typed; when DOS64 did not start from a secured disk but others are, only a Master Key opens them. At the
 * prompt, LOGIN shows the security directory, or sets it.
 */

#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <ansi/screen.h>
#include <dos64/dos64.h>

#define PATH_BYTES 1024

static void usage(void)
{
    printf("Asks for the system security's key at start-up, or shows or sets the\n"
           "directory of its files.\n\n"
           "LOGIN [path]\n\n"
           "  path  The security directory, which holds USER.SYS, LOGIN.TXT and\n"
           "        LOGIN.ERR.\n\n"
           "CONFIG.SYS runs LOGIN at start-up with INSTALL=, which asks for the User Key\n"
           "or the Master Key while security is on. Typed at the prompt, LOGIN shows\n"
           "the security directory, or with a path sets it.\n");
}

/** Reads a key on the console, a star for each character, when the screen cannot be drawn. */
static void read_plain(char out[ANSI_SCREEN_FIELD + 1])
{
    size_t length = 0;

    printf("Key: ");
    fflush(stdout);

    for(;;)
    {
        int key = (int)(dos64_console_read(0) & 0xFF);

        if(key == '\r') break;

        if(key == 0)
            dos64_console_read(0);
        else if(key == 8 && length)
        {
            length--;
            printf("\b \b");
        }
        else if(key >= ' ' && length < ANSI_SCREEN_FIELD)
        {
            out[length++] = (char)key;
            printf("*");
        }

        fflush(stdout);
    }

    out[length] = '\0';
    printf("\n");
}

/** Asks for a key until one LOGIN takes; @p master_only when only a Master Key will do. */
static void ask(const char *directory, bool master_only)
{
    char   folder[PATH_BYTES];
    size_t n = strlen(directory);

    snprintf(folder, sizeof(folder), "%s%s", directory, n && directory[n - 1] != '\\' ? "\\" : "");

    size_t screen_length, error_length;
    char  *screen = ansi_screen_load(
        folder, "LOGIN.TXT", "\x1b[2J\x1b[10;30HSystem security\x1b[13;30HKey: \x1b[7m" ANSI_SCREEN_MARK "\x1b[0m",
        &screen_length);
    char *wrong = ansi_screen_load(folder, "LOGIN.ERR",
                                   "\x1b[15;24H\x1b[7m Wrong key: press Enter to try again \x1b[0m", &error_length);
    ansi_screen s;

    // Without memory to draw, the keys are still asked for, on the console.
    bool drawn = ansi_screen_open(&s) && screen && wrong;

    dos64_keyboard_secure(1);

    int64_t console = dos64_console_mode(DOS64_CONSOLE_RAW);
    char    typed[ANSI_SCREEN_FIELD + 1];

    for(;;)
    {
        if(drawn)
        {
            ansi_screen_draw(&s, screen, screen_length);
            ansi_screen_read(&s, typed);
        }
        else
            read_plain(typed);

        int64_t which = dos64_security_key(typed);

        if(which == DOS64_SECURITY_MASTER || (which == DOS64_SECURITY_USER && !master_only)) break;

        if(drawn)
        {
            ansi_screen_draw(&s, wrong, error_length);
            ansi_screen_wait_enter(&s);
        }
    }

    if(drawn) ansi_screen_close(&s);

    dos64_console_mode(console >= 0 ? (unsigned)console : 0);
    dos64_keyboard_secure(0);
    free(screen);
    free(wrong);
}

int main(int argc, char **argv)
{
    if(argc > 1 && (!strcmp(argv[1], "/?") || !dos64_stricmp(argv[1], "/H")))
    {
        usage();
        return 0;
    }

    if(argc > 2)
    {
        printf("Too many parameters - %s\n", argv[2]);
        return 1;
    }

    if(argc == 2 && dos64_security_directory(argv[1]) < 0)
    {
        printf("Invalid path - %s\n", argv[1]);
        return 1;
    }

    dos64_security_info info;
    dos64_config_info   config;

    memset(&config, 0, sizeof(config));
    config.size = sizeof(config);

    if(dos64_security_get(&info) < 0) return 1;

    // At the prompt: the security directory.
    if(dos64_syscall(DOS64_SYS_CONFIG_INFO, (uint64_t)&config, 0, 0, 0, 0, 0) < 0 || !config.starting)
    {
        printf("Security path is %s\n", info.directory);
        return 0;
    }

    // At start-up: the User Key or the Master Key while security is on, only a Master Key to open other disks.
    if(info.on || info.closed) ask(info.directory, !info.on);

    return 0;
}