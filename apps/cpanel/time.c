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
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program. If not, see <https://www.gnu.org/licenses/>.
 */
/**
 * @file time.c
 * @brief CPANEL's Time category: CONFIG.SYS's TZ= and RTC=, AUTOEXEC.BAT's NTP, and the clock itself (D409).
 *
 * The zones are the files of \\DOS64\\ZONEINFO, IANA's database compiled, offered by area and then by location,
 * as CONFIGURE offers them. The date and time tab, which CONFIGURE does not have, shows the clock DOS64 keeps
 * and lets the user set it with DOS64_SYS_SET_TIME, as the TIME and DATE commands do. The tabs keep their state
 * in memory until OK; Cancel changes no file and does not set the clock.
 */

#include "time.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <dos64.h>

cp_time_state time_state;

/** DOS64's network card drivers, as NETDRIVERS lists them: NTP needs one loaded (D409). */
static const char *const network_drivers[] = {
    "3C905",  "ASIX",   "AX88179", "E1000",  "E1000E",  "EEPRO100", "IGB",     "IPHETH",  "IWX",
    "NE2000", "PCNET",  "RHINE",   "ROCKER", "RTL8125", "RTL8139",  "RTL8152", "RTL8168", "RTL8XXXU",
    "RTW88",  "SR9700", "TG3",     "TULIP",  "USBNET",  "VIRTIO",   "VMXNET3", "WD8003",  "XENNET"};

static int stricmp_local(const char *a, const char *b)
{
    while(*a && *b)
    {
        int ca = tolower((unsigned char)*a), cb = tolower((unsigned char)*b);

        if(ca != cb) return ca - cb;

        a++;
        b++;
    }

    return tolower((unsigned char)*a) - tolower((unsigned char)*b);
}

static int compare_zones(const void *a, const void *b) { return stricmp_local((const char *)a, (const char *)b); }

/** Adds the zones under @p directory, whose name in the database is @p prefix, to the list. */
static void walk(cp_time_state *state, const char *directory, const char *prefix)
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

        // The database's tables are no zones at all; neither are the files with an extension.
        if(found.info.attributes & DOS64_ATTR_DIRECTORY)
            walk(state, path, name);
        else if(state->zone_count < CP_TIME_MAX_ZONES && !strchr(found.name, '.') && strlen(name) < 64)
            strcpy(state->zones[state->zone_count++], name);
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

static void list_zones(cp_time_state *state, const char *zoneinfo)
{
    walk(state, zoneinfo, "");
    qsort(state->zones, state->zone_count, sizeof(state->zones[0]), compare_zones);

    for(unsigned i = 0; i < state->zone_count; i++)
    {
        char area[32];
        bool seen = false;

        area_of(state->zones[i], area, sizeof(area));

        for(unsigned k = 0; k < state->area_count; k++)
            if(!strcmp(state->areas[k], area)) seen = true;

        if(!seen && state->area_count < CP_TIME_MAX_AREAS && strlen(area) < 32)
            strcpy(state->areas[state->area_count++], area);
    }

    qsort(state->areas, state->area_count, sizeof(state->areas[0]), compare_zones);
}

static void read_settings(cp_time_state *state)
{
    char value[64];

    // TIMEZONE= is TZ='s other name.
    if(config_directive_value(&state->config.original, "TZ", value, sizeof(value)) ||
       config_directive_value(&state->config.original, "TIMEZONE", value, sizeof(value)))
        snprintf(state->zone, sizeof(state->zone), "%s", value);

    if(config_directive_value(&state->config.original, "RTC", value, sizeof(value)))
        state->utc = !stricmp_local(value, "UTC");

    long ntp = config_find_command(&state->autoexec.original, "NTP");

    if(ntp >= 0)
    {
        const char *line = state->autoexec.original.lines[ntp];

        state->ntp = strstr(line, "/R") || strstr(line, "/r") ? 2 : 1;
    }

    for(size_t i = 0; i < sizeof(network_drivers) / sizeof(network_drivers[0]); i++)
        if(config_find_device(&state->config.original, network_drivers[i]) >= 0) state->network = true;
}

bool cp_time_open_paths(cp_time_state *state, const char *config, const char *config_backup, const char *autoexec,
                        const char *autoexec_backup, const char *zoneinfo)
{
    cp_time_close(state);

    bool config_ok   = cp_settings_text_open(&state->config, config, config_backup);
    bool autoexec_ok = cp_settings_text_open(&state->autoexec, autoexec, autoexec_backup);

    read_settings(state);
    list_zones(state, zoneinfo);

    // The database's own spelling of the zone, so that it is found in the lists.
    for(unsigned i = 0; i < state->zone_count; i++)
        if(!stricmp_local(state->zones[i], state->zone)) strcpy(state->zone, state->zones[i]);

    area_of(state->zone[0] ? state->zone : "Etc/UTC", state->area, sizeof(state->area));

    strcpy(state->was_zone, state->zone);
    state->was_utc = state->utc;
    state->was_ntp = state->ntp;
    return config_ok && autoexec_ok;
}

void cp_time_close(cp_time_state *state)
{
    cp_settings_text_close(&state->config);
    cp_settings_text_close(&state->autoexec);
    memset(state, 0, sizeof(*state));
}

static void fill_field(sap_field *field, unsigned value, int width)
{
    memset(field, 0, sizeof(*field));
    snprintf(field->text, sizeof(field->text), "%0*u", width, value);
    field->length = (int)strlen(field->text);
    field->cursor = field->length;
    field->max    = width;
}

void cp_time_set_clock(cp_time_state *state, unsigned year, unsigned month, unsigned day, unsigned hour,
                       unsigned minute, unsigned second)
{
    state->read[CP_TIME_FIELD_DAY]    = day;
    state->read[CP_TIME_FIELD_MONTH]  = month;
    state->read[CP_TIME_FIELD_YEAR]   = year;
    state->read[CP_TIME_FIELD_HOUR]   = hour;
    state->read[CP_TIME_FIELD_MINUTE] = minute;
    state->read[CP_TIME_FIELD_SECOND] = second;

    fill_field(&state->fields[CP_TIME_FIELD_DAY], day, 2);
    fill_field(&state->fields[CP_TIME_FIELD_MONTH], month, 2);
    fill_field(&state->fields[CP_TIME_FIELD_YEAR], year, 4);
    fill_field(&state->fields[CP_TIME_FIELD_HOUR], hour, 2);
    fill_field(&state->fields[CP_TIME_FIELD_MINUTE], minute, 2);
    fill_field(&state->fields[CP_TIME_FIELD_SECOND], second, 2);

    state->clock_read = true;
}

void cp_time_open(sap_handle *h, const cpanel_category *cat)
{
    (void)h;
    (void)cat;

    char boot = 'C';

    const dos64_pib *pib     = dos64_get_pib();
    const char      *program = pib ? pib->program : NULL;

    if(program && isalpha((unsigned char)program[0]) && program[1] == ':') boot = program[0];

    char config[300], config_backup[300], autoexec[300], autoexec_backup[300], zoneinfo[300];

    snprintf(config, sizeof(config), "%c:\\CONFIG.SYS", boot);
    snprintf(config_backup, sizeof(config_backup), "%c:\\CONFIG.BAK", boot);
    snprintf(autoexec, sizeof(autoexec), "%c:\\AUTOEXEC.BAT", boot);
    snprintf(autoexec_backup, sizeof(autoexec_backup), "%c:\\AUTOEXEC.BAK", boot);
    snprintf(zoneinfo, sizeof(zoneinfo), "%c:\\DOS64\\ZONEINFO", boot);
    cp_time_open_paths(&time_state, config, config_backup, autoexec, autoexec_backup, zoneinfo);

    dos64_time now;

    if(dos64_get_time(&now) >= 0)
        cp_time_set_clock(&time_state, now.year, now.month, now.day, now.hour, now.minute, now.second);
}

static void append_item(char *buffer, size_t capacity, size_t *used, const char *item)
{
    int written = snprintf(buffer + *used, capacity - *used, "%s%s", *used ? "\n" : "", item);

    if(written < 0 || (size_t)written >= capacity - *used) return;

    *used += (size_t)written;
}

/** The display name of an area: the string table's name for Other, the database's name for the rest. */
static const char *area_name(const char *area)
{ return !strcmp(area, "Other") ? CP_STR(CP_STR_TIME_AREA_OTHER) : area; }

/** Fills the zone tab's items for the current area. Returns their number and sets @p selected to the current
 *  zone's item, or -1 when the zone is not in the area. */
static unsigned fill_zone_items(cp_time_state *state, int *selected)
{
    size_t   used  = 0;
    unsigned count = 0;

    *selected = -1;

    for(unsigned i = 0; i < state->zone_count && count < CP_TIME_MAX_ZONES; i++)
    {
        char area[32];

        area_of(state->zones[i], area, sizeof(area));

        if(strcmp(area, state->area)) continue;

        if(!strcmp(state->zones[i], state->zone)) *selected = (int)count;

        // The location alone: the area is the tab's label.
        const char *slash = strchr(state->zones[i], '/');

        state->zone_of[count] = (int)i;
        append_item(state->zone_items, sizeof(state->zone_items), &used, slash ? slash + 1 : state->zones[i]);
        count++;
    }

    return count;
}

static void set_list(sap_object *obj, cp_time_state *state, const char *items, int selected, int y)
{
    state->list.selected = selected;
    state->list.top      = selected > 5 ? selected - 5 : 0;
    cpanel_set_object(obj, SAP_OBJ_LIST, 0, y + 88, 440, 180, items, (uintptr_t)&state->list, SAP_OBJ_FLAG_SELECTABLE);
}

static int build_area(cp_time_state *state, sap_object *objs, int y)
{
    if(!state->zone_count)
    {
        cpanel_set_object(&objs[3], SAP_OBJ_TEXT, 0, y + 64, 440, 44, CP_STR(CP_STR_TIME_ZONES_UNAVAILABLE), 0, 0);
        return 4;
    }

    size_t used     = 0;
    int    selected = 0;

    for(unsigned i = 0; i < state->area_count; i++)
    {
        append_item(state->area_items, sizeof(state->area_items), &used, area_name(state->areas[i]));

        if(!strcmp(state->areas[i], state->area)) selected = (int)i;
    }

    cpanel_set_object(&objs[3], SAP_OBJ_TEXT, 0, y + 64, 440, 22, CP_STR(CP_STR_TIME_AREA_LABEL), 0, 0);
    set_list(&objs[4], state, state->area_items, selected, y);
    return 5;
}

static int build_zone(cp_time_state *state, sap_object *objs, int y)
{
    if(!state->zone_count)
    {
        cpanel_set_object(&objs[3], SAP_OBJ_TEXT, 0, y + 64, 440, 44, CP_STR(CP_STR_TIME_ZONES_UNAVAILABLE), 0, 0);
        return 4;
    }

    int      selected = -1;
    unsigned count    = fill_zone_items(state, &selected);

    if(!count)
    {
        cpanel_set_object(&objs[3], SAP_OBJ_TEXT, 0, y + 64, 440, 44, CP_STR(CP_STR_TIME_ZONE_EMPTY), 0, 0);
        return 4;
    }

    snprintf(state->zone_label, sizeof(state->zone_label), CP_STR(CP_STR_TIME_ZONE_LABEL), area_name(state->area));

    cpanel_set_object(&objs[3], SAP_OBJ_TEXT, 0, y + 64, 440, 22, state->zone_label, 0, 0);
    set_list(&objs[4], state, state->zone_items, selected, y);
    return 5;
}

static int build_clock(cp_time_state *state, sap_object *objs, int y)
{
    static const int labels[] = {CP_STR_TIME_CLOCK_LOCAL, CP_STR_TIME_CLOCK_UTC};

    cpanel_set_object(&objs[3], SAP_OBJ_TEXT, 0, y + 64, 440, 22, CP_STR(CP_STR_TIME_CLOCK_LABEL), 0, 0);

    for(int i = 0; i < 2; i++)
    {
        cpanel_set_object(&objs[4 + i], SAP_OBJ_RADIO, 0, y + 92 + i * 26, 440, 22, CP_STR(labels[i]), 0,
                          SAP_OBJ_FLAG_SELECTABLE | (i == 0 ? SAP_OBJ_FLAG_RADIO_GROUP : 0));

        if((i == 1) == state->utc) objs[4 + i].state = SAP_OBJ_STATE_CHECKED;
    }

    return 6;
}

static int build_server(cp_time_state *state, sap_object *objs, int y)
{
    if(!state->network)
    {
        cpanel_set_object(&objs[3], SAP_OBJ_TEXT, 0, y + 64, 440, 44, CP_STR(CP_STR_TIME_SERVER_UNAVAILABLE), 0, 0);
        return 4;
    }

    static const int labels[] = {CP_STR_TIME_SERVER_NONE, CP_STR_TIME_SERVER_START, CP_STR_TIME_SERVER_RESIDENT};

    cpanel_set_object(&objs[3], SAP_OBJ_TEXT, 0, y + 64, 440, 22, CP_STR(CP_STR_TIME_SERVER_LABEL), 0, 0);

    for(int i = 0; i < 3; i++)
    {
        cpanel_set_object(&objs[4 + i], SAP_OBJ_RADIO, 0, y + 92 + i * 26, 440, 22, CP_STR(labels[i]), 0,
                          SAP_OBJ_FLAG_SELECTABLE | (i == 0 ? SAP_OBJ_FLAG_RADIO_GROUP : 0));

        if(state->ntp == (unsigned)i) objs[4 + i].state = SAP_OBJ_STATE_CHECKED;
    }

    return 7;
}

static int build_datetime(cp_time_state *state, sap_object *objs, int y)
{
    if(!state->clock_read)
    {
        cpanel_set_object(&objs[3], SAP_OBJ_TEXT, 0, y + 64, 440, 44, CP_STR(CP_STR_TIME_CLOCK_UNAVAILABLE), 0, 0);
        return 4;
    }

    /* The six fields share one width and one gap, so both rows space them evenly (D436): 56 pixels wide —
     *  the year's four digits and the six-character labels need the room — with a 10-pixel gap, from x 90,
     *  right of the row's label. */
    static const struct
    {
        int label_id;
        int x, w;
    } names[CP_TIME_FIELD_COUNT] = {
        {   CP_STR_TIME_DAY,  90, 56},
        { CP_STR_TIME_MONTH, 156, 56},
        {  CP_STR_TIME_YEAR, 222, 56},
        {  CP_STR_TIME_HOUR,  90, 56},
        {CP_STR_TIME_MINUTE, 156, 56},
        {CP_STR_TIME_SECOND, 222, 56},
    };

    cpanel_set_object(&objs[3], SAP_OBJ_TEXT, 0, y + 60, 80, 22, CP_STR(CP_STR_TIME_DATE_LABEL), 0, 0);
    cpanel_set_object(&objs[10], SAP_OBJ_TEXT, 0, y + 104, 80, 22, CP_STR(CP_STR_TIME_TIME_LABEL), 0, 0);

    for(int i = 0; i < CP_TIME_FIELD_COUNT; i++)
    {
        int row = i < 3 ? 0 : 1;
        int oy  = y + 60 + row * 44;
        int at  = i < 3 ? 4 + i : 8 + i; /* date fields 4..6, time fields 11..13 */

        cpanel_set_object(&objs[at], SAP_OBJ_FIELD, names[i].x, oy, names[i].w, 22, NULL, (uintptr_t)&state->fields[i],
                          SAP_OBJ_FLAG_SELECTABLE | SAP_OBJ_FLAG_EDITABLE);
        cpanel_set_object(&objs[at + 3], SAP_OBJ_TEXT, names[i].x, oy + 20, names[i].w, 16, CP_STR(names[i].label_id),
                          0, 0);
    }

    return 17;
}

int cp_time_build(sap_handle *h, const cpanel_category *cat, int tab, sap_object *objs, int cap)
{
    (void)h;

    int need = tab == CP_TIME_TAB_DATETIME ? 17 : 7;

    if(cap < need || tab < CP_TIME_TAB_AREA || tab > CP_TIME_TAB_DATETIME) return -1;

    static const int lines[5][3] = {
        {    CP_STR_TIME_AREA_LINE1,     CP_STR_TIME_AREA_LINE2,     CP_STR_TIME_AREA_LINE3},
        {    CP_STR_TIME_ZONE_LINE1,     CP_STR_TIME_ZONE_LINE2,     CP_STR_TIME_ZONE_LINE3},
        {   CP_STR_TIME_CLOCK_LINE1,    CP_STR_TIME_CLOCK_LINE2,    CP_STR_TIME_CLOCK_LINE3},
        {  CP_STR_TIME_SERVER_LINE1,   CP_STR_TIME_SERVER_LINE2,   CP_STR_TIME_SERVER_LINE3},
        {CP_STR_TIME_DATETIME_LINE1, CP_STR_TIME_DATETIME_LINE2, CP_STR_TIME_DATETIME_LINE3},
    };
    int y = CP_BODY_Y(cat);

    for(int i = 0; i < 3; i++)
        cpanel_set_object(&objs[i], SAP_OBJ_TEXT, 0, y + i * 18, 460, 16, CP_STR(lines[tab][i]), 0, 0);

    switch(tab)
    {
        case CP_TIME_TAB_AREA:
            return build_area(&time_state, objs, y);
        case CP_TIME_TAB_ZONE:
            return build_zone(&time_state, objs, y);
        case CP_TIME_TAB_CLOCK:
            return build_clock(&time_state, objs, y);
        case CP_TIME_TAB_SERVER:
            return build_server(&time_state, objs, y);
        default:
            return build_datetime(&time_state, objs, y);
    }
}

void cp_time_sync(sap_handle *h, const cpanel_category *cat, int tab, const sap_object *objs, int count)
{
    (void)h;
    (void)cat;

    if(tab == CP_TIME_TAB_AREA || tab == CP_TIME_TAB_ZONE)
    {
        const sap_list *list = NULL;

        for(int i = 0; i < count; i++)
            if(objs[i].kind == SAP_OBJ_LIST && objs[i].value)
            {
                list = (const sap_list *)objs[i].value;
                break;
            }

        if(!list || list->selected < 0) return;

        if(tab == CP_TIME_TAB_AREA)
        {
            if(list->selected < (int)time_state.area_count)
                snprintf(time_state.area, sizeof(time_state.area), "%s", time_state.areas[list->selected]);
        }
        else
        {
            int      selected = -1;
            unsigned n        = fill_zone_items(&time_state, &selected);

            if(list->selected < (int)n)
                snprintf(time_state.zone, sizeof(time_state.zone), "%s",
                         time_state.zones[time_state.zone_of[list->selected]]);
        }

        return;
    }

    if(tab == CP_TIME_TAB_CLOCK || tab == CP_TIME_TAB_SERVER)
        for(int i = 0; i < count; i++)
            if(objs[i].kind == SAP_OBJ_RADIO && (objs[i].state & SAP_OBJ_STATE_CHECKED))
            {
                if(tab == CP_TIME_TAB_CLOCK)
                    time_state.utc = i == 5;
                else if(i >= 4 && i <= 6)
                    time_state.ntp = (unsigned)(i - 4);
            }
}

/** A field's text as an unsigned number, or false when it is not nothing but digits. */
static bool parse_uint(const char *text, unsigned *value)
{
    if(!*text) return false;

    unsigned v = 0;

    for(const char *p = text; *p; p++)
    {
        if(*p < '0' || *p > '9') return false;

        v = v * 10 + (unsigned)(*p - '0');

        if(v > 99999) return false;
    }

    *value = v;
    return true;
}

static unsigned days_in_month(unsigned year, unsigned month)
{
    static const uint8_t days[] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};

    if(month < 1 || month > 12) return 0;

    unsigned d = days[month - 1];

    if(month == 2 && (year % 4 == 0 && year % 100 != 0 || year % 400 == 0)) d = 29;

    return d;
}

/** The fields' values as a clock TIME and DATE would accept: the day in its month, 24 hours, 60 minutes. */
static bool valid_clock(const unsigned *v)
{
    if(v[CP_TIME_FIELD_YEAR] < 1900 || v[CP_TIME_FIELD_YEAR] > 9999) return false;
    if(v[CP_TIME_FIELD_MONTH] < 1 || v[CP_TIME_FIELD_MONTH] > 12) return false;
    if(v[CP_TIME_FIELD_DAY] < 1 || v[CP_TIME_FIELD_DAY] > days_in_month(v[CP_TIME_FIELD_YEAR], v[CP_TIME_FIELD_MONTH]))
        return false;
    if(v[CP_TIME_FIELD_HOUR] > 23 || v[CP_TIME_FIELD_MINUTE] > 59 || v[CP_TIME_FIELD_SECOND] > 59) return false;

    return true;
}

/** TZ= and RTC= in CONFIG.SYS, TIMEZONE= taken out; NTP in AUTOEXEC.BAT; and the clock itself: each when it
 *  changes. The clock's fields are validated before any file is written. */
int cp_time_apply(sap_handle *h, const cpanel_category *cat)
{
    (void)cat;

    cp_time_state *state = &time_state;
    unsigned       v[CP_TIME_FIELD_COUNT], set[CP_TIME_FIELD_COUNT];
    bool           set_clock = false;

    if(state->clock_read)
    {
        for(int i = 0; i < CP_TIME_FIELD_COUNT; i++)
            if(!parse_uint(state->fields[i].text, &v[i]))
            {
                sap_dialog_alert(h, SAP_ICON_STOP, CP_STR(CP_STR_TIME_DATETIME_INVALID), CP_STR(CP_STR_BTN_OK), 0);
                return 1;
            }

        for(int i = 0; i < CP_TIME_FIELD_COUNT; i++)
            if(v[i] != state->read[i]) set_clock = true;

        /* The fields left alone take the clock's values now, not those it had when the dialog opened: changing
         * the hour must not set the minutes, the seconds and the date back. */
        dos64_time now;

        memcpy(set, v, sizeof(set));

        if(set_clock && dos64_get_time(&now) >= 0)
        {
            unsigned current[CP_TIME_FIELD_COUNT];

            current[CP_TIME_FIELD_DAY]    = now.day;
            current[CP_TIME_FIELD_MONTH]  = now.month;
            current[CP_TIME_FIELD_YEAR]   = now.year;
            current[CP_TIME_FIELD_HOUR]   = now.hour;
            current[CP_TIME_FIELD_MINUTE] = now.minute;
            current[CP_TIME_FIELD_SECOND] = now.second;

            for(int i = 0; i < CP_TIME_FIELD_COUNT; i++)
                if(v[i] == state->read[i]) set[i] = current[i];
        }

        if(set_clock && !valid_clock(set))
        {
            sap_dialog_alert(h, SAP_ICON_STOP, CP_STR(CP_STR_TIME_DATETIME_INVALID), CP_STR(CP_STR_BTN_OK), 0);
            return 1;
        }
    }

    if(strcmp(state->zone, state->was_zone))
    {
        config_remove_directive(&state->config.text, "TIMEZONE");

        if(state->zone[0] && strcmp(state->zone, "UTC") && strcmp(state->zone, "Etc/UTC"))
            config_set_directive(&state->config.text, "TZ", state->zone);
        else
            config_remove_directive(&state->config.text, "TZ");
    }

    if(state->utc != state->was_utc)
    {
        if(state->utc)
            config_set_directive(&state->config.text, "RTC", "UTC");
        else
            config_remove_directive(&state->config.text, "RTC");
    }

    if(state->ntp != state->was_ntp)
    {
        if(!state->ntp)
            config_remove_command(&state->autoexec.text, "NTP");
        else
            config_set_command(&state->autoexec.text, "NTP", state->ntp == 2 ? "NTP /R /Q" : "NTP /Q");

        if(!cp_settings_autoexec_echo_off(&state->autoexec)) return -1;
    }

    if(!cp_settings_text_write(&state->config)) return -1;

    if(!cp_settings_text_write(&state->autoexec)) return -1;

    if(set_clock)
    {
        dos64_time t;

        memset(&t, 0, sizeof(t));
        t.year   = (uint16_t)set[CP_TIME_FIELD_YEAR];
        t.month  = (uint8_t)set[CP_TIME_FIELD_MONTH];
        t.day    = (uint8_t)set[CP_TIME_FIELD_DAY];
        t.hour   = (uint8_t)set[CP_TIME_FIELD_HOUR];
        t.minute = (uint8_t)set[CP_TIME_FIELD_MINUTE];
        t.second = (uint8_t)set[CP_TIME_FIELD_SECOND];

        if(dos64_set_time(&t) < 0)
        {
            sap_dialog_alert(h, SAP_ICON_STOP, CP_STR(CP_STR_TIME_DATETIME_FAILED), CP_STR(CP_STR_BTN_OK), 0);
            return 1;
        }

        for(int i = 0; i < CP_TIME_FIELD_COUNT; i++) state->read[i] = v[i];
    }

    return 0;
}