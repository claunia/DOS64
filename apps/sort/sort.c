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
 * @file sort.c
 * @brief SORT: sorts the lines of its input, or of a file, and writes them out.
 *
 * MS-DOS and DR-DOS SORT's /R and /+n, with Windows NT SORT's input file as an argument and its /O, /L, /M, /T and
 * /REC. The whole input is sorted in memory, which DOS64 has plenty of, so the 64 KiB limit of MS-DOS's is gone and
 * /M and /T, which size the memory and place the temporary files of NT's, are accepted and change nothing. Lines are
 * compared by the collating table of the current country for the active code page, as MS-DOS's SORT did, or, without
 * country data, without regard to case and with accented letters by their base letters (lib/text); /L C compares
 * bytes.
 */

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <dos64/dos64.h>

#include <text/sort.h>

static long read_handle(void *context, void *buffer, size_t bytes)
{
    int64_t got = dos64_read(*(int64_t *)context, buffer, bytes);

    return got < 0 ? -1 : (long)got;
}

static int fail(const char *message, const char *argument)
{
    fflush(stdout);

    if(argument)
        fprintf(stderr, "SORT: %s - %s\n", message, argument);
    else
        fprintf(stderr, "SORT: %s\n", message);

    return 1;
}

static void help(void)
{
    printf("Sorts input and writes the results to the screen, a file or another device.\n\n"
           "SORT [/R] [/+n] [/L C] [/REC n] [/M kilobytes] [/T [drive:][path]]\n"
           "     [[drive1:][path1]filename1] [/O [drive2:][path2]filename2]\n"
           "[command |] SORT [/R] [/+n] [> [drive2:][path2]filename2]\n\n"
           "  /R         Reverses the sort order; that is, sorts Z to A, then 9 to 0.\n"
           "  /+n        Sorts the file according to characters in column n.\n"
           "  /L C       Sorts by the bytes of the lines, with no collating order.\n"
           "  /REC n     Sets the longest a line may be, in characters.\n"
           "  /M, /T     Accepted for compatibility; SORT works in memory.\n"
           "  filename1  Specifies the file to be sorted; without it, SORT reads its input.\n"
           "  /O         Specifies the file to write the sorted lines to.\n\n"
           "Lines sort by the collating order of the current country and code page.\n");
}

/** Whether @p argument is @p name or longer (its prefix: /M, /MEM, /MEMORY), from @p shortest characters on. */
static bool is_switch(const char *argument, const char *name, size_t shortest)
{
    size_t length = strcspn(argument + 1, ":");

    if(length < shortest || length > strlen(name)) return false;

    for(size_t i = 0; i < length; i++)
        if(toupper((unsigned char)argument[1 + i]) != name[i]) return false;

    return true;
}

/** The value of a switch: after its colon, or the next argument. NULL when there is none. */
static const char *value(int argc, char **argv, int *i)
{
    const char *colon = strchr(argv[*i], ':');

    if(colon) return colon[1] ? colon + 1 : NULL;

    return *i + 1 < argc ? argv[++*i] : NULL;
}

static bool number(const char *text, unsigned long *out)
{
    char *end;

    if(!text || !isdigit((unsigned char)*text)) return false;

    *out = strtoul(text, &end, 10);

    return !*end;
}

int main(int argc, char **argv)
{
    sort_options  options = {0};
    const char   *input = NULL, *output = NULL;
    unsigned long record = 0, ignored;

    for(int i = 1; i < argc; i++)
    {
        char *a = argv[i];

        if(a[0] == '/' && a[1] == '+')
        {
            unsigned long column;

            if(!number(a + 2, &column)) return fail("Invalid switch", a);

            options.column = column;
        }
        else if(a[0] != '/')
        {
            if(input) return fail("Too many parameters", a);

            input = a;
        }
        else if(!strcmp(a, "/?") || is_switch(a, "H", 1))
        {
            help();
            return 0;
        }
        else if(is_switch(a, "REVERSE", 1))
            options.reverse = true;
        else if(is_switch(a, "OUTPUT", 1))
        {
            if(!(output = value(argc, argv, &i))) return fail("Required parameter missing", a);
        }
        else if(is_switch(a, "LOCALE", 1))
        {
            const char *locale = value(argc, argv, &i);

            if(!locale) return fail("Required parameter missing", a);

            if(strcmp(locale, "C") && strcmp(locale, "c")) return fail("Invalid locale", locale);

            options.binary = true;
        }
        else if(is_switch(a, "RECORD_MAXIMUM", 3))
        {
            if(!number(value(argc, argv, &i), &record) || !record) return fail("Invalid record length", a);
        }
        else if(is_switch(a, "MEMORY", 1))
        {
            if(!number(value(argc, argv, &i), &ignored)) return fail("Invalid memory size", a);
        }
        else if(is_switch(a, "TEMPORARY", 1))
        {
            if(!value(argc, argv, &i)) return fail("Required parameter missing", a);
        }
        else
            return fail("Invalid switch", a);
    }

    // The current country's collating table for the active code page; lib/text's own order without one.
    static dos64_country_info country;

    if(dos64_syscall(DOS64_SYS_NLS_COUNTRY_INFO, 0, 0, (uint64_t)&country, 0, 0, 0) >= 0)
    {
        options.codepage = nls_codepage_find(country.codepage);
        options.collate  = options.codepage ? country.collate : NULL;
    }
    else
        options.codepage = nls_codepage_find(437);

    int64_t handle = 0;

    if(input && (handle = dos64_open(input, DOS64_OPEN_READ, 0)) < 0)
        return fail(handle == -DOS64_E_ACCESS_DENIED ? "Access denied" : "File not found", input);

    text_file file;
    bool      read = text_file_read(&file, read_handle, &handle, true);

    if(input) dos64_close(handle);

    if(!read) return fail("Insufficient memory, or the input could not be read", NULL);

    if(record)
        for(size_t i = 0; i < file.count; i++)
            if(text_char_count(file.lines[i].text, file.lines[i].length) > record)
                return fail("A line is longer than the record length", NULL);

    if(!sort_lines(file.lines, file.count, &options)) return fail("Insufficient memory", NULL);

    FILE *out = stdout;

    if(output && !(out = fopen(output, "w"))) return fail("Cannot create the output file", output);

    for(size_t i = 0; i < file.count; i++)
    {
        fwrite(file.lines[i].text, 1, file.lines[i].length, out);
        putc('\n', out);
    }

    bool written = !ferror(out);

    if(out != stdout)
        written = !fclose(out) && written;
    else
        written = !fflush(out) && written;

    text_file_free(&file);

    return written ? 0 : fail("Error writing the output", output);
}