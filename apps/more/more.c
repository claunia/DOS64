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
 * @file more.c
 * @brief MORE: shows its input, or files, a screen at a time.
 *
 * MS-DOS MORE's "-- More --" after each screen, filled to the console's height and width (25, 43 or 50 rows), with
 * Windows NT MORE's files and switches (/E, /C, /P, /S, /Tn and +n) and its keys at the prompt: Space for the next
 * page, Enter for the next line, P n and S n to show or skip n lines, F for the next file, = for the line number and Q
 * to quit; any other key shows the next page, as with MS-DOS's. The shell runs pipes through temporary files, so MORE
 * reads its input to the end first, then takes the keys from the console. When its output is not the console, MORE
 * copies the text without stopping.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <dos64/dos64.h>

#include <text/page.h>

static more_options        options;
static const nls_codepage *codepage;
static bool                interactive;
static unsigned            rows = 25, columns = 80;
static unsigned            used;     // Rows written on this page.
static unsigned            allowed;  // Rows the page may have before the prompt.
static bool                quit, next_file;
static unsigned long       skipping;                 // Lines S n asked to skip.
static unsigned long       line_number, shown_line;  // The line being shown, and the last one on the screen.
static size_t              position, shown, total;   // Bytes up to the end of those lines, and the text's size.

static long read_handle(void *context, void *buffer, size_t bytes)
{
    int64_t got = dos64_read(*(int64_t *)context, buffer, bytes);

    return got < 0 ? -1 : (long)got;
}

static void clear_screen(void)
{
    dos64_rect all = {0, 0, 0xFFFF, 0xFFFF};

    fflush(stdout);
    dos64_video_scroll(&all, 0, (unsigned)dos64_console_attribute(-1));
    dos64_video_set_cursor(0, 0, 0);
}

/** Takes keys from the console from now on, as standard input may be a file or a pipe's. */
static void use_console_keys(void)
{
    int64_t con = dos64_open("CON", DOS64_OPEN_READ, 0);

    if(con < 0) return;

    dos64_redirect(con, 0);
    dos64_close(con);
}

static int read_key(void)
{
    int key = (int)(dos64_console_read(0) & 0xFF);

    // An extended key: its scan code follows, and it counts as any key.
    if(!key)
    {
        dos64_console_read(0);
        return 0x100;
    }

    return key;
}

/** Shows @p text where the prompt is, then removes it once a key is pressed; returns the key. */
static int ask(const char *text)
{
    size_t length = strlen(text);

    fputs(text, stdout);
    fflush(stdout);

    int key = read_key();

    putchar('\r');

    for(size_t i = 0; i < length; i++) putchar(' ');

    putchar('\r');

    return key;
}

/** Reads the number for P and S after "Lines: ", on the prompt's row, which it leaves empty; 0 for Esc. */
static unsigned long ask_number(void)
{
    char   digits[10];
    size_t n       = 0;
    bool   escaped = false;

    fputs("Lines: ", stdout);
    fflush(stdout);

    for(;;)
    {
        int key = read_key();

        if(key == '\r' || key == 27)
        {
            escaped = key == 27;
            break;
        }

        if(key == '\b' && n)
        {
            n--;
            fputs("\b \b", stdout);
        }
        else if(key >= '0' && key <= '9' && n < sizeof(digits) - 1)
        {
            digits[n++] = (char)key;
            putchar(key);
        }

        fflush(stdout);
    }

    digits[n] = '\0';
    fputs("\r                 \r", stdout);

    return escaped ? 0 : strtoul(digits, NULL, 10);
}

/** The prompt at the end of a page, and what its keys ask for. */
static void prompt(void)
{
    char text[64];

    for(;;)
    {
        if(options.extended && total)
            snprintf(text, sizeof(text), "-- More (%u%%) --", (unsigned)(shown * 100 / total));
        else
            snprintf(text, sizeof(text), "-- More --");

        int key = ask(text);

        switch(key)
        {
            case 'q':
            case 'Q':
            case 3:
                quit = true;
                return;
            case '\r':
                allowed = 1;
                break;
            case 'p':
            case 'P':
            {
                unsigned long n = ask_number();

                allowed = n && n < rows ? (unsigned)n : rows - 1;
                break;
            }
            case 's':
            case 'S':
                skipping = ask_number();
                allowed  = rows - 1;
                break;
            case 'f':
            case 'F':
                next_file = true;
                allowed   = rows - 1;
                break;
            case '=':
                snprintf(text, sizeof(text), "-- Line: %lu --", shown_line);
                ask(text);
                continue;
            case '?':
                ask("-- P n  S n  F  Q  =  <space>  <ret> --");
                continue;
            default:
                allowed = rows - 1;
                break;
        }

        used = 0;

        if(options.clear && allowed == rows - 1) clear_screen();

        return;
    }
}

/** Writes a row of text, decoding code page bytes for the console, which shows UTF-8. */
static void write_text(const char *text, size_t length)
{
    if(!interactive)
    {
        fwrite(text, 1, length, stdout);
        return;
    }

    for(size_t at = 0, n; at < length; at += n)
    {
        char     utf8[4];
        uint32_t character = text_decode(text + at, length - at, codepage, &n);
        size_t   bytes     = nls_utf8_encode(character, utf8);

        fwrite(bytes ? utf8 : text + at, 1, bytes ? bytes : n, stdout);
    }
}

static void row(void *context, const char *text, size_t length, bool full)
{
    (void)context;

    if(quit || next_file) return;

    if(interactive && used >= allowed) prompt();

    if(quit || next_file) return;

    write_text(text, length);

    // A full row has already moved the cursor to the next one.
    if(!full || !interactive) putchar('\n');

    used++;
    shown_line = line_number;
    shown      = position;
}

/** Shows a line, which may hold form feeds. */
static void show_line(const text_line *line)
{
    text_line part = *line;

    if(options.form_feeds)
    {
        const char *feed;

        while(!quit && !next_file && (feed = memchr(part.text, '\f', part.length)))
        {
            text_line before = {part.text, (size_t)(feed - part.text)};

            if(before.length) more_rows(&before, columns, options.tab_size, row, NULL);

            // A new page, unless this one is still empty.
            if(interactive && used) used = allowed;

            part.length -= before.length + 1;
            part.text = feed + 1;
        }

        if(!part.length && part.text != line->text) return;
    }

    if(!quit && !next_file) more_rows(&part, columns, options.tab_size, row, NULL);
}

/** Shows a whole text, skipping @p skip lines first. */
static void show(const text_file *file, unsigned long skip)
{
    bool blank = false;

    next_file   = false;
    line_number = shown_line = 0;
    shown                    = 0;
    total                    = file->size;
    position                 = 0;

    for(size_t i = 0; i < file->count && !quit && !next_file; i++)
    {
        const text_line *line = &file->lines[i];

        line_number = i + 1;
        position    = (size_t)(line->text - file->data) + line->length;

        if(i < skip) continue;

        if(skipping)
        {
            skipping--;
            continue;
        }

        // /S: a run of blank lines shows as one.
        if(options.squeeze)
        {
            if(!line->length && blank) continue;

            blank = !line->length;
        }

        show_line(line);
    }
}

static bool console_output(void)
{
    int64_t info = dos64_ioctl(1, DOS64_IOCTL_GET_INFO, 0);

    return info >= 0 && (info & DOS64_DEVICE_CHAR) && (info & DOS64_DEVICE_STDOUT);
}

static void help(void)
{
    printf("Displays output one screen at a time.\n\n"
           "MORE [/E [/C] [/P] [/S] [/Tn] [+n]] < [drive:][path]filename\n"
           "command-name | MORE [/E [/C] [/P] [/S] [/Tn] [+n]]\n"
           "MORE /E [/C] [/P] [/S] [/Tn] [+n] [files]\n\n"
           "  [drive:][path]filename  Specifies a file to display one screen at a time.\n"
           "  command-name            Specifies a command whose output will be displayed.\n\n"
           "  /E    Shows how far through the file each page is.\n"
           "  /C    Clears the screen before displaying a page.\n"
           "  /P    Expands form feed characters.\n"
           "  /S    Squeezes multiple blank lines into a single line.\n"
           "  /Tn   Expands tabs to n spaces (default 8).\n"
           "  +n    Starts displaying the first file at line n.\n"
           "  files List of files to be displayed. Files in the list are separated by blanks.\n\n"
           "At the -- More -- prompt:\n"
           "  <space>  Displays the next page        <ret>  Displays the next line\n"
           "  P n      Displays the next n lines     S n    Skips the next n lines\n"
           "  F        Displays the next file        Q      Quits\n"
           "  =        Shows the line number         ?      Shows the keys\n");
}

int main(int argc, char **argv)
{
    if(!more_parse(argc, argv, &options))
    {
        fprintf(stderr, "MORE: Invalid switch - %s\n", options.bad);
        free(options.files);
        return 1;
    }

    if(options.help)
    {
        help();
        free(options.files);
        return 0;
    }

    dos64_video_mode mode;

    if(dos64_video_get_mode(&mode) >= 0 && mode.rows && mode.columns && !mode.graphics)
    {
        rows    = mode.rows;
        columns = mode.columns;
    }

    // Text that is not UTF-8 is in the active code page, which CHCP may have changed since CONFIG.SYS.
    int64_t active = dos64_syscall(DOS64_SYS_NLS_GET_CODEPAGE, 0, 0, 0, 0, 0, 0);

    codepage    = nls_codepage_find(active > 0 ? (uint16_t)active : 437);
    interactive = console_output();
    allowed     = rows - 1;

    int  status = 0;
    bool keys   = false;

    if(options.clear && interactive) clear_screen();

    if(!options.file_count)
    {
        // The whole of standard input first, as it may be the console too.
        text_file file;
        int64_t   handle = 0;

        if(!text_file_read(&file, read_handle, &handle, true))
        {
            fprintf(stderr, "MORE: Insufficient memory\n");
            return 1;
        }

        if(interactive) use_console_keys();

        show(&file, options.skip);
        text_file_free(&file);
    }

    for(size_t i = 0; i < options.file_count && !quit; i++)
    {
        int64_t handle = dos64_open(options.files[i], DOS64_OPEN_READ, 0);

        if(handle < 0)
        {
            fflush(stdout);
            fprintf(stderr, "Cannot access file %s\n", options.files[i]);
            status = 1;
            continue;
        }

        text_file file;
        bool      read = text_file_read(&file, read_handle, &handle, true);

        dos64_close(handle);

        if(!read)
        {
            fflush(stdout);
            fprintf(stderr, "MORE: Cannot read %s, or there is not enough memory\n", options.files[i]);
            status = 1;
            continue;
        }

        if(interactive && !keys)
        {
            use_console_keys();
            keys = true;
        }

        show(&file, i ? 0 : options.skip);
        text_file_free(&file);
    }

    fflush(stdout);
    free(options.files);

    return status;
}