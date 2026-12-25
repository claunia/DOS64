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
 * @brief MD5DEEP, SHA1DEEP, SHA256DEEP and XXHDEEP: files' hashes, as md5deep and hashdeep make them (D258).
 *
 * One program, whose copies tell their algorithm by their name. Without -c it writes md5deep's lines, a hash, two
 * spaces and the name, in its own algorithm; -c names the algorithms of a run and writes hashdeep's file format.
 * Known hashes, from -k's files in either format, are matched (-m, -x, -M, -X, -w) or audited (-a, -v) as hashdeep
 * does. Files come from the command line, its wildcards expanded here, from -f's list, and from directories with -r.
 */

#include <errno.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <dos64.h>
#include <shell/listing.h>

#include "hashes.h"
#include "known.h"

#define BUFFER_BYTES (1u << 20)

/** Exit codes, as hashdeep's manual gives them: bits of what matching found, or a mistake. */
enum
{
    EXIT_UNUSED_KNOWN = 1,  ///< A known hash no file matched; an audit that failed.
    EXIT_UNMATCHED    = 2,  ///< A file that matched no known hash.
    EXIT_USER         = 64,
};

/** What a run does with each file's hashes. */
typedef enum
{
    MODE_HASH,
    MODE_MATCH,           ///< -m: the names of files that are known.
    MODE_MATCH_NEGATIVE,  ///< -x: the names of files that are not.
    MODE_AUDIT,           ///< -a.
} mode;

static struct
{
    const char *program;  ///< As messages name it: md5deep, sha1deep...
    unsigned    set;      ///< The algorithms.
    bool        hashdeep_format;
    mode        mode;
    bool        recursive, relative, bare, silent, sizes, estimate, which_known, print_hashes;
    int         verbose;
    uint64_t    piece;  ///< -p: bytes of each piece, 0 for whole files.
    known_set   known;
    uint8_t    *buffer;
    bool        header_written;
    int         result;
    // An audit's counts.
    uint64_t    examined, matched, partial, moved, new_files;
    // The command line, for hashdeep's header.
    char        command[1024];
} run;

static void usage(void)
{
    printf("Computes files' hashes, compares them with known ones, or audits a set of\n"
           "files against them, as md5deep and hashdeep do.\n\n"
           "%s [switches] [filenames]\n\n"
           "  -r        Goes into directories and those within them.\n"
           "  -c ALGS   The algorithms, md5,sha1,sha256,xxh64; writes hashdeep's format.\n"
           "  -k FILE   Reads known hashes from FILE, hashdeep's or md5deep's.\n"
           "  -m / -x   Lists the files whose hashes are known / are not; -w also says\n"
           "            which known file each matched. -M / -X write their hashes.\n"
           "  -a        Audits: whether the files are the known ones; -v, -vv say more.\n"
           "  -p SIZE   Hashes each piece of SIZE bytes (k, m and g multiply).\n"
           "  -z        Writes each file's size before its hash.\n"
           "  -l / -b   Names files as given / without their directory.\n"
           "  -f FILE   Also hashes the files FILE lists, one a line.\n"
           "  -e        Shows how long each file has left.\n"
           "  -s        Says nothing of files it cannot read.\n",
           run.program);
}

/** Says what went wrong with @p name, unless -s. */
static void complain(const char *name, int64_t error)
{
    char listed[800];

    if(!run.silent)
        fprintf(stderr, "%s: %s\n", shell_list_path(name, listed, sizeof(listed)), strerror(dos64_to_errno(error)));
}

/**
 * The name a file is written with: as given with -l, without its directory with -b, else its whole path; each name the
 * code page does not spell by its alias, which can be typed back.
 */
static void display_name(const char *path, char *out, size_t size)
{
    if(run.bare)
    {
        char        listed[800];
        const char *base = shell_list_path(path, listed, sizeof(listed));

        for(const char *p = listed; *p; p++)
            if(*p == '\\' || *p == '/' || *p == ':') base = p + 1;

        snprintf(out, size, "%s", base);
    }
    else if(run.relative)
        shell_list_path(path, out, size);
    else
        shell_list_full_path(path, out, size);
}

/** hashdeep's header, once, before the first line in its format. */
static void write_header(void)
{
    char cwd[768] = "";

    if(run.header_written) return;

    run.header_written = true;
    dos64_getcwd(0, cwd, sizeof(cwd));
    printf("%%%%%%%% HASHDEEP-1.0\n%%%%%%%% size,");

    for(int id = 0; id < HASH_COUNT; id++)
        if(run.set & 1u << id) printf("%s,", hash_name((hash_id)id));

    printf("filename\n## Invoked from: %s\n## $ %s\n## \n", cwd, run.command);
}

/** A file's (or a piece's) line, in hashdeep's format or md5deep's. */
static void write_line(const char hashes[HASH_COUNT][HASH_TEXT], uint64_t size, const char *name)
{
    if(run.hashdeep_format || run.print_hashes)
    {
        write_header();
        printf("%llu,", (unsigned long long)size);

        for(int id = 0; id < HASH_COUNT; id++)
            if(run.set & 1u << id) printf("%s,", hashes[id]);

        printf("%s\n", name);
        return;
    }

    if(run.sizes) printf("%10llu  ", (unsigned long long)size);

    for(int id = 0; id < HASH_COUNT; id++)
        if(run.set & 1u << id) printf("%s  ", hashes[id]);

    printf("%s\n", name);
}

/** What a run does with one file's, or piece's, hashes. */
static void take(const char hashes[HASH_COUNT][HASH_TEXT], uint64_t size, const char *name)
{
    known_entry *entry = NULL;
    known_result found = run.mode == MODE_HASH ? KNOWN_NONE : known_find(&run.known, hashes, size, name, &entry);

    if(run.mode == MODE_HASH)
    {
        write_line(hashes, size, name);
        return;
    }

    if(found == KNOWN_MATCH) entry->used = 1;

    if(run.mode == MODE_AUDIT)
    {
        run.examined++;

        if(found == KNOWN_MATCH && known_same_name(entry->name, name))
        {
            run.matched++;

            if(run.verbose >= 3) printf("%s: Ok\n", name);
        }
        else if(found == KNOWN_MATCH)
        {
            run.moved++;

            if(run.verbose >= 2) printf("%s: Moved from %s\n", name, entry->name);
        }
        else if(found == KNOWN_PARTIAL)
        {
            run.partial++;

            if(run.verbose >= 2) printf("%s: Partial match\n", name);
        }
        else
        {
            run.new_files++;

            if(run.verbose >= 2) printf("%s: No match\n", name);
        }

        return;
    }

    bool known = found == KNOWN_MATCH;

    if(!known) run.result |= EXIT_UNMATCHED;

    if(known != (run.mode == MODE_MATCH)) return;

    if(run.print_hashes)
        write_line(hashes, size, name);
    else if(run.which_known && known)
        printf("%s matches %s\n", name, entry->name);
    else
        puts(name);
}

/** -e: how much of a file is done and how long the rest should take, on one line of the error output. */
static void estimate(const char *name, uint64_t done, uint64_t total, int64_t started)
{
    int64_t elapsed = dos64_ticks() - started;

    if(!total || elapsed < 500) return;

    uint64_t left = done ? (uint64_t)elapsed * (total - done) / done / 1000 : 0;

    fprintf(stderr, "\r%s: %llu MB of %llu MB done, %02llu:%02llu:%02llu left ", name, (unsigned long long)(done >> 20),
            (unsigned long long)(total >> 20), (unsigned long long)(left / 3600), (unsigned long long)(left / 60 % 60),
            (unsigned long long)(left % 60));
}

/** Hashes one file, whole or in -p's pieces. */
static void hash_file(const char *path)
{
    char            name[800];
    dos64_file_info info;
    int64_t         handle = dos64_open(path, DOS64_OPEN_READ, 0);

    if(handle < 0)
    {
        complain(path, handle);
        return;
    }

    display_name(path, name, sizeof(name));

    uint64_t   total = dos64_handle_info(handle, &info) >= 0 ? info.size : 0;
    uint64_t   done = 0, piece_start = 0, in_piece = 0;
    int64_t    started = dos64_ticks();
    bool       shown   = false;
    char       hashes[HASH_COUNT][HASH_TEXT];
    hash_state state;

    hash_start(&state, run.set);

    for(;;)
    {
        // A piece ends where -p says, so a read stops there.
        size_t want = BUFFER_BYTES;

        if(run.piece && run.piece - in_piece < want) want = (size_t)(run.piece - in_piece);

        int64_t n = dos64_read(handle, run.buffer, want);

        if(n < 0)
        {
            complain(path, n);
            break;
        }

        if(n > 0)
        {
            hash_update(&state, run.buffer, (size_t)n);
            done += (uint64_t)n;
            in_piece += (uint64_t)n;
        }

        if(run.piece && (in_piece == run.piece || (n == 0 && in_piece)))
        {
            char piece_name[900];

            hash_finish(&state, hashes);
            snprintf(piece_name, sizeof(piece_name), "%s offset %llu-%llu", name, (unsigned long long)piece_start,
                     (unsigned long long)(piece_start + in_piece - 1));
            take(hashes, in_piece, piece_name);
            piece_start += in_piece;
            in_piece = 0;
            hash_start(&state, run.set);
        }

        if(run.estimate && n > 0)
        {
            estimate(name, done, total, started);
            shown = true;
        }

        if(n == 0) break;
    }

    // The whole file's hashes; with -p, only an empty file's, which has no piece.
    hash_finish(&state, hashes);

    if(!run.piece || done == 0) take(hashes, done, name);

    if(shown) fprintf(stderr, "\r%*s\r", (int)strlen(name) + 48, "");

    dos64_close(handle);
}

static void hash_path(const char *path);

/** Hashes what a directory holds, and with -r what the directories within it hold. */
static void hash_directory(const char *directory)
{
    char            pattern[800];
    dos64_find_data data;
    size_t          length = strlen(directory);
    const char     *slash  = length && (directory[length - 1] == '\\' || directory[length - 1] == ':') ? "" : "\\";

    snprintf(pattern, sizeof(pattern), "%s%s*", directory, slash);

    int64_t search = dos64_find_first(pattern, DOS64_ATTR_DIRECTORY | DOS64_ATTR_HIDDEN | DOS64_ATTR_SYSTEM, &data);

    if(search < 0) return;

    do
    {
        char path[800];

        if(!strcmp(data.name, ".") || !strcmp(data.name, "..")) continue;

        snprintf(path, sizeof(path), "%s%s%s", directory, slash, data.name);

        if(data.info.attributes & DOS64_ATTR_DIRECTORY)
            hash_directory(path);
        else
            hash_file(path);
    } while(dos64_find_next(search, &data) >= 0);

    dos64_find_close(search);
}

/** Hashes a name given: a file, a directory with -r, or each file its wildcards match. */
static void hash_path(const char *path)
{
    dos64_file_info info;

    if(strpbrk(path, "*?"))
    {
        dos64_find_data data;
        int64_t search   = dos64_find_first(path, DOS64_ATTR_DIRECTORY | DOS64_ATTR_HIDDEN | DOS64_ATTR_SYSTEM, &data);
        const char *base = path;

        if(search < 0)
        {
            complain(path, search);
            return;
        }

        for(const char *p = path; *p; p++)
            if(*p == '\\' || *p == '/' || *p == ':') base = p + 1;

        do
        {
            char full[800];

            if(!strcmp(data.name, ".") || !strcmp(data.name, "..")) continue;

            snprintf(full, sizeof(full), "%.*s%s", (int)(base - path), path, data.name);

            if(data.info.attributes & DOS64_ATTR_DIRECTORY)
            {
                if(run.recursive) hash_directory(full);
            }
            else
                hash_file(full);
        } while(dos64_find_next(search, &data) >= 0);

        dos64_find_close(search);
        return;
    }

    int64_t r = dos64_get_info(path, &info);

    if(r < 0)
    {
        complain(path, r);
        return;
    }

    if(!(info.attributes & DOS64_ATTR_DIRECTORY))
        hash_file(path);
    else if(run.recursive)
        hash_directory(path);
    else if(!run.silent)
        fprintf(stderr, "%s: Is a directory\n", path);
}

/** Reads a whole file into memory, its length in @p length: NULL when it cannot. */
static char *read_whole(const char *path, size_t *length)
{
    FILE *file = fopen(path, "rb");

    if(!file) return NULL;

    size_t size = 0, capacity = 0;
    char  *text = NULL;

    for(;;)
    {
        if(size == capacity)
        {
            char *more = realloc(text, capacity = capacity ? capacity * 2 : 65536);

            if(!more)
            {
                free(text);
                fclose(file);
                return NULL;
            }

            text = more;
        }

        size_t n = fread(text + size, 1, capacity - size, file);

        if(!n) break;

        size += n;
    }

    fclose(file);
    *length = size;
    return text;
}

/** -f: hashes each file of a list, a name on each line. */
static void hash_list(const char *list)
{
    size_t length;
    char  *text = read_whole(list, &length);

    if(!text)
    {
        if(!run.silent) fprintf(stderr, "%s: %s\n", list, strerror(errno));
        return;
    }

    for(char *line = text, *end = text + length; line < end;)
    {
        char *newline = memchr(line, '\n', (size_t)(end - line));
        char *stop    = newline ? newline : end;

        while(stop > line && (stop[-1] == '\r' || stop[-1] == ' ')) stop--;

        if(stop > line)
        {
            char name[800];

            snprintf(name, sizeof(name), "%.*s", (int)(stop - line), line);
            hash_path(name);
        }

        line = newline ? newline + 1 : end;
    }

    free(text);
}

/** -p's size, with k, m and g multiplying it: 0 when it is not one. */
static uint64_t parse_size(const char *text)
{
    char    *end;
    uint64_t size = strtoull(text, &end, 10);

    switch(*end)
    {
        case 'k':
        case 'K':
            size <<= 10, end++;
            break;
        case 'm':
        case 'M':
            size <<= 20, end++;
            break;
        case 'g':
        case 'G':
            size <<= 30, end++;
            break;
        default:
            break;
    }

    return *end ? 0 : size;
}

/** The audit's ending: what it found, and whether it passed. */
static void end_audit(void)
{
    uint64_t not_found = 0;

    for(size_t i = 0; i < run.known.count; i++)
        if(!run.known.entries[i].used)
        {
            not_found++;

            if(run.verbose >= 2) printf("%s: Known file not used\n", run.known.entries[i].name);
        }

    bool passed = !run.partial && !run.moved && !run.new_files && !not_found;

    printf("%s: Audit %s\n", run.program, passed ? "passed" : "failed");

    if(run.verbose >= 2)
        printf("   Input files examined: %llu\n  Known files expecting: %llu\n", (unsigned long long)run.examined,
               (unsigned long long)run.known.count);

    if(run.verbose)
        printf("          Files matched: %llu\nFiles partially matched: %llu\n            Files moved: %llu\n"
               "        New files found: %llu\n  Known files not found: %llu\n",
               (unsigned long long)run.matched, (unsigned long long)run.partial, (unsigned long long)run.moved,
               (unsigned long long)run.new_files, (unsigned long long)not_found);

    if(!passed) run.result = EXIT_UNUSED_KNOWN;
}

/** Fails a mistake on the command line. */
static int user_error(const char *message)
{
    fprintf(stderr, "%s: %s\nTry `%s -h` for more information.\n", run.program, message, run.program);
    return EXIT_USER;
}

/** The program's name, from argv[0]: its base name in lowercase, without .EXE. */
static void name_program(const char *argv0, char *out, size_t size)
{
    const char *base = argv0;

    for(const char *p = argv0; *p; p++)
        if(*p == '\\' || *p == '/' || *p == ':') base = p + 1;

    size_t i = 0;

    for(; base[i] && base[i] != '.' && i + 1 < size; i++)
        out[i] = (char)(base[i] >= 'A' && base[i] <= 'Z' ? base[i] - 'A' + 'a' : base[i]);

    out[i] = 0;
}

int main(int argc, char **argv)
{
    static char program[32];
    const char *lists[32];
    int         list_count = 0, matching = 0;

    name_program(argc ? argv[0] : "md5deep", program, sizeof(program));
    run.program = program;

    // Each copy's own algorithm, by its name.
    run.set = 1u << HASH_MD5;

    if(!strncmp(program, "sha1", 4))
        run.set = 1u << HASH_SHA1;
    else if(!strncmp(program, "sha256", 6))
        run.set = 1u << HASH_SHA256;
    else if(!strncmp(program, "xxh", 3))
        run.set = 1u << HASH_XXH64;

    known_init(&run.known);

    // The command line, for hashdeep's header.
    size_t used = (size_t)snprintf(run.command, sizeof(run.command), "%s", program);

    for(int i = 1; i < argc && used < sizeof(run.command); i++)
        used += (size_t)snprintf(run.command + used, sizeof(run.command) - used, " %s", argv[i]);

    int first_name = argc;

    for(int i = 1; i < argc; i++)
    {
        const char *a = argv[i];

        if(!strcmp(a, "/?") || !strcmp(a, "-h") || !strcmp(a, "--help"))
        {
            usage();
            return 0;
        }

        if(a[0] != '-' || !a[1])
        {
            first_name = i;
            break;
        }

        if(!strcmp(a, "--"))
        {
            first_name = i + 1;
            break;
        }

        // Switches may share a dash, as -rl; those that take a value take the rest, or the next argument.
        for(const char *s = a + 1; *s; s++)
        {
            const char *value = NULL;

            if(strchr("ckpf", *s))
            {
                value = s[1] ? s + 1 : (i + 1 < argc ? argv[++i] : NULL);

                if(!value)
                {
                    char message[64];

                    snprintf(message, sizeof(message), "-%c needs a value", *s);
                    return user_error(message);
                }
            }

            switch(*s)
            {
                case 'c':
                    if(!hash_parse_list(value, &run.set)) return user_error("unknown algorithm");

                    run.hashdeep_format = true;
                    break;
                case 'k':
                {
                    size_t length;
                    char  *text = read_whole(value, &length);

                    if(!text)
                    {
                        fprintf(stderr, "%s: %s\n", value, strerror(errno));
                        break;
                    }

                    if(known_add_text(&run.known, text, length) < 0)
                        fprintf(stderr, "%s: Unable to identify file format\n", value);

                    free(text);
                    break;
                }
                case 'p':
                    if(!(run.piece = parse_size(value))) return user_error("bad piece size");

                    break;
                case 'f':
                    if(list_count < 32) lists[list_count++] = value;

                    break;
                case 'r':
                    run.recursive = true;
                    break;
                case 'l':
                    run.relative = true;
                    break;
                case 'b':
                    run.bare = true;
                    break;
                case 's':
                    run.silent = true;
                    break;
                case 'z':
                    run.sizes = true;
                    break;
                case 'e':
                    run.estimate = true;
                    break;
                case 'v':
                    run.verbose++;
                    break;
                case 'w':
                    run.which_known = true;
                    break;
                case 'a':
                    run.mode = MODE_AUDIT;
                    matching++;
                    break;
                case 'm':
                case 'M':
                    run.mode         = MODE_MATCH;
                    run.print_hashes = *s == 'M';
                    matching++;
                    break;
                case 'x':
                case 'X':
                    run.mode         = MODE_MATCH_NEGATIVE;
                    run.print_hashes = *s == 'X';
                    matching++;
                    break;
                default:
                {
                    char message[64];

                    snprintf(message, sizeof(message), "unknown switch -%c", *s);
                    return user_error(message);
                }
            }

            if(value) break;
        }
    }

    if(matching > 1) return user_error("only one of -a, -m, -x, -M and -X at a time");

    if(run.mode != MODE_HASH && !run.known.count) return user_error("Unable to load any matching files.");

    // The known files' algorithms that the run computes too.
    if(run.mode != MODE_HASH && !(run.set & run.known.set))
    {
        if(run.hashdeep_format) return user_error("the known files have none of the algorithms of -c");

        run.set = run.known.set;
    }

    if(first_name >= argc && !list_count) return user_error("no files given");

    if(!(run.buffer = malloc(BUFFER_BYTES))) return user_error("out of memory");

    for(int i = 0; i < list_count; i++) hash_list(lists[i]);

    for(int i = first_name; i < argc; i++) hash_path(argv[i]);

    if(run.mode == MODE_AUDIT)
        end_audit();
    else if(run.mode != MODE_HASH)
        for(size_t i = 0; i < run.known.count; i++)
            if(!run.known.entries[i].used) run.result |= EXIT_UNUSED_KNOWN;

    known_free(&run.known);
    free(run.buffer);
    return run.result;
}