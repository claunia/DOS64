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
 * @file schedule.h
 * @brief SCHEDULER's schedule: events, when they occur, and SCHEDULER.INI, which holds them.
 */

#ifndef SCHEDULER_SCHEDULE_H
#define SCHEDULER_SCHEDULE_H

#include <stdbool.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C"
{
#endif

#define SCHED_MAX     64
#define SCHED_COMMAND 128  ///< An event's command, up to 127 characters.

    typedef struct
    {
        int year, month, day;
    } sched_date;

    /** How often an event occurs, as the PC DOS 7 User's Guide's chapter 16 lists them. */
    enum
    {
        SCHED_ONCE,             ///< One Time Only.
        SCHED_DAILY,            ///< Every day.
        SCHED_WORKDAYS,         ///< The days the options make workdays.
        SCHED_WEEKLY,           ///< Its weekday each week.
        SCHED_MONTHLY_DAY,      ///< Its day of the month each month.
        SCHED_MONTHLY_WEEKDAY,  ///< Its weekday each month: the third Tuesday, say.
        SCHED_BIWEEKLY,         ///< Its weekday every other week.
        SCHED_FREQUENCIES
    };

    /** The Scheduled Events list shows the day's events, the month's or all of them. */
    enum
    {
        SCHED_LIST_DAY,
        SCHED_LIST_MONTH,
        SCHED_LIST_ALL
    };

    typedef struct
    {
        sched_date date;  ///< Its first day.
        int        hour, minute;
        int        frequency;
        bool       wake;  ///< The computer switches itself on for it, when it is off (D270).
        char       command[SCHED_COMMAND];
    } sched_event;

    typedef struct
    {
        sched_event events[SCHED_MAX];
        int         count;
        unsigned    workdays;  ///< Bit 0 Sunday to bit 6 Saturday.
        int         list;      ///< SCHED_LIST_*.
    } schedule;

    /** No events; Monday to Friday the workdays; the day's events listed. */
    void sched_defaults(schedule *s);

    bool sched_valid_date(sched_date d);

    /** Days since 1 January 1980; 0 for that day. */
    long sched_day_number(sched_date d);

    /** The date @p number days after 1 January 1980. */
    sched_date sched_from_day_number(long number);

    /** 0 Sunday to 6 Saturday. */
    int sched_weekday(sched_date d);

    /** Whether @p e occurs on day @p d. */
    bool sched_occurs(const schedule *s, const sched_event *e, sched_date d);

    /**
     * The first event that occurs at a minute after @p from and up to @p to, minutes since 1 January 1980, from
     * event @p first on; -1 when none does. Only the last day's worth of minutes is looked at.
     */
    int sched_due(const schedule *s, long from, long to, int first);

    /**
     * The first minute after @p after, minutes since 1 January 1980, at which an event that wakes the computer
     * occurs, looking a year and a half ahead; -1 when none does.
     */
    long sched_next_wake(const schedule *s, long after);

    /** Reads SCHEDULER.INI's text into @p s, which starts as sched_defaults() gives it. */
    void sched_read(const char *text, size_t length, schedule *s);

    /** Writes @p s as SCHEDULER.INI; its length, or 0 when @p size is too small. */
    size_t sched_write(const schedule *s, char *out, size_t size);

    /** Reads a date typed as mm/dd/yy (or yyyy); false when it is no real date. */
    bool sched_parse_date(const char *text, sched_date *d);

    /** Reads a time typed as hh:mma or hh:mmp (an m after it may be there), or hh:mm in 24 hours; false when it is no
     *  time. */
    bool sched_parse_time(const char *text, int *hour, int *minute);

    /** A date as mm/dd/yy, and a time as hh:mmam, as the window shows them. */
    void sched_format_date(sched_date d, char out[9]);
    void sched_format_time(int hour, int minute, char out[8]);

    /** Adds @p e at the end; false when the schedule is full. */
    bool sched_add(schedule *s, const sched_event *e);

    /** Removes event @p index, moving the ones after it up. */
    void sched_remove(schedule *s, int index);

    /** Whether an event occurs on @p d, for the calendar's icon. */
    bool sched_day_has_events(const schedule *s, sched_date d);

    /**
     * The events the Scheduled Events list shows, by their indexes, in @p out of SCHED_MAX: as s->list says, those that
     * occur on @p selected, in its month, or all of them; by their first time in that day or month, or by their dates
     * for all. How many.
     */
    int sched_listed(const schedule *s, sched_date selected, int *out);

    /** @p d moved by @p days, or by @p months keeping its day as far as the month has it; 1980 to 2099 at most. */
    sched_date sched_add_days(sched_date d, long days);
    sched_date sched_add_months(sched_date d, int months);

    /** Frequency @p f's name, as the file and the Schedule or Edit an Event window give it. */
    const char *sched_frequency_name(int f);

#ifdef __cplusplus
}
#endif

#endif  // SCHEDULER_SCHEDULE_H