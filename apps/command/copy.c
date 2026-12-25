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
 * @file copy.c
 * @brief COMMAND.COM's COPY and MOVE.
 *
 * Both work through one engine. A destination that is a directory takes the files under their names, one with
 * wildcards renames them, and a file name takes them appended one after another; + joins sources into one file.
 * COPY keeps each file's date and sets its archive attribute; MOVE renames on the same drive and copies, then
 * deletes, between drives. /V reads each copy back.
 */

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <dos64.h>
#include <ioctl.h>
#include <shell/select.h>

#include "command.h"

#define MAX_NAMES 128

typedef enum
{
    TO_DIRECTORY,  ///< Each file under its name.
    TO_PATTERN,    ///< Each file under the name the wildcards make.
    TO_FILE,       ///< All files into one, appended.
    TO_DEVICE      ///< Each file written to a device.
} target_kind;

typedef struct
{
    bool          move;
    switches      found;
    target_kind   kind;
    char          destination[PATH_BYTES];  ///< A directory ends with \.
    char          base[PATH_BYTES];         ///< The source's directory, for /S's relative paths.
    bool          prompt;                   ///< /P, until R.
    bool          replace_prompt;           ///< /R, until R.
    bool          stop;
    bool          started;   ///< TO_FILE: the first file was written.
    bool          joined;    ///< The sources were joined with +.
    bool          ascii;     ///< Sources end at Ctrl-Z.
    bool          progress;  ///< Show a bar while big files copy.
    unsigned long count;
    int           result;
} copy_state;

static bool on(const copy_state *state, char letter) { return has_switch(&state->found, letter); }

static const char *full_name(const char *path, char *out, size_t size)
{
    if(dos64_truename(path, out, size) < 0) snprintf(out, size, "%s", path);

    return out;
}

static int compare_times(const dos64_time *a, const dos64_time *b)
{
    int fields[2][7] = {
        {a->year, a->month, a->day, a->hour, a->minute, a->second, a->hundredths},
        {b->year, b->month, b->day, b->hour, b->minute, b->second, b->hundredths}
    };

    for(int i = 0; i < 7; i++)
        if(fields[0][i] != fields[1][i]) return fields[0][i] < fields[1][i] ? -1 : 1;

    return 0;
}

/** Whether @p name is a character device, the kernel's or a driver's, as the kernel says. */
static bool is_device(const char *name)
{
    int fd = dos64_open(name, DOS64_OPEN_READ, 0);

    if(fd < 0) return false;

    int64_t info = dos64_ioctl(fd, DOS64_IOCTL_GET_INFO, 0);

    dos64_close(fd);

    return info >= 0 && (info & DOS64_DEVICE_CHAR);
}

static void error(copy_state *state, const char *format, const char *a, const char *b)
{
    if(!on(state, 'E')) err_print(format, a, b);

    state->result = 1;
}

/** Makes the directories of @p path that are missing, up to its last \. */
static void make_parents(const char *path)
{
    char copy[PATH_BYTES];

    snprintf(copy, sizeof(copy), "%s", path);

    for(char *p = copy + (isalpha((unsigned char)copy[0]) && copy[1] == ':' ? 3 : 1); *p; p++)
        if(*p == '\\')
        {
            *p = '\0';
            dos64_mkdir(copy);
            *p = '\\';
        }
}

/** Copies @p source into @p target, appended with @p append. False after saying why it could not. */
#define PROGRESS_LEAST (256 * 1024)  ///< Smaller files are copied without a bar, unless /G asks for one.
#define PROGRESS_WIDTH 30

/** Draws the progress bar of a file being copied: how much is done, as a bar, a percentage and bytes. */
static void progress_draw(unsigned long long done, unsigned long long total)
{
    char     line[160], bytes[32], all[32];
    unsigned filled  = total ? (unsigned)(done * PROGRESS_WIDTH / total) : PROGRESS_WIDTH;
    unsigned percent = total ? (unsigned)(done * 100 / total) : 100;
    size_t   n       = 0;

    line[n++] = '\r';
    line[n++] = '[';

    // Code page 437's full and light shade blocks.
    for(unsigned i = 0; i < PROGRESS_WIDTH; i++) line[n++] = (char)(i < filled ? 0xDB : 0xB0);

    snprintf(line + n, sizeof(line) - n, "] %3u%%  %s of %s bytes", percent, grouped_number(done, bytes, sizeof(bytes)),
             grouped_number(total, all, sizeof(all)));
    out_write(line, strlen(line));
}

/** Takes the bar off the screen, leaving the cursor where it started. */
static void progress_clear(void)
{
    // 79 blanks: a whole row would move the cursor to the next.
    char blanks[81];

    memset(blanks, ' ', sizeof(blanks));
    blanks[0]  = '\r';
    blanks[80] = '\r';
    out_write(blanks, sizeof(blanks));
}

/** /V: whether @p target holds what @p source does, from where the copy started. */
static bool same_data(const char *source, const char *target, long long from)
{
    int  a = dos64_open(source, DOS64_OPEN_READ, 0), b = dos64_open(target, DOS64_OPEN_READ, 0);
    bool same = a >= 0 && b >= 0;
    char x[4096], y[4096];

    if(same) dos64_seek(b, from, DOS64_SEEK_SET);

    while(same)
    {
        int64_t n = dos64_read(a, x, sizeof(x));

        if(n <= 0) break;

        same = dos64_read(b, y, (size_t)n) == n && !memcmp(x, y, (size_t)n);
    }

    if(a >= 0) dos64_close(a);
    if(b >= 0) dos64_close(b);

    return same;
}

static bool copy_data(copy_state *state, const char *source, const char *target, bool append, bool to_device)
{
    int input = (int)system_result(dos64_open(file_passwords(source), DOS64_OPEN_READ, 0));

    if(input < 0)
    {
        char shown[LISTED_BYTES];

        if(password_refused(source))
            state->result = 1;
        else
            error(state, "Can't open \"%s\"%s\n", listed_made_path(source, shown, sizeof(shown)), "");
        return false;
    }

    int output =
        to_device
            ? dos64_open(target, DOS64_OPEN_WRITE, 0)
            : dos64_open(target,
                         DOS64_OPEN_WRITE | DOS64_OPEN_CREATE | (append ? DOS64_OPEN_APPEND : DOS64_OPEN_TRUNCATE), 0);

    if(system_result(output) < 0)
    {
        char shown[LISTED_BYTES];

        dos64_close(input);
        error(state, "Can't create \"%s\"%s\n", listed_made_path(target, shown, sizeof(shown)), "");
        return false;
    }

    // Long enough for a fast disk to work at its speed, short enough for a diskette to show its progress.
    enum
    {
        COPY_BYTES = 256 * 1024
    };

    char   *buffer = malloc(COPY_BYTES);
    int64_t got    = 0;
    bool    ok     = buffer != NULL;
    bool    ended  = false;

    // The bar, on the console, for files big enough to wait for or with /G.
    long long          total    = to_device ? -1 : dos64_seek(input, 0, DOS64_SEEK_END);
    unsigned long long done     = 0;
    bool               progress = state->progress && total > 0 && (on(state, 'G') || total >= PROGRESS_LEAST);

    if(total > 0) dos64_seek(input, 0, DOS64_SEEK_SET);
    if(progress) progress_draw(0, (unsigned long long)total);

    while(ok && !ended && !shell.interrupted && (got = dos64_read(input, buffer, COPY_BYTES)) > 0)
    {
        // Text ends at Ctrl-Z.
        char *end = state->ascii ? memchr(buffer, 0x1A, (size_t)got) : NULL;

        if(end)
        {
            got   = end - buffer;
            ended = true;
        }

        if(dos64_write(output, buffer, (size_t)got) != got)
        {
            if(progress) progress_clear();

            char shown[LISTED_BYTES];

            progress = false;
            error(state, "Error writing \"%s\"%s\n", listed_made_path(target, shown, sizeof(shown)), "");
            ok = false;
        }

        done += (unsigned long long)got;

        if(progress) progress_draw(done, (unsigned long long)total);
    }

    if(progress) progress_clear();

    if(got < 0)
    {
        char shown[LISTED_BYTES];

        error(state, "Error reading \"%s\"%s\n", listed_made_path(source, shown, sizeof(shown)), "");
        ok = false;
    }

    // Where the copy started in the target, for /V.
    long long start = to_device ? 0 : dos64_seek(output, 0, DOS64_SEEK_CURRENT) - (long long)done;

    free(buffer);
    dos64_close(input);
    dos64_close(output);

    // /V reads the copy back, unless it was cut at a Ctrl-Z or went to a device.
    if(ok && on(state, 'V') && !to_device && !state->ascii && !same_data(source, target, start < 0 ? 0 : start))
    {
        char shown[LISTED_BYTES];

        error(state, "Verify failed \"%s\"%s\n", listed_made_path(target, shown, sizeof(shown)), "");
        ok = false;
    }

    return ok;
}

/** The destination of one source file, in @p out. */
static bool destination_of(copy_state *state, const char *path, const dos64_find_data *data, char *out, size_t size)
{
    // With /S, the file keeps its place below the source's directory.
    const char *relative = path;
    size_t      base     = strlen(state->base);

    if(base && !dos64_strnicmp(path, state->base, base)) relative = path + base;

    const char *slash     = strrchr(relative, '\\');
    int         directory = slash ? (int)(slash - relative + 1) : 0;

    switch(state->kind)
    {
        case TO_DIRECTORY:
            snprintf(out, size, "%s%.*s%s", state->destination, directory, relative, data->name);
            return true;
        case TO_PATTERN:
        {
            const char *pattern = strrchr(state->destination, '\\');
            const char *colon   = strchr(state->destination, ':');
            char        name[PATH_BYTES];

            if(!pattern) pattern = colon ? colon : NULL;

            const char *mask   = pattern ? pattern + 1 : state->destination;
            int         prefix = pattern ? (int)(pattern - state->destination + 1) : 0;

            if(!shell_wildcard_target(mask, data->name, name, sizeof(name))) return false;

            snprintf(out, size, "%.*s%.*s%s", prefix, state->destination, directory, relative, name);
            return true;
        }
        default:
            snprintf(out, size, "%s", state->destination);
            return true;
    }
}

/** Ends a text file at its first Ctrl-Z, as COPY A+B appends to it. */
static void cut_at_end_of_text(const char *path)
{
    int64_t handle = dos64_open(path, DOS64_OPEN_READ_WRITE, 0);

    if(handle < 0) return;

    char    buffer[4096];
    int64_t at = 0, got;

    while((got = dos64_read(handle, buffer, sizeof(buffer))) > 0)
    {
        char *end = memchr(buffer, 0x1A, (size_t)got);

        if(end)
        {
            dos64_seek(handle, at + (end - buffer), DOS64_SEEK_SET);
            dos64_truncate(handle);
            break;
        }

        at += got;
    }

    dos64_close(handle);
}

static bool copy_file(void *context, const char *path, const dos64_find_data *data)
{
    copy_state *state = context;
    char        target[PATH_BYTES], from[PATH_BYTES], to[PATH_BYTES];

    if(data->info.attributes & DOS64_ATTR_DIRECTORY) return true;

    // /M: only files with the archive attribute.
    if(on(state, 'M') && !(data->info.attributes & DOS64_ATTR_ARCHIVE)) return true;

    if(!destination_of(state, path, data, target, sizeof(target)))
    {
        char shown[LISTED_BYTES];

        error(state, "File name too long \"%s\"%s\n", listed_given_path(path, shown, sizeof(shown)), "");
        return true;
    }

    // With /S the directories of the tree the target goes in are made first; without it the target's directory must be
    // there, as COPY x C:\NOSUCH\NUL says "Path not found" on DOS.
    if(on(state, 'S') && !on(state, 'N') && state->kind != TO_DEVICE) make_parents(target);

    full_name(path, from, sizeof(from));
    full_name(target, to, sizeof(to));

    // As they are shown: each name the code page does not spell by its alias, the target's by the one it will get.
    char shown_from[LISTED_BYTES], shown_to[LISTED_BYTES];

    listed_made_path(from, shown_from, sizeof(shown_from));
    listed_made_path(to, shown_to, sizeof(shown_to));

    bool append = state->kind == TO_FILE && state->started;

    if(!dos64_stricmp(from, to))
    {
        // COPY A+B [A]: the first source is the destination, and the others are appended to it.
        if(state->joined && state->kind == TO_FILE && !state->started)
        {
            if(!on(state, 'N') && state->ascii) cut_at_end_of_text(path);
            if(!on(state, 'Q') && !on(state, 'T')) out_print("%s\n", shown_from);

            state->started = true;
            state->count++;
            return true;
        }

        // A later source that is the destination was overwritten by the first.
        if(append)
            error(state, "Content of destination lost before copy \"%s\"%s\n", shown_from, "");
        else
            error(state, "Can't COPY or MOVE file to itself \"%s\"%s\n", shown_from, "");

        return true;
    }

    dos64_file_info existing;
    bool            exists = state->kind != TO_DEVICE && !append && dos64_get_info(target, &existing) >= 0;

    // /O only when the target is missing; /U when it is missing or older; /C when it is there and older.
    if(exists && on(state, 'O')) return true;
    if(exists && (on(state, 'U') || on(state, 'C')) && compare_times(&data->info.modified, &existing.modified) <= 0)
        return true;
    if(!exists && on(state, 'C')) return true;

    if(state->prompt)
    {
        char question[LISTED_BYTES + 16];

        snprintf(question, sizeof(question), "%s %s", state->move ? "Move" : "Copy", shown_from);

        switch(prompt_choice(question, "YNR"))
        {
            case 'N':
                return true;
            case 'R':
                state->prompt = false;
                break;
            case 'Y':
                break;
            default:
                state->stop = true;
                return false;
        }
    }

    if(exists && state->replace_prompt)
    {
        char question[LISTED_BYTES + 16];

        snprintf(question, sizeof(question), "Replace %s", shown_to);

        switch(prompt_choice(question, "YNR"))
        {
            case 'N':
                return true;
            case 'R':
                state->replace_prompt = false;
                break;
            case 'Y':
                break;
            default:
                state->stop = true;
                return false;
        }
    }

    if(exists && (existing.attributes & DOS64_ATTR_READ_ONLY))
    {
        if(!on(state, 'Z'))
        {
            system_result(-DOS64_E_ACCESS_DENIED);
            error(state, "Access denied \"%s\"%s\n", shown_to, "");
            return true;
        }

        if(!on(state, 'N')) dos64_set_attributes(target, existing.attributes & ~DOS64_ATTR_READ_ONLY);
    }

    if(!on(state, 'Q') && !on(state, 'T'))
        out_print("%s %s %s%s\n", shown_from, state->move ? "->" : "=>", shown_to, append ? " (Append)" : "");

    if(!on(state, 'N'))
    {
        // MOVE on the same drive renames.
        bool renamed = state->move && toupper((unsigned char)from[0]) == toupper((unsigned char)to[0]) &&
                       state->kind != TO_FILE && state->kind != TO_DEVICE && !exists &&
                       dos64_rename(file_passwords(path), target) >= 0;

        // The description goes with the file, or with its copy.
        if(state->kind != TO_DEVICE && !append)
        {
            if(state->move)
                description_move(path, target);
            else
                description_copy(path, target);
        }

        if(!renamed)
        {
            if(exists && state->move) dos64_delete(target);

            if(!copy_data(state, path, target, append, state->kind == TO_DEVICE)) return true;

            if(state->kind != TO_DEVICE)
            {
                // The copy keeps the source's date, and has its archive attribute set.
                uint8_t attributes = DOS64_ATTR_ARCHIVE;

                if(on(state, 'H') || state->move)
                    attributes |= data->info.attributes & (DOS64_ATTR_HIDDEN | DOS64_ATTR_SYSTEM);
                if(on(state, 'K') || state->move) attributes |= data->info.attributes & DOS64_ATTR_READ_ONLY;

                if(!append && data->info.modified.year) dos64_set_times(target, NULL, &data->info.modified, NULL);

                dos64_set_attributes(target, attributes);
            }

            if(state->move)
            {
                if(data->info.attributes & DOS64_ATTR_READ_ONLY)
                    dos64_set_attributes(file_passwords(path), data->info.attributes & ~DOS64_ATTR_READ_ONLY);

                if(system_result(dos64_delete(file_passwords(path))) < 0 && !password_refused(from))
                    error(state, "Can't delete \"%s\"%s\n", shown_from, "");
            }
        }

        // /X: the source's archive attribute is cleared.
        if(!state->move && on(state, 'X'))
            dos64_set_attributes(file_passwords(path), data->info.attributes & ~DOS64_ATTR_ARCHIVE);
    }

    state->started = true;
    state->count++;

    return true;
}

/** Removes the directories a MOVE /S emptied, deepest first. */
static void remove_moved(const char *directory, int depth)
{
    char            search[PATH_BYTES];
    dos64_find_data data;
    char           *names[256];
    int             count = 0;

    snprintf(search, sizeof(search), "%s*", directory);

    int64_t handle = dos64_find_first(search, DOS64_ATTR_DIRECTORY | DOS64_ATTR_HIDDEN | DOS64_ATTR_SYSTEM, &data);

    if(handle < 0) return;

    do
        if((data.info.attributes & DOS64_ATTR_DIRECTORY) && strcmp(data.name, ".") && strcmp(data.name, "..") &&
           count < 256)
            names[count++] = strdup(data.name);
    while(dos64_find_next(handle, &data) >= 0);

    dos64_find_close(handle);

    for(int i = 0; i < count; i++)
    {
        char path[PATH_BYTES];

        if(!names[i]) continue;

        snprintf(path, sizeof(path), "%s%s\\", directory, names[i]);

        if(depth < 64) remove_moved(path, depth + 1);

        path[strlen(path) - 1] = '\0';
        dos64_rmdir(path);
        free(names[i]);
    }
}

/** Counts the files a source names, for MOVE to a file name. */
static bool count_file(void *context, const char *path, const dos64_find_data *data)
{
    (void)path;

    if(!(data->info.attributes & DOS64_ATTR_DIRECTORY)) ++*(long *)context;

    return true;
}

/** The directory part of @p spec, with its \, or what a directory named alone holds. */
static void base_of(const char *spec, char *out, size_t size)
{
    if(names_directory(spec))
    {
        size_t length = strlen(spec);

        snprintf(out, size, "%s%s", spec, length && spec[length - 1] != '\\' && spec[length - 1] != ':' ? "\\" : "");
        return;
    }

    const char *slash = strrchr(spec, '\\');
    size_t      n = slash ? (size_t)(slash - spec + 1) : (isalpha((unsigned char)spec[0]) && spec[1] == ':' ? 2 : 0);

    snprintf(out, size, "%.*s", (int)n, spec);
}

static int copy_or_move(const char *arguments, bool move)
{
    char           storage[LINE_MAX_BYTES];
    char          *argv[MAX_NAMES];
    copy_state     state     = {.move = move};
    int            argc      = command_line(arguments, storage, sizeof(storage), argv, MAX_NAMES, &state.found);
    file_selection selection = {0};

    if(!argc)
    {
        err_print("Required parameter missing\n");
        return 1;
    }

    if(!selection_from_switches(&state.found, &selection)) return 1;

    selection.hidden     = on(&state, 'H');
    selection.recurse    = on(&state, 'S');
    selection.contents   = true;
    state.prompt         = on(&state, 'P');
    state.replace_prompt = on(&state, 'R');

    // Sources joined by + go into one file.
    char *sources[MAX_NAMES];
    int   count  = 0;
    bool  joined = false;

    for(int i = 0; i < argc; i++)
    {
        if(strchr(argv[i], '+')) joined = true;

        for(char *part = strtok(argv[i], "+"); part && count < MAX_NAMES; part = strtok(NULL, "+"))
            sources[count++] = part;
    }

    // The last name is the destination, unless there is only one, which goes to the current directory.
    const char *destination = ".";

    if(!move && joined && argc == 1)
    {
        const char *first = sources[0], *slash = strrchr(first, '\\');

        destination = slash ? slash + 1 : (isalpha((unsigned char)first[0]) && first[1] == ':' ? first + 2 : first);
    }
    else if(argc > 1)
        destination = sources[--count];
    else if(move)
    {
        err_print("Required parameter missing\n");
        return 1;
    }

    size_t length = strlen(destination);
    bool   slash  = length && destination[length - 1] == '\\';

    if(is_device(destination))
    {
        state.kind = TO_DEVICE;
        snprintf(state.destination, sizeof(state.destination), "%.*s", (int)(length - (destination[length - 1] == ':')),
                 destination);
    }
    else if(names_directory(destination) || slash || (length == 2 && destination[1] == ':') || on(&state, 'S') ||
            (move && on(&state, 'D')))
    {
        if(!names_directory(destination) && !(length == 2 && destination[1] == ':'))
        {
            // MOVE /D asks before making the destination; /S makes it; otherwise it must be there.
            if(move && on(&state, 'D'))
            {
                char question[LISTED_BYTES + 16], shown[LISTED_BYTES];

                listed_given_path(destination, shown, sizeof(shown));

                if(dos64_get_attributes(destination) >= 0)
                {
                    err_print("Access denied \"%s\"\n", shown);
                    return 1;
                }

                snprintf(question, sizeof(question), "Create \"%s\"", shown);

                if(prompt_choice(question, "YN") != 'Y') return 1;
            }
            else if(!on(&state, 'S'))
            {
                char shown[LISTED_BYTES];

                err_print("Not a directory \"%s\"\n", listed_given_path(destination, shown, sizeof(shown)));
                return 1;
            }

            char directory[PATH_BYTES];

            snprintf(directory, sizeof(directory), "%s%s", destination, slash ? "" : "\\");
            make_parents(directory);
        }

        state.kind = TO_DIRECTORY;
        snprintf(state.destination, sizeof(state.destination), "%s%s", destination,
                 slash || (length == 2 && destination[1] == ':') ? "" : "\\");
    }
    else if(shell_has_wildcards(destination))
    {
        state.kind = TO_PATTERN;
        snprintf(state.destination, sizeof(state.destination), "%s", destination);
    }
    else
    {
        // Several files into one name are appended, as + asks; one file is copied under the name.
        state.kind = TO_FILE;
        snprintf(state.destination, sizeof(state.destination), "%s", destination);
    }

    state.joined = joined;
    state.ascii  = (joined && !on(&state, 'B')) || on(&state, 'A');

    // The bar is drawn on the console only, and not when /Q keeps COPY quiet.
    state.progress = dos64_is_console(1) && !on(&state, 'Q');

    // MOVE takes one file to a file name; several are not joined, as COPY would, since their sources would be gone.
    if(move && state.kind == TO_FILE)
    {
        long files = 0;

        for(int i = 0; i < count && files < 2; i++)
            if(is_device(sources[i]))
                files++;
            else
                files_each(sources[i], &selection, count_file, &files);

        if(files > 1)
        {
            char shown[LISTED_BYTES];

            err_print("Not a directory \"%s\"\n", listed_given_path(destination, shown, sizeof(shown)));
            return 1;
        }
    }

    // A single file to a new name is renamed rather than appended to.
    if(state.kind == TO_FILE && !joined && count == 1 && !shell_has_wildcards(sources[0]) &&
       !names_directory(sources[0]))
        state.kind = TO_PATTERN;

    for(int i = 0; i < count && !state.stop; i++)
    {
        base_of(sources[i], state.base, sizeof(state.base));

        if(is_device(sources[i]))
        {
            // A device as source, such as COPY CON FILE.
            dos64_find_data data = {0};

            snprintf(data.name, sizeof(data.name), "%s", sources[i]);
            state.base[0] = '\0';

            // What a device sends ends at Ctrl-Z, as on DOS, unless /B asks for all of it.
            bool ascii = state.ascii;

            state.ascii = !on(&state, 'B');
            copy_file(&state, sources[i], &data);
            state.ascii = ascii;
            continue;
        }

        if(files_each(sources[i], &selection, copy_file, &state) == 0)
        {
            if(!on(&state, 'E')) file_not_found(sources[i]);

            state.result = 2;
        }

        if(move && on(&state, 'S') && !on(&state, 'N')) remove_moved(state.base, 0);
    }

    if(!on(&state, 'Q'))
        out_print("%6lu %s %s\n", state.count, state.count == 1 ? "file" : "files", move ? "moved" : "copied");

    return state.count ? state.result : (state.result ? state.result : 1);
}

static int cmd_copy(const char *arguments) { return copy_or_move(arguments, false); }

static int cmd_move(const char *arguments) { return copy_or_move(arguments, true); }

const builtin copy_builtins[] = {
    {"COPY", cmd_copy},
    {"MOVE", cmd_move},
    {  NULL,     NULL},
};