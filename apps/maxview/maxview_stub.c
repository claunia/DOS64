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
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the GNU
 * General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program. If not, see <https://www.gnu.org/licenses/>.
 */
/**
 * @file maxview_stub.c
 * @brief MAXVIEW.EXE: the console-subsystem stub that starts SAPPHIRE with MAXVIEW.APP (D343).
 *
 * MAXVIEW itself is a .APP of the sapphire subsystem (5341h), which COMMAND.COM does not run. This small console
 * program is the one exception: typing MAXVIEW at the prompt runs this, which starts SAPPHIRE.EXE with
 * MAXVIEW.APP, as GEM's GEM.EXE started the Desktop.
 */

#include <stdio.h>

#include <dos64.h>

int main(int argc, char **argv)
{
    const char *app = argc > 1 ? argv[1] : "C:\\DOS64\\SAPPHIRE\\MAXVIEW.APP";

    int64_t result = dos64_exec("C:\\DOS64\\SAPPHIRE.EXE", app, NULL, 0);

    if(result < 0)
    {
        fprintf(stderr, "MAXVIEW: cannot start SAPPHIRE (error %d).\n", (int)result);
        return 1;
    }

    return (int)(result & 0xFF);
}
