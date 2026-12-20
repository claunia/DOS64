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
 * @file main.c
 * @brief ZSTD.EXE's main(): zstd's own, renamed zstd_main() by DOS64's patch, after the arguments' wildcards, which
 * COMMAND.COM leaves to programs, are expanded, as a Unix shell expands them and MSVC's setargv on Windows.
 */

#include <dos64/dos64.h>

#include <stdio.h>

int zstd_main(int argc, const char *argv[]);

int main(int argc, char *argv[])
{
    char **expanded;
    int    count = dos64_expand_arguments(argc, argv, "-", &expanded);

    if(count < 0)
    {
        fputs("zstd: not enough memory\n", stderr);
        return 1;
    }

    return zstd_main(count, (const char **)expanded);
}