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
 * @file powertimer.h
 * @brief The power timers (D406): when the disks stand by, the monitor is blanked, the computer sleeps and it switches
 * off, after a time without use.
 *
 * Portable: the kernel keeps one state, and the host tests check it. Times are milliseconds of any clock that only goes
 * forward; the settings are seconds, 0 for never.
 */

#ifndef DOS64_KERNEL_CORE_POWERTIMER_H
#define DOS64_KERNEL_CORE_POWERTIMER_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C"
{
#endif

#define POWER_TIMER_MOST (24u * 60 * 60)  ///< The longest time a setting takes: a day, in seconds.

    /** The four settings, in seconds; 0 for never. */
    typedef struct
    {
        uint32_t disk;     ///< After a disk's last transfer, until it stands by.
        uint32_t monitor;  ///< After the last key or mouse movement, until the monitor is blanked.
        uint32_t sleep;    ///< After the last key, mouse movement or disk transfer, until the computer sleeps.
        uint32_t off;      ///< The same, until it switches off.
    } power_timer_settings;

    /** What the timers know. */
    typedef struct
    {
        power_timer_settings settings;
        uint64_t             set;     ///< When the settings were last set: no timer counts from before.
        uint64_t             input;   ///< The last key or mouse movement.
        uint64_t             active;  ///< The last key, mouse movement or disk transfer.
        bool                 blank;   ///< The monitor is blank.
    } power_timer_state;

#define POWER_TIMER_BLANK 0x01  ///< power_timer_due(): blank the monitor now.
#define POWER_TIMER_SLEEP 0x02  ///< Put the computer to sleep.
#define POWER_TIMER_OFF   0x04  ///< Switch it off.

    /** Starts the timers at @p now, all never. */
    void power_timer_init(power_timer_state *state, uint64_t now);

    /** Replaces the settings at @p now; every timer counts from then. */
    void power_timer_set(power_timer_state *state, const power_timer_settings *settings, uint64_t now);

    /** A key or a mouse movement at @p now. True when it ends a blank monitor, which the caller shows again. */
    bool power_timer_input(power_timer_state *state, uint64_t now);

    /** A disk transfer at @p now. */
    void power_timer_transfer(power_timer_state *state, uint64_t now);

    /**
     * What is due at @p now: POWER_TIMER_BLANK once each time the monitor's time passes, after which the monitor counts
     * as blank, and POWER_TIMER_SLEEP or POWER_TIMER_OFF as long as their time has passed, OFF first when both have.
     */
    unsigned power_timer_due(power_timer_state *state, uint64_t now);

    /** Whether a disk whose last transfer was at @p last should stand by at @p now. */
    bool power_timer_disk_due(const power_timer_state *state, uint64_t last, uint64_t now);

    /** Seconds since the last key or mouse movement at @p now. */
    uint32_t power_timer_idle(const power_timer_state *state, uint64_t now);

#ifdef __cplusplus
}
#endif

#endif  // DOS64_KERNEL_CORE_POWERTIMER_H