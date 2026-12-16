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
 * @file label.c
 * @brief LABEL: shows, sets or deletes a volume's label.
 */

#include <ctype.h>
#include <stdbool.h>
#include <stdio.h>
#include <string.h>

#include <dos64/dos64.h>

/** Reads a line of up to @p size - 1 characters, echoing it; false for Esc or Ctrl-C. */
static bool read_line(char *text, size_t size)
{
    size_t length = 0;

    for(;;)
    {
        int key = (int)(dos64_console_read(0) & 0xFF);

        if(!key)
        {
            dos64_console_read(0);
            continue;
        }

        if(key == '\r')
        {
            printf("\n");
            text[length] = '\0';
            return true;
        }

        if(key == 27 || key == 3)
        {
            printf("\n");
            return false;
        }

        if(key == '\b' && length)
        {
            length--;
            printf("\b \b");
        }
        else if(key >= ' ' && length + 1 < size)
        {
            text[length++] = (char)key;
            printf("%c", key);
        }

        fflush(stdout);
    }
}

static int set(int drive, const char *label)
{
    if(dos64_set_label(drive, label) < 0)
    {
        printf("Invalid volume label, or the drive cannot be written\n");
        return 1;
    }

    return 0;
}

int main(int argc, char **argv)
{
    int  drive     = 0;
    char label[64] = "";

    // LABEL [drive:][label]: the label may follow the drive without a blank, and may hold blanks.
    for(int i = 1; i < argc; i++)
    {
        const char *a = argv[i];

        if(!strcmp(a, "/?"))
        {
            printf("Creates, changes or deletes the volume label of a disk.\n\n"
                   "LABEL [drive:][label]\n\n"
                   "Without a label, LABEL shows the current one and asks for a new one.\n");
            return 0;
        }

        if(i == 1 && isalpha((unsigned char)a[0]) && a[1] == ':')
        {
            drive = toupper((unsigned char)a[0]) - 'A' + 1;
            a += 2;
        }

        if(*a)
        {
            size_t used = strlen(label);

            snprintf(label + used, sizeof(label) - used, "%s%s", used ? " " : "", a);
        }
    }

    if(strlen(label) > 11)
    {
        printf("Volume label is longer than 11 characters\n");
        return 1;
    }

    dos64_drive_info info;

    if(dos64_get_drive_info(drive, &info) >= 0 && (info.flags & DOS64_DRIVE_FLAG_SUBST))
    {
        printf("Cannot LABEL a SUBSTed or ASSIGNed drive\n");
        return 1;
    }

    if(label[0]) return set(drive, label);

    if(dos64_get_drive_info(drive, &info) < 0)
    {
        printf("Invalid drive specification\n");
        return 1;
    }

    char letter = (char)(drive ? 'A' + drive - 1 : 'A' + (int)dos64_get_drive());

    if(info.label[0])
        printf("Volume in drive %c is %s\n", letter, info.label);
    else
        printf("Volume in drive %c has no label\n", letter);

    printf("Volume Serial Number is %04X-%04X\n", (unsigned)(info.serial >> 16), (unsigned)(info.serial & 0xFFFF));

    for(;;)
    {
        printf("Volume label (11 characters, ENTER for none)? ");
        fflush(stdout);

        if(!read_line(label, sizeof(label))) return 1;

        if(strlen(label) <= 11) break;

        printf("Volume label is longer than 11 characters\n");
    }

    if(label[0]) return set(drive, label);

    // ENTER with a label there: delete it, if the user says so.
    if(!info.label[0]) return 0;

    printf("\nDelete current volume label (Y/N)? ");
    fflush(stdout);

    char answer[4];

    if(read_line(answer, sizeof(answer)) && toupper((unsigned char)answer[0]) == 'Y') return set(drive, "");

    return 0;
}