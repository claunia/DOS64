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
 * @brief COMMAND.COM's start: its switches, AUTOEXEC.BAT, and the loop that reads and runs lines.
 *
 * /P keeps the shell (EXIT does not end it) and runs AUTOEXEC.BAT from the boot drive, unless F5 bypassed it; /C runs
 * the rest of the line and ends; /K runs it, then reads lines. Lines are read with the console's editing until the
 * shell's own comes.
 */

#include <stdio.h>
#include <string.h>
#include <strings.h>
#include <unistd.h>

#include <dos64/dos64.h>

#include <shell/eval.h>

#include "command.h"

shell_state shell;

static void run_autoexec(void)
{
    dos64_config_info info;

    if(dos64_syscall(DOS64_SYS_CONFIG_INFO, (uint64_t)&info, 0, 0, 0, 0, 0) == 0 && info.start == DOS64_START_BYPASS)
        return;

    char path[PATH_BYTES], cwd[PATH_BYTES];

    // AUTOEXEC.BAT is in the root of the boot drive, which the first program starts on.
    snprintf(path, sizeof(path), "%c:\\AUTOEXEC.BAT", 'A' + (int)dos64_get_drive());

    if(dos64_get_attributes(path) < 0) return;

    (void)cwd;
    run_line(path);
}

static void interactive(void)
{
    char line[LINE_MAX_BYTES];

    while(!shell.exiting)
    {
        show_prompt();

        shell.interrupted = false;

        if(!read_command_line(line, sizeof(line))) continue;

        snprintf(shell.command_line, sizeof(shell.command_line), "%s", line);
        run_line(line);
    }
}

int main(int argc, char **argv, char **envp)
{
    shell_syntax_default(&shell.syntax);
    settings_defaults();
    breaks_install();
    shell.eval_max   = SHELL_EVAL_DECIMALS;
    shell.boot_drive = (char)('A' + (int)dos64_get_drive());

    if(!getcwd(shell.start_directory, sizeof(shell.start_directory))) shell.start_directory[0] = '\0';
    env_init(envp);

    // The command line, joined back: switches first, then what /C or /K run.
    char command[LINE_MAX_BYTES] = "";
    int  mode                    = 0;  // 'C', 'K' or 0.

    for(int i = 1; i < argc; i++)
    {
        if(!mode && argv[i][0] == '/' && argv[i][1] && !argv[i][2])
        {
            switch(argv[i][1] & ~0x20)
            {
                case 'P':
                    shell.permanent = true;
                    continue;
                case 'C':
                case 'K':
                    mode = argv[i][1] & ~0x20;
                    continue;
                default:
                    // /E, /F, /L, /Y and the rest come with their tasks.
                    continue;
            }
        }

        if(mode)
        {
            if(*command) strncat(command, " ", sizeof(command) - strlen(command) - 1);

            strncat(command, argv[i], sizeof(command) - strlen(command) - 1);
        }
    }

    if(!env_get("COMSPEC", 7)) env_set("COMSPEC", 7, argv[0]);

    settings_read(NULL);

    if(shell.permanent) run_autoexec();

    if(mode)
    {
        int code = run_line(command);

        if(mode == 'C') return code;
    }

    interactive();

    return 0;
}