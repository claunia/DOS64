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
 * with @ is never echoed. A .BAT file that starts with a REXX comment is a REXX program, as on PC-DOS 7: REXX runs it,
 * as it would a program, and the shell goes on after it.
 */

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <dos64.h>

#include <shell/encoding.h>

#include "command.h"

#define MAX_DEPTH      16
#define MAX_PARAMETERS 128
#define MAX_LOOPS      16

/** A DO loop that is running: its lines go from first to the ENDDO before after. */
typedef struct
{
    long      line;   ///< Where the DO line starts, to read its condition again.
    long      first;  ///< The line after DO.
    long      after;  ///< The line after the matching ENDDO.
    char      kind;   ///< 'n' counted, 'f' forever, 'v' a variable from start to end, 'w' while, 'u' until, 'i' in.
    long long remaining, end, step;
    char      variable[64];
    char    **values;
    size_t    count, index;
    unsigned  blocks;  ///< The IFF blocks open when it started.
} do_loop;

typedef struct
{
    char    path[PATH_BYTES];
    char   *text;
    long    length;
    long    at;  ///< Where the next line starts.
    char   *parameters[MAX_PARAMETERS];
    int     count;
    int     shift;
    bool    echo;
    bool    ended;
    bool    returning;                               ///< RETURN ends the subroutine running.
    int     subroutines;                             ///< GOSUBs running in this batch file.
    char   *on_break, *on_error, *on_error_message;  ///< ON\'s commands, from malloc.
    long    line_start;                              ///< Where the line running starts.
    do_loop loops[MAX_LOOPS];
    int     loop_count;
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
/** The jumps counted at each depth: [0] for those that end every batch file, [n] for those of the batch file at depth
 * n, so that a GOTO or QUIT in a batch file another CALLs does not end the caller's line or loop. */
static unsigned    jumps[MAX_DEPTH + 1];

unsigned batch_jumps(void)
{
    unsigned sum = 0;

    for(int i = 0; i <= depth; i++) sum += jumps[i];

    return sum;
}

/** A jump in the batch file running: it ends that batch file's line and the loops it is outside of. */
static void jumped(void) { jumps[depth]++; }

/** A batch file to run in place of the current one, when one ran another without CALL. */
static char chained_path[PATH_BYTES];
static char chained_arguments[LINE_MAX_BYTES];
static bool chained;

bool batch_active(void) { return depth > 0; }

int batch_depth(void) { return depth; }

const char *batch_name(void) { return depth ? stack[depth - 1]->path : NULL; }

long batch_line(void)
{
    if(!depth) return 0;

    const batch *b    = stack[depth - 1];
    long         line = 1;

    for(long i = 0; i < b->line_start && i < b->length; i++)
        if(b->text[i] == '\n') line++;

    return line;
}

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

static void end_loop(batch *b)
{
    do_loop *loop = &b->loops[--b->loop_count];

    for(size_t i = 0; i < loop->count; i++) free(loop->values[i]);

    free(loop->values);
    loop->values = NULL;
    loop->count  = 0;
}

static void release(batch *b)
{
    while(b->loop_count) end_loop(b);

    free(b->on_break);
    free(b->on_error);
    free(b->on_error_message);

    for(int i = 0; i < b->count; i++) free(b->parameters[i]);

    free(b->text);
    free(b);
}

static batch *load(const char *path, const char *arguments)
{
    int handle = dos64_open(path, DOS64_OPEN_READ, 0);

    if(handle < 0) return NULL;

    batch *b    = calloc(1, sizeof(*b));
    long   size = dos64_seek(handle, 0, DOS64_SEEK_END);

    if(b && size >= 0) b->text = malloc((size_t)size + 1);

    if(!b || !b->text || dos64_seek(handle, 0, DOS64_SEEK_SET) != 0 ||
       dos64_read(handle, b->text, (size_t)size) != size)
    {
        dos64_close(handle);

        if(b) release(b);

        return NULL;
    }

    dos64_close(handle);
    b->text[size] = '\0';
    b->length     = size;
    b->echo       = shell.batch_echo;
    // The full path, which %_BATCHNAME gives as 4DOS's does.
    if(dos64_truename(path, b->path, sizeof(b->path)) < 0) snprintf(b->path, sizeof(b->path), "%s", path);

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

    b->line_start = b->at;

    long end = b->at;

    while(end < b->length && b->text[end] != '\n' && b->text[end] != 0x1A) end++;

    size_t length = (size_t)(end - b->at);

    if(length && b->text[b->at + (long)length - 1] == '\r') length--;
    if(length >= size) length = size - 1;

    memcpy(line, b->text + b->at, length);
    line[length] = '\0';
    line_to_utf8(line, size);

    b->at = end < b->length && b->text[end] == '\n' ? end + 1 : b->length;

    return true;
}

/** After Ctrl-C: asks whether to end this batch file (Y), go on (N) or end all of them (A). */
static void ask_cancel(batch *b)
{
    char question[LISTED_BYTES + 32], shown[LISTED_BYTES];

    shell.interrupted = false;
    snprintf(question, sizeof(question), "\nCancel batch job %s", listed_given_path(b->path, shown, sizeof(shown)));

    switch(prompt_choice(question, "YNA"))
    {
        case 'N':
            break;
        case 'A':
            for(int i = 0; i < depth; i++) stack[i]->ended = true;

            jumps[0]++;
            break;
        default:
            b->ended = true;
            jumped();
            break;
    }
}

/** Runs @p b's lines until its end, a RETURN, or a batch file that takes its place. */
static int run_lines(batch *b)
{
    int  code = 0;
    char line[LINE_MAX_BYTES];

    while(!b->ended && !b->returning && !shell.exiting)
    {
        if(break_check())
        {
            // ON BREAK runs its command in place of the question.
            if(b->on_break)
            {
                shell.interrupted = false;
                run_line(b->on_break);
            }
            else
                ask_cancel(b);
        }

        if(b->ended || !next_line(b, line, sizeof(line))) break;

        char *text = line;

        while(*text == ' ' || *text == '\t') text++;

        if(*text == ':' || !*text) continue;

        // /Y shows the line once, as its question.
        if(!shell.single_step && (shell.verbose == 2 || (b->echo && *text != '@')))
        {
            show_prompt();
            out_print("%s\n", text);
        }

        // /Y: each line asks first.
        if(shell.single_step)
        {
            char question[LINE_MAX_BYTES + 8];

            snprintf(question, sizeof(question), "%s", text);

            char answer = prompt_choice(question, "YN");

            if(answer == 'N') continue;

            if(!answer)
            {
                b->ended = true;
                break;
            }
        }

        shell.error_raised = false;
        code               = run_line(text);

        // Abort ended the line's command; the batch file goes on with its next line, as DOS's did.
        if(shell.aborted)
        {
            shell.aborted     = false;
            shell.interrupted = false;
        }

        // ON ERROR and ON ERRORMSG run their command after an error.
        const char *handler = b->on_error ? b->on_error : b->on_error_message;

        if(shell.error_raised && handler && !chained)
        {
            shell.error_raised = false;
            run_line(handler);
        }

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
            char shown[LISTED_BYTES];

            err_print("File not found \"%s\"\n", listed_given_path(chained_path, shown, sizeof(shown)));
            break;
        }

        // The batch file it replaces ends its SETLOCALs.
        locals_end(depth);
        next->echo = b->echo;
        release(b);
        stack[depth - 1] = next;
    }

    locals_end(depth);
    release(stack[--depth]);
    conditional_unwind(blocks);

    return code;
}

/** Whether the batch file at @p path is a REXX program: a .BAT file that starts, after blanks, with a REXX comment. */
static bool is_rexx(const char *path)
{
    const char *extension = strrchr(path, '.');

    if(!extension || dos64_stricmp(extension, ".BAT")) return false;

    FILE *file = fopen(path, "rb");

    if(!file) return false;

    int c;

    while((c = fgetc(file)) == ' ' || c == '\t' || c == '\r' || c == '\n') {}

    bool rexx = c == '/' && fgetc(file) == '*';

    fclose(file);
    return rexx;
}

/** Runs a REXX program in a .BAT file through REXX.EXE, found as programs are; its exit code is the ERRORLEVEL. */
static int run_rexx(const char *path, const char *arguments)
{
    char rexx[PATH_BYTES], line[LINE_MAX_BYTES];

    if(!find_program("REXX.EXE", rexx, sizeof(rexx)))
    {
        char shown[LISTED_BYTES];

        err_print("REXX.EXE, which runs \"%s\", is not found\n", listed_given_path(path, shown, sizeof(shown)));
        return 1;
    }

    snprintf(line, sizeof(line), strchr(path, ' ') ? "\"%s\"%s%s" : "%s%s%s", path, *arguments ? " " : "", arguments);
    return run_program(rexx, line);
}

int batch_run(const char *path, const char *arguments, bool call)
{
    if(is_rexx(path)) return run_rexx(path, arguments);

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
        char shown[LISTED_BYTES];

        err_print("File not found \"%s\"\n", listed_given_path(path, shown, sizeof(shown)));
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

        if(start < end && b->text[start] == ':')
        {
            // The label as UTF-8, as the line naming it was read.
            char   label[LINE_MAX_BYTES];
            size_t raw = (size_t)(end - start - 1);

            if(raw >= sizeof(label)) raw = sizeof(label) - 1;

            memcpy(label, b->text + start + 1, raw);
            label[raw] = '\0';

            bool utf8 = shell_is_utf8(b->text + start + 1, (size_t)(end - start - 1));

            line_to_utf8(label, sizeof(label));

            size_t have = strlen(label);

            if(have >= length && !dos64_strnicmp(label, name, length) &&
               (have == length || !isalnum((unsigned char)label[length])))
            {
                // Where the label line goes on, in the file's own bytes: a code page line has a byte a character.
                long skipped = 0;

                for(size_t i = 0; i < length; i++)
                    if(utf8 || ((unsigned char)label[i] & 0xC0) != 0x80) skipped++;

                if(rest) *rest = start + 1 + skipped;

                return end < b->length ? end + 1 : end;
            }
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
        // The loops the label is outside of end.
        while(b->loop_count && (at < b->loops[b->loop_count - 1].first || at >= b->loops[b->loop_count - 1].after))
            end_loop(b);

        b->at = at;
        jumped();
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
        if(strlen(frame->names[i]) == length && !dos64_strnicmp(frame->names[i], name, length)) return frame->values[i];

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
    line_to_utf8(list, sizeof(list));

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
    int      loops  = b->loop_count;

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

    // A subroutine's DO loops end with it.
    while(b->loop_count > loops) end_loop(b);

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
    jumped();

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
       (!dos64_stricmp(extension, ".BAT") || !dos64_stricmp(extension, ".BTM")))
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
    jumped();

    if(depth) stack[depth - 1]->ended = true;

    // The value given is ERRORLEVEL's too, as a program's exit code would be.
    if(*arguments) shell.exit_code = atoi(arguments) & 0xFF;

    return *arguments ? atoi(arguments) : 0;
}

static int cmd_cancel(const char *arguments)
{
    jumps[0]++;

    for(int i = 0; i < depth; i++) stack[i]->ended = true;

    // The value given is ERRORLEVEL's too, as a program's exit code would be.
    if(*arguments) shell.exit_code = atoi(arguments) & 0xFF;

    return *arguments ? atoi(arguments) : 0;
}

static int cmd_pause(const char *arguments)
{
    out_print("%s", *arguments ? arguments : "Press any key when ready...");
    dos64_console_read(0);
    out_print("\n");

    return 0;
}

// ----- ON

bool batch_errors_quiet(void) { return depth && stack[depth - 1]->on_error; }

static int cmd_on(const char *arguments)
{
    batch *b = depth ? stack[depth - 1] : NULL;

    if(!b)
    {
        err_print("Command only valid in batch file\n");
        return 1;
    }

    while(*arguments == ' ' || *arguments == '\t') arguments++;

    size_t n = strcspn(arguments, " \t");
    char **slot;

    if(n == 5 && !dos64_strnicmp(arguments, "BREAK", 5))
        slot = &b->on_break;
    else if(n == 5 && !dos64_strnicmp(arguments, "ERROR", 5))
        slot = &b->on_error;
    else if(n == 8 && !dos64_strnicmp(arguments, "ERRORMSG", 8))
        slot = &b->on_error_message;
    else
    {
        err_print("Syntax error \"%s\"\n", arguments);
        return 1;
    }

    const char *command = arguments + n;

    while(*command == ' ' || *command == '\t') command++;

    // A new command takes the place of the old; none turns it off.
    free(*slot);
    *slot = *command ? strdup(command) : NULL;

    return 0;
}

// ----- TEXT

static int cmd_text(const char *arguments)
{
    (void)arguments;

    batch *b = depth ? stack[depth - 1] : NULL;
    char   line[LINE_MAX_BYTES];

    if(!b)
    {
        err_print("Command only valid in batch file\n");
        return 1;
    }

    // The lines up to ENDTEXT, shown as they are.
    while(next_line(b, line, sizeof(line)))
    {
        const char *word = line;

        while(*word == ' ' || *word == '\t' || *word == '@') word++;

        size_t length = strlen(word);

        while(length && (word[length - 1] == ' ' || word[length - 1] == '\t')) length--;

        if(length == 7 && !dos64_strnicmp(word, "ENDTEXT", 7)) return 0;

        out_print("%s\n", line);
    }

    err_print("Missing ENDTEXT\n");
    return 1;
}

static int cmd_endtext(const char *arguments)
{
    (void)arguments;

    return 0;
}

// ----- DO

/** Whether the line at @p at starts with the word @p word, after blanks and an @. */
static bool line_starts_with(const batch *b, long at, const char *word)
{
    while(at < b->length && (b->text[at] == ' ' || b->text[at] == '\t' || b->text[at] == '@')) at++;

    size_t length = strlen(word);

    if(b->length - at < (long)length || dos64_strnicmp(b->text + at, word, length)) return false;

    long next = at + (long)length;

    return next >= b->length || b->text[next] == ' ' || b->text[next] == '\t' || b->text[next] == '\r' ||
           b->text[next] == '\n';
}

/** The line after the ENDDO that matches a DO whose lines start at @p first, or the end of the file. */
static long after_enddo(const batch *b, long first)
{
    int nested = 0;

    for(long at = first; at < b->length;)
    {
        long end = at;

        while(end < b->length && b->text[end] != '\n') end++;

        long next = end < b->length ? end + 1 : end;

        if(line_starts_with(b, at, "DO"))
            nested++;
        else if(line_starts_with(b, at, "ENDDO") && nested-- == 0)
            return next;

        at = next;
    }

    return b->length;
}

/** Evaluates the condition of a WHILE or UNTIL loop, reading its DO line again for fresh variables. */
static bool loop_condition(const batch *b, const do_loop *loop, bool *result)
{
    char raw[LINE_MAX_BYTES], text[LINE_MAX_BYTES];
    long end = loop->line;

    while(end < b->length && b->text[end] != '\n' && b->text[end] != '\r') end++;

    snprintf(raw, sizeof(raw), "%.*s", (int)(end - loop->line), b->text + loop->line);
    line_to_utf8(raw, sizeof(raw));

    // Past DO and WHILE or UNTIL.
    char *p = raw;

    while(*p == ' ' || *p == '\t' || *p == '@') p++;

    for(int words = 0; words < 2; words++)
    {
        while(*p && *p != ' ' && *p != '\t') p++;
        while(*p == ' ' || *p == '\t') p++;
    }

    size_t used;

    return expand_text(p, text, sizeof(text)) && conditional_evaluate(text, result, &used);
}

static void set_number(const char *name, long long value)
{
    char text[32];

    snprintf(text, sizeof(text), "%lld", value);
    env_set(name, strlen(name), text);
}

/** Whether the loop goes round again, moving it on to its next value. */
static bool loop_again(batch *b, do_loop *loop)
{
    bool result = false;

    switch(loop->kind)
    {
        case 'n':
            return --loop->remaining > 0;
        case 'f':
            return true;
        case 'v':
        {
            const char *value = env_get(loop->variable, strlen(loop->variable));
            long long   next  = (value ? atoll(value) : 0) + loop->step;

            set_number(loop->variable, next);

            return loop->step > 0 ? next <= loop->end : next >= loop->end;
        }
        case 'w':
            return loop_condition(b, loop, &result) && result;
        case 'u':
            return loop_condition(b, loop, &result) && !result;
        case 'i':
            if(++loop->index >= loop->count) return false;

            env_set(loop->variable, strlen(loop->variable), loop->values[loop->index]);
            return true;
        default:
            return false;
    }
}

static batch *loop_batch(const char *command)
{
    batch *b = depth ? stack[depth - 1] : NULL;

    if(!b || !b->loop_count)
    {
        err_print("%s outside of a DO loop\n", command);
        return NULL;
    }

    return b;
}

/** Goes round again, or past the ENDDO when the loop is over. */
static void next_round(batch *b)
{
    do_loop *loop = &b->loops[b->loop_count - 1];

    conditional_unwind(loop->blocks);

    if(loop_again(b, loop))
        b->at = loop->first;
    else
    {
        b->at = loop->after;
        end_loop(b);
    }
}

typedef struct
{
    char **values;
    size_t count, capacity;
} value_list;

static bool add_value(value_list *list, const char *value)
{
    if(list->count == list->capacity)
    {
        size_t capacity = list->capacity ? list->capacity * 2 : 32;
        char **grown    = realloc(list->values, capacity * sizeof(*grown));

        if(!grown) return false;

        list->values   = grown;
        list->capacity = capacity;
    }

    list->values[list->count] = strdup(value);

    if(!list->values[list->count]) return false;

    list->count++;
    return true;
}

static bool collect_file(void *context, const char *path, const dos64_find_data *data)
{
    (void)data;

    return add_value(context, path);
}

/** DO var IN set: the values, file names unless /L, or the lines of @file. */
static void gather_set(const char *set, value_list *list)
{
    char  storage[LINE_MAX_BYTES];
    char *argv[MAX_PARAMETERS];
    bool  text = false;
    int   argc = split_arguments(set, storage, sizeof(storage), argv, MAX_PARAMETERS, true);

    for(int i = 0; i < argc; i++)
    {
        if(!dos64_stricmp(argv[i], "/L"))
        {
            text = true;
            continue;
        }

        if(argv[i][0] == '/') continue;

        if(argv[i][0] == '@' && argv[i][1] && dos64_get_attributes(argv[i]) < 0)
        {
            FILE *file = fopen(argv[i] + 1, "r");
            char  line[LINE_MAX_BYTES];

            if(!file)
            {
                char shown[LISTED_BYTES];

                err_print("Can't open \"%s\"\n", listed_given_path(argv[i] + 1, shown, sizeof(shown)));
                continue;
            }

            while(fgets(line, sizeof(line), file))
            {
                line[strcspn(line, "\r\n")] = '\0';
                line_to_utf8(line, sizeof(line));
                add_value(list, line);
            }

            fclose(file);
        }
        else if(text)
            add_value(list, argv[i]);
        else
        {
            file_selection selection = {0};

            files_each(argv[i], &selection, collect_file, list);
        }
    }
}

static int cmd_do(const char *arguments)
{
    batch *b = depth ? stack[depth - 1] : NULL;

    if(!b)
    {
        err_print("Command only valid in batch file\n");
        return 1;
    }

    if(b->loop_count == MAX_LOOPS)
    {
        err_print("DO nested too deeply\n");
        return 1;
    }

    do_loop loop = {.line = b->line_start, .first = b->at, .blocks = conditional_depth()};
    char    word[64];
    size_t  n = 0;
    bool    enter;

    loop.after = after_enddo(b, loop.first);

    while(*arguments == ' ' || *arguments == '\t') arguments++;

    while(arguments[n] && arguments[n] != ' ' && arguments[n] != '\t' && arguments[n] != '=' && n + 1 < sizeof(word))
    {
        word[n] = arguments[n];
        n++;
    }

    word[n] = '\0';

    const char *rest = arguments + n;

    while(*rest == ' ' || *rest == '\t') rest++;

    if(!word[0] || isdigit((unsigned char)word[0]))
    {
        loop.kind      = 'n';
        loop.remaining = word[0] ? atoll(word) : 0;
        enter          = loop.remaining > 0;
    }
    else if(!dos64_stricmp(word, "FOREVER"))
    {
        loop.kind = 'f';
        enter     = true;
    }
    else if(!dos64_stricmp(word, "WHILE") || !dos64_stricmp(word, "UNTIL"))
    {
        bool   result;
        size_t used;

        loop.kind = toupper((unsigned char)word[0]) == 'W' ? 'w' : 'u';

        if(!conditional_evaluate(rest, &result, &used)) return 1;

        enter = loop.kind == 'u' || result;
    }
    else if(*rest == '=')
    {
        // var = start TO end [BY step]
        char *end;

        loop.kind = 'v';
        snprintf(loop.variable, sizeof(loop.variable), "%s", word);

        long long start = strtoll(rest + 1, &end, 10);

        while(*end == ' ') end++;

        if(dos64_strnicmp(end, "TO", 2))
        {
            err_print("Syntax error\n");
            return 1;
        }

        loop.end  = strtoll(end + 2, &end, 10);
        loop.step = 1;

        while(*end == ' ') end++;

        if(!dos64_strnicmp(end, "BY", 2)) loop.step = strtoll(end + 2, &end, 10);

        if(!loop.step)
        {
            err_print("Syntax error\n");
            return 1;
        }

        set_number(loop.variable, start);
        enter = loop.step > 0 ? start <= loop.end : start >= loop.end;
    }
    else if(!dos64_strnicmp(rest, "IN", 2) && (rest[2] == ' ' || rest[2] == '\t'))
    {
        value_list list = {0};

        loop.kind = 'i';
        snprintf(loop.variable, sizeof(loop.variable), "%s", word);
        gather_set(rest + 2, &list);
        loop.values = list.values;
        loop.count  = list.count;
        enter       = loop.count > 0;

        if(enter) env_set(loop.variable, strlen(loop.variable), loop.values[0]);
    }
    else
    {
        err_print("Syntax error\n");
        return 1;
    }

    b->loops[b->loop_count++] = loop;

    // A loop that does not run goes on past its ENDDO.
    if(!enter)
    {
        b->at = loop.after;
        end_loop(b);
    }

    return 0;
}

static int cmd_enddo(const char *arguments)
{
    (void)arguments;

    batch *b = loop_batch("ENDDO");

    if(!b) return 1;

    next_round(b);

    return 0;
}

static int cmd_iterate(const char *arguments)
{
    (void)arguments;

    batch *b = loop_batch("ITERATE");

    if(!b) return 1;

    next_round(b);
    jumped();

    return 0;
}

static int cmd_leave(const char *arguments)
{
    (void)arguments;

    batch *b = loop_batch("LEAVE");

    if(!b) return 1;

    conditional_unwind(b->loops[b->loop_count - 1].blocks);
    b->at = b->loops[b->loop_count - 1].after;
    end_loop(b);
    jumped();

    return 0;
}

const builtin batch_builtins[] = {
    {"CALL", cmd_call},
    {"CANCEL", cmd_cancel},
    {"DO", cmd_do},
    {"ENDDO", cmd_enddo},
    {"ENDTEXT", cmd_endtext},
    {"GOSUB", cmd_gosub},
    {"GOTO", cmd_goto},
    {"ITERATE", cmd_iterate},
    {"LEAVE", cmd_leave},
    {"ON", cmd_on, true},
    {"PAUSE", cmd_pause},
    {"QUIT", cmd_quit},
    {"RETURN", cmd_return},
    {"SHIFT", cmd_shift},
    {"TEXT", cmd_text},
    {NULL, NULL},
};