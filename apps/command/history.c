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
 * @file history.c
 * @brief COMMAND.COM's histories: HISTORY, DIRHISTORY, the directory history and the history windows.
 *
 * The command history is what the command line recalls; the directory history keeps each directory the shell
 * leaves, once, newest last. The windows show either list in the upper right corner of the screen, over what was
 * there, which they put back when they close.
 */

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <dos64.h>
#include <shell/edit.h>

#include "command.h"

#define HISTORY_LINES     256
#define DIRECTORY_ENTRIES 64

static shell_history commands, directories;
static bool          started;

static void start(void)
{
    if(started) return;

    // History and DirHistory give bytes; a line takes some 16 of them on average.
    shell_history_init(&commands, shell.history_bytes ? shell.history_bytes / 16 : HISTORY_LINES);
    shell_history_init(&directories,
                       shell.directory_history_bytes ? shell.directory_history_bytes / 16 : DIRECTORY_ENTRIES);
    started = true;
}

shell_history *command_history(void)
{
    start();
    return &commands;
}

/** Adds @p directory to the directory history, where it is then the newest, once. */
static void remember_directory(const char *directory)
{
    start();

    for(size_t i = 0; i < directories.count; i++)
        if(!dos64_stricmp(directories.lines[i], directory))
        {
            shell_history_remove(&directories, i);
            break;
        }

    shell_history_add(&directories, directory);
}

void directory_leaving(void)
{
    char cwd[PATH_BYTES];

    if(dos64_getcwd(0, cwd, sizeof(cwd)) >= 0) remember_directory(cwd);
}

// ----- HISTORY and DIRHISTORY

static void list(shell_history *history, bool pause)
{
    pager page = {pause, 0, 0};

    for(size_t i = 0; i < history->count; i++)
    {
        char listed[LISTED_BYTES];

        // DIRHISTORY's directories as DIR lists them: each name the code page does not spell by its alias.
        out_print("%s\n", history == &directories ? listed_given_path(history->lines[i], listed, sizeof(listed))
                                                  : history->lines[i]);

        if(!pager_line(&page)) break;
    }
}

static int read_list(shell_history *history, const char *path, bool directory)
{
    FILE *file = fopen(path, "r");
    char  line[LINE_MAX_BYTES];

    if(!file)
    {
        char shown[LISTED_BYTES];

        err_print("Can't open \"%s\"\n", listed_given_path(path, shown, sizeof(shown)));
        return 2;
    }

    while(fgets(line, sizeof(line), file))
    {
        line[strcspn(line, "\r\n")] = '\0';
        line_to_utf8(line, sizeof(line));

        if(!line[0]) continue;

        if(directory)
            remember_directory(line);
        else
            shell_history_add(history, line);
    }

    fclose(file);
    return 0;
}

/** HISTORY and DIRHISTORY: /A adds, /F empties, /N drops repeats, /P pauses, /R reads a file. */
static int history_command(const char *arguments, shell_history *history, bool directory)
{
    bool pause = false;

    start();

    for(;;)
    {
        while(*arguments == ' ' || *arguments == '\t') arguments++;

        if(arguments[0] != '/' || !arguments[1]) break;

        char option = (char)toupper((unsigned char)arguments[1]);

        arguments += 2;

        while(*arguments == ' ' || *arguments == '\t') arguments++;

        switch(option)
        {
            case 'A':
                if(directory)
                    remember_directory(arguments);
                else
                    shell_history_add(history, arguments);
                return 0;
            case 'F':
                while(history->count) shell_history_remove(history, history->count - 1);
                break;
            case 'N':
                // Repeats go, the newest of each kept.
                for(size_t i = history->count; i-- > 0;)
                    for(size_t j = 0; j < i; j++)
                        if(!strcmp(history->lines[j], history->lines[i]))
                        {
                            shell_history_remove(history, j);
                            i--;
                            j--;
                        }
                break;
            case 'P':
                pause = true;
                break;
            case 'R':
            {
                char  storage[LINE_MAX_BYTES];
                char *argv[1];

                if(!split_arguments(arguments, storage, sizeof(storage), argv, 1, true))
                {
                    err_print("Required parameter missing\n");
                    return 1;
                }

                return read_list(history, argv[0], directory);
            }
            default:
                err_print("Invalid parameter \"/%c\"\n", option);
                return 1;
        }
    }

    if(!*arguments) list(history, pause);

    return 0;
}

void history_show(void) { list(&commands, false); }

static int cmd_history(const char *arguments) { return history_command(arguments, &commands, false); }

static int cmd_dirhistory(const char *arguments) { return history_command(arguments, &directories, true); }

// ----- The windows

static bool starts_with(const char *line, const char *prefix)
{
    for(; *prefix; prefix++, line++)
        if(toupper((unsigned char)*line) != toupper((unsigned char)*prefix)) return false;

    return true;
}

/**
 * Shows @p history in a window, only the lines starting with @p filter, and lets the user pick one. Enter picks it,
 * Ctrl-Enter picks it to edit (@p edit set), Esc gives up. Ctrl-D removes the line shown.
 */
static bool pick(shell_history *history, const char *title, const char *filter, char *out, size_t size, bool *edit)
{
    unsigned columns, rows, row, column, shape;
    popup    w;
    bool     picked = false;

    screen_size(&columns, &rows);

    unsigned width = columns > 50 ? 48 : columns - 4, height = rows > 12 ? rows / 2 : rows - 4;

    if(!popup_open(&w, title, 1, columns - width - 2, height, width, 0x1F)) return false;

    dos64_video_get_cursor(0, &row, &column, &shape);
    dos64_video_cursor_shape(0, 0, 1);

    size_t *shown    = malloc(sizeof(size_t) * (history->count + 1));
    long    selected = -1, first = 0;
    size_t  count = 0, shift = 0;
    bool    done = !shown;

    while(!done)
    {
        count = 0;

        for(size_t i = 0; i < history->count; i++)
            if(starts_with(history->lines[i], filter)) shown[count++] = i;

        if(!count) break;

        if(selected < 0 || selected >= (long)count) selected = (long)count - 1;
        if(selected < first) first = selected;
        if(selected >= first + (long)w.height) first = selected - (long)w.height + 1;

        for(unsigned r = 0; r < w.height; r++)
        {
            long i = first + (long)r;
            char listed[LISTED_BYTES], text[LISTED_BYTES];

            // In the code page's bytes, as the cells take them; directories as DIR lists them, by aliases.
            if(i >= (long)count)
                text[0] = '\0';
            else if(history == &directories)
                screen_text(listed_given_path(history->lines[shown[i]], listed, sizeof(listed)), text, sizeof(text));
            else
                screen_text(history->lines[shown[i]], text, sizeof(text));

            size_t skip = strlen(text) > shift ? shift : strlen(text);

            for(unsigned c = 0; c < w.width; c++)
            {
                char ch = c < strlen(text + skip) ? text[skip + c] : ' ';

                popup_put(w.top + r, w.left + c, ch, i == selected ? 0x71 : 0x1F);
            }
        }

        int key = (int)(dos64_console_read(0) & 0xFF), scan = 0;

        if(!key) scan = (int)(dos64_console_read(0) & 0xFF);

        switch(key ? key : -scan)
        {
            case 27:
            case 3:
                done = true;
                break;
            case '\r':
            case '\n':
                snprintf(out, size, "%s", history->lines[shown[selected]]);
                *edit  = key == '\n';
                picked = done = true;
                break;
            case 'D' - 64:
                shell_history_remove(history, shown[selected]);
                break;
            case -0x48:
                selected = selected ? selected - 1 : 0;
                break;
            case -0x50:
                selected = selected + 1 < (long)count ? selected + 1 : selected;
                break;
            case -0x49:
                selected = selected > (long)w.height ? selected - (long)w.height : 0;
                break;
            case -0x51:
                selected += (long)w.height;
                break;
            case -0x47:
            case -0x84:
                selected = 0;
                break;
            case -0x4F:
            case -0x76:
                selected = (long)count - 1;
                break;
            case -0x4B:
                shift = shift >= 4 ? shift - 4 : 0;
                break;
            case -0x4D:
                shift += 4;
                break;
            default:
                break;
        }
    }

    free(shown);
    popup_close(&w);
    dos64_video_set_cursor(row, column, 0);
    dos64_video_cursor_shape(13, 14, 0);

    return picked;
}

bool history_window(const char *filter, char *out, size_t size, bool *edit)
{
    start();
    return pick(&commands, " History ", filter, out, size, edit);
}

bool directory_window(char *out, size_t size, bool *edit)
{
    char directory[PATH_BYTES];

    start();

    if(!pick(&directories, " Directories ", "", directory, sizeof(directory), edit)) return false;

    // Enter changes to it at once, without the command going into the history; Ctrl-Enter puts it on the line, each
    // name the code page does not spell by its alias, which can be typed and finds it.
    if(*edit)
        listed_given_path(directory, out, size);
    else
        snprintf(out, size, "@cdd \"%s\"", directory);

    return true;
}

const builtin history_builtins[] = {
    {"DIRHISTORY", cmd_dirhistory},
    {   "HISTORY",    cmd_history},
    {        NULL,           NULL},
};