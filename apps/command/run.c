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
 * @file run.c
 * @brief Running lines in COMMAND.COM: the tree, each command, redirection, pipes and finding programs.
 *
 * Each command is expanded just before it runs, as 4DOS does, then its redirections are applied around it. Pipes go
 * through temporary files, as only one program runs at a time: the left side writes one, which the right side reads.
 */

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <dos64/dos64.h>
#include <shell/alias.h>
#include <shell/expand.h>
#include <shell/functions.h>
#include <shell/redirect.h>

#include "command.h"
#include "usage.h"

#define MAX_NODES 256

// ----- Values for variable expansion

static bool copy_value(const char *value, char *out, size_t size)
{
    snprintf(out, size, "%s", value);
    return true;
}

static bool value_variable(void *context, const char *name, size_t length, char *out, size_t size)
{
    (void)context;

    const char *value = loop_variable(name, length);

    if(!value) value = batch_variable(name, length);
    if(!value) value = env_get(name, length);

    return value && copy_value(value, out, size);
}

static bool value_internal(void *context, const char *name, size_t length, char *out, size_t size)
{
    (void)context;

    char full[64];

    // ?, ?? and _? as they are; the others with their _ back.
    if(name[0] == '?' || name[0] == '_')
        snprintf(full, sizeof(full), "%.*s", (int)length, name);
    else
        snprintf(full, sizeof(full), "_%.*s", (int)length, name);

    // A variable of the environment of the same name comes first.
    const char *value = full[0] == '_' ? env_get(full, strlen(full)) : NULL;

    if(value) return copy_value(value, out, size);

    return internal_variable(full, strlen(full), out, size);
}

static bool value_parameter(void *context, unsigned n, char *out, size_t size)
{
    (void)context;

    return batch_parameter(n, out, size);
}

static unsigned value_parameter_count(void *context)
{
    (void)context;

    return batch_parameter_count();
}

static bool value_function(void *context, const char *name, size_t length, const char *arguments, char *out,
                           size_t size)
{
    (void)context;

    return function_call(name, length, arguments, out, size);
}

static bool value_single(void *context, char letter, char *out, size_t size)
{
    (void)context;

    const char *value = loop_single(letter);

    return value && copy_value(value, out, size);
}

static shell_values values = {NULL,           value_variable, value_parameter, value_parameter_count,
                              value_internal, value_function, value_single};

bool expand_text(const char *text, char *out, size_t size)
{
    values.flat = !expansion_enabled(4);

    shell_status status = shell_expand(text, strlen(text), &shell.syntax, &values, out, size);

    if(status == SHELL_OK) return true;

    err_print(status == SHELL_TOO_COMPLEX ? "Command line too long\n" : "Syntax error\n");
    return false;
}

/** The line being run was expanded already: its commands are not expanded again. */
static bool already_expanded;

// ----- Programs

static bool exists(const char *path)
{
    long long attributes = dos64_get_attributes(path);

    return attributes >= 0 && !(attributes & DOS64_ATTR_DIRECTORY);
}

bool executable_extension(const char *path, char *handler, size_t size)
{
    const char *dot   = strrchr(path, '.');
    const char *slash = strrchr(path, '\\');

    if(!dot || (slash && dot < slash)) return false;

    const char *value = env_get(dot, strlen(dot));

    if(!value || !*value) return false;

    snprintf(handler, size, "%s", value);
    return true;
}

/** The extensions a name without one is tried with: PATHEXT's, or 4DOS's, then the executable extensions. */
static int search_extensions(char extensions[][16], int max)
{
    const char *list  = env_get("PATHEXT", 7);
    int         count = 0;

    if(!list) list = ".COM;.EXE;.BTM;.BAT";

    for(const char *p = list; *p && count < max;)
    {
        size_t n = strcspn(p, ";");

        if(n && n < 16) snprintf(extensions[count++], 16, "%.*s", (int)n, p);

        p += n + (p[n] == ';');
    }

    // SET .TXT=LIST makes README run as LIST README.TXT.
    for(int i = 0; i < env_count() && count < max; i++)
    {
        const char *entry = env_entry(i);
        size_t      n     = strcspn(entry, "=");

        if(entry[0] == '.' && n > 1 && n < 16) snprintf(extensions[count++], 16, "%.*s", (int)n, entry);
    }

    return count;
}

/**
 * Says how the program @p path was ended by an exception: which, where in which module, and for a page fault the
 * address it read, wrote or ran.
 */
static void report_fault(const char *path)
{
    dos64_fault f;

    if(dos64_last_fault(&f) < 0)
    {
        err_print("%s ended by an exception\n", path);
        return;
    }

    char where[128], access[96] = "";

    if(f.module[0])
        snprintf(where, sizeof(where), "%s+%llXh", f.module, (unsigned long long)f.offset);
    else
        snprintf(where, sizeof(where), "%llXh", (unsigned long long)f.address);

    if(f.vector == 14)
        snprintf(access, sizeof(access), ", %s %llXh",
                 f.error_code & 0x10 ? "running"
                 : f.error_code & 2  ? "writing"
                                     : "reading",
                 (unsigned long long)f.accessed);

    err_print("%s ended by an exception: %s at %s%s\n", path, f.name, where, access);
}

/** Tries @p name, with each executable extension when it has none, in @p directory or as it is. */
static bool try_in(const char *directory, const char *name, bool has_extension, char *path, size_t size)
{
    char extensions[32][16];
    int  count = has_extension ? 0 : search_extensions(extensions, 32);

    for(int i = has_extension ? -1 : 0; i < (has_extension ? 0 : count); i++)
    {
        const char *extension = i < 0 ? "" : extensions[i];

        if(directory)
        {
            size_t n = strlen(directory);

            snprintf(path, size, "%s%s%s%s", directory, n && directory[n - 1] != '\\' ? "\\" : "", name, extension);
        }
        else
            snprintf(path, size, "%s%s", name, extension);

        if(exists(path)) return true;
    }

    return false;
}

bool drive_there(int drive)
{
    dos64_disk_info  disk;
    dos64_drive_info info;

    // A drive with a disk behind it answers without its media being looked at; a SUBST drive or a share has no
    // disk, and says whether it is there with its volume's information.
    return dos64_ioctl(drive + 1, DOS64_IOCTL_DISK_INFO, (uint64_t)&disk) >= 0 ||
           dos64_get_drive_info(drive + 1, &info) != -DOS64_E_INVALID_DRIVE;
}

/** The drive a path names, or the current one. */
static int drive_of_path(const char *path)
{
    return path && isalpha((unsigned char)path[0]) && path[1] == ':' ? toupper((unsigned char)path[0]) - 'A'
                                                                     : (int)dos64_get_drive();
}

bool find_program(const char *name, char *path, size_t size)
{
    const char *last          = strrchr(name, '\\');
    const char *base          = last ? last + 1 : name;
    bool        has_extension = strchr(base, '.') != NULL;

    // A name with a path, or found in the current directory. A drive that has gone is not looked in: each try
    // there would ask "Abort, Retry, Fail?", once for each extension.
    if(drive_there(drive_of_path(name)) && try_in(NULL, name, has_extension, path, size)) return true;

    if(last || strchr(name, ':')) return false;

    const char *list = env_get("PATH", 4);

    while(list && *list)
    {
        const char *end = strchr(list, ';');
        size_t      n   = end ? (size_t)(end - list) : strlen(list);
        char        directory[PATH_BYTES];

        if(n && n < sizeof(directory))
        {
            memcpy(directory, list, n);
            directory[n] = '\0';

            if(drive_there(drive_of_path(directory)) && try_in(directory, name, has_extension, path, size)) return true;
        }

        list = end ? end + 1 : NULL;
    }

    return false;
}

/** Takes the variables the program set in the shell's environment, as DOS programs set COMMAND.COM's (D224). */
static void take_environment_changes(void)
{
    int64_t size = dos64_environment_changes(NULL, 0);

    if(size <= 0) return;

    char *changes = malloc((size_t)size);

    if(!changes) return;

    if(dos64_environment_changes(changes, (size_t)size) > 0)
        for(char *change = changes; *change; change += strlen(change) + 1)
        {
            char *equals = strchr(change, '=');

            if(equals && !env_set(change, (size_t)(equals - change), equals + 1))
                err_print("Out of environment space\n");
        }

    free(changes);
}

int run_program(const char *path, const char *arguments)
{
    // A password after the name, PROGRAM.EXE;PASSWORD, is not part of its extension (D239).
    char        name[PATH_BYTES];
    const char *last = strrchr(path, '\\');

    snprintf(name, sizeof(name), "%s", last ? last + 1 : path);

    char *semicolon = strrchr(name, ';');

    if(semicolon && strchr(name, '.') && strchr(name, '.') < semicolon) *semicolon = '\0';

    const char *extension = strrchr(name, '.');

    if(extension && (!dos64_stricmp(extension, ".BAT") || !dos64_stricmp(extension, ".BTM")))
        return batch_run(path, arguments, false);

    // A file with an executable extension runs through the program it names.
    char handler[LINE_MAX_BYTES];

    if(extension && dos64_stricmp(extension, ".COM") && dos64_stricmp(extension, ".EXE") &&
       executable_extension(path, handler, sizeof(handler)))
    {
        char line[LINE_MAX_BYTES * 2];

        snprintf(line, sizeof(line), "%s \"%s\" %s", handler, path, arguments);
        return run_line(line);
    }

    // DOS programs see their command line with the blank before it.
    char line[LINE_MAX_BYTES];

    snprintf(line, sizeof(line), "%s%s", *arguments ? " " : "", arguments);

    long long result = system_result(dos64_exec(path, line + (*line == ' ' ? 1 : 0), env_block(), 0));

    take_environment_changes();

    if(result < 0)
    {
        if(!password_refused(path)) err_print("Cannot run \"%s\" (error %lld)\n", path, -result);

        return 1;
    }

    shell.exit_code = (int)(result & 0xFF);
    shell.ending    = (int)((result >> 8) & 0xFF);

    // A program ended by Ctrl-C stops the line, and asks to cancel a batch file.
    if(shell.ending == DOS64_ENDED_CTRL_C) shell.interrupted = true;

    // One that raised an exception says nothing itself, as DOS64 ended it: the shell says which, and where.
    if(shell.ending == DOS64_ENDED_FAULT) report_fault(path);

    return shell.exit_code;
}

// ----- One command

/** Runs a command whose variables are expanded and whose redirections are applied. */
static int dispatch(char *command)
{
    while(*command == ' ' || *command == '\t') command++;

    // A leading @ hides the command in batch files; here it is only passed over. A * only kept it from aliases.
    if(*command == '@') command++;
    if(*command == '*') command++;

    if(!*command) return 0;

    // A program's name in double quotes, as a name with blanks in it must be, up to the closing quote.
    if(*command == '"' && strchr(command + 1, '"'))
    {
        const char *end = strchr(command + 1, '"');
        size_t      n   = (size_t)(end - command - 1);
        char        quoted[PATH_BYTES], found[PATH_BYTES];

        if(n >= sizeof(quoted))
        {
            err_print("Unknown command %.*s\n", (int)(n + 2), command);
            return 1;
        }

        memcpy(quoted, command + 1, n);
        quoted[n] = '\0';

        if(!find_program(quoted, found, sizeof(found)))
        {
            err_print("Unknown command \"%s\"\n", quoted);
            return 1;
        }

        const char *rest = end + 1;

        while(*rest == ' ' || *rest == '\t') rest++;

        return run_program(found, rest);
    }

    // The name: up to a blank, or a switch or separator some commands allow straight after it (ECHO., CD\).
    size_t length = 0;

    while(command[length] && command[length] != ' ' && command[length] != '\t' && command[length] != '/' &&
          command[length] != '=' && command[length] != ';' && command[length] != ',')
        length++;

    // D: changes drives.
    if(length == 2 && command[1] == ':' && isalpha((unsigned char)command[0]))
    {
        directory_leaving();

        if(dos64_set_drive(toupper((unsigned char)command[0]) - 'A') < 0 ||
           dos64_get_drive() != toupper((unsigned char)command[0]) - 'A')
        {
            err_print("Invalid drive specification \"%c:\"\n", command[0]);
            return 1;
        }

        return 0;
    }

    // Internal commands, which may be followed by . or \ (ECHO., CD\).
    size_t name_length = length;

    while(name_length && (command[name_length - 1] == '.' || command[name_length - 1] == '\\')) name_length--;

    const builtin *b = builtin_find(command, name_length);

    if(b)
    {
        const char *arguments = command + name_length;

        // The separator after the name goes; what ECHO. means is kept for ECHO.
        if(*arguments == ' ' || *arguments == '\t') arguments++;

        // name /? shows the command's usage, as MS-DOS's commands did; HELP name tells more (D192).
        const char *question = arguments;

        while(*question == ' ' || *question == '\t') question++;

        if(question[0] == '/' && question[1] == '?' && (!question[2] || question[2] == ' '))
        {
            char        topic[64];
            const char *text;

            snprintf(topic, sizeof(topic), "%.*s", (int)name_length, command);
            text                = usage_text(topic);
            shell.internal_code = text ? (out_write(text, strlen(text)), 0) : system_help(topic);
            return shell.internal_code;
        }

        shell.internal_code = b->run(arguments);
        return shell.internal_code;
    }

    // A program's name runs on past a ';': DR-DOS's passwords follow names, PROGRAM.EXE;PASSWORD or
    // \FOLDER;PASSWORD\PROGRAM.EXE, and the kernel takes them (D239).
    while(command[length] == ';')
        for(length++; command[length] && command[length] != ' ' && command[length] != '\t' && command[length] != '/' &&
                      command[length] != '=' && command[length] != ',' && command[length] != ';';
            length++)
        {
        }

    char name[PATH_BYTES], path[PATH_BYTES];

    if(length >= sizeof(name))
    {
        err_print("Unknown command \"%.*s\"\n", (int)length, command);
        return 1;
    }

    memcpy(name, command, length);
    name[length] = '\0';

    if(!find_program(name, path, sizeof(path)))
    {
        // A program in a folder whose password was not given is there, but not to be run.
        if(drive_there(drive_of_path(name)) && dos64_get_attributes(name) == -DOS64_E_INVALID_PASSWORD)
        {
            system_result(-DOS64_E_INVALID_PASSWORD);
            password_refused(name);
        }
        else
            err_print("Unknown command \"%s\"\n", name);

        return 1;
    }

    const char *arguments = command + length;

    while(*arguments == ' ' || *arguments == '\t') arguments++;

    return run_program(path, arguments);
}

/** The redirection being opened has !, to overwrite despite NoClobber. */
static bool redirect_clobber;

/** Opens a redirection's file, giving its handle, or -1 after saying why. */
static int open_target(const char *name, bool append, bool input)
{
    if(!input && shell.no_clobber && !redirect_clobber)
    {
        // NoClobber: > does not overwrite a file, and >> needs one.
        bool exists = dos64_get_attributes(name) >= 0;

        if(exists != append)
        {
            err_print("%s \"%s\"\n", exists ? "File exists" : "File not found", name);
            return -1;
        }
    }

    int handle =
        input ? dos64_open(name, DOS64_OPEN_READ, 0)
              : dos64_open(
                    name, DOS64_OPEN_WRITE | DOS64_OPEN_CREATE | (append ? DOS64_OPEN_APPEND : DOS64_OPEN_TRUNCATE), 0);

    if(system_result(handle) < 0 && !password_refused(name))
        err_print("%s \"%s\"\n", input ? "File not found" : "Cannot create", name);

    return handle;
}

/** Points @p target at @p handle, keeping a copy of what it was in @p *saved. */
static void redirect_handle(int handle, int target, int *saved)
{
    if(*saved < 0) *saved = dos64_duplicate(target);

    dos64_redirect(handle, target);
}

/** Writes @p r back as redirection text, such as >>&out.txt, into @p out. */
static void redirection_text(const shell_redirection *r, char *out, size_t size)
{
    size_t n = 0;

    out[0] = '\0';

    if(r->input[0]) n += (size_t)snprintf(out + n, size - n, " <\"%s\"", r->input);

    if(r->output[0] && n < size)
        n += (size_t)snprintf(out + n, size - n, " %s%s%s\"%s\"", r->append ? ">>" : ">", r->errors_too ? "&" : "",
                              r->clobber ? "!" : "", r->output);

    if(r->errors[0] && n < size) snprintf(out + n, size - n, " %s\"%s\"", r->errors_append ? ">>&>" : ">&>", r->errors);
}

static int alias_depth;

/** Runs the command as an alias when its name is one; false when it is not. */
static bool run_alias(const char *text, size_t length, int *code)
{
    const char *name = text, *end = text + length;

    while(name < end && (*name == ' ' || *name == '\t' || *name == '@')) name++;

    // A * before the name keeps it from aliases; SETDOS /X-1 turns them off, /X-2 those within aliases.
    if(name < end && *name == '*') return false;
    if(!expansion_enabled(1) || (alias_depth && !expansion_enabled(2))) return false;

    size_t n = 0;

    while(name + n < end && !strchr(" \t<>|", name[n])) n++;

    const char *value = n ? alias_find(name, n) : NULL;

    if(!value) return false;

    if(alias_depth >= 16)
    {
        err_print("Alias loop \"%.*s\"\n", (int)n, name);
        *code = 1;
        return true;
    }

    // The alias's redirections go around all of it.
    char              rest[LINE_MAX_BYTES], arguments[LINE_MAX_BYTES], expanded[LINE_MAX_BYTES], line[LINE_MAX_BYTES];
    char              alias_name[PATH_BYTES], redirections[PATH_BYTES * 3 + 32];
    shell_redirection redirection;

    snprintf(rest, sizeof(rest), "%.*s", (int)(end - name - n), name + n);
    snprintf(alias_name, sizeof(alias_name), "%.*s", (int)n, name);

    if(shell_redirections(rest, strlen(rest), &shell.syntax, arguments, sizeof(arguments), &redirection) != SHELL_OK ||
       shell_alias_arguments(alias_name, value, arguments, expanded, sizeof(expanded)) != SHELL_OK)
    {
        err_print("Command line too long\n");
        *code = 1;
        return true;
    }

    redirection_text(&redirection, redirections, sizeof(redirections));

    if(redirections[0])
        snprintf(line, sizeof(line), "(%s)%s", expanded, redirections);
    else
        snprintf(line, sizeof(line), "%s", expanded);

    alias_depth++;
    *code = run_line(line);
    alias_depth--;

    return true;
}

static int run_command(const char *text, size_t length)
{
    char expanded[LINE_MAX_BYTES], rest[LINE_MAX_BYTES];

    // In the skipped part of an IFF block, only the commands of IFF blocks count, and nothing is expanded.
    if(conditional_skipping())
    {
        snprintf(expanded, sizeof(expanded), "%.*s", (int)length, text);

        if(!conditional_command(expanded)) return 0;
    }

    // An alias takes the place of the command.
    int code;

    if(run_alias(text, length, &code)) return code;

    // FOR and its like get their text as it is, to expand it themselves.
    {
        const char *name = text, *end = text + length;

        while(name < end && (*name == ' ' || *name == '\t' || *name == '@' || *name == '*')) name++;

        size_t n = 0;

        while(name + n < end && name[n] != ' ' && name[n] != '\t' && name[n] != '/') n++;

        const builtin *b = n ? builtin_find(name, n) : NULL;

        if(b && b->raw)
        {
            const char *arguments = name + n;

            while(arguments < end && (*arguments == ' ' || *arguments == '\t')) arguments++;

            snprintf(expanded, sizeof(expanded), "%.*s", (int)(end - arguments), arguments);
            shell.internal_code = b->run(expanded);
            return shell.internal_code;
        }
    }

    shell_status status = SHELL_OK;

    // SETDOS /X-3 leaves variables as they are.
    if(already_expanded || !expansion_enabled(3))
    {
        if(length >= sizeof(expanded)) status = SHELL_TOO_COMPLEX;

        snprintf(expanded, sizeof(expanded), "%.*s", (int)length, text);
    }
    else
    {
        values.flat = !expansion_enabled(4);
        status      = shell_expand(text, length, &shell.syntax, &values, expanded, sizeof(expanded));
    }

    if(status != SHELL_OK)
    {
        err_print(status == SHELL_TOO_COMPLEX ? "Command line too long\n" : "Syntax error\n");
        return 1;
    }

    if(shell.log_on) log_write(false, expanded);

    shell_redirection redirection;

    // SETDOS /X-6 leaves redirection characters as they are.
    if(expansion_enabled(6))
        status = shell_redirections(expanded, strlen(expanded), &shell.syntax, rest, sizeof(rest), &redirection);
    else
    {
        memset(&redirection, 0, sizeof(redirection));
        snprintf(rest, sizeof(rest), "%s", expanded);
    }

    if(status != SHELL_OK)
    {
        err_print("Syntax error\n");
        return 1;
    }

    int saved[3] = {-1, -1, -1}, opened[3] = {-1, -1, -1};
    int result = 1;

    redirect_clobber = redirection.clobber;

    if(redirection.input[0] && (opened[0] = open_target(redirection.input, false, true)) < 0) goto done;
    if(redirection.output[0] && (opened[1] = open_target(redirection.output, redirection.append, false)) < 0) goto done;
    if(redirection.errors[0] && (opened[2] = open_target(redirection.errors, redirection.errors_append, false)) < 0)
        goto done;

    if(opened[0] >= 0) redirect_handle(opened[0], 0, &saved[0]);
    if(opened[1] >= 0) redirect_handle(opened[1], 1, &saved[1]);
    if(opened[1] >= 0 && redirection.errors_too) redirect_handle(opened[1], 2, &saved[2]);
    if(opened[2] >= 0) redirect_handle(opened[2], 2, &saved[2]);

    result = dispatch(rest);

done:
    for(int i = 0; i < 3; i++)
    {
        if(saved[i] >= 0)
        {
            dos64_redirect(saved[i], i);
            dos64_close(saved[i]);
        }

        if(opened[i] >= 0) dos64_close(opened[i]);
    }

    return result;
}

// ----- The tree

static int run_node(const shell_node *node);

/** A temporary file for a pipe, in TEMP or TMP, or the root of the current drive. */
static void pipe_file(char *path, size_t size)
{
    static unsigned serial;
    const char     *directory = env_get("TEMP", 4);

    if(!directory) directory = env_get("TMP", 3);

    snprintf(path, size, "%s%sPIPE%04u.TMP", directory ? directory : "\\",
             directory && directory[strlen(directory) - 1] != '\\' ? "\\" : "", serial++ % 10000);
}

static int run_pipe(const shell_node *node)
{
    char path[PATH_BYTES];
    int  saved_out = dos64_duplicate(1), saved_err = -1;

    pipe_file(path, sizeof(path));

    int file = dos64_open(path, DOS64_OPEN_WRITE | DOS64_OPEN_CREATE | DOS64_OPEN_TRUNCATE, 0);

    if(file < 0)
    {
        err_print("Cannot create the pipe \"%s\"\n", path);
        dos64_close(saved_out);
        return 1;
    }

    dos64_redirect(file, 1);

    if(node->pipe_errors)
    {
        saved_err = dos64_duplicate(2);
        dos64_redirect(file, 2);
    }

    dos64_close(file);
    run_node(node->left);

    dos64_redirect(saved_out, 1);
    dos64_close(saved_out);

    if(saved_err >= 0)
    {
        dos64_redirect(saved_err, 2);
        dos64_close(saved_err);
    }

    int saved_in = dos64_duplicate(0), input = dos64_open(path, DOS64_OPEN_READ, 0), result = 1;

    if(input >= 0)
    {
        bool was_in_pipe = shell.in_pipe;

        dos64_redirect(input, 0);
        dos64_close(input);
        shell.in_pipe = true;
        result        = run_node(node->right);
        shell.in_pipe = was_in_pipe;
        dos64_redirect(saved_in, 0);
    }

    dos64_close(saved_in);
    dos64_delete(path);

    return result;
}

/** The jumps counted when the line started: a GOTO, QUIT or RETURN ends the rest of the line. */
static unsigned line_jumps;

static int on_break(void)
{
    shell.interrupted = true;

    return 1;
}

void breaks_install(void) { dos64_set_handler(DOS64_HANDLER_CTRL_C, (void *)on_break); }

bool break_check(void)
{
    // A console call lets the system find a Ctrl-C waiting, and call on_break.
    dos64_console_status();

    return shell.interrupted;
}

static int run_node(const shell_node *node)
{
    if(!node || shell.exiting || shell.interrupted || batch_jumps() != line_jumps) return 0;

    switch(node->kind)
    {
        case SHELL_COMMAND:
            return run_command(node->text, node->length);
        case SHELL_SEQUENCE:
            run_node(node->left);
            return run_node(node->right);
        case SHELL_AND:
        {
            int code = run_node(node->left);

            return code == 0 ? run_node(node->right) : code;
        }
        case SHELL_OR:
        {
            int code = run_node(node->left);

            return code != 0 ? run_node(node->right) : code;
        }
        case SHELL_PIPE:
            return run_pipe(node);
        case SHELL_GROUP:
        {
            // What follows the ) redirects the whole group.
            shell_redirection redirection;
            char              rest[LINE_MAX_BYTES];
            int               saved = -1, handle = -1;

            if(node->length &&
               shell_redirections(node->text, node->length, &shell.syntax, rest, sizeof(rest), &redirection) ==
                   SHELL_OK &&
               redirection.output[0] && (handle = open_target(redirection.output, redirection.append, false)) >= 0)
                redirect_handle(handle, 1, &saved);

            int code = run_node(node->body);

            if(saved >= 0)
            {
                dos64_redirect(saved, 1);
                dos64_close(saved);
                dos64_close(handle);
            }

            return code;
        }
    }

    return 0;
}

static int run_text(const char *line)
{
    shell_node *nodes = malloc(sizeof(shell_node) * MAX_NODES);
    shell_node *root;
    unsigned    saved = line_jumps;

    if(!nodes) return 1;

    line_jumps = batch_jumps();

    // SETDOS /X-5: the line is one command, separators and all; /X-8: no escape character.
    shell_syntax syntax = shell.syntax;

    if(!expansion_enabled(8)) syntax.escape = '\0';

    shell_status status;

    if(expansion_enabled(5))
        status = shell_parse(line, strlen(line), &syntax, nodes, MAX_NODES, &root);
    else
    {
        nodes[0] = (shell_node){.kind = SHELL_COMMAND, .text = line, .length = strlen(line)};
        root     = &nodes[0];
        status   = SHELL_OK;
    }
    int code = 1;

    if(status == SHELL_OK)
        code = run_node(root);
    else
        err_print(status == SHELL_TOO_COMPLEX ? "Command line too complex\n" : "Syntax error\n");

    free(nodes);
    line_jumps = saved;

    return code;
}

int run_line(const char *line)
{
    bool saved = already_expanded;

    already_expanded = false;

    int code = run_text(line);

    already_expanded = saved;

    return code;
}

int run_expanded(const char *line)
{
    bool saved = already_expanded;

    already_expanded = true;

    int code = run_text(line);

    already_expanded = saved;

    return code;
}

// ----- The prompt

/** The directory of drive @p drive (0 for A:), with its letter, in @p out. */
static void drive_directory(int drive, char *out, size_t size)
{
    if(dos64_getcwd(drive + 1, out, size) < 0) snprintf(out, size, "%c:\\", 'A' + drive);
}

static void put_lower(const char *text)
{
    for(; *text; text++)
    {
        char c = (char)tolower((unsigned char)*text);

        out_write(&c, 1);
    }
}

void show_prompt(void)
{
    static const char *const days[]   = {"Sun", "Mon", "Tue", "Wed", "Thu", "Fri", "Sat"};
    static const char *const months[] = {"Jan", "Feb", "Mar", "Apr", "May", "Jun",
                                         "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"};
    const char              *prompt   = env_get("PROMPT", 6);
    char                     expanded[LINE_MAX_BYTES], cwd[PATH_BYTES];
    int                      drive = (int)dos64_get_drive();
    dos64_time               t     = {0};

    // The drive DOS64 was working on has gone, as a USB disk pulled out: MS-DOS's prompt for it, until another drive
    // is chosen or it comes back.
    if(!drive_there(drive))
    {
        unsigned row, column, shape;

        if(dos64_video_get_cursor(0, &row, &column, &shape) >= 0 && column) out_write("\r\n", 2);

        out_write("Current drive is no longer valid>", 33);
        return;
    }

    // The default is $n$g on A: and B:, $p$g elsewhere.
    if(!prompt) prompt = drive < 2 ? "$n$g" : "$p$g";

    // Variables and functions in it are worked out each time.
    if(!expand_text(prompt, expanded, sizeof(expanded))) snprintf(expanded, sizeof(expanded), "%s", prompt);

    dos64_get_time(&t);

    // A program whose last line had no line end leaves the cursor after it: the prompt starts a line of its own.
    int64_t  info = dos64_ioctl(1, DOS64_IOCTL_GET_INFO, 0);
    unsigned row, column, shape;

    if(info >= 0 && (info & DOS64_DEVICE_STDOUT) && dos64_video_get_cursor(0, &row, &column, &shape) >= 0 && column)
        out_write("\r\n", 2);

    int weekday = (int)((shell_days(t.year ? t.year : 1980, t.month ? t.month : 1, t.day ? t.day : 1) % 7 + 11) % 7);

    for(const char *p = expanded; *p; p++)
    {
        if(*p != '$' || !p[1])
        {
            out_write(p, 1);
            continue;
        }

        char code = *++p;

        switch(code)
        {
            case 'P':
                drive_directory(drive, cwd, sizeof(cwd));
                out_print("%s", cwd);
                break;
            case 'p':
                drive_directory(drive, cwd, sizeof(cwd));
                put_lower(cwd);
                break;
            case 'n':
            case 'N':
                out_print("%c", 'A' + drive);
                break;
            case 'g':
            case 'G':
                out_write(">", 1);
                break;
            case 'l':
            case 'L':
                out_write("<", 1);
                break;
            case 'b':
            case 'B':
                out_write("|", 1);
                break;
            case 'q':
            case 'Q':
                out_write("=", 1);
                break;
            case 'c':
            case 'C':
                out_write("(", 1);
                break;
            case 'f':
            case 'F':
                out_write(")", 1);
                break;
            case 's':
            case 'S':
                out_write(" ", 1);
                break;
            case '$':
                out_write("$", 1);
                break;
            case '_':
                out_write("\n", 1);
                break;
            case 'e':
            case 'E':
                out_write("\x1B", 1);
                break;
            case 'h':
            case 'H':
                out_write("\b \b", 3);
                break;
            case 'd':
            {
                char date[16];

                format_date(t.year, t.month, t.day, false, true, date, sizeof(date));
                out_print("%s %s", days[weekday], date);
                break;
            }
            case 'D':
                out_print("%s  %s %u, %u", days[weekday], months[(t.month + 11) % 12], t.day, t.year);
                break;
            case 'J':
            case 'j':
                out_print("%04u-%02u-%02u", t.year, t.month, t.day);
                break;
            case 't':
                out_print("%02u:%02u:%02u", t.hour, t.minute, t.second);
                break;
            case 'T':
                out_print("%2u:%02u:%02u%c", t.hour % 12 ? t.hour % 12 : 12, t.minute, t.second,
                          t.hour < 12 ? 'a' : 'p');
                break;
            case 'm':
                out_print("%02u:%02u", t.hour, t.minute);
                break;
            case 'M':
                out_print("%u:%02u%c", t.hour % 12 ? t.hour % 12 : 12, t.minute, t.hour < 12 ? 'a' : 'p');
                break;
            case 'r':
            case 'R':
                out_print("%d", shell.exit_code);
                break;
            case 'u':
            case 'U':
            {
                const char *user = env_get("LOGINNAME", 9);

                out_print("%s", user ? user : "");
                break;
            }
            case 'v':
            case 'V':
            {
                unsigned dos = 0;

                dos64_version(&dos);
                out_print("%u.%02u", dos >> 8, dos & 0xFF);
                break;
            }
            case 'W':
            case 'w':
            {
                // The root and the first level as they are; deeper, the first level and the last.
                drive_directory(drive, cwd, sizeof(cwd));

                char *first = strchr(cwd + 3, '\\'), *last = strrchr(cwd, '\\');

                if(first && last != first)
                    out_print("%.*s\\...%s", (int)(first - cwd), cwd, last);
                else
                    out_print("%s", cwd);
                break;
            }
            case 'x':
            case 'X':
                // $xd: and $Xd: a drive's directory, lower case or as it is.
                if(isalpha((unsigned char)p[1]) && p[2] == ':')
                {
                    drive_directory(toupper((unsigned char)p[1]) - 'A', cwd, sizeof(cwd));

                    if(code == 'x')
                        put_lower(cwd);
                    else
                        out_print("%s", cwd);

                    p += 2;
                }
                break;
            case 'z':
            case 'Z':
                out_print("%d", shell.permanent ? 0 : 1);
                break;
            case '+':
                for(int i = directory_stack_depth(); i > 0; i--) out_write("+", 1);
                break;
            case 'i':
            case 'I':
                break;
            default:
                out_write(p - 1, 2);
                break;
        }
    }
}