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
 * @file rtc.h
 * @brief Real-time clock: the date and time.
 *
 * Times are local time, as DOS keeps them.
 */

#ifndef DOS64_KERNEL_DEV_RTC_H
#define DOS64_KERNEL_DEV_RTC_H

#include <stdbool.h>
#include <stdint.h>

typedef struct
{
    uint16_t year;  ///< Full year, such as 2026.
    uint8_t  month;
    uint8_t  day;
    uint8_t  hour;
    uint8_t  minute;
    uint8_t  second;
} rtc_time;

/** Picks the clock: the UEFI runtime services when they work, the CMOS RTC otherwise. */
void rtc_init(void);

bool rtc_get(rtc_time *time);
bool rtc_set(const rtc_time *time);

/** Whether the computer has an RTC alarm that can switch it on: the CMOS RTC with ACPI, or the firmware's. */
bool rtc_can_wake(void);

/**
 * Sets the RTC's alarm to @p time, in the RTC's own time, for it to switch the computer on, or turns it off when
 * @p time is NULL: the CMOS RTC's alarm registers, with the FADT's day and month alarm registers where it has them, or
 * the firmware's SetWakeupTime without one. False when neither can.
 */
bool rtc_set_wake(const rtc_time *time);

#endif  // DOS64_KERNEL_DEV_RTC_H