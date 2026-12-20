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
 * @file screen.c
 * @brief CONFIGURE's screen: the default text mode, AUTOEXEC.BAT's MODE CON LINES=, and ANSI.SYS in CONFIG.SYS.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "configure.h"

static struct
{
    unsigned lines, was_lines;  ///< 25, 43 or 50.
    bool     ansi, was_ansi;
} c = {.lines = 25};

static void read(void)
{
    long mode = config_find_command_for(configure_original(FILE_AUTOEXEC), "MODE", "CON");

    if(mode >= 0)
    {
        // MODE CON LINES=n, in any case.
        const char *line = configure_original(FILE_AUTOEXEC)->lines[mode];

        for(const char *p = line; *p; p++)
            if(!strncmp(p, "LINES=", 6) || !strncmp(p, "lines=", 6) || !strncmp(p, "Lines=", 6))
            {
                unsigned lines = (unsigned)strtoul(p + 6, NULL, 10);

                c.lines = lines >= 50 ? 50 : lines >= 43 ? 43 : 25;
            }
    }

    c.ansi      = config_find_device(configure_original(FILE_CONFIG), "ANSI") >= 0;
    c.was_lines = c.lines;
    c.was_ansi  = c.ansi;
}

static int lines_page(bool first)
{
    static const char *const choices[] = {"&25 lines of 80 columns", "&43 lines of 80 columns",
                                          "&50 lines of 80 columns"};
    unsigned                 chosen    = c.lines == 50 ? 2 : c.lines == 43 ? 1 : 0;
    int r = configure_choice_page("Screen",
                                  "The text mode the console starts in: 80 columns, and 25 lines of large "
                                  "characters, or 43 or 50 lines of smaller ones, which show more of a listing or a "
                                  "file at once. AUTOEXEC.BAT's MODE CON LINES= sets it; programs may still choose "
                                  "a mode of their own.",
                                  "The text mode:", choices, 3, &chosen, first);

    if(r != CONFIGURE_CANCEL) c.lines = chosen == 2 ? 50 : chosen == 1 ? 43 : 25;

    return r;
}

bool configure_ansi(void) { return c.ansi; }

static int ansi_page(bool first)
{
    static const char *const choices[] = {"&Load ANSI.SYS: colours and cursor moves for terminal programs",
                                          "Do &not load it: the console drops ANSI's sequences"};
    unsigned                 chosen    = c.ansi ? 0 : 1;
    int r = configure_choice_page("ANSI.SYS",
                                  "ANSI.SYS carries out ANSI's escape sequences, which programs written for "
                                  "terminals, and batch files, write to colour their output, move the cursor and "
                                  "clear the screen. Without it the console drops the sequences, showing the text "
                                  "alone. It is a DEVICE line of CONFIG.SYS.",
                                  "ANSI.SYS:", choices, 2, &chosen, first);

    if(r != CONFIGURE_CANCEL) c.ansi = chosen == 0;

    return r;
}

/** MODE CON LINES= for 43 and 50 lines, none for 25; ANSI.SYS's DEVICE line, its switches kept: each when it changes.
 */
static void apply(void)
{
    config_text *autoexec = configure_text(FILE_AUTOEXEC), *config = configure_text(FILE_CONFIG);

    if(c.lines != c.was_lines && c.lines == 25) config_remove_command_for(autoexec, "MODE", "CON");

    if(c.lines != c.was_lines && c.lines != 25)
    {
        char line[32];

        snprintf(line, sizeof(line), "MODE CON LINES=%u", c.lines);
        config_set_command_for(autoexec, "MODE", "CON", line);
    }

    if(c.ansi != c.was_ansi && !c.ansi) config_remove_device(config, "ANSI");

    if(c.ansi != c.was_ansi && c.ansi)
    {
        char line[300];

        snprintf(line, sizeof(line), "DEVICE=%s\\ANSI.SYS", configure.directory);
        config_set_device(config, "ANSI", line);
    }
}

static const configure_page pages[] = {
    {  "Screen", lines_page, NULL},
    {"ANSI.SYS",  ansi_page, NULL},
};

const configure_subject configure_screen = {"Screen", read, apply, pages, sizeof(pages) / sizeof(pages[0])};