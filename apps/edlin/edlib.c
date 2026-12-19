// SPDX-License-Identifier: GPL-2.0-or-later
/* edlib.c -- block manipulation routines for edlin

  AUTHOR: Gregory Pietsch <gpietsch@comcast.net>

  DESCRIPTION:

  This file contains block manipulation routines for edlin, an
  edlin-style line editor.

  COPYRIGHT NOTICE AND DISCLAIMER:

  Copyright (C) 2003 Gregory Pietsch

  This program is free software; you can redistribute it and/or
  modify it under the terms of the GNU General Public License
  as published by the Free Software Foundation; either version 2
  of the License, or (at your option) any later version.

  This program is distributed in the hope that it will be useful,
  but WITHOUT ANY WARRANTY; without even the implied warranty of
  MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
  GNU General Public License for more details.

  You should have received a copy of the GNU General Public License along
  with this program; if not, write to the Free Software Foundation, Inc.,
  51 Franklin St, Fifth Floor, Boston, MA  02110-1301  USA.
*/

/* includes */

#include <ctype.h>
#include "config.h"
#ifdef HAVE_MEMORY_H
#include <memory.h>
#endif
#ifdef HAVE_PROCESS_H
#include <process.h>
#endif
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifdef HAVE_STRINGS_H
#include <strings.h>
#endif
#ifdef HAVE_SYS_STAT_H
#include <sys/stat.h>
#endif
#ifdef HAVE_UNISTD_H
#include <unistd.h> /* need access */
#endif
#if defined(_MSC_VER) || defined(HAVE_IO_H)
#include <io.h> /* need access */
#ifdef _MSC_VER
#define access _access /* silly Microsoft naming convention */
#define unlink _unlink
#endif
#ifndef HAVE_ACCESS
#define HAVE_ACCESS
#endif
#ifndef HAVE_UNLINK
#define HAVE_UNLINK
#endif
#endif
#include "dynstr.h"
#include "msgs.h"
#ifdef HAVE_DOS64
#include <dos64/dos64.h>
#endif

/* typedefs */

/* macros */

#ifndef F_OK
#define F_OK 0
#endif
#ifndef W_OK
#define W_OK 2
#endif
#ifndef R_OK
#define R_OK 4
#endif
#if defined(HAVE_UNLINK) && defined(HAVE_LINK) && !defined(HAVE_RENAME)
#define rename(x, y) (link(x, y) ? (-1) : (unlink(x)))
#endif
#define FILENAME_DELIMITERS ":/\\"
/* static variables */

DAS_ARRAY_T *buffer = 0;

/* functions */

#ifndef __STDC__
#ifndef HAVE_STRCHR
/* no strchr(), so roll our own */
#ifndef OPTIMIZED_FOR_SIZE
#include <limits.h>

/* Nonzero if X is not aligned on an "unsigned long" boundary.  */
#ifdef ALIGN
#define UNALIGNED(X) ((unsigned long)X & (sizeof(unsigned long) - 1))
#else
#define UNALIGNED(X) 0
#endif
/* Null character detection.  */
#if ULONG_MAX == 0xFFFFFFFFUL
#define DETECTNULL(X) (((X) - 0x01010101UL) & ~(X) & 0x80808080UL)
#elif ULONG_MAX == 0xFFFFFFFFFFFFFFFFUL
#define DETECTNULL(X) (((X) - 0x0101010101010101UL) & ~(X) & 0x8080808080808080UL)
#else
#error unsigned long is not 32 or 64 bits wide
#endif
#if UCHAR_MAX != 0xFF
#error char is not 8 bits wide
#endif
/* Detect whether the character used to fill mask is in X */
#define DETECTCHAR(X, MASK) (DETECTNULL(X ^ MASK))
#endif /* OPTIMIZED_FOR_SIZE */
static char *strchr(const char *s, int c)
{
    char pc = (char)c;
#ifndef OPTIMIZED_FOR_SIZE
    const unsigned long *ps;
    unsigned long        mask = 0;
    size_t               i;

    /* Special case for finding \0. */
    if(c == '\0')
    {
        while(UNALIGNED(s))
        {
            if(*s == '\0') return (char *)s;
            ++s;
        }
        /* Operate a word at a time. */
        ps = (const unsigned long *)s;
        while(!DETECTNULL(*ps)) ++ps;
        /* Found the end of the string. */
        s = (const char *)ps;
        while(*s != '\0') ++s;
        return (char *)s;
    }
    /* All other bytes.  Align the pointer, then search a long at a time.  */
    while(UNALIGNED(s))
    {
        if(*s == '\0' || *s == pc) return *s ? (char *)s : 0;
        ++s;
    }
    ps = (const unsigned long *)s;
    for(i = 0; i < sizeof(unsigned long); ++i) mask = ((mask << CHAR_BIT) + ((unsigned char)pc & ~(~0 << CHAR_BIT)));
    /* Move ps a block at a time. */
    while(!DETECTNULL(*ps) && !DETECTCHAR(*ps, mask)) ++ps;
    /* Pick up any residual with a byte searcher.  */
    s = (const char *)ps;
#endif
    /* The normal byte-search loop.  */
    while(*s && *s != pc) ++s;
    return *s == pc ? (char *)s : 0;
}

#ifndef OPTIMIZED_FOR_SIZE
#undef UNALIGNED
#undef DETECTNULL
#undef DETECTCHAR
#endif /* OPTIMIZED_FOR_SIZE */
#endif /* HAVE_STRCHR */
#endif /* __STDC__ */

/* file_exists - returns whether a file exists or not.  */
int file_exists(char *filename)
{
#ifdef HAVE_ACCESS
    return access(filename, F_OK) == 0;
#else
    /* Do a reasonable job of faking it on non-Posix systems. */
    FILE *f = fopen(filename, "r");

    if(f)
    {
        fclose(f);
        return 1;
    }
    else
        return 0;
#endif
}

/* file_is_readonly - returns true iff specified file is read-only.
   A file is read-only if it is readable but not writable. */
static int file_is_readonly(const char *filename)
{
#ifdef HAVE_DOS64
    int64_t attributes = dos64_get_attributes(filename);

    return attributes >= 0 && !(attributes & DOS64_ATTR_DIRECTORY) && (attributes & DOS64_ATTR_READ_ONLY);
#elif defined(HAVE_ACCESS)
    return (access(filename, R_OK) == 0) && (access(filename, W_OK) != 0);
#elif defined(HAVE_STAT)
#define IS_READONLY(m)	((m) & 0600) == 0400)
    struct stat st;
    int         r = stat(filename, &st);

    if(r != 0) return 0; /* file does not exist or is a bad filename */
    return (S_ISREG(st.st_mode) && IS_READONLY(st.st_mode));
#undef IS_READONLY
#else
    /* No access() or stat(), have to fake it somehow. There has to be a pure
       DOS way of handling this with some INT 21H call, and your humble
       programmer has checked for a portable way of doing this. For now, punt. */
#error NO WAY TO DETERMINE IF FILE IS READ-ONLY
#endif
}

/* make_bakfile - make a backup file: filename renamed to the same name with .BAK, replacing the one there */
static void make_bakfile(char *filename)
{
    STRING_T   *s = 0;
    size_t      pos, dotpos;
    static char dot[2] = {'.', '\0'}; /* to foil cstrings */
    static char bak[5] = {'.', 'b', 'a', 'k', '\0'};

    if(!file_exists(filename)) return;
    s = DScreate();
    DSassigncstr(s, filename, NPOS);
    pos    = DSfind_last_of(s, FILENAME_DELIMITERS, NPOS, NPOS);
    dotpos = DSfind(s, dot, pos == NPOS ? 0 : pos + 1, NPOS);
    if(dotpos != NPOS) DSresize(s, dotpos, 0);
    DSappendcstr(s, bak, NPOS);
    if(file_exists(DScstr(s)) && file_is_readonly(DScstr(s)))
        puts(G00040);
    else
    {
        remove(DScstr(s));
        rename(filename, DScstr(s));
    }
    DSdestroy(s);
}

/* commands */

/* the lines W wrote out of memory, which E writes before those still in it, as MS-DOS's EDLIN did */
static DAS_ARRAY_T *written = 0;

/* transfer_file - merges the contents of a file on disk with a file in memory, before line; its text up to the first
   Ctrl+Z unless binary, lines ending at CR LF or LF. Returns the lines read, or NPOS when the file cannot be read. */
size_t transfer_file(unsigned long line, char *filename, int binary)
{
    FILE     *f;
    STRING_T *s     = DScreate();
    size_t    lines = 0;
    int       c;

    if(line > DAS_length(buffer)) line = DAS_length(buffer);
    if(!(f = fopen(filename, "rb")))
    {
        DSdestroy(s);
        return NPOS;
    }
    while((c = getc(f)) != EOF && (binary || c != '\032'))
    {
        if(c != '\n')
        {
            DSappendchar(s, c, 1);
            continue;
        }
        if(DSlength(s) && DSget_at(s, DSlength(s) - 1) == '\r') DSresize(s, DSlength(s) - 1, 0);
        DAS_insert(buffer, line++, s, 1, 1);
        DSresize(s, 0, 0);
        lines++;
    }
    /* a last line without its end */
    if(DSlength(s))
    {
        DAS_insert(buffer, line, s, 1, 1);
        lines++;
    }
    fclose(f);
    DSdestroy(s);
    return lines;
}

static int write_lines(FILE *f, DAS_ARRAY_T *lines, size_t count)
{
    for(size_t i = 0; i < count && i < DAS_length(lines); i++)
    {
        STRING_T *s = DAS_get_at(lines, i);

        if(fwrite(DScstr(s), 1, DSlength(s), f) != DSlength(s) || fputs("\r\n", f) == EOF) return 0;
    }
    return 1;
}

/* write X number of lines to a file */
void write_file(unsigned long lines, char *filename)
{
    FILE *f;

    make_bakfile(filename);
    if((f = fopen(filename, "wb")))
    {
        if(lines > DAS_length(buffer)) lines = DAS_length(buffer);
        write_lines(f, buffer, lines);
        fclose(f);
        printf((lines == 1) ? G00006 : G00007, filename, lines);
    }
}

/* write_out - MS-DOS's W: the first lines go out of memory, ahead of the rest in the file E writes */
void write_out(unsigned long lines)
{
    if(written == 0) written = DAS_create();
    if(lines > DAS_length(buffer)) lines = DAS_length(buffer);
    if(lines == 0) return;
    DAS_insert(written, DAS_length(written), DAS_base(buffer), lines, 1);
    DAS_remove(buffer, 0, lines);
}

/* save_file - MS-DOS's E: the lines go to filename.$$$, then filename becomes filename.BAK and filename.$$$
   filename. False when the file cannot be written. */
int save_file(char *filename)
{
    STRING_T *temp = DScreate();
    FILE     *f;
    size_t    pos, dotpos;
    int       ok;

    DSassigncstr(temp, filename, NPOS);
    pos    = DSfind_last_of(temp, FILENAME_DELIMITERS, NPOS, NPOS);
    dotpos = DSfind(temp, ".", pos == NPOS ? 0 : pos + 1, NPOS);
    if(dotpos != NPOS) DSresize(temp, dotpos, 0);
    DSappendcstr(temp, ".$$$", NPOS);
    ok = (f = fopen(DScstr(temp), "wb")) != 0;
    if(ok)
    {
        ok = (written == 0 || write_lines(f, written, DAS_length(written))) &&
             write_lines(f, buffer, DAS_length(buffer));
        ok = fclose(f) == 0 && ok;
    }
    if(ok)
    {
        make_bakfile(filename);
        ok = rename(DScstr(temp), filename) == 0;
    }
    else
        remove(DScstr(temp));
    DSdestroy(temp);
    return ok;
}

/* copy a block of lines elsewhere in the buffer */
void copy_block(unsigned long line1, unsigned long line2, unsigned long line3, size_t count)
{
    DAS_ARRAY_T *s        = DAS_create();
    size_t       numlines = DAS_length(buffer);
    size_t       i;

    if(line1 >= numlines || line2 >= numlines || line3 > numlines || (line1 < line3 && line3 <= line2))
        puts(G00003);
    else
    {
        DAS_subarray(buffer, s, line1, line2 - line1 + 1);
        for(i = 0; i < count; ++i) DAS_insert(buffer, line3, DAS_base(s), DAS_length(s), 1);
    }
    DAS_destroy(s);
}

/* delete a block from line1 to line2 */
void delete_block(unsigned long line1, unsigned long line2)
{
    size_t numlines = DAS_length(buffer);

    if(line1 > numlines) line1 = numlines - 1;
    if(line2 > numlines) line2 = numlines - 1;
    if(line1 > line2)
        puts(G00003);
    else
        DAS_remove(buffer, line1, line2 - line1 + 1);
}

/* move the block from line1 to line2 to immediately before line3 */
void move_block(unsigned long line1, unsigned long line2, unsigned long line3)
{
    DAS_ARRAY_T *s        = DAS_create();
    size_t       numlines = DAS_length(buffer);

    if(line1 >= numlines || line2 >= numlines || line3 > numlines || (line1 < line3 && line3 <= line2))
        puts(G00003);
    else
    {
        numlines = line2 - line1 + 1;
        DAS_subarray(buffer, s, line1, numlines);
        if(line3 >= line2)
        {
            DAS_insert(buffer, line3, DAS_base(s), numlines, 1);
            DAS_remove(buffer, line1, numlines);
        }
        else
        {
            DAS_remove(buffer, line1, numlines);
            DAS_insert(buffer, line3, DAS_base(s), numlines, 1);
        }
    }
    DAS_destroy(s);
}

#ifdef HAVE_DOS64
/* Ctrl+C and Ctrl+Break cancel the line being typed, as with MS-DOS's EDLIN, instead of ending the program. */
static volatile int broken = 0;

static int on_break(void)
{
    broken = 1;
    return 1;
}

void catch_breaks(void) { dos64_set_handler(DOS64_HANDLER_CTRL_C, (void *)on_break); }

int line_cancelled(void) { return broken; }
#else
void catch_breaks(void) {}

int line_cancelled(void) { return 0; }
#endif

/* read a line from stdin, the console's editing keys taking from template_line (the previous line when it is 0) */
char *read_line_template(char *prompt, const char *template_line)
{
    static STRING_T *ds = 0;
    int              c;

    if(ds == 0) ds = DScreate();
    DSresize(ds, 0, 0);
    fputs(prompt, stdout);
    fflush(stdout);
#ifdef HAVE_DOS64
    broken = 0;
    if(dos64_is_console(0))
    {
        static char line[1024];
        int64_t     n = dos64_console_line_template(line, sizeof(line), template_line);

        if(n < 0) return 0;
        DSassigncstr(ds, line, (size_t)n);
        return DScstr(ds);
    }
#else
    (void)template_line;
#endif
    /* Redirected input: a line up to its end, a carriage return before it dropped. */
    while((c = getchar()) != EOF && c != '\n') DSappendchar(ds, c, 1);
    if(DSlength(ds) && DSget_at(ds, DSlength(ds) - 1) == '\r') DSresize(ds, DSlength(ds) - 1, 0);
    return (c == EOF && DSlength(ds) == 0) ? 0 : DScstr(ds);
}

char *read_line(char *prompt) { return read_line_template(prompt, 0); }

/* display_block_of - a line as MS-DOS's EDLIN shows it, number and asterisk, with text */
void display_block_of(unsigned long line, const char *text) { printf(G00008, line + 1, '*', text); }

/* display a block of text */
void display_block(unsigned long first_line, unsigned long last_line, unsigned long current_line, size_t page_size)
{
    unsigned long i;
    size_t        lines_written;
    for(i = first_line, lines_written = 0; i <= last_line && i < DAS_length(buffer); i++)
    {
        printf(G00008, i + 1, i == current_line ? '*' : ' ', DScstr(DAS_get_at(buffer, i)));
        lines_written++;
        /* a pause after each screen, but not when the lines go to a file or come from one */
        if(lines_written == page_size && i != last_line && dos64_is_console(0) && dos64_is_console(1))
        {
            read_line(G00009);
            if(line_cancelled()) break;
            lines_written = 0;
        }
    }
}

/* typed_text - a line as typed, Ctrl+V and a character making that control character, as with MS-DOS's EDLIN
   (Ctrl+V Z for Ctrl+Z) */
STRING_T *typed_text(const char *s)
{
    static STRING_T *r = 0;

    if(r == 0) r = DScreate();
    DSresize(r, 0, 0);
    for(; *s; s++)
        if(*s == '\026' && s[1])
        {
            int c = toupper((unsigned char)*++s);

            DSappendchar(r, c >= '@' && c <= '_' ? c - '@' : (c == '?' ? 127 : c), 1);
        }
        else
            DSappendchar(r, *s, 1);
    return r;
}

/* modify_line - modify a line in the buffer: the line is shown, then typed again with it as the template, as with
   MS-DOS's EDLIN; Enter alone, or Ctrl+C, leaves it as it was */
void modify_line(unsigned long line)
{
    char *new_line;
    char  prompt[16];

    if(line >= DAS_length(buffer))
    {
        puts(G00003);
        return;
    }
    display_block(line, line, line, 1);
    sprintf(prompt, G00010, line + 1);
    new_line = read_line_template(prompt, DScstr(DAS_get_at(buffer, line)));
    if(new_line && *new_line && !line_cancelled()) DAS_put_at(buffer, (size_t)(line), typed_text(new_line));
}

/* insert_block - go into insert mode: each line typed goes in before line, until Ctrl+Z (F6) begins one or Ctrl+C
   is pressed */
unsigned long insert_block(unsigned long line)
{
    char *new_line;
    char  prompt[16];

    if(line > DAS_length(buffer)) line = DAS_length(buffer);
    for(;;)
    {
        sprintf(prompt, G00010, line + 1);
        new_line = read_line(prompt);
        if(new_line == 0 || line_cancelled() || *new_line == '\032') break;
        DAS_insert(buffer, line++, typed_text(new_line), 1, 1);
    }
    if(new_line == 0) putchar('\n');
    /* the line after those inserted becomes the current one */
    return line + 1 <= DAS_length(buffer) ? line + 1 : DAS_length(buffer);
}

/* search_buffer - search lines line1 to line2 for s, as MS-DOS's S: the line found becomes the current one; with
   verify, "O.K.?" answered N goes on to the next one */
unsigned long search_buffer(unsigned long current_line, unsigned long line1, unsigned long line2, int verify,
                            STRING_T *s)
{
    unsigned long line;
    char         *yn;
    size_t        numlines = DAS_length(buffer);

    if(line2 >= numlines) line2 = numlines - 1;
    if(DSlength(s) != 0 && numlines != 0)
        for(line = line1; line <= line2; ++line)
        {
            if(DSfind(DAS_get_at(buffer, (size_t)line), DScstr(s), 0, DSlength(s)) != NPOS)
            {
                display_block(line, line, line, 1);
                if(!verify) return line + 1;
                yn = read_line(G00002);
                if(yn == 0 || line_cancelled()) return current_line;
                if(*yn == 0 || strchr(YES, *yn) != 0) return line + 1;
            }
        }
    puts(G00011);
    return current_line;
}

/* replace_buffer - replace s with r in lines line1 to line2, as MS-DOS's R: each line changed is shown, and with
   verify kept only when "O.K.?" is answered Y; the last line changed becomes the current one */
unsigned long replace_buffer(unsigned long current_line, unsigned long line1, unsigned long line2, int verify,
                             STRING_T *s, STRING_T *r)
{
    unsigned long line;
    STRING_T     *dc;
    char         *yn = 0;
    size_t        origpos, numlines = DAS_length(buffer);
    int           found = 0;

    if(line2 >= numlines) line2 = numlines - 1;
    if(DSlength(s) != 0 && numlines != 0)
        for(line = line1; line <= line2; line++)
        {
            origpos = 0;
            while((origpos = DSfind(DAS_get_at(buffer, (size_t)line), DScstr(s), origpos, DSlength(s))) != NPOS)
            {
                found = 1;
                dc    = DScreate();
                DSassign(dc, DAS_get_at(buffer, line), 0, NPOS);
                DSreplace(dc, origpos, DSlength(s), r, 0, NPOS);
                display_block_of(line, DScstr(dc));
                if(verify)
                {
                    yn = read_line(G00002);
                    if(yn == 0 || line_cancelled())
                    {
                        DSdestroy(dc);
                        return current_line;
                    }
                }
                if(!verify || (*yn == 0 || strchr(YES, *yn) != 0))
                {
                    current_line = line + 1;
                    DAS_put_at(buffer, line, dc);
                    origpos += DSlength(r);
                }
                else
                    origpos++;
                DSdestroy(dc);
            }
        }
    if(!found) puts(G00011);
    return current_line;
}

/* Are we really quitting the program? */
int quitting(void)
{
    char *yn = 0;

    yn = read_line(G00039);
    return (yn && strchr(YES, *yn) != 0);
}

/* get the last line in the buffer */
unsigned long get_last_line(void) { return DAS_length(buffer); }

/* initialize the buffer */
void create_buffer(void) { buffer = DAS_create(); }

/* destroy the buffer */
void destroy_buffer(void)
{
    DAS_destroy(buffer);
    buffer = 0;
}

/* END OF FILE */