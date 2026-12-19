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
 * @brief Unit tests for batteries and AC adapters through PNP0C0A's _BIX, _BIF and _BST, and ACPI0003's _PSR.
 */

#include <gtest/gtest.h>

#include "fake_host.h"

TEST(Power, BatteriesAndTheAcAdapter)
{
    FakeHost h;

    if(!h.load(DOS64_ACPI_TABLES "/power.aml")) GTEST_SKIP() << "power.aml was not built";

    EXPECT_EQ(aml_ac_online(h.ns), 0) << "on its batteries";

    aml_battery b;

    // _BIX: milliwatt-hours, its cycles, and discharging.
    ASSERT_TRUE(aml_battery_find(h.ns, 0, &b));
    EXPECT_TRUE(b.present);
    EXPECT_FALSE(b.milliamps);
    EXPECT_TRUE(b.rechargeable);
    EXPECT_EQ(b.design_capacity, 50000u);
    EXPECT_EQ(b.full_capacity, 45000u);
    EXPECT_EQ(b.design_voltage, 11400u);
    EXPECT_EQ(b.warning, 4500u);
    EXPECT_EQ(b.low, 1500u);
    EXPECT_EQ(b.cycles, 312u);
    EXPECT_STREQ(b.model, "DELL 5XJ28");
    EXPECT_STREQ(b.type, "LION");
    EXPECT_STREQ(b.oem, "SMP");
    EXPECT_EQ(b.state, (uint32_t)AML_BATTERY_DISCHARGING);
    EXPECT_EQ(b.rate, 9000u);
    EXPECT_EQ(b.remaining, 30000u);
    EXPECT_EQ(b.voltage, 11800u);

    // _BIF alone: milliamp-hours, no cycles, charging.
    ASSERT_TRUE(aml_battery_find(h.ns, 1, &b));
    EXPECT_TRUE(b.milliamps);
    EXPECT_EQ(b.full_capacity, 3800u);
    EXPECT_EQ(b.cycles, (uint32_t)AML_BATTERY_UNKNOWN);
    EXPECT_STREQ(b.model, "Second");
    EXPECT_STREQ(b.serial, "77");
    EXPECT_EQ(b.state, (uint32_t)AML_BATTERY_CHARGING);
    EXPECT_EQ(b.remaining, 1900u);

    // An empty bay.
    ASSERT_TRUE(aml_battery_find(h.ns, 2, &b));
    EXPECT_FALSE(b.present);
    EXPECT_FALSE(aml_battery_find(h.ns, 3, &b));
    EXPECT_FALSE(h.errors()) << h.text();
}