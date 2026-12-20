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
 * @brief Tests of the kernel's time zones: TZif files that zic makes of IANA's database, POSIX TZ strings, and the
 * calendar (D255).
 */

#include <cstring>
#include <fstream>
#include <memory>
#include <string>
#include <vector>

#include <gtest/gtest.h>

#include "core/tz.h"

namespace
{

int64_t At(int year, int month, int day, int hour, int minute = 0)
{ return tz_days(year, month, day) * 86400 + hour * 3600 + minute * 60; }

std::vector<uint8_t> File(const std::string &name)
{
    std::ifstream f(std::string(DOS64_TEST_ZONES) + "/" + name, std::ios::binary);

    return std::vector<uint8_t>(std::istreambuf_iterator<char>(f), {});
}

/** A zone of the database; the test fails when it cannot be read. */
std::unique_ptr<tz_zone> Zone(const char *name)
{
    auto z    = std::make_unique<tz_zone>();
    auto data = File(name);

    EXPECT_FALSE(data.empty()) << name;
    EXPECT_TRUE(tz_load(z.get(), name, data.data(), data.size())) << name;
    return z;
}

void ExpectType(const tz_zone *z, int64_t utc, int32_t offset, const char *abbreviation, bool dst)
{
    tz_type t = tz_at(z, utc);

    EXPECT_EQ(t.offset, offset) << z->name << " at " << utc;
    EXPECT_STREQ(t.abbreviation, abbreviation) << z->name << " at " << utc;
    EXPECT_EQ(t.dst, dst) << z->name << " at " << utc;
}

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
}

TEST(Tz, ZonesOfTheDatabaseGiveTheirTimes)
{
    // The values are what the host's database says.
    auto madrid = Zone("Europe/Madrid");

    EXPECT_STREQ(madrid->name, "Europe/Madrid");
    EXPECT_TRUE(madrid->has_footer);
    ExpectType(madrid.get(), At(2026, 7, 1, 12), 7200, "CEST", true);
    ExpectType(madrid.get(), At(2026, 1, 1, 12), 3600, "CET", false);
    ExpectType(madrid.get(), At(2060, 7, 1, 12), 7200, "CEST", true);  // From the footer's rules.
    ExpectType(madrid.get(), At(1950, 1, 1, 0), 3600, "CET", false);

    // New York's summer time all through 1974, then not.
    auto new_york = Zone("America/New_York");

    ExpectType(new_york.get(), At(1974, 2, 1, 12), -14400, "EDT", true);
    ExpectType(new_york.get(), At(1973, 2, 1, 12), -18000, "EST", false);
    ExpectType(new_york.get(), At(2070, 7, 4, 12), -14400, "EDT", true);

    ExpectType(Zone("Australia/Sydney").get(), At(2026, 1, 10, 0), 39600, "AEDT", true);
    ExpectType(Zone("Asia/Kolkata").get(), At(2026, 1, 1, 0), 19800, "IST", false);

    // Moscow at UTC+4 all year in 2012, then UTC+3 from 2014.
    auto moscow = Zone("Europe/Moscow");

    ExpectType(moscow.get(), At(2012, 1, 1, 0), 14400, "MSK", false);
    ExpectType(moscow.get(), At(2016, 1, 1, 0), 10800, "MSK", false);

    // British Standard Time, which kept summer's offset in winter from 1968 to 1971.
    ExpectType(Zone("Europe/London").get(), At(1970, 1, 1, 0), 3600, "BST", false);

    // The backward file's old names.
    ExpectType(Zone("US/Eastern").get(), At(2026, 7, 1, 12), -14400, "EDT", true);
    ExpectType(Zone("UTC").get(), At(2026, 7, 1, 12), 0, "UTC", false);
}

TEST(Tz, SummerTimeChangesAtItsInstant)
{
    auto z = Zone("Europe/Madrid");

    // 2026: summer time from 29 March 01:00 UTC to 25 October 01:00 UTC.
    EXPECT_FALSE(tz_at(z.get(), At(2026, 3, 29, 0, 59) + 59).dst);
    EXPECT_TRUE(tz_at(z.get(), At(2026, 3, 29, 1)).dst);
    EXPECT_TRUE(tz_at(z.get(), At(2026, 10, 25, 0, 59) + 59).dst);
    EXPECT_FALSE(tz_at(z.get(), At(2026, 10, 25, 1)).dst);
    EXPECT_EQ(tz_local(z.get(), At(2026, 7, 1, 12)), At(2026, 7, 1, 14));

    // Back from local time: the repeated hour gives its first, summer's; the skipped one as if winter went on.
    EXPECT_EQ(tz_utc_of(z.get(), At(2026, 10, 25, 2, 30)), At(2026, 10, 25, 0, 30));
    EXPECT_EQ(tz_utc_of(z.get(), At(2026, 3, 29, 2, 30)), At(2026, 3, 29, 1, 30));
    EXPECT_EQ(tz_utc_of(z.get(), At(2026, 7, 1, 14)), At(2026, 7, 1, 12));
    EXPECT_EQ(tz_utc_of(z.get(), At(2026, 1, 1, 13)), At(2026, 1, 1, 12));

    // Asked for the second, the repeated hour gives winter's; other times as before.
    EXPECT_EQ(tz_utc_of_second(z.get(), At(2026, 10, 25, 2, 30)), At(2026, 10, 25, 1, 30));
    EXPECT_EQ(tz_utc_of_second(z.get(), At(2026, 3, 29, 2, 30)), At(2026, 3, 29, 1, 30));
    EXPECT_EQ(tz_utc_of_second(z.get(), At(2026, 7, 1, 14)), At(2026, 7, 1, 12));

    // Every hour of years old and to come goes there and back; that of the hour autumn repeats, to its first.
    for(int64_t t = At(1980, 1, 1, 0); t < At(2040, 1, 1, 0); t += 3600)
    {
        int64_t local = tz_local(z.get(), t), back = tz_utc_of(z.get(), local);

        ASSERT_EQ(tz_local(z.get(), back), local) << t;
        ASSERT_TRUE(back == t || back == t - 3600) << t;
    }
}

TEST(Tz, PosixStringsAsFootersHaveThem)
{
    tz_posix p;
    auto     text = [](const char *s) { return std::pair<const char *, size_t>(s, strlen(s)); };

    auto [cet, cet_length] = text("CET-1CEST,M3.5.0,M10.5.0/3");
    ASSERT_TRUE(tz_parse_posix(cet, cet_length, &p));
    EXPECT_EQ(p.standard.offset, 3600);
    EXPECT_EQ(p.summer.offset, 7200);
    EXPECT_STREQ(p.summer.abbreviation, "CEST");

    auto [india, india_length] = text("<+0530>-5:30");
    ASSERT_TRUE(tz_parse_posix(india, india_length, &p));
    EXPECT_STREQ(p.standard.abbreviation, "+0530");
    EXPECT_EQ(p.standard.offset, 19800);
    EXPECT_FALSE(p.has_summer);

    // A time past 24 hours, as POSIX.1-2017 allows and zic writes, and a summer offset of its own.
    auto [greenland, greenland_length] = text("<-02>2<-01>,M3.5.0/-1,M10.5.0/0");
    ASSERT_TRUE(tz_parse_posix(greenland, greenland_length, &p));
    EXPECT_EQ(p.start.time, -3600);

    for(const char *bad : {"", "C-1", "CET", "CET-1CEST,M3.5.0", "CET-1CEST,M13.5.0,M10.5.0", "CET-25", "CET-1x"})
        EXPECT_FALSE(tz_parse_posix(bad, strlen(bad), &p)) << bad;
}

TEST(Tz, WhatIsNoZoneIsRefused)
{
    auto    z      = std::make_unique<tz_zone>();
    auto    data   = File("Europe/Madrid");
    uint8_t text[] = "not a zone at all, but long enough to be one if it were, with fifty bytes";

    EXPECT_FALSE(tz_load(z.get(), "X", text, sizeof(text)));
    EXPECT_STREQ(z->name, "UTC") << "left as UTC";
    EXPECT_EQ(tz_at(z.get(), 0).offset, 0);

    // Cut short anywhere, it is refused.
    for(size_t n : {(size_t)10, (size_t)44, data.size() / 2, data.size() - 3})
        EXPECT_FALSE(tz_load(z.get(), "Europe/Madrid", data.data(), n)) << n;

    // Version 1 alone is not read.
    auto old = data;
    old[4]   = 0;
    EXPECT_FALSE(tz_load(z.get(), "Europe/Madrid", old.data(), old.size()));
}