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
 * @file power.c
 * @brief POWER: how DOS64 saves power while programs wait, and the state of the AC adapter and the batteries (D205).
 *
 *     POWER [ADV[:MAX | REG | MIN] | STD | OFF]
 *
 * MS-DOS's POWER drove APM; DOS64's kernel halts the processor itself, and with the advanced settings also halts
 * programs that poll the keyboard or the clock, as POWER ADV did. The AC adapter and the batteries come from ACPI.
 */

#include <ctype.h>
#include <stdbool.h>
#include <stdio.h>
#include <string.h>

#include <dos64/dos64.h>

static const char *const settings[] = {"OFF", "STD", "ADV:MIN", "ADV:REG", "ADV:MAX"};

static void usage(void)
{
    printf("Sets how DOS64 saves power while programs wait, and shows the power state.\n\n"
           "POWER [ADV[:MAX | REG | MIN] | STD | OFF]\n\n"
           "  ADV[:REG]  Halts programs that keep asking for a key or the time, soon.\n"
           "  ADV:MAX    Halts them at once: the most saving.\n"
           "  ADV:MIN    Halts them late, for programs that run too slowly with REG.\n"
           "  STD        Halts only programs that wait; those that keep asking run on.\n"
           "  OFF        The same as STD.\n\n"
           "POWER alone shows the setting, how idle the processor has been, and the\n"
           "AC adapter and the batteries.\n");
}

static bool known(uint32_t value) { return value != DOS64_BATTERY_UNKNOWN; }

static void battery(unsigned index, const dos64_battery *b)
{
    const char *unit = b->milliamps ? "mAh" : "mWh";

    printf("\nBattery %u: ", index + 1);

    if(!b->present)
    {
        printf("none in the bay\n");
        return;
    }

    printf("%s%s%s\n",
           b->state & DOS64_BATTERY_CHARGING      ? "charging"
           : b->state & DOS64_BATTERY_DISCHARGING ? "discharging"
                                                  : "neither charging nor discharging",
           b->state & DOS64_BATTERY_CRITICAL ? ", critically low" : "", b->rechargeable ? "" : ", not rechargeable");

    uint32_t full = known(b->full_capacity) && b->full_capacity ? b->full_capacity : b->design_capacity;

    if(known(b->remaining) && known(full) && full)
    {
        unsigned percent = (unsigned)((uint64_t)b->remaining * 100 / full);

        printf("  Charge:    %u%% (%u of %u %s)\n", percent > 100 ? 100 : percent, b->remaining, full, unit);
    }

    // The time left at the present rate, or to a full charge.
    if(known(b->rate) && b->rate && known(b->remaining))
    {
        uint64_t minutes = 0;

        if(b->state & DOS64_BATTERY_DISCHARGING)
            minutes = (uint64_t)b->remaining * 60 / b->rate;
        else if(b->state & DOS64_BATTERY_CHARGING && known(full) && full > b->remaining)
            minutes = (uint64_t)(full - b->remaining) * 60 / b->rate;

        if(minutes)
            printf("  %s %llu:%02llu\n", b->state & DOS64_BATTERY_DISCHARGING ? "Time left: " : "Until full:",
                   (unsigned long long)(minutes / 60), (unsigned long long)(minutes % 60));
    }

    if(known(b->design_capacity) && b->design_capacity && known(b->full_capacity))
        printf("  Wear:      holds %u%% of its design capacity, %u %s\n",
               (unsigned)((uint64_t)b->full_capacity * 100 / b->design_capacity), b->design_capacity, unit);

    if(known(b->cycles) && b->cycles) printf("  Cycles:    %u\n", b->cycles);

    if(known(b->voltage) && b->voltage)
        printf("  Voltage:   %u.%03u V, %u.%03u V by design\n", b->voltage / 1000, b->voltage % 1000,
               known(b->design_voltage) ? b->design_voltage / 1000 : 0,
               known(b->design_voltage) ? b->design_voltage % 1000 : 0);

    if(b->model[0] || b->oem[0])
        printf("  Model:     %s%s%s%s%s\n", b->oem, b->oem[0] && b->model[0] ? " " : "", b->model,
               b->type[0] ? ", " : "", b->type);

    if(b->serial[0]) printf("  Serial:    %s\n", b->serial);
}

static int status(void)
{
    dos64_power_status s = {.size = sizeof(s)};

    if(dos64_get_power_status(&s) < 0)
    {
        printf("The power state cannot be read.\n");
        return 1;
    }

    printf("Setting:   %s\n", s.setting < 5 ? settings[s.setting] : "?");

    if(s.up_us)
        printf("Processor: idle %llu%% of the time since DOS64 started\n",
               (unsigned long long)(s.idle_us * 100 / s.up_us));

    if(s.halted_polls)
        printf("           %llu times a program that polled was halted\n", (unsigned long long)s.halted_polls);

    printf("AC line:   %s\n", s.ac == 1 ? "on mains power" : s.ac == 0 ? "on batteries" : "no AC adapter tells");

    if(!s.battery_count) printf("Batteries: none\n");

    for(unsigned i = 0; i < s.battery_count && i < DOS64_BATTERIES; i++) battery(i, &s.batteries[i]);

    return 0;
}

int main(int argc, char **argv)
{
    if(argc > 2)
    {
        printf("Too many parameters - %s\n", argv[2]);
        return 1;
    }

    if(argc < 2) return status();

    const char *a = argv[1];
    int         wanted;

    if(!strcmp(a, "/?"))
    {
        usage();
        return 0;
    }
    else if(!dos64_stricmp(a, "ADV") || !dos64_stricmp(a, "ADV:REG"))
        wanted = DOS64_POWER_ADV_REG;
    else if(!dos64_stricmp(a, "ADV:MAX"))
        wanted = DOS64_POWER_ADV_MAX;
    else if(!dos64_stricmp(a, "ADV:MIN"))
        wanted = DOS64_POWER_ADV_MIN;
    else if(!dos64_stricmp(a, "STD"))
        wanted = DOS64_POWER_STD;
    else if(!dos64_stricmp(a, "OFF"))
        wanted = DOS64_POWER_OFF;
    else
    {
        printf("Invalid parameter - %s\n", a);
        return 1;
    }

    if(dos64_power_setting(wanted) < 0)
    {
        printf("The power setting cannot be changed.\n");
        return 1;
    }

    return status();
}