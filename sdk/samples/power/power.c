// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
 * <https://llvm.org/LICENSE.txt> for the license and its exceptions.
 */
/**
 * @file power.c
 * @brief The power: where it comes from, the batteries' charge and state, how long the processor slept, the setting
 * of how DOS64 halts the processor while programs wait, and the power timers: after how long unused the disks stop,
 * the monitor goes black, and the computer sleeps and turns off; the setting and the timers changed, and the computer
 * turned off.
 *
 * POWER shows them. POWER /S:n sets the setting, from 0, off, to 4, the most saving; POWER /T:sleep,off sets the
 * minutes until the computer sleeps and turns off, 0 for never; POWER /OFF turns the computer off.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <dos64.h>

/** A battery's charge and state. */
static void show_battery(unsigned index, const dos64_battery *b)
{
    printf("Battery %u: ", index + 1);

    if(!b->present)
    {
        printf("none in its bay\n");
        return;
    }

    printf("%s%s%s\n",
           b->state & DOS64_BATTERY_CHARGING      ? "charging"
           : b->state & DOS64_BATTERY_DISCHARGING ? "discharging"
                                                  : "neither charging nor discharging",
           b->state & DOS64_BATTERY_CRITICAL ? ", critically low" : "", b->rechargeable ? "" : ", not rechargeable");

    // Capacities are in mWh and rates in mW, or in mAh and mA; the firmware may not know some of them.
    const char *unit = b->milliamps ? "mAh" : "mWh";
    uint32_t    full = b->full_capacity != DOS64_BATTERY_UNKNOWN ? b->full_capacity : b->design_capacity;

    if(b->remaining != DOS64_BATTERY_UNKNOWN && full != DOS64_BATTERY_UNKNOWN && full)
        printf("  Charged %u%%, %u of %u %s\n", (unsigned)((uint64_t)b->remaining * 100 / full), b->remaining, full,
               unit);

    // Time left at the rate it discharges now, or until full at the rate it charges.
    if(b->rate != DOS64_BATTERY_UNKNOWN && b->rate && b->remaining != DOS64_BATTERY_UNKNOWN)
    {
        uint64_t minutes = 0;

        if(b->state & DOS64_BATTERY_DISCHARGING)
            minutes = (uint64_t)b->remaining * 60 / b->rate;
        else if(b->state & DOS64_BATTERY_CHARGING && full != DOS64_BATTERY_UNKNOWN && full > b->remaining)
            minutes = (uint64_t)(full - b->remaining) * 60 / b->rate;

        if(minutes)
            printf("  %s %llu:%02llu\n",
                   b->state & DOS64_BATTERY_DISCHARGING ? "Time left:" : "Full in:", (unsigned long long)(minutes / 60),
                   (unsigned long long)(minutes % 60));
    }

    if(b->model[0]) printf("  %s %s, %s\n", b->oem, b->model, b->type);
}

static int show(void)
{
    static const char *const settings[] = {
        "off: programs that poll never halt the processor", "standard: only programs that wait halt it",
        "advanced, at its least: halted after 64 polls that found nothing", "advanced, regular: halted after 8 polls",
        "advanced, at its most: halted after every poll"};
    dos64_power_status s;

    memset(&s, 0, sizeof(s));
    s.size = sizeof(s);

    if(dos64_get_power_status(&s) < 0)
    {
        printf("The power's state cannot be read.\n");
        return 1;
    }

    printf("Power from: %s\n", s.ac == 1 ? "the mains" : s.ac == 0 ? "the batteries" : "unknown: no AC adapter tells");
    printf("Setting:    %u, %s\n", s.setting, s.setting < 5 ? settings[s.setting] : "?");

    if(s.up_us)
        printf("Processor:  halted %llu%% of the %llu seconds since DOS64 started, %llu times for a program that "
               "polled\n",
               (unsigned long long)(s.idle_us * 100 / s.up_us), (unsigned long long)(s.up_us / 1000000),
               (unsigned long long)s.halted_polls);

    // The power timers: seconds without use, 0 for never.
    dos64_power_timers t;

    memset(&t, 0, sizeof(t));
    t.size = sizeof(t);

    if(dos64_set_power_timers(NULL, &t) >= 0)
    {
        printf("Disks:      stop after %lu seconds unused (0: never)\n", (unsigned long)t.disk);
        printf("Monitor:    goes black after %lu seconds without a key or the mouse%s\n", (unsigned long)t.monitor,
               t.flags & DOS64_POWER_BLANK ? ", and is black now" : "");
        printf("Sleep:      after %lu seconds unused%s\n", (unsigned long)t.sleep,
               t.flags & DOS64_POWER_CAN_SLEEP ? "" : "; this computer cannot sleep");
        printf("Turn off:   after %lu seconds unused%s\n", (unsigned long)t.off,
               t.flags & DOS64_POWER_CAN_OFF ? "" : "; this computer cannot turn itself off");
        printf("Last used:  %lu seconds ago\n", (unsigned long)t.idle);
    }

    if(!s.battery_count) printf("There is no battery.\n");

    for(unsigned i = 0; i < s.battery_count && i < DOS64_BATTERIES; i++) show_battery(i, &s.batteries[i]);

    return 0;
}

int main(int argc, char **argv)
{
    if(argc < 2) return show();

    const char *a = argv[1];

    if((a[0] == '/' || a[0] == '-') && (a[1] == 'S' || a[1] == 's') && a[2] == ':' && a[3] >= '0' && a[3] <= '4')
    {
        // The setting returns the one before it.
        int64_t old = dos64_power_setting(a[3] - '0');

        if(old < 0)
        {
            printf("The setting cannot be changed.\n");
            return 1;
        }

        printf("The setting was %lld, and is %c.\n", (long long)old, a[3]);
        return show();
    }

    if((a[0] == '/' || a[0] == '-') && (a[1] == 'T' || a[1] == 't') && a[2] == ':')
    {
        // The timers are set all at once: read them, change two, and give them back.
        dos64_power_timers t;
        char              *end;

        memset(&t, 0, sizeof(t));
        t.size = sizeof(t);
        dos64_set_power_timers(NULL, &t);

        t.sleep = (uint32_t)strtoul(a + 3, &end, 10) * 60;
        t.off   = *end == ',' ? (uint32_t)strtoul(end + 1, &end, 10) * 60 : t.off;

        int64_t status = dos64_set_power_timers(&t, NULL);

        if(status == -DOS64_E_NOT_SUPPORTED)
            printf("This computer cannot do that: it cannot sleep, or turn itself off.\n");
        else if(status < 0)
            printf("The timers cannot be changed.\n");

        return status < 0 ? 1 : show();
    }

    if((a[0] == '/' || a[0] == '-') && !dos64_stricmp(a + 1, "OFF"))
    {
        printf("Turning the computer off.\n");
        dos64_power_off();

        // Only a computer that cannot be turned off comes back here.
        printf("The computer cannot be turned off.\n");
        return 1;
    }

    printf("POWER [/S:0-4 | /T:sleep[,off] | /OFF]\n");
    return 1;
}