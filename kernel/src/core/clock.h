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
 * @file clock.h
 * @brief The system's clock: UTC, kept from the RTC and the timer, and local time through the time zone (D255).
 *
 * The clock counts UTC, in microseconds since 1970, from the moment it was read from the RTC or set. Local time, which
 * DOS's calls give, is UTC in the zone CONFIG.SYS's TZ= names, with its summer time. The RTC holds local time, as DOS
 * and Windows keep it, unless CONFIG.SYS's RTC=UTC says that it holds UTC, as Linux keeps it; holding local time, it is
 * moved by the kernel when summer time starts and ends.
 */

#ifndef DOS64_KERNEL_CLOCK_H
#define DOS64_KERNEL_CLOCK_H

#include <stdbool.h>
#include <stdint.h>

#include "core/tz.h"
#include "dev/rtc.h"

/** Starts the clock from the RTC, taken as local time in UTC's zone until a zone is set. */
void clock_init(void);

/** The zone; the clock is started again from the RTC, whose local time is now this zone's. */
void clock_set_zone(const tz_zone *zone);

const tz_zone *clock_zone(void);

/** Whether the RTC holds UTC (RTC=UTC) or local time; the clock is started again from it. */
void clock_set_rtc_utc(bool utc);

bool clock_rtc_utc(void);

/** UTC now, in microseconds since 1970. */
int64_t clock_utc(void);

/** Sets the clock, and the RTC, to UTC @p microseconds since 1970. */
bool clock_set_utc(int64_t microseconds);

/** The local time now, its hundredths in @p hundredths when it is not NULL. */
void clock_local(rtc_time *time, uint8_t *hundredths);

/** Sets the clock to a local time, of the zone; false when the RTC cannot be written. */
bool clock_set_local(const rtc_time *time);

/** A local time of the zone in UTC seconds since 1970; of a repeated hour, the first. */
int64_t clock_utc_of_local(const rtc_time *time);

/** UTC @p seconds since 1970 as local time of the zone. */
rtc_time clock_local_of(int64_t seconds);

/** UTC @p seconds since 1970 as the RTC keeps time: UTC, or local time as RTC= says. */
rtc_time clock_rtc_of(int64_t seconds);

#endif