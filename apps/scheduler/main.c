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
 * @file main.c
 * @brief SCHEDULER, DOS64's program scheduler, after PC-DOS 7's Central Point Scheduler: the calendar, and the
 *        resident part, which runs the events of SCHEDULER.INI at their times.
 *
 *     SCHEDULER [command]
 *     SCHEDULER /LOAD
 *     SCHEDULER /U
 *
 * Without switches SCHEDULER shows the calendar (calendar.c), where the events are added, changed and deleted; the
 * command given starts the events added. Saving them there has the resident part, when it is loaded, read them again.
 *
 * /LOAD stays resident with a timer hook. At an event's time it saves the screen, warns for 15 seconds (Enter runs the
 * event at once, Esc leaves it out this time), runs the event's command through COMMAND.COM, whatever program is
 * running, and puts the screen back for it. /U unloads it. SCHEDULER.INI is beside SCHEDULER.EXE; the resident part
 * reads it again when its service is asked to.
 *
 * The resident part also keeps the time the computer switches itself on (DOS64_SYS_WAKE, D270) two minutes before the
 * next event that wakes it, for SCHEDULER /LOAD in AUTOEXEC.BAT to be resident when its time comes.
 */

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <dos64/dos64.h>

#include "calendar.h"
#include "schedule.h"

#define SERVICE   "SCHEDULER"
#define SIGNATURE 0x5343484544ULL  ///< "SCHED".

#define WARNING_SECONDS 15
#define WAKE_EARLY      2  ///< Minutes before an event that the computer switches itself on, to start DOS64 by then.

enum
{
    SCHED_INSTALLED = 0,  ///< Returns SIGNATURE.
    SCHED_RELOAD    = 1,  ///< Reads SCHEDULER.INI again.
    SCHED_UNLOAD    = 2,  ///< Unloads the resident part.
};

static char     ini_path[300], comspec[300];
static schedule plan;
static long     last_minute;  ///< The minute the hook last looked at, since 1 January 1980.
static bool     busy;
static long     wake_minute = -1;  ///< The wake time set, minutes since 1 January 1980; -1 for none.

static dos64_video_state video;

static void read_schedule(schedule *s)
{
    sched_defaults(s);

    FILE *f = fopen(ini_path, "rb");

    if(!f) return;

    static char text[32768];
    size_t      length = fread(text, 1, sizeof(text), f);

    fclose(f);
    sched_read(text, length, s);
}

/** Minutes since 1 January 1980, now. */
static long now_minute(void)
{
    dos64_time t = {0};

    dos64_get_time(&t);

    if(!t.year) return 0;

    return sched_day_number((sched_date){t.year, t.month, t.day}) * 24 * 60 + t.hour * 60 + t.minute;
}

// ----- The warning, in text mode

static void text_at(unsigned row, unsigned column, const char *text, unsigned attribute)
{ dos64_video_write_string(row, column, text, strlen(text), attribute, 0); }

/** Warns for 15 seconds that @p e is to run; true to run it, false when Esc leaves it out. */
static bool warn(const sched_event *e)
{
    enum
    {
        TOP    = 8,
        LEFT   = 10,
        WIDTH  = 60,
        HEIGHT = 8,
        BOX    = 0x1F,  ///< White on blue.
    };

    dos64_rect all = {0, 0, 24, 79}, box = {TOP, LEFT, TOP + HEIGHT - 1, LEFT + WIDTH - 1};

    dos64_video_scroll(&all, 0, 0x07);
    dos64_video_scroll(&box, 0, BOX);
    dos64_video_cursor_shape(0, 0, 1);

    char line[WIDTH + 1];

    snprintf(line, sizeof(line), " SCHEDULER ");
    text_at(TOP, LEFT + (WIDTH - (unsigned)strlen(line)) / 2, line, 0x71);
    text_at(TOP + 2, LEFT + 3, "A scheduled event is about to run:", BOX);
    snprintf(line, sizeof(line), "%.54s", e->command);
    text_at(TOP + 3, LEFT + 5, line, 0x1E);
    text_at(TOP + 6, LEFT + 3, "Enter runs it now; Esc leaves it out this time.", BOX);

    int64_t start = dos64_ticks(), shown = -1;

    for(;;)
    {
        int64_t left = WARNING_SECONDS - (dos64_ticks() - start) / 1000;

        if(left <= 0) return true;

        if(left != shown)
        {
            snprintf(line, sizeof(line), "It runs in %2d seconds.", (int)left);
            text_at(TOP + 4, LEFT + 3, line, BOX);
            shown = left;
        }

        while(dos64_console_status() > 0)
        {
            int64_t key = dos64_console_read(0) & 0xFF;

            if(key == 0x0D) return true;
            if(key == 0x1B) return false;
        }

        dos64_sleep(100);
    }
}

/** Runs @p e over whatever is on the screen, and puts the screen back. */
static void run_event(const sched_event *e)
{
    dos64_video_map map;
    uint8_t        *pixels = NULL;
    size_t          bytes  = 0;

    // What the program had on the screen, and how it was set up.
    if(dos64_video_map_screen(&map) >= 0)
    {
        bytes  = (size_t)map.pitch * map.height;
        pixels = malloc(bytes);

        if(pixels) memcpy(pixels, map.address, bytes);
    }

    dos64_video_save_restore(&video, 1);
    dos64_video_set_mode(DOS64_VIDEO_TEXT_80X25, 0);

    if(warn(e))
    {
        char       line[SCHED_COMMAND + 8];
        dos64_rect all = {0, 0, 24, 79};

        dos64_video_scroll(&all, 0, 0x07);
        dos64_video_set_cursor(0, 0, 0);
        dos64_video_cursor_shape(0, 0, 0);
        snprintf(line, sizeof(line), "/C %s", e->command);
        dos64_exec(comspec, line, NULL, 0);
    }

    dos64_video_save_restore(&video, 0);

    if(pixels)
    {
        dos64_video_map again;

        if(dos64_video_map_screen(&again) >= 0 && (size_t)again.pitch * again.height == bytes)
        {
            memcpy(again.address, pixels, bytes);

            dos64_rect area = {0, 0, (uint16_t)(again.height - 1), (uint16_t)(again.width - 1)};

            dos64_video_present(&area);
        }

        free(pixels);
    }
}

// ----- The resident part

/** Sets the time the computer switches itself on before the next event that wakes it, or cancels it without one. */
static void keep_wake(long now)
{
    long next = sched_next_wake(&plan, now + WAKE_EARLY);
    long at   = next < 0 ? -1 : next - WAKE_EARLY;

    if(at == wake_minute) return;

    wake_minute = at;

    if(at < 0)
    {
        dos64_wake(DOS64_WAKE_CANCEL, SERVICE, NULL);
        return;
    }

    sched_date day  = sched_from_day_number(at / (24 * 60));
    dos64_time when = {(uint16_t)day.year,
                       (uint8_t)day.month,
                       (uint8_t)day.day,
                       (uint8_t)(at % (24 * 60) / 60),
                       (uint8_t)(at % 60),
                       0,
                       0};

    // Where the computer cannot switch itself on, there is nothing to keep.
    dos64_wake(DOS64_WAKE_SET, SERVICE, &when);
}

static uint64_t timer_hook(void *context, uint64_t tick)
{
    (void)context;

    // Once a second is enough to see a minute go by.
    if(busy || tick % 18) return 0;

    long now = now_minute();

    if(now <= last_minute) return 0;

    busy = true;

    for(int i = sched_due(&plan, last_minute, now, 0); i >= 0; i = sched_due(&plan, last_minute, now, i + 1))
        run_event(&plan.events[i]);

    last_minute = now;
    keep_wake(now);
    busy = false;
    return 0;
}

static int64_t service(void *context, uint64_t function, uint64_t argument)
{
    (void)context;
    (void)argument;

    switch(function)
    {
        case SCHED_INSTALLED:
            return (int64_t)SIGNATURE;
        case SCHED_RELOAD:
            read_schedule(&plan);
            keep_wake(now_minute());
            return plan.count;
        case SCHED_UNLOAD:
            dos64_wake(DOS64_WAKE_CANCEL, SERVICE, NULL);
            return dos64_release_resident();
        default:
            return -1;
    }
}

static bool installed(void) { return dos64_service_call(SERVICE, SCHED_INSTALLED, 0) == (int64_t)SIGNATURE; }

static void usage(void)
{
    printf("Schedules commands, and runs them at their times.\n"
           "\n"
           "SCHEDULER [command]\n"
           "SCHEDULER /LOAD\n"
           "SCHEDULER /U\n"
           "\n"
           "  command  Shows the calendar, where the events are added, changed and\n"
           "           deleted; the events added start with this command.\n"
           "  /LOAD    Stays resident, and runs each event when its time comes, after a\n"
           "           15-second warning, whatever program is running.\n"
           "  /U       Unloads the resident part.\n");
}

int main(int argc, char **argv)
{
    // SCHEDULER.INI is beside SCHEDULER.EXE.
    const char *slash = argc > 0 ? strrchr(argv[0], '\\') : NULL;

    snprintf(ini_path, sizeof(ini_path), "%.*sSCHEDULER.INI", slash ? (int)(slash - argv[0] + 1) : 0,
             slash ? argv[0] : "");

    if(argc == 2 && !strcmp(argv[1], "/?"))
    {
        usage();
        return 0;
    }

    if(argc == 2 && !dos64_stricmp(argv[1], "/U"))
    {
        if(!installed())
        {
            printf("SCHEDULER is not resident.\n");
            return 1;
        }

        if(dos64_service_call(SERVICE, SCHED_UNLOAD, 0) < 0)
        {
            printf("SCHEDULER cannot be unloaded.\n");
            return 1;
        }

        printf("SCHEDULER unloaded.\n");
        return 0;
    }

    if(argc == 2 && !dos64_stricmp(argv[1], "/LOAD"))
    {
        if(installed())
        {
            printf("SCHEDULER is already resident.\n");
            return 0;
        }

        const char *shell = getenv("COMSPEC");

        snprintf(comspec, sizeof(comspec), "%s", shell ? shell : "C:\\DOS64\\COMMAND.COM");
        read_schedule(&plan);
        last_minute = now_minute();
        keep_wake(last_minute);

        if(dos64_hook(DOS64_HOOK_TIMER, (void *)timer_hook, NULL) <= 0 ||
           dos64_service_add(SERVICE, (void *)service, NULL) < 0)
        {
            printf("SCHEDULER cannot stay resident.\n");
            return 1;
        }

        printf("SCHEDULER is resident, with %d event%s scheduled.\n", plan.count, plan.count == 1 ? "" : "s");
        dos64_keep_resident(0, 0);
    }

    if(argc > 1 && argv[1][0] == '/')
    {
        usage();
        return 1;
    }

    // The calendar, the command given starting each event added.
    char command[SCHED_COMMAND] = "";

    for(int i = 1; i < argc; i++)
        snprintf(command + strlen(command), sizeof(command) - strlen(command), "%s%s", i > 1 ? " " : "", argv[i]);

    int result = calendar_run(ini_path, command[0] ? command : NULL);

    if(result < 0)
    {
        printf("SCHEDULER: the screen cannot be used.\n");
        return 1;
    }

    // The resident part runs the events as they are now.
    if(result > 0 && installed()) dos64_service_call(SERVICE, SCHED_RELOAD, 0);

    return 0;
}