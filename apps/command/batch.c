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
 * @file batch.c
 * @brief COMMAND.COM's batch files: .BAT and .BTM files, their parameters, labels, GOTO, CALL, SHIFT, QUIT and CANCEL.
 *
 * A batch file is read into memory whole and run a line at a time. Running a batch file from another without CALL
 * replaces it, as DOS does; CALL runs it and comes back. ECHO is on in batch files unless ECHO OFF, and a line starting
 * with @ is never echoed.
 */

#include <ctype.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <unistd.h>

#include <dos64/dos64.h>

#include "command.h"

#define MAX_DEPTH      16
#define MAX_PARAMETERS 128

typedef struct
{
    char  path[PATH_BYTES];
    char *text;
    long  length;
    long  at;  ///< Where the next line starts.
    char *parameters[MAX_PARAMETERS];
    int   count;
    int   shift;
    bool  echo;
    bool  ended;
    bool  returning;    ///< RETURN ends the subroutine running.
    int   subroutines;  ///< GOSUBs running in this batch file.
} batch;

static batch *stack[MAX_DEPTH];
static int    depth;

#define MAX_GOSUB      32
#define MAX_GOSUB_VARS 32

/** A GOSUB's variables, named on its label line, which mask the environment's while it runs. */
typedef struct
{
    const batch *owner;
    int          count;
    char        *names[MAX_GOSUB_VARS];
    char        *values[MAX_GOSUB_VARS];
} gosub_frame;

static gosub_frame frames[MAX_GOSUB];
static int         frame_count;
static unsigned    jumps;

unsigned batch_jumps(void) { return jumps; }

/** A batch file to run in place of the current one, when one ran another without CALL. */
static char chained_path[PATH_BYTES];
static char chained_arguments[LINE_MAX_BYTES];
static bool chained;

bool batch_active(void) { return depth > 0; }

bool batch_echo(void) { return depth ? stack[depth - 1]->echo : true; }

void batch_set_echo(bool on)
{
    if(depth) stack[depth - 1]->echo = on;
}

bool batch_parameter(unsigned n, char *out, size_t size)
{
    if(!depth) return false;

    batch   *b     = stack[depth - 1];
    unsigned index = n == 0 ? 0 : n + (unsigned)b->shift;

    if(index >= (unsigned)b->count) return false;

    snprintf(out, size, "%s", b->parameters[index]);
    return true;
}

unsigned batch_parameter_count(void)
{
    if(!depth) return 0;

    batch *b = stack[depth - 1];

    return b->count - 1 > b->shift ? (unsigned)(b->count - 1 - b->shift) : 0;
}

static void release(batch *b)
{
    for(int i = 0; i < b->count; i++) free(b->parameters[i]);

    free(b->text);
    free(b);
}

static batch *load(const char *path, const char *arguments)
{
    int handle = open(path, O_RDONLY);

    if(handle < 0) return NULL;

    batch *b    = calloc(1, sizeof(*b));
    long   size = lseek(handle, 0, SEEK_END);

    if(b && size >= 0) b->text = malloc((size_t)size + 1);

    if(!b || !b->text || lseek(handle, 0, SEEK_SET) != 0 || read(handle, b->text, (size_t)size) != size)
    {
        close(handle);

        if(b) release(b);

        return NULL;
    }

    close(handle);
    b->text[size] = '\0';
    b->length     = size;
    b->echo       = true;
    snprintf(b->path, sizeof(b->path), "%s", path);

    // %0 is the name as given, then the parameters, quotes kept as 4DOS keeps them.
    char  storage[LINE_MAX_BYTES];
    char *argv[MAX_PARAMETERS - 1];
    int   argc = split_arguments(arguments, storage, sizeof(storage), argv, MAX_PARAMETERS - 1, false);

    b->parameters[b->count++] = strdup(path);

    for(int i = 0; i < argc; i++) b->parameters[b->count++] = strdup(argv[i]);

    return b;
}

/** The next line of the current batch file into @p line; false at its end. */
static bool next_line(batch *b, char *line, size_t size)
{
    if(b->at >= b->length) return false;

    long end = b->at;

    while(end < b->length && b->text[end] != '\n' && b->text[end] != 0x1A) end++;

    size_t length = (size_t)(end - b->at);

    if(length && b->text[b->at + (long)length - 1] == '\r') length--;
    if(length >= size) length = size - 1;

    memcpy(line, b->text + b->at, length);
    line[length] = '\0';

    b->at = end < b->length && b->text[end] == '\n' ? end + 1 : b->length;

    return true;
}

/** Runs @p b's lines until its end, a RETURN, or a batch file that takes its place. */
static int run_lines(batch *b)
{
    int  code = 0;
    char line[LINE_MAX_BYTES];

    while(!b->ended && !b->returning && !shell.exiting && next_line(b, line, sizeof(line)))
    {
        char *text = line;

        while(*text == ' ' || *text == '\t') text++;

        if(*text == ':' || !*text) continue;

        if(b->echo && *text != '@')
        {
            show_prompt();
            out_print("%s\n", text);
        }

        code = run_line(text);

        if(chained) break;
    }

    return code;
}

/** Runs the batch file on top of the stack to its end, following chains to other batch files. */
static int run_top(void)
{
    int      code   = 0;
    unsigned blocks = conditional_depth();

    for(;;)
    {
        batch *b = stack[depth - 1];

        code = run_lines(b);

        if(!chained) break;

        // Another batch file takes this one's place.
        batch *next = load(chained_path, chained_arguments);

        chained = false;

        if(!next)
        {
            err_print("File not found \"%s\"\n", chained_path);
            break;
        }

        next->echo = b->echo;
        release(b);
        stack[depth - 1] = next;
    }

    release(stack[--depth]);
    conditional_unwind(blocks);

    return code;
}

int batch_run(const char *path, const char *arguments, bool call)
{
    // Without CALL, a batch file run from another takes its place when the line ends.
    if(depth && !call)
    {
        snprintf(chained_path, sizeof(chained_path), "%s", path);
        snprintf(chained_arguments, sizeof(chained_arguments), "%s", arguments);
        chained = true;
        return 0;
    }

    if(depth == MAX_DEPTH)
    {
        err_print("Batch files nested too deeply\n");
        return 1;
    }

    batch *b = load(path, arguments);

    if(!b)
    {
        err_print("File not found \"%s\"\n", path);
        return 1;
    }

    if(depth) b->echo = stack[depth - 1]->echo;

    stack[depth++] = b;

    return run_top();
}

// ----- Commands that act on batch files

/**
 * Where the line after label @p name (@p length bytes) starts in @p b, or -1. @p rest, when given, receives where the
 * label line goes on after the name.
 */
static long find_label(const batch *b, const char *name, size_t length, long *rest)
{
    // Labels are found from the start of the file, whatever their case.
    for(long at = 0; at < b->length;)
    {
        long end = at;

        while(end < b->length && b->text[end] != '\n') end++;

        long start = at;

        while(start < end && (b->text[start] == ' ' || b->text[start] == '\t')) start++;

        if(start < end && b->text[start] == ':' && end - start - 1 >= (long)length &&
           !strncasecmp(b->text + start + 1, name, length) &&
           (start + 1 + (long)length == end || !isalnum((unsigned char)b->text[start + 1 + length])))
        {
            if(rest) *rest = start + 1 + (long)length;

            return end < b->length ? end + 1 : end;
        }

        at = end + 1;
    }

    return -1;
}

static size_t label_length(const char *name)
{
    size_t length = 0;

    while(name[length] && name[length] != ' ' && name[length] != '\t') length++;

    return length;
}

bool batch_has_label(const char *name)
{
    while(*name == ':') name++;

    return depth && find_label(stack[depth - 1], name, label_length(name), NULL) >= 0;
}

static int cmd_goto(const char *arguments)
{
    if(!depth)
    {
        err_print("Not in a batch file\n");
        return 1;
    }

    batch *b = stack[depth - 1];

    while(*arguments == ' ' || *arguments == ':') arguments++;

    size_t length = label_length(arguments);
    long   at     = find_label(b, arguments, length, NULL);

    if(at >= 0)
    {
        b->at = at;
        jumps++;
        return 0;
    }

    err_print("Label not found \"%.*s\"\n", (int)length, arguments);
    b->ended = true;

    return 1;
}

const char *batch_variable(const char *name, size_t length)
{
    if(!frame_count || !depth || frames[frame_count - 1].owner != stack[depth - 1]) return NULL;

    const gosub_frame *frame = &frames[frame_count - 1];

    for(int i = 0; i < frame->count; i++)
        if(strlen(frame->names[i]) == length && !strncasecmp(frame->names[i], name, length)) return frame->values[i];

    return NULL;
}

/** Names the GOSUB variables of the label line from @p rest ([name ...]) after the values in @p arguments. */
static void name_variables(const batch *b, long rest, const char *arguments, gosub_frame *frame)
{
    char  names[LINE_MAX_BYTES], values[LINE_MAX_BYTES];
    char *name_list[MAX_GOSUB_VARS], *value_list[MAX_GOSUB_VARS];
    long  end = rest;

    while(end < b->length && b->text[end] != '\n' && b->text[end] != '\r') end++;
    while(rest < end && (b->text[rest] == ' ' || b->text[rest] == '\t')) rest++;

    if(rest >= end || b->text[rest] != '[') return;

    const char *close = memchr(b->text + rest, ']', (size_t)(end - rest));
    char        list[LINE_MAX_BYTES];

    if(!close) return;

    snprintf(list, sizeof(list), "%.*s", (int)(close - b->text - rest - 1), b->text + rest + 1);

    int count = split_arguments(list, names, sizeof(names), name_list, MAX_GOSUB_VARS, false);
    int given = split_arguments(arguments, values, sizeof(values), value_list, MAX_GOSUB_VARS, true);

    for(int i = 0; i < count; i++)
    {
        frame->names[frame->count]  = strdup(name_list[i]);
        frame->values[frame->count] = strdup(i < given ? value_list[i] : "");

        if(frame->names[frame->count] && frame->values[frame->count]) frame->count++;
    }
}

static int cmd_gosub(const char *arguments)
{
    if(!depth)
    {
        err_print("Not in a batch file\n");
        return 1;
    }

    batch *b = stack[depth - 1];

    while(*arguments == ' ' || *arguments == ':') arguments++;

    size_t length = label_length(arguments);
    long   rest   = 0;
    long   at     = find_label(b, arguments, length, &rest);

    if(at < 0)
    {
        err_print("Label not found \"%.*s\"\n", (int)length, arguments);
        b->ended = true;
        return 1;
    }

    if(frame_count == MAX_GOSUB)
    {
        err_print("GOSUB nested too deeply\n");
        b->ended = true;
        return 1;
    }

    gosub_frame *frame  = &frames[frame_count++];
    const char  *values = arguments + length;

    *frame = (gosub_frame){.owner = b};

    while(*values == ' ' || *values == '\t') values++;

    name_variables(b, rest, values, frame);

    // The subroutine has IFF blocks of its own; where it was called from goes on after it.
    long     back   = b->at;
    unsigned blocks = conditional_depth();

    b->subroutines++;
    b->at = at;

    int code = run_lines(b);

    if(b->returning)
    {
        b->returning = false;
        code         = shell.exit_code;
        b->at        = back;
    }
    else if(!chained)
        b->ended = true;

    b->subroutines--;
    conditional_unwind(blocks);

    for(int i = 0; i < frame->count; i++)
    {
        free(frame->names[i]);
        free(frame->values[i]);
    }

    frame_count--;

    return code;
}

static int cmd_return(const char *arguments)
{
    batch *b = depth ? stack[depth - 1] : NULL;

    if(!b || !b->subroutines)
    {
        err_print("Missing GOSUB\n");
        return 1;
    }

    if(*arguments) shell.exit_code = atoi(arguments) & 0xFF;

    b->returning = true;
    jumps++;

    return shell.exit_code;
}

static int cmd_call(const char *arguments)
{
    char   name[PATH_BYTES], path[PATH_BYTES];
    size_t length = 0;

    while(arguments[length] && arguments[length] != ' ' && arguments[length] != '\t') length++;

    if(!length || length >= sizeof(name))
    {
        err_print("Required parameter missing\n");
        return 1;
    }

    memcpy(name, arguments, length);
    name[length] = '\0';

    const char *rest = arguments + length;

    while(*rest == ' ' || *rest == '\t') rest++;

    const char *extension;

    if(find_program(name, path, sizeof(path)) && (extension = strrchr(path, '.')) &&
       (!strcasecmp(extension, ".BAT") || !strcasecmp(extension, ".BTM")))
        return batch_run(path, rest, true);

    // CALL of anything else runs it as a command.
    return run_line(arguments);
}

static int cmd_shift(const char *arguments)
{
    if(!depth) return 0;

    batch *b = stack[depth - 1];
    int    n = *arguments ? atoi(arguments) : 1;

    b->shift += n;

    if(b->shift < 0) b->shift = 0;

    return 0;
}

static int cmd_quit(const char *arguments)
{
    jumps++;

    if(depth) stack[depth - 1]->ended = true;

    return *arguments ? atoi(arguments) : 0;
}

static int cmd_cancel(const char *arguments)
{
    jumps++;

    for(int i = 0; i < depth; i++) stack[i]->ended = true;

    return *arguments ? atoi(arguments) : 0;
}

static int cmd_pause(const char *arguments)
{
    out_print("%s", *arguments ? arguments : "Press any key when ready...");
    dos64_console_read(0);
    out_print("\n");

    return 0;
}

const builtin batch_builtins[] = {
    {  "CALL",   cmd_call},
    {"CANCEL", cmd_cancel},
    { "GOSUB",  cmd_gosub},
    {  "GOTO",   cmd_goto},
    { "PAUSE",  cmd_pause},
    {  "QUIT",   cmd_quit},
    {"RETURN", cmd_return},
    { "SHIFT",  cmd_shift},
    {    NULL,       NULL},
};