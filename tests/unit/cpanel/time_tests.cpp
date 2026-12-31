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
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program. If not, see <https://www.gnu.org/licenses/>.
 */
/**
 * @file time_tests.cpp
 * @brief Host tests of CPANEL's Time category: the zone walk, the file edits and the clock.
 */

#include <cctype>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#include <unistd.h>

#include <gtest/gtest.h>

#include <dos64.h>

#include "../../../apps/cpanel/time.h"

namespace
{
struct FakeEntry
{
    std::string dir;
    std::string name;
    bool        is_dir;
};

std::vector<FakeEntry> fake_fs;

struct Search
{
    std::vector<size_t> matches;
    size_t              pos;
};

std::vector<Search> searches;

bool iequals(const std::string &a, const std::string &b)
{
    if(a.size() != b.size()) return false;

    for(size_t i = 0; i < a.size(); i++)
        if(tolower((unsigned char)a[i]) != tolower((unsigned char)b[i])) return false;

    return true;
}

void fill_found(dos64_find_data *data, const FakeEntry &entry)
{
    memset(data, 0, sizeof(*data));
    snprintf(data->name, sizeof(data->name), "%s", entry.name.c_str());
    data->info.attributes = entry.is_dir ? DOS64_ATTR_DIRECTORY : 0;
}

int        alert_count    = 0;
int        set_time_count = 0;
dos64_time set_time_value;
bool       get_time_ok = false; /* the clock reads, as get_time_value, or fails as without one */
dos64_time get_time_value;
}  // namespace

extern "C"
{
    const char *cp_strings[CP_STR_COUNT] = {};

    dos64_pib *dos64_get_pib(void) { return NULL; }

    int64_t dos64_find_first(const char *pattern, unsigned attributes, dos64_find_data *data)
    {
        (void)attributes;

        std::string pat   = pattern;
        size_t      slash = pat.find_last_of('\\');
        std::string dir   = slash == std::string::npos ? "" : pat.substr(0, slash);

        Search search;

        for(size_t i = 0; i < fake_fs.size(); i++)
            if(iequals(fake_fs[i].dir, dir)) search.matches.push_back(i);

        if(search.matches.empty()) return -1;

        search.pos = 0;
        fill_found(data, fake_fs[search.matches[0]]);
        searches.push_back(search);
        return (int64_t)searches.size();
    }

    int64_t dos64_find_next(int64_t search, dos64_find_data *data)
    {
        Search &s = searches[(size_t)search - 1];

        if(++s.pos >= s.matches.size()) return -1;

        fill_found(data, fake_fs[s.matches[s.pos]]);
        return search;
    }

    int64_t dos64_find_close(int64_t search)
    {
        (void)search;
        return 0;
    }

    int64_t dos64_get_time(dos64_time *time)
    {
        if(!get_time_ok) return -1;

        *time = get_time_value;
        return 0;
    }

    int64_t dos64_set_time(const dos64_time *time)
    {
        set_time_count++;
        set_time_value = *time;
        return 0;
    }

    int sap_dialog_alert(sap_handle *h, int icon, const char *text, const char *buttons, int default_button)
    {
        (void)h;
        (void)icon;
        (void)text;
        (void)buttons;
        (void)default_button;
        alert_count++;
        return 0;
    }

    void cpanel_set_object(sap_object *obj, int kind, int x, int y, int w, int h, const char *text, uintptr_t value,
                           int flags)
    {
        memset(obj, 0, sizeof(*obj));
        obj->kind  = kind;
        obj->flags = flags;
        obj->x     = x;
        obj->y     = y;
        obj->w     = w;
        obj->h     = h;
        obj->text  = text;
        obj->value = value;
    }
}

namespace
{
struct TempFiles
{
    char config[80], config_backup[80], autoexec[80], autoexec_backup[80];

    TempFiles()
    {
        static int counter = 0;
        int        id      = counter++;

        snprintf(config, sizeof(config), "/tmp/dos64-cpanel-time-%d-%d-config.sys", (int)getpid(), id);
        snprintf(config_backup, sizeof(config_backup), "%s.bak", config);
        snprintf(autoexec, sizeof(autoexec), "/tmp/dos64-cpanel-time-%d-%d-autoexec.bat", (int)getpid(), id);
        snprintf(autoexec_backup, sizeof(autoexec_backup), "%s.bak", autoexec);

        for(const char *path : {config, config_backup, autoexec, autoexec_backup}) std::remove(path);
    }

    ~TempFiles()
    {
        for(const char *path : {config, config_backup, autoexec, autoexec_backup}) std::remove(path);
    }

    static void write(const char *path, const std::string &content)
    {
        FILE *f = std::fopen(path, "wb");
        ASSERT_NE(f, nullptr);
        ASSERT_EQ(std::fwrite(content.data(), 1, content.size(), f), content.size());
        ASSERT_EQ(std::fclose(f), 0);
    }

    static std::string read(const char *path)
    {
        FILE *f = std::fopen(path, "rb");
        EXPECT_NE(f, nullptr);
        if(!f) return "";

        std::string out;
        char        buffer[512];
        size_t      size;

        while((size = std::fread(buffer, 1, sizeof(buffer), f)) > 0) out.append(buffer, size);

        std::fclose(f);
        return out;
    }

    bool open()
    { return cp_time_open_paths(&time_state, config, config_backup, autoexec, autoexec_backup, "C:\\ZONEINFO"); }

    static bool exists(const char *path)
    {
        FILE *f = std::fopen(path, "rb");
        if(!f) return false;
        std::fclose(f);
        return true;
    }
};

class TimeTest : public ::testing::Test
{
protected:
    TempFiles       files;
    cpanel_category cat;

    void SetUp() override
    {
        cp_time_close(&time_state);
        fake_fs.clear();
        searches.clear();
        alert_count    = 0;
        set_time_count = 0;
        memset(&set_time_value, 0, sizeof(set_time_value));
        get_time_ok = false;
        memset(&cat, 0, sizeof(cat));
        cat.tab_count = 5;
        cat.w         = 480;
        cat.h         = 340;

        cp_strings[CP_STR_TIME_AREA_OTHER] = "Other";
        cp_strings[CP_STR_TIME_ZONE_LABEL] = "The zone, in %s:";
    }

    void TearDown() override
    {
        cp_time_close(&time_state);
        cp_strings[CP_STR_TIME_AREA_OTHER] = nullptr;
        cp_strings[CP_STR_TIME_ZONE_LABEL] = nullptr;
    }

    void add_zone_tree()
    {
        fake_fs.push_back({"C:\\ZONEINFO", "Europe", true});
        fake_fs.push_back({"C:\\ZONEINFO", "America", true});
        fake_fs.push_back({"C:\\ZONEINFO", "UTC", false});
        fake_fs.push_back({"C:\\ZONEINFO", "CET", false});
        fake_fs.push_back({"C:\\ZONEINFO", "zone.tab", false});
        fake_fs.push_back({"C:\\ZONEINFO\\Europe", "Madrid", false});
        fake_fs.push_back({"C:\\ZONEINFO\\Europe", "London", false});
        fake_fs.push_back({"C:\\ZONEINFO\\America", "New_York", false});
    }
};
}  // namespace

TEST_F(TimeTest, WalkReadsZonesAreasAndSettings)
{
    add_zone_tree();

    const std::string config   = "REM keep\r\nDEVICE=C:\\DOS64\\NE2000.SYS\r\nTZ=europe/madrid\r\nRTC=UTC\r\n";
    const std::string autoexec = "@ECHO OFF\r\nNTP /R /Q\r\nPATH C:\\DOS64\r\n";

    files.write(files.config, config);
    files.write(files.autoexec, autoexec);
    ASSERT_TRUE(files.open());

    ASSERT_EQ(time_state.zone_count, 5u);
    EXPECT_STREQ(time_state.zones[0], "America/New_York");
    EXPECT_STREQ(time_state.zones[1], "CET");
    EXPECT_STREQ(time_state.zones[2], "Europe/London");
    EXPECT_STREQ(time_state.zones[3], "Europe/Madrid");
    EXPECT_STREQ(time_state.zones[4], "UTC");

    ASSERT_EQ(time_state.area_count, 3u);
    EXPECT_STREQ(time_state.areas[0], "America");
    EXPECT_STREQ(time_state.areas[1], "Europe");
    EXPECT_STREQ(time_state.areas[2], "Other");

    // The database's own spelling replaces the file's lowercase one.
    EXPECT_STREQ(time_state.zone, "Europe/Madrid");
    EXPECT_STREQ(time_state.area, "Europe");
    EXPECT_TRUE(time_state.utc);
    EXPECT_EQ(time_state.ntp, 2u);
    EXPECT_TRUE(time_state.network);
}

TEST_F(TimeTest, MissingZoneinfoOffersNoZonesAndNoNetwork)
{
    const std::string config   = "REM keep\r\n";
    const std::string autoexec = "@ECHO OFF\r\n";

    files.write(files.config, config);
    files.write(files.autoexec, autoexec);
    ASSERT_TRUE(files.open());

    EXPECT_EQ(time_state.zone_count, 0u);
    EXPECT_EQ(time_state.area_count, 0u);
    EXPECT_FALSE(time_state.network);
    EXPECT_STREQ(time_state.area, "Etc");

    sap_object objs[8];
    EXPECT_EQ(cp_time_build(nullptr, &cat, CP_TIME_TAB_AREA, objs, 8), 4);
    EXPECT_EQ(cp_time_build(nullptr, &cat, CP_TIME_TAB_SERVER, objs, 8), 4);
}

TEST_F(TimeTest, SyncAreaThenZoneChoosesTheZone)
{
    add_zone_tree();

    files.write(files.config, "TZ=Europe/Madrid\r\n");
    files.write(files.autoexec, "@ECHO OFF\r\n");
    ASSERT_TRUE(files.open());

    sap_object objs[8];

    ASSERT_EQ(cp_time_build(nullptr, &cat, CP_TIME_TAB_AREA, objs, 8), 5);
    EXPECT_EQ(objs[4].kind, SAP_OBJ_LIST);
    time_state.list.selected = 0;  // America
    cp_time_sync(nullptr, &cat, CP_TIME_TAB_AREA, objs, 5);
    EXPECT_STREQ(time_state.area, "America");

    ASSERT_EQ(cp_time_build(nullptr, &cat, CP_TIME_TAB_ZONE, objs, 8), 5);
    EXPECT_STREQ(objs[3].text, "The zone, in America:");
    EXPECT_STREQ(objs[4].text, "New_York");
    EXPECT_EQ(time_state.list.selected, -1);  // Europe/Madrid is not in America

    time_state.list.selected = 0;
    cp_time_sync(nullptr, &cat, CP_TIME_TAB_ZONE, objs, 5);
    EXPECT_STREQ(time_state.zone, "America/New_York");
}

TEST_F(TimeTest, BuildLayoutsPutEachControlInItsOwnObject)
{
    add_zone_tree();

    files.write(files.config, "DEVICE=C:\\DOS64\\NE2000.SYS\r\nTZ=Europe/Madrid\r\nRTC=UTC\r\n");
    files.write(files.autoexec, "@ECHO OFF\r\nNTP /Q\r\n");
    ASSERT_TRUE(files.open());
    cp_time_set_clock(&time_state, 2026, 12, 26, 10, 30, 0);

    sap_object objs[20];

    EXPECT_EQ(cp_time_build(nullptr, &cat, CP_TIME_TAB_CLOCK, objs, 20), 6);
    EXPECT_EQ(objs[4].kind, SAP_OBJ_RADIO);
    EXPECT_EQ(objs[5].kind, SAP_OBJ_RADIO);
    EXPECT_FALSE(objs[4].state & SAP_OBJ_STATE_CHECKED);
    EXPECT_TRUE(objs[5].state & SAP_OBJ_STATE_CHECKED);

    EXPECT_EQ(cp_time_build(nullptr, &cat, CP_TIME_TAB_SERVER, objs, 20), 7);
    EXPECT_FALSE(objs[4].state & SAP_OBJ_STATE_CHECKED);
    EXPECT_TRUE(objs[5].state & SAP_OBJ_STATE_CHECKED);  // NTP /Q: set at start-up
    EXPECT_FALSE(objs[6].state & SAP_OBJ_STATE_CHECKED);

    ASSERT_EQ(cp_time_build(nullptr, &cat, CP_TIME_TAB_DATETIME, objs, 20), 17);

    static const int kinds[17] = {SAP_OBJ_TEXT,  SAP_OBJ_TEXT,  SAP_OBJ_TEXT,  SAP_OBJ_TEXT,  SAP_OBJ_FIELD,
                                  SAP_OBJ_FIELD, SAP_OBJ_FIELD, SAP_OBJ_TEXT,  SAP_OBJ_TEXT,  SAP_OBJ_TEXT,
                                  SAP_OBJ_TEXT,  SAP_OBJ_FIELD, SAP_OBJ_FIELD, SAP_OBJ_FIELD, SAP_OBJ_TEXT,
                                  SAP_OBJ_TEXT,  SAP_OBJ_TEXT};

    for(int i = 0; i < 17; i++) EXPECT_EQ(objs[i].kind, kinds[i]) << "object " << i;

    EXPECT_EQ(objs[4].value, (uintptr_t)&time_state.fields[CP_TIME_FIELD_DAY]);
    EXPECT_EQ(objs[5].value, (uintptr_t)&time_state.fields[CP_TIME_FIELD_MONTH]);
    EXPECT_EQ(objs[6].value, (uintptr_t)&time_state.fields[CP_TIME_FIELD_YEAR]);
    EXPECT_EQ(objs[11].value, (uintptr_t)&time_state.fields[CP_TIME_FIELD_HOUR]);
    EXPECT_EQ(objs[12].value, (uintptr_t)&time_state.fields[CP_TIME_FIELD_MINUTE]);
    EXPECT_EQ(objs[13].value, (uintptr_t)&time_state.fields[CP_TIME_FIELD_SECOND]);

    /* The six fields share one width and one gap, so both rows space them evenly (D436): 56 pixels wide
     *  with a 10-pixel gap, from x 90, and each label under its field at the same x and width. */
    for(int i = 0; i < 6; i++)
    {
        int at = i < 3 ? 4 + i : 8 + i;
        EXPECT_EQ(objs[at].w, 56) << "field " << i;
        EXPECT_EQ(objs[at].x, 90 + (i % 3) * 66) << "field " << i;
        EXPECT_EQ(objs[at + 3].x, objs[at].x) << "label " << i;
        EXPECT_EQ(objs[at + 3].w, objs[at].w) << "label " << i;
    }
    EXPECT_STREQ(time_state.fields[CP_TIME_FIELD_DAY].text, "26");
    EXPECT_STREQ(time_state.fields[CP_TIME_FIELD_YEAR].text, "2026");
    EXPECT_STREQ(time_state.fields[CP_TIME_FIELD_HOUR].text, "10");
}

TEST_F(TimeTest, ApplyWritesZoneClockAndServerAndKeepsBackups)
{
    add_zone_tree();

    const std::string config =
        "REM keep\r\nDEVICE=C:\\DOS64\\NE2000.SYS\r\nTZ=Europe/Madrid\r\nRTC=UTC\r\nTIMEZONE=CET\r\n";
    const std::string autoexec = "@ECHO OFF\r\nNTP /Q\r\nPATH C:\\DOS64\r\n";

    files.write(files.config, config);
    files.write(files.autoexec, autoexec);
    ASSERT_TRUE(files.open());

    strcpy(time_state.zone, "America/New_York");
    time_state.utc = false;
    time_state.ntp = 2;
    ASSERT_EQ(cp_time_apply(nullptr, nullptr), 0);

    EXPECT_EQ(files.read(files.config), "REM keep\r\nDEVICE=C:\\DOS64\\NE2000.SYS\r\nTZ=America/New_York\r\n");
    EXPECT_EQ(files.read(files.autoexec), "@ECHO OFF\r\nNTP /R /Q\r\nPATH C:\\DOS64\r\n");
    EXPECT_EQ(files.read(files.config_backup), config);
    EXPECT_EQ(files.read(files.autoexec_backup), autoexec);
}

TEST_F(TimeTest, UtcZoneAndLocalClockAndNoServerRemoveTheirLines)
{
    add_zone_tree();

    const std::string config   = "REM keep\r\nTZ=Europe/Madrid\r\nRTC=UTC\r\n";
    const std::string autoexec = "ECHO OFF\r\nNTP /R /Q\r\nPATH C:\\DOS64\r\n";

    files.write(files.config, config);
    files.write(files.autoexec, autoexec);
    ASSERT_TRUE(files.open());

    strcpy(time_state.zone, "UTC");
    time_state.utc = false;
    time_state.ntp = 0;
    ASSERT_EQ(cp_time_apply(nullptr, nullptr), 0);

    EXPECT_EQ(files.read(files.config), "REM keep\r\n");
    EXPECT_EQ(files.read(files.autoexec), "@ECHO OFF\r\nPATH C:\\DOS64\r\n");
    EXPECT_EQ(files.read(files.config_backup), config);
    EXPECT_EQ(files.read(files.autoexec_backup), autoexec);
}

TEST_F(TimeTest, UnchangedApplyLeavesFilesAndClockAlone)
{
    add_zone_tree();

    const std::string config   = "TZ=Europe/Madrid\r\nRTC=UTC\r\n";
    const std::string autoexec = "@ECHO OFF\r\nNTP /Q\r\n";

    files.write(files.config, config);
    files.write(files.autoexec, autoexec);
    ASSERT_TRUE(files.open());
    cp_time_set_clock(&time_state, 2026, 12, 26, 10, 30, 0);

    EXPECT_EQ(cp_time_apply(nullptr, nullptr), 0);
    EXPECT_EQ(files.read(files.config), config);
    EXPECT_EQ(files.read(files.autoexec), autoexec);
    EXPECT_FALSE(files.exists(files.config_backup));
    EXPECT_FALSE(files.exists(files.autoexec_backup));
    EXPECT_EQ(set_time_count, 0);
    EXPECT_EQ(alert_count, 0);
}

TEST_F(TimeTest, DateTimeEditsSetTheClockAtOnce)
{
    files.write(files.config, "REM keep\r\n");
    files.write(files.autoexec, "@ECHO OFF\r\n");
    ASSERT_TRUE(files.open());
    cp_time_set_clock(&time_state, 2026, 12, 26, 10, 30, 0);

    strcpy(time_state.fields[CP_TIME_FIELD_HOUR].text, "11");
    ASSERT_EQ(cp_time_apply(nullptr, nullptr), 0);

    ASSERT_EQ(set_time_count, 1);
    EXPECT_EQ(set_time_value.year, 2026u);
    EXPECT_EQ(set_time_value.month, 12u);
    EXPECT_EQ(set_time_value.day, 26u);
    EXPECT_EQ(set_time_value.hour, 11u);
    EXPECT_EQ(set_time_value.minute, 30u);
    EXPECT_EQ(set_time_value.second, 0u);
    EXPECT_EQ(set_time_value.hundredths, 0u);
    EXPECT_EQ(time_state.read[CP_TIME_FIELD_HOUR], 11u);

    // A second OK with no new edit does not set the clock again.
    EXPECT_EQ(cp_time_apply(nullptr, nullptr), 0);
    EXPECT_EQ(set_time_count, 1);
}

/* The fields left alone take the clock's time now, not the time the dialog was opened at. */
TEST_F(TimeTest, AnEditKeepsTheClocksOtherFieldsAsTheyAreNow)
{
    files.write(files.config, "REM keep\r\n");
    files.write(files.autoexec, "@ECHO OFF\r\n");
    ASSERT_TRUE(files.open());
    cp_time_set_clock(&time_state, 2026, 12, 26, 10, 30, 0);

    get_time_ok    = true;
    get_time_value = {};
    get_time_value.year   = 2026;
    get_time_value.month  = 12;
    get_time_value.day    = 26;
    get_time_value.hour   = 10;
    get_time_value.minute = 35;
    get_time_value.second = 20;

    strcpy(time_state.fields[CP_TIME_FIELD_HOUR].text, "11");
    ASSERT_EQ(cp_time_apply(nullptr, nullptr), 0);

    ASSERT_EQ(set_time_count, 1);
    EXPECT_EQ(set_time_value.hour, 11u);
    EXPECT_EQ(set_time_value.minute, 35u);
    EXPECT_EQ(set_time_value.second, 20u);

    // A second OK with no new edit does not set the clock again.
    EXPECT_EQ(cp_time_apply(nullptr, nullptr), 0);
    EXPECT_EQ(set_time_count, 1);
}

TEST_F(TimeTest, InvalidDateOrTimeSetsNothingAndWritesNothing)
{
    add_zone_tree();

    const std::string config   = "TZ=Europe/Madrid\r\n";
    const std::string autoexec = "@ECHO OFF\r\n";

    files.write(files.config, config);
    files.write(files.autoexec, autoexec);
    ASSERT_TRUE(files.open());
    cp_time_set_clock(&time_state, 2025, 2, 28, 10, 30, 0);

    // 2025 is not a leap year: February 29 is invalid, and the zone change is not written either.
    strcpy(time_state.fields[CP_TIME_FIELD_DAY].text, "29");
    strcpy(time_state.zone, "America/New_York");
    EXPECT_EQ(cp_time_apply(nullptr, nullptr), 1);
    EXPECT_EQ(set_time_count, 0);
    EXPECT_EQ(alert_count, 1);
    EXPECT_EQ(files.read(files.config), config);
    EXPECT_FALSE(files.exists(files.config_backup));

    // 2024 is a leap year: the same day is valid.
    cp_time_set_clock(&time_state, 2024, 2, 28, 10, 30, 0);
    strcpy(time_state.fields[CP_TIME_FIELD_DAY].text, "29");
    EXPECT_EQ(cp_time_apply(nullptr, nullptr), 0);
    ASSERT_EQ(set_time_count, 1);
    EXPECT_EQ(set_time_value.year, 2024u);
    EXPECT_EQ(set_time_value.month, 2u);
    EXPECT_EQ(set_time_value.day, 29u);

    // Month 13 and a non-numeric field are rejected, too.
    cp_time_set_clock(&time_state, 2026, 12, 26, 10, 30, 0);
    strcpy(time_state.fields[CP_TIME_FIELD_MONTH].text, "13");
    EXPECT_EQ(cp_time_apply(nullptr, nullptr), 1);
    strcpy(time_state.fields[CP_TIME_FIELD_MONTH].text, "12");
    strcpy(time_state.fields[CP_TIME_FIELD_DAY].text, "abc");
    EXPECT_EQ(cp_time_apply(nullptr, nullptr), 1);
    EXPECT_EQ(set_time_count, 1);
}