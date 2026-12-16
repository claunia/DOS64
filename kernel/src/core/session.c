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
 * @file session.c
 * @brief A temporary interactive session on the console, until there is a shell.
 *
 * It reads lines from CON and echoes them back in turning colours, and understands cls and lines 25, 43 or 50. It
 * exists to exercise the keyboard, CON and the text screen until COMMAND.COM can run (milestone M9), which replaces
 * it.
 */

#include <base/format.h>
#include <base/string.h>

#include "console/con.h"
#include "console/screen.h"
#include "core/log.h"
#include "core/session.h"

static void banner(void)
{
    screen_set_attribute(0x1F);
    con_print(" DOS64 ");
    screen_set_attribute(SCREEN_DEFAULT_ATTRIBUTE);
    con_print(" kernel test console: no shell yet, typed lines are echoed back.\r\n");
    con_print("Commands: cls, lines 25, lines 43, lines 50.\r\n\r\n");
}

_Noreturn void session_run(void)
{
    char    line[128];
    uint8_t color = 9;

    banner();

    for(;;)
    {
        con_print("DOS64>");

        int length = con_read_line(line, sizeof(line), false);

        con_print("\n");

        if(length < 0) continue;

        line[length] = '\0';
        klog("session", "line: %s", line);

        if(!base_strcmp(line, "cls"))
        {
            screen_clear(SCREEN_DEFAULT_ATTRIBUTE);
            continue;
        }

        if(!base_strncmp(line, "lines ", 6))
        {
            uint32_t rows = 0;

            for(const char *p = line + 6; *p >= '0' && *p <= '9'; p++) rows = rows * 10 + (uint32_t)(*p - '0');

            if(!screen_set_rows(rows)) con_print("Only 25, 43 and 50 lines are possible.\r\n");

            continue;
        }

        if(!length) continue;

        screen_set_attribute(color);
        con_write(line, (size_t)length);
        screen_set_attribute(SCREEN_DEFAULT_ATTRIBUTE);
        con_print("\r\n");

        color = color == 15 ? 9 : color + 1;
    }
}