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
 * @file choice.c
 * @brief CHOICE: waits for the user to press one of a set of keys, and gives its position as the ERRORLEVEL.
 *
 * MS-DOS 6's syntax, CHOICE [/C[:]choices] [/N] [/S] [/T[:]c,nn] [text], and Windows' where it does not conflict:
 * /C choices, /CS, /T nn with /D c, and /M text. Keys are read through the console calls, which read redirected
 * input as well, so that "ECHO Y | CHOICE" works; a timeout ends the wait when the input runs out.
 */

#include <ctype.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <dos64.h>
#include <ioctl.h>

#define FAILED 255  ///< The ERRORLEVEL of a syntax error, as MS-DOS's CHOICE gives.

typedef struct
{
    char choices[128];
    bool hide;       ///< /N: no list of choices after the prompt.
    bool exact;      ///< /S or /CS: the case of the keys matters.
    char fallback;   ///< The choice taken when the time runs out, or 0.
    long seconds;    ///< How long to wait, or -1 for ever.
    bool windows;    ///< The timeout was given Windows' way, /T nn, which needs /D.
    char text[512];  ///< The prompt.
    bool spaced;     ///< /M: a blank between the prompt and the choices, as Windows puts it.
} options;

static void usage(void)
{
    printf("Asks the user to press one of a set of keys, and sets ERRORLEVEL to its place\n"
           "in the set.\n\n"
           "CHOICE [/C[:]choices] [/N] [/S] [/T[:]c,nn] [text]\n\n"
           "/C[:]choices The keys that may be pressed: YN without /C.\n"
           "/N           Shows the text without the keys and the question mark.\n"
           "/S           Tells capital and small letters apart.\n"
           "/T[:]c,nn    Chooses c by itself when no key is pressed within nn seconds.\n"
           "text         The text to show before the keys.\n\n"
           "Windows' forms are accepted too: /C choices, /CS, /T nn /D c and /M text.\n\n"
           "The first key of the set gives ERRORLEVEL 1, the second 2, and so on.\n");
}

static bool same(char a, char b, bool exact)
{ return exact ? a == b : toupper((unsigned char)a) == toupper((unsigned char)b); }

/** Position of @p key in the choices, from 1, or 0. */
static int position(const options *o, char key)
{
    for(size_t i = 0; o->choices[i]; i++)
        if(same(o->choices[i], key, o->exact)) return (int)i + 1;

    return 0;
}

/** Reads "c,nn", MS-DOS's timeout. */
static bool dos_timeout(const char *text, options *o)
{
    char *end;

    if(!text[0] || text[1] != ',' || !isdigit((unsigned char)text[2])) return false;

    long seconds = strtol(text + 2, &end, 10);

    if(*end || seconds > 99) return false;

    o->fallback = text[0];
    o->seconds  = seconds;
    o->windows  = false;
    return true;
}

/** Reads "nn", Windows' timeout, from 0 to 9999 seconds. */
static bool windows_timeout(const char *text, options *o)
{
    char *end;

    if(!isdigit((unsigned char)text[0])) return false;

    long seconds = strtol(text, &end, 10);

    if(*end || seconds > 9999) return false;

    o->seconds = seconds;
    o->windows = true;
    return true;
}

static void append_text(options *o, const char *text)
{
    size_t used = strlen(o->text);

    snprintf(o->text + used, sizeof(o->text) - used, "%s%s", used ? " " : "", text);
}

/** The argument of a switch: what follows it, after an optional colon, or else the next argument. */
static const char *value(const char *rest, int *i, int argc, char **argv)
{
    if(*rest == ':') rest++;

    if(*rest) return rest;

    return *i + 1 < argc ? argv[++*i] : NULL;
}

static int parse(int argc, char **argv, options *o)
{
    bool text_ended = false;  // A switch came after the text: more text is a second prompt.

    for(int i = 1; i < argc; i++)
    {
        const char *a = argv[i];

        if(a[0] != '/')
        {
            if(text_ended)
            {
                printf("CHOICE: only one prompt string allowed. Expected Form:\n"
                       "CHOICE [/C[:]choices] [/N] [/S] [/T[:]c,nn] [text]\n");
                return FAILED;
            }

            append_text(o, a);
            continue;
        }

        if(o->text[0] && !o->spaced) text_ended = true;

        char        letter = (char)toupper((unsigned char)a[1]);
        const char *rest   = a + 2;

        if(a[1] == '?')
        {
            usage();
            return 0;
        }

        if(letter == 'C' && toupper((unsigned char)rest[0]) == 'S' && !rest[1])
        {
            // Windows' /CS; to MS-DOS it would be the single choice S.
            o->exact = true;
        }
        else if(letter == 'C')
        {
            const char *keys = value(rest, &i, argc, argv);

            if(!keys || !keys[0] || strlen(keys) >= sizeof(o->choices))
            {
                printf("CHOICE: invalid choice switch syntax. Expected form: /C[:]choices\n");
                return FAILED;
            }

            snprintf(o->choices, sizeof(o->choices), "%s", keys);
        }
        else if(letter == 'N' && !*rest)
            o->hide = true;
        else if(letter == 'S' && !*rest)
            o->exact = true;
        else if(letter == 'T')
        {
            const char *time = value(rest, &i, argc, argv);

            if(!time || (!dos_timeout(time, o) && !windows_timeout(time, o)))
            {
                printf("CHOICE: incorrect timeout syntax.  Expected form Tc,nn or T:c,nn\n");
                return FAILED;
            }
        }
        else if(letter == 'D')
        {
            const char *key = value(rest, &i, argc, argv);

            if(!key || !key[0] || key[1])
            {
                printf("CHOICE: invalid default choice. Expected form: /D c\n");
                return FAILED;
            }

            o->fallback = key[0];
        }
        else if(letter == 'M')
        {
            const char *text = value(rest, &i, argc, argv);

            if(!text)
            {
                printf("CHOICE: the /M switch needs the prompt text\n");
                return FAILED;
            }

            o->text[0] = '\0';
            append_text(o, text);
            o->spaced = true;
        }
        else
        {
            printf("CHOICE: invalid switch - /%c\n", a[1] ? a[1] : ' ');
            return FAILED;
        }
    }

    return -1;
}

/** Waits for a key until @p until (in ticks), or for ever when it is negative. False when the time ran out. */
static bool wait_key(int64_t until)
{
    // Redirected input from a file is there at once, or never: reading it gives its end.
    int64_t info = dos64_ioctl(0, DOS64_IOCTL_GET_INFO, 0);

    if(info >= 0 && !(info & DOS64_DEVICE_CHAR)) return true;

    while(!dos64_console_status())
    {
        if(until >= 0 && dos64_ticks() >= until) return false;

        dos64_sleep(20);
    }

    return true;
}

int main(int argc, char **argv)
{
    options o      = {.choices = "YN", .seconds = -1};
    int     result = parse(argc, argv, &o);

    if(result >= 0) return result;

    // Windows' /T needs /D, and MS-DOS's names the choice itself.
    if(o.seconds >= 0 && !o.fallback)
    {
        printf("CHOICE: incorrect timeout syntax.  Expected form Tc,nn or T:c,nn\n");
        return FAILED;
    }

    if(o.fallback && !position(&o, o.fallback))
    {
        printf("CHOICE: Timeout default not in specified (or default) choices.\n");
        return FAILED;
    }

    if(o.fallback && o.seconds < 0)
    {
        printf("CHOICE: a default choice needs a timeout (/T)\n");
        return FAILED;
    }

    // Without /S the choices are shown, and echoed, in capitals.
    if(!o.exact)
        for(size_t i = 0; o.choices[i]; i++) o.choices[i] = (char)toupper((unsigned char)o.choices[i]);

    printf("%s", o.text);

    if(!o.hide)
    {
        printf("%s[", o.spaced && o.text[0] ? " " : "");

        for(size_t i = 0; o.choices[i]; i++) printf("%s%c", i ? "," : "", o.choices[i]);

        printf("]?");
    }

    fflush(stdout);

    int64_t until = o.seconds >= 0 ? dos64_ticks() + o.seconds * 1000 : -1;

    for(;;)
    {
        char key;

        if(!wait_key(until))
            key = o.fallback;
        else
        {
            int64_t c = dos64_console_read(0);

            // The end of redirected input: the default if there is one, else nothing to choose.
            if(c < 0)
            {
                if(!o.fallback)
                {
                    printf("\n");
                    return FAILED;
                }

                key = o.fallback;
            }
            else if(c == 0)
            {
                // An extended key, such as F1, is no choice.
                dos64_console_read(0);
                printf("\a");
                fflush(stdout);
                continue;
            }
            else
                key = (char)c;
        }

        int chosen = position(&o, key);

        if(!chosen)
        {
            // Enter and line ends in redirected input are passed over; other keys beep.
            if(key != '\r' && key != '\n')
            {
                printf("\a");
                fflush(stdout);
            }

            continue;
        }

        printf("%c\n", o.choices[chosen - 1]);
        return chosen;
    }
}