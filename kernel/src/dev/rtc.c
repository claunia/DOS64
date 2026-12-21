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
 * @file rtc.c
 * @brief Real-time clock: the date and time.
 */

#include <efi.h>

#include "acpi/acpi.h"
#include "arch/cpu.h"
#include "core/kernel.h"
#include "core/log.h"
#include "dev/rtc.h"

#define CMOS_INDEX 0x70
#define CMOS_DATA  0x71

#define CMOS_SECONDS       0x00
#define CMOS_SECONDS_ALARM 0x01
#define CMOS_MINUTES       0x02
#define CMOS_MINUTES_ALARM 0x03
#define CMOS_HOURS         0x04
#define CMOS_HOURS_ALARM   0x05
#define CMOS_DAY           0x07
#define CMOS_MONTH         0x08
#define CMOS_YEAR          0x09
#define CMOS_STATUS_A      0x0A
#define CMOS_STATUS_B      0x0B
#define CMOS_STATUS_C      0x0C

#define STATUS_A_UPDATING 0x80
#define STATUS_B_SET      0x80
#define STATUS_B_ALARM    0x20
#define STATUS_B_24_HOUR  0x02
#define STATUS_B_BINARY   0x04

static EFI_RUNTIME_SERVICES *runtime;

static bool uefi_get(rtc_time *t)
{
    EFI_TIME   time;
    uint64_t   flags  = cpu_save_flags_and_disable();
    EFI_STATUS status = runtime->GetTime(&time, NULL);

    cpu_restore_flags(flags);

    if(EFI_ERROR(status)) return false;

    *t = (rtc_time){time.Year, time.Month, time.Day, time.Hour, time.Minute, time.Second};

    return true;
}

static bool uefi_set(const rtc_time *t)
{
    EFI_TIME   time   = {.Year     = t->year,
                         .Month    = t->month,
                         .Day      = t->day,
                         .Hour     = t->hour,
                         .Minute   = t->minute,
                         .Second   = t->second,
                         .TimeZone = EFI_UNSPECIFIED_TIMEZONE};
    uint64_t   flags  = cpu_save_flags_and_disable();
    EFI_STATUS status = runtime->SetTime(&time);

    cpu_restore_flags(flags);

    return !EFI_ERROR(status);
}

static uint8_t cmos_read(uint8_t reg)
{
    outb(CMOS_INDEX, reg);

    return inb(CMOS_DATA);
}

static void cmos_write(uint8_t reg, uint8_t value)
{
    outb(CMOS_INDEX, reg);
    outb(CMOS_DATA, value);
}

static uint8_t from_bcd(uint8_t v) { return (uint8_t)((v >> 4) * 10 + (v & 0x0F)); }

static uint8_t to_bcd(uint8_t v) { return (uint8_t)((v / 10) << 4 | v % 10); }

/** Reads the raw CMOS clock registers, waiting until no update is in progress. */
static void cmos_read_raw(uint8_t r[7])
{
    for(int i = 0; i < 100000 && (cmos_read(CMOS_STATUS_A) & STATUS_A_UPDATING); i++) cpu_pause();

    r[0] = cmos_read(CMOS_SECONDS);
    r[1] = cmos_read(CMOS_MINUTES);
    r[2] = cmos_read(CMOS_HOURS);
    r[3] = cmos_read(CMOS_DAY);
    r[4] = cmos_read(CMOS_MONTH);
    r[5] = cmos_read(CMOS_YEAR);
    r[6] = acpi_info.century_register ? cmos_read(acpi_info.century_register) : 0;
}

static bool cmos_get(rtc_time *t)
{
    uint8_t  a[7], b[7];
    uint64_t flags = cpu_save_flags_and_disable();

    // Read until two readings agree, so an update in the middle cannot mix two times.
    cmos_read_raw(a);

    for(int tries = 0; tries < 5; tries++)
    {
        cmos_read_raw(b);

        bool same = true;

        for(int i = 0; i < 7; i++) same &= a[i] == b[i];

        if(same) break;

        for(int i = 0; i < 7; i++) a[i] = b[i];
    }

    uint8_t status = cmos_read(CMOS_STATUS_B);

    cpu_restore_flags(flags);

    bool    binary = status & STATUS_B_BINARY;
    bool    pm     = !(status & STATUS_B_24_HOUR) && (a[2] & 0x80);
    uint8_t hour   = a[2] & 0x7F;

    for(int i = 0; i < 7; i++)
        if(!binary) a[i] = from_bcd(i == 2 ? hour : a[i]);

    if(binary) a[2] = hour;

    if(!(status & STATUS_B_24_HOUR)) a[2] = (uint8_t)(a[2] % 12 + (pm ? 12 : 0));

    uint16_t century = a[6] ? a[6] : 20;

    *t = (rtc_time){(uint16_t)(century * 100 + a[5]), a[4], a[3], a[2], a[1], a[0]};

    return true;
}

static bool cmos_set(const rtc_time *t)
{
    uint64_t flags  = cpu_save_flags_and_disable();
    uint8_t  status = cmos_read(CMOS_STATUS_B);
    bool     binary = status & STATUS_B_BINARY;
    uint8_t  hour   = t->hour;
    bool     pm     = false;

    if(!(status & STATUS_B_24_HOUR))
    {
        pm   = hour >= 12;
        hour = hour % 12 ? hour % 12 : 12;
    }

#define ENCODE(v) (binary ? (uint8_t)(v) : to_bcd((uint8_t)(v)))

    cmos_write(CMOS_STATUS_B, status | STATUS_B_SET);  // Stop updates while writing
    cmos_write(CMOS_SECONDS, ENCODE(t->second));
    cmos_write(CMOS_MINUTES, ENCODE(t->minute));
    cmos_write(CMOS_HOURS, (uint8_t)(ENCODE(hour) | (pm ? 0x80 : 0)));
    cmos_write(CMOS_DAY, ENCODE(t->day));
    cmos_write(CMOS_MONTH, ENCODE(t->month));
    cmos_write(CMOS_YEAR, ENCODE(t->year % 100));

    if(acpi_info.century_register) cmos_write(acpi_info.century_register, ENCODE(t->year / 100));

#undef ENCODE

    cmos_write(CMOS_STATUS_B, status & ~STATUS_B_SET);
    cpu_restore_flags(flags);

    return true;
}

void rtc_init(void)
{
    rtc_time now;

    runtime = (EFI_RUNTIME_SERVICES *)boot_info->uefi_runtime_services_virtual;

    if(runtime && !uefi_get(&now))
    {
        klog("rtc", "the UEFI clock does not answer, using the CMOS clock");
        runtime = NULL;
    }

    if(!runtime) cmos_get(&now);

    klog("rtc", "%04u-%02u-%02u %02u:%02u:%02u from the %s clock", now.year, now.month, now.day, now.hour, now.minute,
         now.second, runtime ? "UEFI" : "CMOS");
}

/** Whether the machine has the CMOS RTC, which ACPI's RTC_EN wakes it with. */
static bool have_cmos(void) { return !(acpi_info.boot_flags & ACPI_BOOT_NO_CMOS_RTC) && acpi_info.pm1_event_length; }

bool rtc_can_wake(void)
{
    if(have_cmos()) return true;

    if(!runtime) return false;

    bool       enabled, pending;
    EFI_TIME   time;
    uint64_t   flags  = cpu_save_flags_and_disable();
    EFI_STATUS status = runtime->GetWakeupTime(&enabled, &pending, &time);

    cpu_restore_flags(flags);
    return !EFI_ERROR(status);
}

/** The CMOS RTC's alarm, as Linux's rtc-cmos sets it: the time, the day and month where the FADT has them, AIE. */
static void cmos_set_wake(const rtc_time *t)
{
    uint64_t flags  = cpu_save_flags_and_disable();
    uint8_t  status = cmos_read(CMOS_STATUS_B);

    if(!t)
    {
        cmos_write(CMOS_STATUS_B, status & ~STATUS_B_ALARM);
        cmos_read(CMOS_STATUS_C);
        cpu_restore_flags(flags);
        return;
    }

    bool    binary = status & STATUS_B_BINARY;
    uint8_t hour   = t->hour;
    bool    pm     = false;

    if(!(status & STATUS_B_24_HOUR))
    {
        pm   = hour >= 12;
        hour = hour % 12 ? hour % 12 : 12;
    }

#define ENCODE(v) (binary ? (uint8_t)(v) : to_bcd((uint8_t)(v)))

    // The alarm off while it changes, its flag cleared by reading status C.
    cmos_write(CMOS_STATUS_B, status & ~STATUS_B_ALARM);
    cmos_write(CMOS_SECONDS_ALARM, ENCODE(t->second));
    cmos_write(CMOS_MINUTES_ALARM, ENCODE(t->minute));
    cmos_write(CMOS_HOURS_ALARM, (uint8_t)(ENCODE(hour) | (pm ? 0x80 : 0)));

    if(acpi_info.day_alarm) cmos_write(acpi_info.day_alarm, ENCODE(t->day));

    if(acpi_info.month_alarm) cmos_write(acpi_info.month_alarm, ENCODE(t->month));

#undef ENCODE

    cmos_read(CMOS_STATUS_C);
    cmos_write(CMOS_STATUS_B, status | STATUS_B_ALARM);

    // Read back, for the log: where a computer does not switch itself on, what its RTC was given.
    uint8_t got[6] = {cmos_read(CMOS_HOURS_ALARM),
                      cmos_read(CMOS_MINUTES_ALARM),
                      cmos_read(CMOS_SECONDS_ALARM),
                      acpi_info.day_alarm ? cmos_read(acpi_info.day_alarm) : 0,
                      acpi_info.month_alarm ? cmos_read(acpi_info.month_alarm) : 0,
                      cmos_read(CMOS_STATUS_B)};

    cpu_restore_flags(flags);
    klog("rtc", "alarm %02x:%02x:%02x, day %02x (register %02x), month %02x (register %02x), status B %02x", got[0],
         got[1], got[2], got[3], acpi_info.day_alarm, got[4], acpi_info.month_alarm, got[5]);
}

bool rtc_set_wake(const rtc_time *t)
{
    if(have_cmos())
    {
        cmos_set_wake(t);
        return true;
    }

    if(!runtime) return false;

    EFI_TIME time = {0};

    if(t)
        time = (EFI_TIME){.Year     = t->year,
                          .Month    = t->month,
                          .Day      = t->day,
                          .Hour     = t->hour,
                          .Minute   = t->minute,
                          .Second   = t->second,
                          .TimeZone = EFI_UNSPECIFIED_TIMEZONE};

    uint64_t   flags  = cpu_save_flags_and_disable();
    EFI_STATUS status = runtime->SetWakeupTime(t != NULL, t ? &time : NULL);

    cpu_restore_flags(flags);
    return !EFI_ERROR(status);
}

bool rtc_get(rtc_time *time) { return runtime ? uefi_get(time) : cmos_get(time); }

bool rtc_set(const rtc_time *time) { return runtime ? uefi_set(time) : cmos_set(time); }