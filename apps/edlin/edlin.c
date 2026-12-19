// SPDX-License-Identifier: GPL-2.0-or-later
/* edlin.c -- main file for edlin

  AUTHOR: Gregory Pietsch <gpietsch@comcast.net>

  DESCRIPTION:

  This file is the main file for edlin, an edlin-style line editor.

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
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include "config.h"
#include "dynstr.h"
#include "edlib.h"
#define EXTERN /* force a declaration */
#include <dos64/dos64.h>
#include <string.h>
#include "msgs.h"
#ifdef USE_CATGETS
#include "nl_types.h"
#endif
#ifdef USE_KITTEN
#include "kitten.h"
#endif

/* typedefs */
#ifndef MIN
#define MIN(x, y) ((x) < (y) ? (x) : (y))
#endif
#ifndef MAX
#define MAX(x, y) ((x) > (y) ? (x) : (y))
#endif

/* static variables */

long     current_line     = 1L;
unsigned page_size        = 23;
int      exiting          = 0;
char    *current_filename = 0;

/* functions */

void help(void)
{
    /* put out the copyright notice and disclaimer */
    fputs(PACKAGE_NAME " " PACKAGE_VERSION, stdout);
    puts(G00024);
    puts(G00025);
    puts(G00026);
    puts(G00027);
    puts(G00028);
    puts(G00029);
    /* regular help text */
    puts(G00013);
    puts(G00014);
    puts(G00015);
    puts(G00016);
    puts(G00017);
    puts(G00018);
    puts(G00019);
    puts(G00020);
    puts(G00021);
    puts(G00022);
    puts(G00023);
}

static void entry_error(void) { puts(G00003); }

/* term - a line number's term: digits, . (the current line), # (after the last) or $ (the last). False when there
   is none. */
static int term(char **pp, long *value)
{
    char *p = *pp;

    if(*p == '.')
        *value = current_line, p++;
    else if(*p == '#')
        *value = (long)get_last_line() + 1, p++;
    else if(*p == '$')
        *value = (long)get_last_line(), p++;
    else if(isdigit((unsigned char)*p))
        for(*value = 0; isdigit((unsigned char)*p); p++) *value = *value * 10 + (*p - '0');
    else
        return 0;
    *pp = p;
    return 1;
}

/* line_number - a line number, which +n or -n alone counts from the current line, as with MS-DOS's EDLIN, and which
   may add or take numbers from a term (.+5). 1 when there is one, 0 when there is none, -1 when it is wrong. */
static int line_number(char **pp, long *value)
{
    char *p = *pp;
    long  t;

    while(*p == ' ') p++;
    if(*p == '+' || *p == '-')
        *value = current_line;
    else if(!term(&p, value))
    {
        *pp = p;
        return 0;
    }
    while(*p == '+' || *p == '-')
    {
        int negative = *p++ == '-';

        if(!term(&p, &t)) return -1;
        *value += negative ? -t : t;
    }
    while(*p == ' ') p++;
    *pp = p;
    return 1;
}

/* text_until - the text from p to a Ctrl+Z or the end of the line, which p is left at */
static STRING_T *text_until(char **pp)
{
    char     *p = *pp, *end = strchr(p, '\032');
    STRING_T *raw = DScreate(), *text = DScreate();

    DSassigncstr(raw, p, end ? (size_t)(end - p) : strlen(p));
    DSassign(text, typed_text(DScstr(raw)), 0, NPOS);
    DSdestroy(raw);
    *pp = end ? end : p + strlen(p);
    return text;
}

/* the last strings searched for and replaced, which S and R without them take again */
static STRING_T *last_search = 0, *last_replace = 0;

static void remember(STRING_T **where, STRING_T *s)
{
    if(*where) DSdestroy(*where);
    *where = DScreate();
    DSassign(*where, s, 0, NPOS);
}

/* parse_command - carries out the commands of a line, separated by semicolons; a string of S or R ends at a Ctrl+Z
   or at the end of the line. Returns where the next command starts, or 0 at the end. */
static char *parse_command(char *ip)
{
    long lp[4]    = {0, 0, 0, 0};
    int  given[4] = {0, 0, 0, 0};
    int  count = 0, verifying = 0;
    long last = (long)get_last_line();
    char cmd;

    while(*ip == ' ') ip++;
    /* up to four line numbers, separated by commas */
    for(;;)
    {
        int found = line_number(&ip, &lp[count]);

        if(found < 0 || count >= 4)
        {
            entry_error();
            return 0;
        }
        given[count] = found;
        if(*ip != ',') break;
        ip++;
        if(++count >= 4)
        {
            entry_error();
            return 0;
        }
    }
    if(*ip == '?')
    {
        ip++;
        verifying = 1;
    }
    cmd = (char)toupper((unsigned char)*ip);
    if(cmd && cmd != ';') ip++;
    /* a number below 1 is the first line */
    for(int i = 0; i < 4; i++)
        if(given[i] && lp[i] < 1) lp[i] = 1;
    switch(cmd)
    {
        case '\0':
        case ';': /* edit a line: the one after the current line when none is given */
            if(verifying && !given[0])
                help();
            else
            {
                long line = given[0] ? lp[0] : current_line + 1;

                if(line <= last)
                {
                    current_line = line;
                    modify_line(current_line - 1);
                }
                else if(given[0])
                    entry_error();
            }
            break;
        case 'A': /* the whole file is in memory: nothing more to read from it */
            puts(G00041);
            break;
        case 'C': /* copy */
        case 'M': /* move */
            if(!given[2])
            {
                puts(G00045);
                return 0;
            }
            if(!given[0]) lp[0] = current_line;
            if(!given[1]) lp[1] = current_line;
            if(lp[0] > lp[1] || lp[1] > last || lp[2] > last + 1 || (lp[2] > lp[0] && lp[2] <= lp[1]))
            {
                entry_error();
                break;
            }
            if(cmd == 'C')
            {
                copy_block(lp[0] - 1, lp[1] - 1, lp[2] - 1, given[3] && lp[3] > 0 ? (size_t)lp[3] : 1);
                current_line = lp[2];
            }
            else
            {
                move_block(lp[0] - 1, lp[1] - 1, lp[2] - 1);
                /* the first line moved, at its new place */
                current_line = lp[2] > lp[1] ? lp[2] - (lp[1] - lp[0] + 1) : lp[2];
            }
            break;
        case 'D': /* delete */
            if(!given[0]) lp[0] = current_line;
            if(!given[1]) lp[1] = lp[0];
            if(last == 0) break;
            if(lp[1] > last) lp[1] = last;
            if(lp[0] > lp[1])
            {
                entry_error();
                break;
            }
            delete_block(lp[0] - 1, lp[1] - 1);
            current_line = lp[0];
            break;
        case 'E': /* save and end; a file name after E saves there instead */
        {
            char *name = ip;

            while(*name == ' ') name++;
            if(*name ? (write_file(ULONG_MAX, name), 1) : save_file(current_filename))
                exiting = 1;
            else
                printf(G00047, current_filename);
            return 0;
        }
        case 'I': /* insert */
            current_line = (long)insert_block((given[0] ? lp[0] : current_line) - 1);
            break;
        case 'L': /* list: around the current line, which does not change */
        case 'P': /* page: from the line after the current one, which becomes the last shown */
            if(!given[0])
                lp[0] = cmd == 'L' ? MAX(current_line - (long)(page_size >> 1), 1L)
                                   : (current_line > 1 ? current_line + 1 : 1);
            if(!given[1]) lp[1] = lp[0] + page_size - 1;
            if(lp[0] > last || lp[0] > lp[1])
            {
                if(lp[0] > lp[1]) entry_error();
                break;
            }
            display_block(lp[0] - 1, lp[1] - 1, current_line - 1, cmd == 'L' ? page_size : NPOS);
            if(cmd == 'P') current_line = MIN(lp[1], last);
            break;
        case 'Q': /* quit */
            exiting = quitting();
            return 0;
        case 'R': /* replace: oldtext, Ctrl+Z, newtext */
        case 'S': /* search */
        {
            STRING_T *what = text_until(&ip), *with = 0;

            if(cmd == 'R')
            {
                if(*ip == '\032') ip++;
                with = text_until(&ip);
                /* R alone does the last replacement again */
                if(DSlength(what) == 0 && last_search)
                {
                    DSassign(what, last_search, 0, NPOS);
                    if(last_replace) DSassign(with, last_replace, 0, NPOS);
                }
                remember(&last_replace, with);
            }
            else if(DSlength(what) == 0 && last_search)
                DSassign(what, last_search, 0, NPOS);
            remember(&last_search, what);
            if(*ip == '\032') ip++;
            if(!given[0]) lp[0] = MIN(current_line + 1, last);
            if(!given[1]) lp[1] = last;
            if(last == 0 || lp[0] > lp[1])
                puts(G00011);
            else if(cmd == 'S')
                current_line = (long)search_buffer(current_line, lp[0] - 1, lp[1] - 1, verifying, what);
            else
                current_line = (long)replace_buffer(current_line, lp[0] - 1, lp[1] - 1, verifying, what, with);
            DSdestroy(what);
            if(with) DSdestroy(with);
            break;
        }
        case 'T': /* transfer a file in, before the line */
        {
            char  *name = ip;
            size_t lines;

            while(*name == ' ') name++;
            if(!*name)
            {
                entry_error();
                return 0;
            }
            if(!given[0]) lp[0] = current_line;
            if((lines = transfer_file(lp[0] - 1, name, 0)) == NPOS) puts(G00046);
            current_line = lp[0];
            return 0;
        }
        case 'W': /* write lines out of memory; a file name after W writes them all there instead */
        {
            char *name = ip;

            while(*name == ' ') name++;
            if(*name)
            {
                write_file(given[0] ? (unsigned long)lp[0] : ULONG_MAX, name);
                return 0;
            }
            if(given[0])
            {
                write_out((unsigned long)lp[0]);
                current_line = 1;
            }
            break;
        }
        default:
            entry_error();
            return 0;
    }
    while(*ip == ' ') ip++;
    if(*ip == ';') return ip + 1;
    if(*ip) entry_error();
    return 0;
}

/* Main function for edlin.  */
int main(int argc, char **argv)
{
    char  *s;
    int    binary = 0;
    size_t lines;

    for(int i = 1; i < argc; i++)
    {
        if(argv[i][0] == '/' && argv[i][1] == '?' && !argv[i][2])
        {
            puts(G00049);
            return 0;
        }
        if(argv[i][0] == '/' && toupper((unsigned char)argv[i][1]) == 'B' && !argv[i][2])
            binary = 1;
        else if(argv[i][0] == '/' || current_filename)
        {
            printf("Invalid parameter - %s\n", argv[i]);
            return 1;
        }
        else
            current_filename = argv[i];
    }
    if(!current_filename)
    {
        puts(G00042);
        return 1;
    }
    /* the .BAK file is the one E would replace */
    {
        const char *dot = strrchr(current_filename, '.');

        if(dot && !strpbrk(dot, "\\/:") && !dos64_stricmp(dot, ".BAK"))
        {
            puts(G00043);
            return 1;
        }
    }
    {
        int64_t attributes = dos64_get_attributes(current_filename);

        if(attributes >= 0 && (attributes & DOS64_ATTR_DIRECTORY))
        {
            puts(G00048);
            return 1;
        }
        if(attributes >= 0 && (attributes & DOS64_ATTR_READ_ONLY))
        {
            puts(G00044);
            return 1;
        }
    }
    catch_breaks();
    create_buffer();
    if(file_exists(current_filename))
    {
        if((lines = transfer_file(0, current_filename, binary)) == NPOS)
        {
            puts(G00048);
            return 1;
        }
        puts(G00041);
    }
    else
        puts(G00038);
    while(!exiting)
    {
        s = read_line("*");
        /* the end of redirected input ends the editing, the file left as it was */
        if(s == 0) break;
        if(line_cancelled()) continue;
        /* the line is copied, as the commands read lines of their own */
        STRING_T *command = DScreate();
        char     *next;

        DSassigncstr(command, s, NPOS);
        for(next = DScstr(command); next && *next && !exiting;) next = parse_command(next);
        /* Enter alone edits the line after the current one */
        if(DSlength(command) == 0) parse_command(DScstr(command));
        DSdestroy(command);
    }
    destroy_buffer();
    return 0;
}

/* END OF FILE */