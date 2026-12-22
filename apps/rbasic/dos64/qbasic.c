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
 * @file qbasic.c
 * @brief QBASIC.COM: MS-DOS's command, which runs RBASIC.EXE with its command line (D318, D328).
 *
 * A native DOS64 program named .COM, as COMMAND.COM is: EXEC tells programs by their header, not their name (D019).
 * It runs RBASIC.EXE from its own directory with the command line as it was given, and ends with RBASIC's exit code.
 * Its /? text is its own; every other switch is RBASIC's.
 */

#include <dos64.h>
#include <stdio.h>
#include <string.h>

int main(void)
{
    const dos64_pib *pib  = dos64_get_pib();
    const char      *line = pib->command_line ? pib->command_line : "";

    while(*line == ' ' || *line == '\t') line++;

    if(!strcmp(line, "/?"))
    {
        printf("Starts Claunia's Rapid BASIC, as MS-DOS's QBASIC started QBasic.\n\n"
               "QBASIC [/B] [/EDITOR] [/G] [/H] [/MBF] [/NOHI] [[/RUN] [drive:][path]filename]\n\n"
               "The switches are RBASIC's: RBASIC /? tells what each does.\n");
        return 0;
    }

    // RBASIC.EXE is beside QBASIC.COM, in \DOS64.
    char  path[512];
    char *slash;

    snprintf(path, sizeof(path), "%s", pib->program ? pib->program : "");
    slash = strrchr(path, '\\');
    snprintf(slash ? slash + 1 : path, sizeof(path) - (size_t)(slash ? slash + 1 - path : 0), "RBASIC.EXE");

    int64_t result = dos64_exec(path, line, NULL, 0);

    if(result < 0)
    {
        printf("QBASIC cannot run %s.\n", path);
        return 1;
    }

    return (int)(result & 0xFF);
}