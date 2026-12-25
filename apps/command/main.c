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
 * @brief COMMAND.COM's start: its command line, COMMAND.INI, COMSTART, AUTOEXEC.BAT, and the loop that reads lines.
 *
 * The command line is 4DOS's: [d:\path] [@inifile] [//directive]... [/D] [/E:n] [/F] [/L...] [/Y] [/P[:file]]
 * [[/C | /K] command]. The shell reads COMMAND.INI, runs COMSTART with the command line as its parameters, then, when
 * permanent (/P), AUTOEXEC.BAT with %CONFIG% set from the CONFIG.SYS menu, unless F5 or /D skipped it; F8 or /Y
 * steps through it. /C runs its command and ends, /K runs it and goes on; a command without either is run as with
 * /K. COMEXIT runs when the shell ends.
 */

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <dos64.h>
#include <shell/eval.h>

#include "command.h"

#define MAX_DIRECTIVES 16

shell_state shell;

/** Runs the automatic batch file @p name (COMSTART or COMEXIT), .BTM or .BAT, from 4StartPath or COMMAND.COM's
 * directory.
 */
static void run_automatic(const char *name, const char *arguments)
{
    char        directory[PATH_BYTES] = "", path[PATH_BYTES];
    const char *comspec               = env_get("COMSPEC", 7);

    if(shell.start_path[0])
    {
        size_t length = strlen(shell.start_path);

        snprintf(directory, sizeof(directory), "%s%s", shell.start_path,
                 shell.start_path[length - 1] == '\\' ? "" : "\\");
    }
    else if(comspec && strrchr(comspec, '\\'))
        snprintf(directory, sizeof(directory), "%.*s", (int)(strrchr(comspec, '\\') - comspec + 1), comspec);

    static const char *const extensions[] = {".BTM", ".BAT"};

    for(int i = 0; i < 2; i++)
    {
        snprintf(path, sizeof(path), "%s%s%s", directory, name, extensions[i]);

        if(dos64_get_attributes(path) >= 0)
        {
            batch_run(path, arguments, true);
            return;
        }
    }
}

static void run_autoexec(bool skip, bool step)
{
    dos64_config_info info = {.size = sizeof(info)};

    dos64_syscall(DOS64_SYS_CONFIG_INFO, (uint64_t)&info, 0, 0, 0, 0, 0);

    // %CONFIG%: the CONFIG.SYS menu item chosen.
    if(info.config[0]) env_set("CONFIG", 6, info.config);

    if(skip || info.start == DOS64_START_BYPASS) return;

    char path[PATH_BYTES];

    // AUTOEXEC.BAT is in the root of the boot drive, unless AutoExecPath or /P:file name another.
    if(shell.autoexec_path[0])
        snprintf(path, sizeof(path), "%s", shell.autoexec_path);
    else
        snprintf(path, sizeof(path), "%c:\\AUTOEXEC.BAT", shell.boot_drive);

    if(dos64_get_attributes(path) < 0) return;

    // F8 at "Starting DOS64" asks whether to run it, and then steps through it.
    if(info.start == DOS64_START_CONFIRM && !step)
    {
        char question[LISTED_BYTES + 16], shown[LISTED_BYTES];

        snprintf(question, sizeof(question), "Process %s", listed_given_path(path, shown, sizeof(shown)));

        if(prompt_choice(question, "YN") != 'Y') return;

        step = true;
    }

    shell.single_step = step;
    batch_run(path, shell.autoexec_parameters, true);
    shell.single_step = false;
}

static void interactive(void)
{
    char line[LINE_MAX_BYTES];
    bool announced = false;

    while(!shell.exiting)
    {
        show_prompt();
        shell.interrupted = false;
        shell.aborted     = false;

        // Test scenarios wait for this line on the kernel log's serial port (docs/TESTING.md).
        if(!announced)
        {
            dos64_log("shell", "DOS64: shell ready");
            announced = true;
        }

        if(!read_command_line(line, sizeof(line))) continue;

        snprintf(shell.command_line, sizeof(shell.command_line), "%s", line);

        if(shell.history_log_on && line[0]) log_write(true, line);
        run_line(line);
    }
}

/**
 * COMMAND.COM's own critical-error handler, always installed, as DOS's COMMAND.COM had its INT 24h handler. It asks
 * DOS's question, or with CritFail or /F answers Fail without asking. Abort ends the command that met the error, not
 * COMMAND.COM: the call fails, and the command stops with nothing more said, back at the prompt or the batch file's
 * next line. The programs it runs have no handler of its: they get DOS64's question, and Abort ends them.
 */
static int critical_error(const dos64_critical_error *error)
{
    // After Abort the command's later calls fail without asking again, until it stops.
    if(shell.critical_fail || shell.critical_quiet || shell.aborted) return DOS64_CRITICAL_FAIL;

    int64_t answer = dos64_critical_ask(error);

    if(answer < 0) return DOS64_CRITICAL_FAIL;

    if(answer != DOS64_CRITICAL_ABORT) return (int)answer;

    shell.aborted     = true;
    shell.interrupted = true;

    return DOS64_CRITICAL_FAIL;
}

/**
 * Where argument @p index (1 for the first after the program's name) starts in the command line as it was given, the
 * PIB's: the C library splits it into argv as this does, blanks between arguments and double quotes grouping them, but
 * takes the quotes away. NULL when there is no such argument.
 */
static const char *raw_argument(int index)
{
    const char *line = dos64_get_pib()->command_line;

    for(int i = 1; line; i++)
    {
        while(*line == ' ' || *line == '\t') line++;

        if(!*line) return NULL;

        if(i == index) return line;

        for(bool quoted = false; *line && (quoted || (*line != ' ' && *line != '\t')); line++)
            if(*line == '"') quoted = !quoted;
    }

    return NULL;
}

/** COMMAND /?: the shell's own switches. */
static void shell_usage(void)
{
    static const char text[] = "Starts a new copy of the command interpreter, COMMAND.COM.\n"
                               "\n"
                               "COMMAND [d:\\path] [@inifile] [//directive=value ...] [/D] [/F] [/Y]\n"
                               "        [/P[:file]] [/E:n] [/L...] [[/C | /K] command]\n"
                               "\n"
                               "  d:\\path              The directory COMMAND.COM is in: COMSPEC is set to\n"
                               "                       COMMAND.COM in it.\n"
                               "  @inifile             The settings file to read instead of COMMAND.INI.\n"
                               "  //directive=value    Sets a COMMAND.INI directive, after the file is read.\n"
                               "  /P[:file]            Makes the shell permanent: it runs AUTOEXEC.BAT, or the\n"
                               "                       file named, when it starts, and EXIT does not end it.\n"
                               "  /D                   Does not run AUTOEXEC.BAT.\n"
                               "  /Y                   Steps through AUTOEXEC.BAT, asking before each line.\n"
                               "  /F                   Fails a disk or device error by itself, instead of\n"
                               "                       asking whether to abort, retry or fail.\n"
                               "  /E:n, /L, /LA, /LD,  Accepted, and ignored: the environment and the lists\n"
                               "  /LF, /LH             have no fixed size.\n"
                               "  /C command           Runs the command, then ends.\n"
                               "  /K command           Runs the command, then goes on reading commands.\n";

    out_write(text, sizeof(text) - 1);
}

/**
 * Makes @p command what follows argument @p index of the command line, from @p skip bytes into it, as it was given:
 * the command keeps its quotes and blanks, as COMMAND.COM runs it as if it was typed.
 */
static void raw_command(char *command, size_t size, int index, size_t skip)
{
    const char *raw = raw_argument(index);

    if(!raw) return;

    snprintf(command, size, "%s", raw + skip);
    line_to_utf8(command, size);
}

int main(int argc, char **argv, char **envp)
{
    shell.boot_drive = (char)('A' + (int)dos64_get_drive());
    shell_syntax_default(&shell.syntax);
    settings_defaults();
    breaks_install();
    shell.eval_max = SHELL_EVAL_DECIMALS;

    if(dos64_getcwd(0, shell.start_directory, sizeof(shell.start_directory)) < 0) shell.start_directory[0] = '\0';

    env_init(envp);

    // The command line, from a program or from CONFIG.SYS's SHELL line, may be in the code page's bytes.
    for(int i = 1; i < argc; i++)
    {
        char argument[LINE_MAX_BYTES];

        snprintf(argument, sizeof(argument), "%s", argv[i]);
        line_to_utf8(argument, sizeof(argument));

        char *copy = strcmp(argument, argv[i]) ? strdup(argument) : NULL;

        if(copy) argv[i] = copy;
    }

    char  command[LINE_MAX_BYTES] = "", arguments[LINE_MAX_BYTES] = "", ini_path[PATH_BYTES] = "";
    char *directives[MAX_DIRECTIVES];
    int   directive_count = 0, mode = 0;  // mode: 'C', 'K' or 0.
    bool  skip_autoexec = false, step = false;

    for(int i = 1; i < argc; i++)
    {
        const char *a = argv[i];

        // What follows /C or /K, or the first word that is not an option, is the command: the rest of the line.
        strncat(arguments, *arguments ? " " : "", sizeof(arguments) - strlen(arguments) - 1);
        strncat(arguments, a, sizeof(arguments) - strlen(arguments) - 1);

        if(a[0] == '/' && a[1] == '/')
        {
            if(directive_count < MAX_DIRECTIVES) directives[directive_count++] = argv[i] + 2;
        }
        else if(a[0] == '@')
            snprintf(ini_path, sizeof(ini_path), "%s", a + 1);
        else if(a[0] == '/' && a[1])
        {
            switch(toupper((unsigned char)a[1]))
            {
                case 'C':
                case 'K':
                    mode = toupper((unsigned char)a[1]);

                    // The rest of the line, as it was given, is the command; it may follow straight on: /Cdir.
                    if(a[2]) snprintf(command, sizeof(command), "%s", a + 2);

                    raw_command(command, sizeof(command), i, 2);
                    i = argc;
                    break;
                case 'P':
                    shell.permanent = true;

                    if(a[2] == ':') snprintf(shell.autoexec_path, sizeof(shell.autoexec_path), "%s", a + 3);
                    break;
                case 'D':
                    skip_autoexec = true;
                    break;
                case 'F':
                    shell.critical_fail = true;
                    break;
                case 'Y':
                    step = true;
                    break;
                case '?':
                    shell_usage();
                    return 0;
                default:
                    break;  // /E:n, /L, /LA, /LD, /LF and /LH: one environment, local lists.
            }
        }
        else if(isalpha((unsigned char)a[0]) && a[1] == ':' && !command[0] && dos64_get_attributes(a) >= 0 &&
                (dos64_get_attributes(a) & DOS64_ATTR_DIRECTORY))
        {
            // The COMSPEC directory.
            char   comspec[PATH_BYTES];
            size_t length = strlen(a);

            snprintf(comspec, sizeof(comspec), "%s%sCOMMAND.COM", a, a[length - 1] == '\\' ? "" : "\\");
            env_set("COMSPEC", 7, comspec);
        }
        else
        {
            mode = 'K';
            snprintf(command, sizeof(command), "%s", a);
            raw_command(command, sizeof(command), i, 0);
            i = argc;
        }
    }

    if(!env_get("COMSPEC", 7)) env_set("COMSPEC", 7, argv[0]);

    settings_read(ini_path);

    for(int i = 0; i < directive_count; i++)
    {
        char  *equals = strchr(directives[i], '=');
        char   name[64];
        size_t length = equals ? (size_t)(equals - directives[i]) : strlen(directives[i]);

        snprintf(name, sizeof(name), "%.*s", (int)length, directives[i]);
        setting_apply(name, equals ? equals + 1 : "", NULL, 0);
    }

    dos64_set_handler(DOS64_HANDLER_CRITICAL_ERROR, (void *)critical_error);

    run_automatic("COMSTART", arguments);

    if(shell.permanent) run_autoexec(skip_autoexec, step);

    int code = 0;

    if(mode)
    {
        code = run_line(command);

        if(mode == 'C')
        {
            run_automatic("COMEXIT", "");
            return code;
        }
    }

    interactive();
    run_automatic("COMEXIT", "");

    return shell.exit_code;
}