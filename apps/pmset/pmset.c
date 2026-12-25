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
 * @file pmset.c
 * @brief PMSET: when the disks stop, the monitor turns off, and the computer sleeps and switches off (D406).
 *
 * Changes the kernel's power timers at once, through DOS64_SYS_POWER_TIMERS, and writes them to CONFIG.SYS's
 * POWERSAVE line, which sets them at the next start. With no switch it shows them.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <dos64.h>

#include "settings.h"

#define UNSET 0xFFFFFFFFU  ///< A time no switch gave.

static void usage(void)
{
    printf("Sets when DOS64 stops the disks, turns off the monitor, puts the computer to\n"
           "sleep and switches it off, after minutes without use.\n\n"
           "PMSET [/DISK:time] [/MONITOR:time] [/SLEEP:time] [/OFF:time]\n\n"
           "  /DISK:time     Stops a disk's motor this long after its last read or write.\n"
           "  /MONITOR:time  Turns the screen black after this long without a key or the\n"
           "                 mouse.\n"
           "  /SLEEP:time    Puts the computer to sleep after this long without a key, the\n"
           "                 mouse or a disk.\n"
           "  /OFF:time      Switches the computer off after this long without them.\n"
           "  time           Minutes, 1 to 1440, or OFF for never.\n\n"
           "The times change at once, and are written to CONFIG.SYS's POWERSAVE line for\n"
           "the next start. PMSET alone shows them.\n");
}

/** Seconds as PMSET shows them: never, minutes, or seconds when a program set a time that is not whole minutes. */
static const char *time_text(uint32_t seconds, char *text, size_t size)
{
    if(!seconds)
        snprintf(text, size, "never");
    else if(seconds % 60)
        snprintf(text, size, "%lu seconds", (unsigned long)seconds);
    else
        snprintf(text, size, "%lu minute%s", (unsigned long)(seconds / 60), seconds == 60 ? "" : "s");

    return text;
}

static int show(void)
{
    dos64_power_timers t = {.size = sizeof(t)};
    char               text[32];

    if(dos64_set_power_timers(NULL, &t) < 0)
    {
        printf("The power settings cannot be read.\n");
        return 1;
    }

    printf("Disks stop after:    %s\n", time_text(t.disk, text, sizeof(text)));
    printf("Monitor off after:   %s\n", time_text(t.monitor, text, sizeof(text)));
    printf("Sleep after:         %s%s\n", time_text(t.sleep, text, sizeof(text)),
           t.flags & DOS64_POWER_CAN_SLEEP ? "" : " (this computer cannot sleep)");
    printf("Switch off after:    %s%s\n", time_text(t.off, text, sizeof(text)),
           t.flags & DOS64_POWER_CAN_OFF ? "" : " (this computer cannot switch itself off)");

    if(t.idle < 60)
        printf("Last key or mouse:   less than a minute ago\n");
    else
        printf("Last key or mouse:   %s ago\n", time_text(t.idle - t.idle % 60, text, sizeof(text)));

    return 0;
}

/** The whole file at @p path, with its length; an empty one when there is none. NULL without memory. */
static char *read_all(const char *path, size_t *length)
{
    FILE  *f    = fopen(path, "rb");
    size_t size = 0, capacity = 4096;
    char  *data = malloc(capacity);

    while(data && f)
    {
        if(size == capacity)
        {
            char *more = realloc(data, capacity *= 2);

            if(!more)
            {
                free(data);
                data = NULL;
                break;
            }

            data = more;
        }

        size_t n = fread(data + size, 1, capacity - size, f);

        if(!n) break;

        size += n;
    }

    if(f) fclose(f);

    *length = size;
    return data;
}

/** Writes the POWERSAVE line for @p seconds into CONFIG.SYS, on the drive DOS64 started from. */
static bool save(const dos64_power_timers *seconds, bool *overridden)
{
    // The drive DOS64 started from, COMMAND.COM's.
    const char *comspec = getenv("COMSPEC");
    char        path[16], line[96];

    snprintf(path, sizeof(path), "%c:\\CONFIG.SYS", comspec && comspec[0] && comspec[1] == ':' ? comspec[0] : 'C');

    pmset_minutes minutes = {(seconds->disk + 59) / 60, (seconds->monitor + 59) / 60, (seconds->sleep + 59) / 60,
                             (seconds->off + 59) / 60};

    pmset_line(&minutes, line, sizeof(line));

    size_t length, new_length;
    char  *text   = read_all(path, &length);
    char  *edited = text ? pmset_edit_config(text, length, line, &new_length, overridden) : NULL;
    bool   ok     = edited != NULL;

    // Unchanged, it is not written again.
    if(ok && (new_length != length || memcmp(text, edited, length)))
    {
        FILE *f = fopen(path, "wb");

        ok = f && fwrite(edited, 1, new_length, f) == new_length;

        if(f && fclose(f)) ok = false;
    }

    free(text);
    free(edited);
    return ok;
}

int main(int argc, char **argv)
{
    pmset_minutes given = {UNSET, UNSET, UNSET, UNSET};

    for(int i = 1; i < argc; i++)
    {
        if(!strcmp(argv[i], "/?"))
        {
            usage();
            return 0;
        }

        switch(pmset_switch(argv[i], &given))
        {
            case PMSET_OK:
                break;
            case PMSET_BAD_SWITCH:
                printf("Invalid switch - %s\n", argv[i]);
                return 1;
            case PMSET_BAD_TIME:
                printf("Invalid parameter - %s\n", argv[i]);
                return 1;
        }
    }

    if(argc < 2) return show();

    dos64_power_timers t = {.size = sizeof(t)};

    if(dos64_set_power_timers(NULL, &t) < 0)
    {
        printf("The power settings cannot be read.\n");
        return 1;
    }

    // The times not given stay as they are.
    if(given.disk != UNSET) t.disk = given.disk * 60;

    if(given.monitor != UNSET) t.monitor = given.monitor * 60;

    if(given.sleep != UNSET) t.sleep = given.sleep * 60;

    if(given.off != UNSET) t.off = given.off * 60;

    t.size = sizeof(t);

    int64_t status = dos64_set_power_timers(&t, NULL);

    if(status == -DOS64_E_NOT_SUPPORTED)
    {
        printf(t.sleep && !(t.flags & DOS64_POWER_CAN_SLEEP) ? "This computer cannot sleep.\n"
                                                             : "This computer cannot switch itself off.\n");
        return 1;
    }

    if(status < 0)
    {
        printf("The power settings cannot be changed.\n");
        return 1;
    }

    bool overridden = false;

    if(!save(&t, &overridden))
    {
        printf("CONFIG.SYS cannot be written: the settings apply until DOS64 starts again.\n");
        show();
        return 1;
    }

    if(overridden)
        printf("Menu items of CONFIG.SYS have POWERSAVE lines of their own, which apply\n"
               "instead when they are chosen.\n");

    return show();
}