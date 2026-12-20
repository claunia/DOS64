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
 * @file lock.c
 * @brief LOCK: locks the computer until its password is typed, as DR-DOS 6's did (D240).
 *
 * LOCK password shows LOCK.TXT, beside LOCK.EXE, with the password's field where it says <PASSWORD>, and keeps the
 * keyboard to itself with the keyboard's secure mode until the password, up to 12 characters in either case, is
 * typed; after a wrong one it shows LOCK.ERR until Enter. Both are text with ANSI's colours and cursor movements, which
 * lib/ansi's screens draw, with or without ANSI.SYS. Without a password, while system security is on, the User Key or
 * the Master Key unlocks it (D243).
 */

#include <ctype.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <ansi/screen.h>
#include <dos64/dos64.h>

#define PATH_BYTES 1024

static void usage(void)
{
    printf("Locks the computer until its password is typed.\n\n"
           "LOCK [password]\n\n"
           "  password  What unlocks it: up to 12 letters, digits or signs, in\n"
           "            either case. Without it, while system security is on, the\n"
           "            User Key or the Master Key does.\n\n"
           "While it is locked, LOCK shows LOCK.TXT, kept beside LOCK.EXE, and keeps\n"
           "every key, Ctrl+Alt+Del too, until the password is typed and Enter\n"
           "pressed; a wrong one shows LOCK.ERR.\n");
}

static bool same_password(const char *a, const char *b)
{
    for(; *a && *b; a++, b++)
        if(toupper((unsigned char)*a) != toupper((unsigned char)*b)) return false;

    return !*a && !*b;
}

int main(int argc, char **argv)
{
    if(argc > 1 && (!strcmp(argv[1], "/?") || !dos64_stricmp(argv[1], "/H")))
    {
        usage();
        return 0;
    }

    // Without a password, the system security's keys unlock it, while it is on (D243).
    dos64_security_info security;

    if(argc < 2 && (dos64_security_get(&security) < 0 || !security.on))
    {
        printf("A password must be given to lock the computer, as system security is not on.\n");
        return 1;
    }

    if(argc > 2 || (argc == 2 && strlen(argv[1]) > ANSI_SCREEN_FIELD))
    {
        printf("Invalid password: it is one word of 12 characters at most.\n");
        return 1;
    }

    // LOCK.TXT and LOCK.ERR are beside LOCK.EXE.
    char        directory[PATH_BYTES];
    const char *slash = strrchr(argv[0], '\\');

    snprintf(directory, sizeof(directory), "%.*s", slash ? (int)(slash - argv[0] + 1) : 0, argv[0]);

    const char *password = argc > 1 ? argv[1] : NULL;
    size_t      locked_length, error_length;
    char       *locked = ansi_screen_load(
        directory, "LOCK.TXT",
        "\x1b[2J\x1b[10;30HThe computer is locked.\x1b[13;30HPassword: \x1b[7m" ANSI_SCREEN_MARK "\x1b[0m",
        &locked_length);
    char *wrong = ansi_screen_load(
        directory, "LOCK.ERR", "\x1b[15;24H\x1b[7m Wrong password: press Enter to try again \x1b[0m", &error_length);
    ansi_screen s;

    if(!ansi_screen_open(&s) || !locked || !wrong)
    {
        printf("Not enough memory to lock the computer.\n");
        return 1;
    }

    // Only LOCK has the keyboard from now on, and Ctrl+C is a character like any other.
    dos64_keyboard_secure(1);

    int64_t console = dos64_console_mode(DOS64_CONSOLE_RAW);
    char    typed[ANSI_SCREEN_FIELD + 1];

    dos64_mouse_hide();

    for(;;)
    {
        ansi_screen_draw(&s, locked, locked_length);
        ansi_screen_read(&s, typed);

        // The User Key or the Master Key, DOS64_SECURITY_USER or DOS64_SECURITY_MASTER.
        if(password ? same_password(typed, password) : dos64_security_key(typed) > 0) break;

        ansi_screen_draw(&s, wrong, error_length);
        ansi_screen_wait_enter(&s);
    }

    // Unlocked: a clean screen, as DR-DOS left it.
    ansi_screen_close(&s);
    dos64_console_mode(console >= 0 ? (unsigned)console : 0);
    dos64_keyboard_secure(0);
    dos64_mouse_show();

    free(locked);
    free(wrong);
    return 0;
}