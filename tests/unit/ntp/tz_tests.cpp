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
 * @file tz_tests.cpp
 * @brief Tests of NTP's POSIX time zones and calendar.
 */

#include <gtest/gtest.h>

#include "tz.h"

namespace
{

int64_t At(int year, int month, int day, int hour, int minute = 0)
{ return tz_days(year, month, day) * 86400 + hour * 3600 + minute * 60; }

}  // namespace

TEST(Tz, TheCalendarGoesBothWays)
{
    EXPECT_EQ(tz_days(1970, 1, 1), 0);
    EXPECT_EQ(tz_days(2000, 3, 1), 11017);
    EXPECT_EQ(tz_days(1969, 12, 31), -1);

    for(int64_t d = -800000; d < 800000; d += 37)
    {
        int y, m, day;

        tz_date(d, &y, &m, &day);
        ASSERT_EQ(tz_days(y, m, day), d) << d;
    }

    int y, m, d;

    tz_date(tz_days(2024, 2, 29), &y, &m, &d);
    EXPECT_EQ(y * 10000 + m * 100 + d, 20240229);
}

TEST(Tz, CentralEuropeChangesOnItsLastSundays)
{
    tz_zone z;

    ASSERT_TRUE(tz_parse("CET-1CEST,M3.5.0,M10.5.0/3", &z));
    EXPECT_STREQ(z.std_name, "CET");
    EXPECT_STREQ(z.dst_name, "CEST");
    EXPECT_EQ(z.std_offset, 3600);
    EXPECT_EQ(z.dst_offset, 7200);

    // 2026: summer time from 29 March 01:00 UTC to 25 October 01:00 UTC.
    EXPECT_FALSE(tz_is_dst(&z, At(2026, 3, 29, 0, 59)));
    EXPECT_TRUE(tz_is_dst(&z, At(2026, 3, 29, 1)));
    EXPECT_TRUE(tz_is_dst(&z, At(2026, 10, 25, 0, 59)));
    EXPECT_FALSE(tz_is_dst(&z, At(2026, 10, 25, 1)));
    EXPECT_EQ(tz_local(&z, At(2030, 6, 15, 12)), At(2030, 6, 15, 14));
    EXPECT_EQ(tz_local(&z, At(2030, 1, 15, 12)), At(2030, 1, 15, 13));

    // Back from local time: the repeated hour gives its first, summer's; the skipped one as if winter went on.
    EXPECT_EQ(tz_utc_of(&z, At(2026, 10, 25, 2, 30)), At(2026, 10, 25, 0, 30));
    EXPECT_EQ(tz_utc_of(&z, At(2026, 3, 29, 2, 30)), At(2026, 3, 29, 1, 30));
    EXPECT_EQ(tz_utc_of(&z, At(2030, 6, 15, 14)), At(2030, 6, 15, 12));
}

TEST(Tz, TheUnitedStatesWithoutRulesTakeTheirOwn)
{
    tz_zone z;

    ASSERT_TRUE(tz_parse("EST5EDT", &z));
    EXPECT_EQ(z.std_offset, -5 * 3600);
    EXPECT_EQ(z.dst_offset, -4 * 3600);

    // 2026: from 8 March 02:00 EST to 1 November 02:00 EDT.
    EXPECT_FALSE(tz_is_dst(&z, At(2026, 3, 8, 6, 59)));
    EXPECT_TRUE(tz_is_dst(&z, At(2026, 3, 8, 7)));
    EXPECT_TRUE(tz_is_dst(&z, At(2026, 11, 1, 5, 59)));
    EXPECT_FALSE(tz_is_dst(&z, At(2026, 11, 1, 6)));
}

TEST(Tz, TheSouthHasSummerAcrossTheNewYear)
{
    tz_zone z;

    ASSERT_TRUE(tz_parse("AEST-10AEDT,M10.1.0,M4.1.0/3", &z));
    EXPECT_TRUE(tz_is_dst(&z, At(2026, 1, 10, 0)));
    EXPECT_FALSE(tz_is_dst(&z, At(2026, 6, 10, 0)));
    EXPECT_TRUE(tz_is_dst(&z, At(2026, 12, 25, 0)));
    EXPECT_EQ(tz_local(&z, At(2026, 1, 10, 0)), At(2026, 1, 10, 11));
}

TEST(Tz, OtherFormsOfNamesOffsetsAndRules)
{
    tz_zone z;

    ASSERT_TRUE(tz_parse("<+0530>-5:30", &z));
    EXPECT_STREQ(z.std_name, "+0530");
    EXPECT_EQ(z.std_offset, 5 * 3600 + 30 * 60);
    EXPECT_FALSE(z.has_dst);
    EXPECT_EQ(tz_local(&z, 0), 19800);

    ASSERT_TRUE(tz_parse("UTC0", &z));
    EXPECT_EQ(tz_local(&z, 1000), 1000);

    // Julian days: J60 is always 1 March; 59 counts from 0, so 29 February in a leap year.
    ASSERT_TRUE(tz_parse("XST3XDT,J60/0,J300/0", &z));
    EXPECT_FALSE(tz_is_dst(&z, At(2028, 3, 1, 2, 59)));
    EXPECT_TRUE(tz_is_dst(&z, At(2028, 3, 1, 3)));
    ASSERT_TRUE(tz_parse("XST3XDT,59/0,300/0", &z));
    EXPECT_TRUE(tz_is_dst(&z, At(2028, 2, 29, 3)));

    // A time past 24 hours, as POSIX.1-2017 allows, and a DST offset of its own.
    ASSERT_TRUE(tz_parse("WGT3WGST2,M3.5.0/-2,M10.5.0/-1", &z));
    EXPECT_EQ(z.dst_offset, -2 * 3600);

    for(const char *bad : {"", "C-1", "CET", "CET-1CEST,M3.5.0", "CET-1CEST,M13.5.0,M10.5.0", "CET-25", "CET-1x"})
    {
        EXPECT_FALSE(tz_parse(bad, &z)) << bad;
        EXPECT_STREQ(z.std_name, "UTC") << "left as UTC";
    }
}