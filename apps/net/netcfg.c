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
 * @file netcfg.c
 * @brief NET.CFG's Wi-Fi networks, as NET saves and forgets them: NET JOIN /SAVE, NET FORGET and NET SCAN's dialog
 * (D296).
 *
 * NET.CFG is \DOS64\NET.CFG of the drive DOS64 started from, COMMAND.COM's. lib/wificfg edits its text, every other
 * line kept as it was; the new text is written to NET.$$$ beside it, which then takes its place, so that a failure
 * leaves NET.CFG as it was. The texts read and written hold passphrases: they are wiped once used.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <wificfg/wificfg.h>

#include "net.h"

#define NETCFG_MAX 65536

/** \DOS64\NET.CFG, or another file of \DOS64, on the boot drive. */
static void path_of(const char *name, char *out, size_t size)
{
    const char *comspec = getenv("COMSPEC");

    snprintf(out, size, "%c:\\DOS64\\%s", comspec && comspec[0] && comspec[1] == ':' ? comspec[0] : 'C', name);
}

/** NET.CFG's text, malloc()'s and ended by a null, "" when there is none: NULL when it cannot be read. */
static char *read_netcfg(size_t *length)
{
    char path[64];

    path_of("NET.CFG", path, sizeof(path));
    *length = 0;

    FILE *file = fopen(path, "rb");
    char *text = malloc(NETCFG_MAX + 1);

    if(!text)
    {
        if(file) fclose(file);

        return NULL;
    }

    if(file)
    {
        *length = fread(text, 1, NETCFG_MAX + 1, file);

        bool failed = ferror(file) || *length > NETCFG_MAX;

        fclose(file);

        if(failed)
        {
            wifi_wipe(text, NETCFG_MAX + 1);
            free(text);
            return NULL;
        }
    }

    text[*length] = '\0';
    return text;
}

static void release(char *text, size_t length)
{
    if(!text) return;

    wifi_wipe(text, length);
    free(text);
}

/**
 * Writes NET.CFG's new text: false when it cannot be written, NET.CFG then as it was. The old file stays, as NET.BAK,
 * until the new one has its name, and comes back should the new one not take it: NET.CFG is never missing.
 */
static bool write_netcfg(const char *text, size_t length)
{
    char path[64], temporary[64], backup[64];

    path_of("NET.CFG", path, sizeof(path));
    path_of("NET.$$$", temporary, sizeof(temporary));
    path_of("NET.BAK", backup, sizeof(backup));

    FILE *file = fopen(temporary, "wb");

    if(!file) return false;

    bool written = fwrite(text, 1, length, file) == length;

    if(fclose(file) != 0) written = false;

    if(!written)
    {
        remove(temporary);
        return false;
    }

    // DOS's rename does not replace a file: the old one steps aside as NET.BAK, a NET.BAK of before going first.
    FILE *old     = fopen(path, "rb");
    bool  had_old = old != NULL;

    if(old) fclose(old);

    if(had_old)
    {
        remove(backup);

        if(rename(path, backup) != 0)
        {
            remove(temporary);
            return false;
        }
    }

    if(rename(temporary, path) != 0)
    {
        if(had_old) rename(backup, path);

        remove(temporary);
        return false;
    }

    if(had_old) remove(backup);

    return true;
}

/** Which of its driver's Wi-Fi interfaces @p index is, from 1, as NET.CFG's Bind numbers them. */
static unsigned number_of(unsigned index, const dos64_wifi_interface *info)
{
    unsigned number = 1;

    for(unsigned i = 0; i < index; i++)
    {
        dos64_wifi_interface other = {.size = sizeof(other)};

        if(dos64_wifi_interface_info(i, &other) == 0 && !dos64_stricmp(other.driver, info->driver)) number++;
    }

    return number;
}

bool wifi_is_saved(unsigned index, const dos64_wifi_interface *info, const char *ssid, size_t ssid_length,
                   const char *passphrase)
{
    static wificfg_network networks[32];
    size_t                 length;
    char                  *text  = read_netcfg(&length);
    bool                   saved = false;

    if(!text) return false;

    unsigned count = wificfg_list(text, length, info->driver, number_of(index, info), networks, 32);

    for(unsigned k = 0; k < count && k < 32; k++)
        if(networks[k].ssid_length == ssid_length && !memcmp(networks[k].ssid, ssid, ssid_length) &&
           networks[k].passphrase_length == strlen(passphrase) &&
           !memcmp(networks[k].passphrase, passphrase, networks[k].passphrase_length))
            saved = true;

    wifi_wipe(networks, sizeof(networks));
    release(text, length);
    return saved;
}

bool wifi_save(unsigned index, const dos64_wifi_interface *info, const char *ssid, size_t ssid_length,
               const char *passphrase, char *why, size_t size)
{
    wificfg_network network;
    char            name[33], path[64];

    wifi_name(ssid, (unsigned)ssid_length, name);
    path_of("NET.CFG", path, sizeof(path));

    if(!wifi_network_of(ssid, ssid_length, passphrase, &network))
    {
        snprintf(why, size, "%s cannot be saved in %s: its name or passphrase has a control character.", name, path);
        return false;
    }

    size_t length, saved_length = 0;
    char  *text = read_netcfg(&length);
    bool   read = text != NULL;
    char  *saved =
        text ? wificfg_save(text, length, info->driver, number_of(index, info), &network, &saved_length) : NULL;
    bool done = saved && write_netcfg(saved, saved_length);

    wifi_wipe(&network, sizeof(network));
    release(text, length);
    release(saved, saved_length);

    if(!done)
        snprintf(why, size, "%s cannot be saved: %s cannot be %s.", name, path, read ? "written" : "read");
    else
        snprintf(why, size, "%s is saved in %s: DOS64 joins it when it starts and when %s is added.", name, path,
                 info->name);

    return done;
}

int net_forget(int argc, char **argv)
{
    if(argc != 1 || argv[0][0] == '/' || argv[0][0] == '-')
    {
        puts("Error: the syntax of this command is NET FORGET network");
        return 1;
    }

    const char *ssid        = argv[0];
    size_t      ssid_length = strlen(ssid), length, forgotten_length = 0;
    unsigned    removed = 0;
    char        path[64], name[33], line[256];
    char       *text = read_netcfg(&length);
    char       *forgotten =
        text ? wificfg_forget(text, length, (const uint8_t *)ssid, ssid_length, &removed, &forgotten_length) : NULL;

    path_of("NET.CFG", path, sizeof(path));
    wifi_name(ssid, (unsigned)ssid_length, name);

    int status = 0;

    if(!forgotten)
    {
        printf("Error: %s cannot be read.\n", path);
        status = 1;
    }
    else if(!removed)
    {
        snprintf(line, sizeof(line), "Error: %s saves no network named %s.", path, name);
        print_wrapped(line);
        status = 2;
    }
    else if(!write_netcfg(forgotten, forgotten_length))
    {
        printf("Error: %s cannot be written.\n", path);
        status = 1;
    }
    else
    {
        snprintf(line, sizeof(line),
                 "%s is no longer saved in %s: DOS64 no longer joins it by itself. A network joined now stays "
                 "joined.",
                 name, path);
        print_wrapped(line);
        puts("The command completed successfully.");
    }

    release(text, length);
    release(forgotten, forgotten_length);
    return status;
}