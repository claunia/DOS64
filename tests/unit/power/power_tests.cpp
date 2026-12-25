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
 * @file power_tests.cpp
 * @brief Unit tests for the power timers: the monitor's, the disks', sleep's and switching off's times.
 */

#include <gtest/gtest.h>

#include "core/powertimer.h"

namespace
{

constexpr uint64_t second = 1000;

power_timer_state started(power_timer_settings settings, uint64_t now = 0)
{
    power_timer_state state;

    power_timer_init(&state, 0);
    power_timer_set(&state, &settings, now);
    return state;
}

}  // namespace

TEST(PowerTimer, NeverWhenNothingIsSet)
{
    power_timer_state state = started({0, 0, 0, 0});

    EXPECT_EQ(power_timer_due(&state, 1000000 * second), 0u);
    EXPECT_FALSE(power_timer_disk_due(&state, 0, 1000000 * second));
}

TEST(PowerTimer, BlanksTheMonitorOnceAndAKeyShowsItAgain)
{
    power_timer_state state = started({0, 60, 0, 0});

    EXPECT_EQ(power_timer_due(&state, 59 * second), 0u);
    EXPECT_EQ(power_timer_due(&state, 60 * second), (unsigned)POWER_TIMER_BLANK);
    EXPECT_TRUE(state.blank);

    // Only once while it stays blank.
    EXPECT_EQ(power_timer_due(&state, 90 * second), 0u);

    // The key that shows it again says so, and the time counts from it.
    EXPECT_TRUE(power_timer_input(&state, 100 * second));
    EXPECT_FALSE(state.blank);
    EXPECT_FALSE(power_timer_input(&state, 101 * second));
    EXPECT_EQ(power_timer_due(&state, 160 * second), 0u);
    EXPECT_EQ(power_timer_due(&state, 161 * second), (unsigned)POWER_TIMER_BLANK);
}

TEST(PowerTimer, DiskTransfersKeepTheComputerOnButNotTheMonitor)
{
    power_timer_state state = started({0, 60, 0, 120});

    power_timer_transfer(&state, 100 * second);

    // The monitor counts from the last key; switching off from the last transfer.
    EXPECT_EQ(power_timer_due(&state, 119 * second), (unsigned)POWER_TIMER_BLANK);
    EXPECT_EQ(power_timer_due(&state, 219 * second), 0u);
    EXPECT_EQ(power_timer_due(&state, 220 * second), (unsigned)POWER_TIMER_OFF);
}

TEST(PowerTimer, SwitchingOffComesFirstWhenBothArePast)
{
    power_timer_state state = started({0, 0, 300, 600});

    EXPECT_EQ(power_timer_due(&state, 299 * second), 0u);
    EXPECT_EQ(power_timer_due(&state, 300 * second), (unsigned)POWER_TIMER_SLEEP);
    EXPECT_EQ(power_timer_due(&state, 600 * second), (unsigned)POWER_TIMER_OFF);
}

TEST(PowerTimer, NewSettingsCountFromWhenTheyWereSet)
{
    power_timer_state state;

    power_timer_init(&state, 0);

    // A long idle computer is not switched off the moment a time is set.
    power_timer_settings settings = {60, 60, 0, 60};

    power_timer_set(&state, &settings, 1000 * second);
    EXPECT_EQ(power_timer_due(&state, 1059 * second), 0u);
    EXPECT_FALSE(power_timer_disk_due(&state, 0, 1059 * second));
    EXPECT_EQ(power_timer_due(&state, 1060 * second), (unsigned)(POWER_TIMER_BLANK | POWER_TIMER_OFF));
    EXPECT_TRUE(power_timer_disk_due(&state, 0, 1060 * second));
}

TEST(PowerTimer, ADiskCountsFromItsOwnLastTransfer)
{
    power_timer_state state = started({600, 0, 0, 0});

    EXPECT_FALSE(power_timer_disk_due(&state, 500 * second, 1099 * second));
    EXPECT_TRUE(power_timer_disk_due(&state, 500 * second, 1100 * second));

    // A transfer stamped after the time it is checked at is not due.
    EXPECT_FALSE(power_timer_disk_due(&state, 2000 * second, 1100 * second));
}

TEST(PowerTimer, TellsTheIdleTime)
{
    power_timer_state state = started({0, 0, 0, 0});

    power_timer_input(&state, 10 * second);
    EXPECT_EQ(power_timer_idle(&state, 75 * second + 999), 65u);
    EXPECT_EQ(power_timer_idle(&state, 5 * second), 0u);
}