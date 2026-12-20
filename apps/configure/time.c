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
 * @file time.c
 * @brief CONFIGURE's Time category: the time zone, CONFIG.SYS's TZ=; the hardware clock, its RTC=; and NTP in
 * AUTOEXEC.BAT when a network card's driver is loaded.
 *
 * The zones are the files of \DOS64\ZONEINFO, IANA's database compiled, offered by area, Europe or America, then by
 * location; the zones at the top of the database, as UTC or CET, are the area Other.
 */

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <dos64/dos64.h>

#include "configure.h"

#define MAX_ZONES 1024
#define MAX_AREAS 64

static struct
{
    // The database: every zone's name, Area/Location or a single name, in order.
    char    *zones[MAX_ZONES];
    unsigned zone_count;
    char    *areas[MAX_AREAS];
    unsigned area_count;

    // As chosen, and as the files set them.
    char     zone[64], was_zone[64];  ///< "" for none: UTC.
    char     area[32];                ///< The area the zone page lists.
    bool     utc, was_utc;            ///< RTC=UTC.
    unsigned ntp, was_ntp;            ///< 0 none, 1 NTP at start-up, 2 NTP /R.
} c;

static int compare(const void *a, const void *b) { return dos64_stricmp(*(char *const *)a, *(char *const *)b); }

/** Adds the zones under @p directory, whose name in the database is @p prefix, to the list. */
static void walk(const char *directory, const char *prefix)
{
    char            pattern[400];
    dos64_find_data found;

    snprintf(pattern, sizeof(pattern), "%s\\*.*", directory);

    int64_t search = dos64_find_first(pattern, DOS64_ATTR_DIRECTORY, &found);

    if(search < 0) return;

    do
    {
        char name[128], path[400];

        if(found.name[0] == '.') continue;

        snprintf(name, sizeof(name), "%s%s%s", prefix, *prefix ? "/" : "", found.name);
        snprintf(path, sizeof(path), "%s\\%s", directory, found.name);

        // posixrules and the like are not zones of their own; the database's tables are no zones at all.
        if(found.info.attributes & DOS64_ATTR_DIRECTORY)
            walk(path, name);
        else if(c.zone_count < MAX_ZONES && !strchr(found.name, '.'))
            c.zones[c.zone_count++] = strdup(name);
    } while(dos64_find_next(search, &found) >= 0);

    dos64_find_close(search);
}

/** The area of @p zone: what comes before its first /, or Other for a single name. */
static void area_of(const char *zone, char *area, size_t size)
{
    const char *slash = strchr(zone, '/');

    if(slash)
        snprintf(area, size, "%.*s", (int)(slash - zone), zone);
    else
        snprintf(area, size, "Other");
}

static void list_zones(void)
{
    char directory[300];

    snprintf(directory, sizeof(directory), "%s\\ZONEINFO", configure.directory);
    walk(directory, "");
    qsort(c.zones, c.zone_count, sizeof(c.zones[0]), compare);

    for(unsigned i = 0; i < c.zone_count; i++)
    {
        char area[32];
        bool seen = false;

        area_of(c.zones[i], area, sizeof(area));

        for(unsigned k = 0; k < c.area_count; k++)
            if(!strcmp(c.areas[k], area)) seen = true;

        if(!seen && c.area_count < MAX_AREAS) c.areas[c.area_count++] = strdup(area);
    }

    qsort(c.areas, c.area_count, sizeof(c.areas[0]), compare);
}

static void read(void)
{
    char value[64];

    // TIMEZONE= is TZ='s other name.
    if(config_directive_value(configure_original(FILE_CONFIG), "TZ", value, sizeof(value)) ||
       config_directive_value(configure_original(FILE_CONFIG), "TIMEZONE", value, sizeof(value)))
        snprintf(c.zone, sizeof(c.zone), "%s", value);

    if(config_directive_value(configure_original(FILE_CONFIG), "RTC", value, sizeof(value)))
        c.utc = !dos64_stricmp(value, "UTC");

    long ntp = config_find_command(configure_original(FILE_AUTOEXEC), "NTP");

    if(ntp >= 0)
    {
        const char *line = configure_original(FILE_AUTOEXEC)->lines[ntp];

        c.ntp = strstr(line, "/R") || strstr(line, "/r") ? 2 : 1;
    }

    list_zones();

    // The database's own spelling of the zone, so that it is found in the lists.
    for(unsigned i = 0; i < c.zone_count; i++)
        if(!dos64_stricmp(c.zones[i], c.zone)) strcpy(c.zone, c.zones[i]);

    area_of(c.zone[0] ? c.zone : "Etc/UTC", c.area, sizeof(c.area));
    strcpy(c.was_zone, c.zone);
    c.was_utc = c.utc;
    c.was_ntp = c.ntp;
}

static bool have_zones(void) { return c.zone_count > 0; }

static int area_page(bool first)
{
    int selected = 0;

    for(unsigned i = 0; i < c.area_count; i++)
        if(!strcmp(c.areas[i], c.area)) selected = (int)i;

    int r = configure_list_page(
        "Time zone area",
        "DOS64's clock counts UTC, and gives programs and files local time in the time zone, which moves forward "
        "and back by itself when summer time starts and ends. The zones are those of IANA's time zone database, "
        "named by their area and a city: Europe/Madrid, America/New_York. Choose the area here, the zone on the "
        "next page. Other has the zones of no area, as UTC and CET.",
        "The area:", c.areas, c.area_count, &selected, first);

    if(r != CONFIGURE_CANCEL && c.area_count) snprintf(c.area, sizeof(c.area), "%s", c.areas[selected]);

    return r;
}

static int zone_page(bool first)
{
    static char *items[MAX_ZONES];
    static int   zone_of[MAX_ZONES];
    unsigned     count    = 0;
    int          selected = 0;

    for(unsigned i = 0; i < c.zone_count; i++)
    {
        char area[32];

        area_of(c.zones[i], area, sizeof(area));

        if(strcmp(area, c.area)) continue;

        if(!strcmp(c.zones[i], c.zone)) selected = (int)count;

        // The location alone: the area is the page's.
        const char *slash = strchr(c.zones[i], '/');

        zone_of[count] = (int)i;
        items[count++] = slash ? (char *)slash + 1 : c.zones[i];
    }

    char text[80];

    snprintf(text, sizeof(text), "The zone, in %s:", c.area);

    int r = configure_list_page(
        "Time zone",
        "The zone of the place DOS64 is in, by the city it is named after: each one knows its offset from UTC and "
        "its summer time, through the years. TZ= in CONFIG.SYS sets it, and puts its rules in the TZ environment "
        "variable for programs. Without TZ= the zone is UTC.",
        text, items, count, &selected, first);

    if(r != CONFIGURE_CANCEL && count) snprintf(c.zone, sizeof(c.zone), "%s", c.zones[zone_of[selected]]);

    return r;
}

static int rtc_page(bool first)
{
    static const char *const choices[] = {"&Local time, as DOS and Windows keep it (the default)",
                                          "&UTC, as Linux and macOS keep it"};
    unsigned                 chosen    = c.utc ? 1 : 0;
    int                      r         = configure_choice_page(
        "Hardware clock",
        "The computer's hardware clock, its RTC, keeps the time while it is off. DOS64 reads it at start-up, and "
        "TIME, DATE and NTP write it. RTC= says whether it holds local time, as DOS and Windows keep it, or UTC, "
        "as Linux and macOS do. With local time DOS64 moves it an hour itself when summer time starts and ends, "
        "so a computer that also runs Windows should not let both do so. Choose UTC when the computer also runs "
        "Linux or macOS.",
        "The hardware clock holds:", choices, 2, &chosen, first);

    if(r != CONFIGURE_CANCEL) c.utc = chosen == 1;

    return r;
}

static int ntp_page(bool first)
{
    static const char *const choices[] = {"&Do not ask a time server", "Set the clock at &start-up: NTP",
                                          "Set it at start-up and &keep it in step: NTP /R"};
    int                      r         = configure_choice_page(
        "Time server",
        "With the network up, NTP sets the clock from a time server on the Internet: those the DHCP lease gives, "
        "then those of \\DOS64\\NTP.INI, the NTP Pool's and Cloudflare's. Run from AUTOEXEC.BAT it sets the clock "
        "at each start; with /R it stays resident and sets it again every hour, or every interval NTP.INI gives.",
        "At start-up:", choices, 3, &c.ntp, first);

    return r;
}

/** TZ= and RTC= in CONFIG.SYS, TIMEZONE= taken out; NTP in AUTOEXEC.BAT: each when it changes. */
static void apply(void)
{
    config_text *config = configure_text(FILE_CONFIG);

    if(strcmp(c.zone, c.was_zone))
    {
        config_remove_directive(config, "TIMEZONE");

        if(c.zone[0] && strcmp(c.zone, "UTC") && strcmp(c.zone, "Etc/UTC"))
            config_set_directive(config, "TZ", c.zone);
        else
            config_remove_directive(config, "TZ");
    }

    if(c.utc != c.was_utc)
    {
        if(c.utc)
            config_set_directive(config, "RTC", "UTC");
        else
            config_remove_directive(config, "RTC");
    }

    if(c.ntp != c.was_ntp)
    {
        if(!c.ntp)
            config_remove_command(configure_text(FILE_AUTOEXEC), "NTP");
        else
            config_set_command(configure_text(FILE_AUTOEXEC), "NTP", c.ntp == 2 ? "NTP /R /Q" : "NTP /Q");
    }
}

static const configure_page pages[] = {
    {"Time zone area", area_page,        have_zones},
    {     "Time zone", zone_page,        have_zones},
    {"Hardware clock",  rtc_page,              NULL},
    {   "Time server",  ntp_page, configure_network},
};

const configure_subject configure_time = {"Time", read, apply, pages, sizeof(pages) / sizeof(pages[0])};