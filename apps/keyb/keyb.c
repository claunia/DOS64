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
 * @file keyb.c
 * @brief KEYB: installs a keyboard layout from KEYBOARD.SYS, or tells which one is installed.
 *
 * KEYB [xx[+|-][,[code page][,[drive:][path]file]]] [/E] [/ID:nnn]
 *
 * The layout is found in DOS64's KEYBOARD.SYS (kbd/keyfile.h), by default the one beside KEYB, and handed to the
 * kernel, which keeps it and gives its characters in whatever code page is active; KEYB does not stay resident. The
 * MS-DOS, PC-DOS and DR-DOS switches are taken: /E (an enhanced keyboard on an 8086) and DR-DOS's + and - after the
 * code (enhanced or not) change nothing, as every keyboard DOS64 runs on is an enhanced one. Exit codes are MS-DOS's:
 * 1 for a wrong code, code page or switch, 2 for a bad or missing keyboard file, 4 when the kernel refuses the layout.
 */

#include <ctype.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <dos64/dos64.h>
#include <kbd/keyfile.h>

#define FILE_MAX (4U << 20)

enum
{
    EXIT_OK           = 0,
    EXIT_INVALID      = 1,
    EXIT_BAD_FILE     = 2,
    EXIT_CON          = 4,
    EXIT_NOT_PREPARED = 5,
};

static void usage(void)
{
    printf("Configures a keyboard for a specific language.\n\n"
           "KEYB [xx[,[yyy][,[drive:][path]filename]]] [/E] [/ID:nnn]\n\n"
           "  xx                      Specifies a two-letter keyboard code.\n"
           "  yyy                     Specifies the code page for the character set.\n"
           "  [drive:][path]filename  Specifies the keyboard definition file.\n"
           "  /E                      Specifies that an enhanced keyboard is installed.\n"
           "  /ID:nnn                 Specifies the keyboard in use.\n\n"
           "Without a keyboard code, KEYB shows the keyboard code and code page in use.\n"
           "Ctrl+Alt+F1 switches to the US layout and Ctrl+Alt+F2 back to the installed\n"
           "one.\n");
}

static unsigned active_codepage(void) { return (unsigned)dos64_syscall(DOS64_SYS_NLS_GET_CODEPAGE, 0, 0, 0, 0, 0, 0); }

/** KEYB alone: the installed layout and the console's code page. */
static int report(void)
{
    dos64_keyb_info info;

    dos64_syscall(DOS64_SYS_KEYB_INFO, (uint64_t)&info, 0, 0, 0, 0, 0);

    if(info.installed)
        printf("Current keyboard code: %s  code page: %u\n", info.active ? info.name : "US", info.codepage);
    else
        printf("KEYB has not been installed\n");

    printf("Current CON code page: %u\n", active_codepage());

    return EXIT_OK;
}

/** Reads a whole file; NULL when it cannot. */
static uint8_t *read_file(const char *path, size_t *size)
{
    FILE *f = fopen(path, "rb");

    if(!f) return NULL;

    uint8_t *data = malloc(FILE_MAX);
    size_t   done = data ? fread(data, 1, FILE_MAX, f) : 0;

    fclose(f);

    if(!data || !done)
    {
        free(data);
        return NULL;
    }

    *size = done;
    return data;
}

/** KEYBOARD.SYS beside KEYB itself. */
static void default_file(char *path, size_t size)
{
    const dos64_pib *pib       = dos64_get_pib();
    const char      *program   = pib && pib->program ? pib->program : "";
    const char      *separator = strrchr(program, '\\');

    if(separator)
        snprintf(path, size, "%.*sKEYBOARD.SYS", (int)(separator - program + 1), program);
    else
        snprintf(path, size, "KEYBOARD.SYS");
}

int main(int argc, char **argv)
{
    char     arguments[512] = "";
    unsigned id             = 0;

    // The layout's code, code page and file may be split by blanks as well as commas: put them back together.
    for(int i = 1; i < argc; i++)
    {
        const char *a = argv[i];

        if(a[0] == '/' || a[0] == '-')
        {
            if(!strcmp(a + 1, "?"))
            {
                usage();
                return EXIT_OK;
            }

            if(toupper((unsigned char)a[1]) == 'E' && !a[2]) continue;

            if(!dos64_strnicmp(a + 1, "ID:", 3) && isdigit((unsigned char)a[4]))
            {
                char *end;

                id = (unsigned)strtoul(a + 4, &end, 10);

                if(!*end && id && id <= 0xFFFF) continue;
            }

            printf("Invalid parameter - %s\n", a);
            return EXIT_INVALID;
        }

        size_t used = strlen(arguments);

        snprintf(arguments + used, sizeof(arguments) - used, "%s", a);
    }

    if(!arguments[0])
    {
        if(id)
        {
            printf("Invalid syntax\n");
            return EXIT_INVALID;
        }

        return report();
    }

    // xx[+|-][,[yyy][,[drive:][path]filename]]
    char   code[16] = "", page[16] = "", file[260] = "";
    char  *fields[3] = {code, page, file};
    size_t sizes[3]  = {sizeof(code), sizeof(page), sizeof(file)};
    char  *p         = arguments;

    for(int f = 0; f < 3 && p; f++)
    {
        char  *comma  = f < 2 ? strchr(p, ',') : NULL;
        size_t length = comma ? (size_t)(comma - p) : strlen(p);

        if(length >= sizes[f])
        {
            printf(f == 0   ? "Invalid keyboard code specified\n"
                   : f == 1 ? "Invalid code page specified\n"
                            : "Invalid parameter - %s\n",
                   p);
            return EXIT_INVALID;
        }

        memcpy(fields[f], p, length);
        fields[f][length] = '\0';
        p                 = comma ? comma + 1 : NULL;
    }

    size_t length = strlen(code);

    if(length && (code[length - 1] == '+' || code[length - 1] == '-')) code[--length] = '\0';

    if(!length)
    {
        printf("Invalid keyboard code specified\n");
        return EXIT_INVALID;
    }

    unsigned codepage = 0;

    if(page[0])
    {
        char *end;

        codepage = (unsigned)strtoul(page, &end, 10);

        if(*end || !codepage || codepage > 0xFFFF)
        {
            printf("Invalid code page specified\n");
            return EXIT_INVALID;
        }
    }

    if(!file[0]) default_file(file, sizeof(file));

    size_t   size;
    uint8_t *data = read_file(file, &size);

    if(!data)
    {
        printf("Bad or missing Keyboard Definition File\n");
        return EXIT_BAD_FILE;
    }

    const kbd_file_layout *layout = NULL;
    int                    status = EXIT_OK;

    switch(kbd_file_find(data, size, code, (uint16_t)id, &layout))
    {
        case KBD_FILE_OK:
            break;
        case KBD_FILE_NO_LAYOUT:
            printf("Invalid keyboard code specified\n");
            status = EXIT_INVALID;
            break;
        case KBD_FILE_NO_ID:
            printf("Invalid keyboard ID specified\n");
            status = EXIT_INVALID;
            break;
        default:
            printf("Bad or missing Keyboard Definition File\n");
            status = EXIT_BAD_FILE;
            break;
    }

    if(status == EXIT_OK && codepage && !kbd_file_has_codepage(layout, (uint16_t)codepage))
    {
        printf("Invalid code page specified\n");
        status = EXIT_INVALID;
    }

    if(status == EXIT_OK && dos64_syscall(DOS64_SYS_KEYB_INSTALL, (uint64_t)layout, layout->size, 0, 0, 0, 0) < 0)
    {
        printf("Unable to create KEYB table in resident memory\n");
        status = EXIT_CON;
    }

    // The layout follows the console's code page; another one given here is only a warning, as on MS-DOS.
    if(status == EXIT_OK && codepage && codepage != active_codepage())
        printf("Code page specified is inconsistent with the selected code page\n");

    free(data);

    return status;
}