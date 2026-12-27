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
 * @file time.h
 * @brief CPANEL's Time category: the time zone, the hardware clock, the time server and the clock itself (D409).
 */

#ifndef CPANEL_TIME_H
#define CPANEL_TIME_H

#include "cpanel.h"
#include "settings.h"

#ifdef __cplusplus
extern "C"
{
#endif

#define CP_TIME_MAX_ZONES 1024
#define CP_TIME_MAX_AREAS 64

    /** The Time dialog's tabs, in the category descriptor's order. */
    enum
    {
        CP_TIME_TAB_AREA,
        CP_TIME_TAB_ZONE,
        CP_TIME_TAB_CLOCK,
        CP_TIME_TAB_SERVER,
        CP_TIME_TAB_DATETIME
    };

    /** The date and time tab's fields, in their layout order. */
    enum
    {
        CP_TIME_FIELD_DAY,
        CP_TIME_FIELD_MONTH,
        CP_TIME_FIELD_YEAR,
        CP_TIME_FIELD_HOUR,
        CP_TIME_FIELD_MINUTE,
        CP_TIME_FIELD_SECOND,
        CP_TIME_FIELD_COUNT
    };

    /** The working settings and list data, kept while the modal tabs are rebuilt. Zero-initialize before first use. */
    typedef struct
    {
        cp_text_file config, autoexec;

        char     zones[CP_TIME_MAX_ZONES][64];  ///< The database: every zone, Area/Location or a single name.
        unsigned zone_count;
        char     areas[CP_TIME_MAX_AREAS][32];
        unsigned area_count;
        int      zone_of[CP_TIME_MAX_ZONES];  ///< The zone tab's items, as indices into zones.

        char     zone[64], was_zone[64];  ///< "" for none: UTC.
        char     area[32];                ///< The area the zone tab lists.
        bool     utc, was_utc;            ///< RTC=UTC.
        unsigned ntp, was_ntp;            ///< 0 none, 1 NTP at start-up, 2 NTP /R.
        bool     network;                 ///< A network card's driver is loaded, so NTP can run.

        /** The date and time tab: the fields the host edits, and the clock they were filled from. */
        sap_field fields[CP_TIME_FIELD_COUNT];
        unsigned  read[CP_TIME_FIELD_COUNT];  ///< The clock the fields show, in the fields' order.
        bool      clock_read;

        sap_list list;
        char     area_items[CP_TIME_MAX_AREAS * 40];
        char     zone_items[CP_TIME_MAX_ZONES * 64];
        char     zone_label[80];
    } cp_time_state;

    extern cp_time_state time_state;

    /** Opens explicit paths, for the host's tests; a missing ZONEINFO simply offers no zones. */
    bool cp_time_open_paths(cp_time_state *state, const char *config, const char *config_backup, const char *autoexec,
                            const char *autoexec_backup, const char *zoneinfo);

    /** Frees the open files and the zone data. */
    void cp_time_close(cp_time_state *state);

    /** Fills the date and time tab's fields from a clock, as dos64_get_time() gives it. */
    void cp_time_set_clock(cp_time_state *state, unsigned year, unsigned month, unsigned day, unsigned hour,
                           unsigned minute, unsigned second);

    int  cp_time_build(sap_handle *h, const cpanel_category *cat, int tab, sap_object *objs, int cap);
    void cp_time_sync(sap_handle *h, const cpanel_category *cat, int tab, const sap_object *objs, int count);
    int  cp_time_apply(sap_handle *h, const cpanel_category *cat);
    void cp_time_open(sap_handle *h, const cpanel_category *cat);

#ifdef __cplusplus
}
#endif

#endif