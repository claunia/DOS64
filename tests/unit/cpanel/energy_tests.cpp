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
 * @file energy_tests.cpp
 * @brief Host tests of CPANEL's Energy category: POWERSAVE='s reading, validation and edits.
 */

#include <cstdio>
#include <cstring>
#include <string>

#include <unistd.h>

#include <gtest/gtest.h>

#include <dos64.h>

#include "../../../apps/cpanel/energy.h"

namespace
{
int      alert_count = 0;
uint32_t power_flags = DOS64_POWER_CAN_SLEEP;
}  // namespace

extern "C"
{
    const char *cp_strings[CP_STR_COUNT] = {};

    dos64_pib *dos64_get_pib(void) { return NULL; }

    int64_t dos64_set_power_timers(const dos64_power_timers *timers, dos64_power_timers *old)
    {
        (void)timers;

        if(old)
        {
            memset(old, 0, sizeof(*old));
            old->size  = sizeof(*old);
            old->flags = power_flags;
        }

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
    char config[80], config_backup[80];

    TempFiles()
    {
        static int counter = 0;
        int        id      = counter++;

        snprintf(config, sizeof(config), "/tmp/dos64-cpanel-energy-%d-%d-config.sys", (int)getpid(), id);
        snprintf(config_backup, sizeof(config_backup), "%s.bak", config);

        for(const char *path : {config, config_backup}) std::remove(path);
    }

    ~TempFiles()
    {
        for(const char *path : {config, config_backup}) std::remove(path);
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

    bool open() { return cp_energy_open_paths(&energy_state, config, config_backup); }

    static bool exists(const char *path)
    {
        FILE *f = std::fopen(path, "rb");
        if(!f) return false;
        std::fclose(f);
        return true;
    }
};

class EnergyTest : public ::testing::Test
{
protected:
    TempFiles       files;
    cpanel_category cat;

    void SetUp() override
    {
        cp_energy_close(&energy_state);
        alert_count = 0;
        power_flags = DOS64_POWER_CAN_SLEEP;
        memset(&cat, 0, sizeof(cat));
        cat.tab_count = 1;
        cat.w         = 480;
        cat.h         = 300;

        cp_strings[CP_STR_ENERGY_INVALID]      = "%s must be from 1 to 1440 minutes,\nor empty for never.";
        cp_strings[CP_STR_ENERGY_DISK_NAME]    = "The disks' time";
        cp_strings[CP_STR_ENERGY_MONITOR_NAME] = "The monitor's time";
        cp_strings[CP_STR_ENERGY_SLEEP_NAME]   = "The time to sleep";
        cp_strings[CP_STR_ENERGY_OFF_NAME]     = "The time to switch off";
        cp_strings[CP_STR_ENERGY_CANNOT_SLEEP] = "This computer cannot sleep:\nleave the time to sleep empty.";
    }

    void TearDown() override
    {
        cp_energy_close(&energy_state);
        cp_strings[CP_STR_ENERGY_INVALID]      = nullptr;
        cp_strings[CP_STR_ENERGY_DISK_NAME]    = nullptr;
        cp_strings[CP_STR_ENERGY_MONITOR_NAME] = nullptr;
        cp_strings[CP_STR_ENERGY_SLEEP_NAME]   = nullptr;
        cp_strings[CP_STR_ENERGY_OFF_NAME]     = nullptr;
        cp_strings[CP_STR_ENERGY_CANNOT_SLEEP] = nullptr;
    }
};
}  // namespace

TEST_F(EnergyTest, ReadsPowerAsConfigureDoes)
{
    files.write(files.config, "REM keep\r\nPOWERSAVE=DISK:10,OFF:0\r\n");
    ASSERT_TRUE(files.open());

    EXPECT_STREQ(energy_state.power[CP_ENERGY_FIELD_DISK], "10");
    EXPECT_STREQ(energy_state.power[CP_ENERGY_FIELD_MONITOR], "");
    EXPECT_STREQ(energy_state.power[CP_ENERGY_FIELD_SLEEP], "");
    EXPECT_STREQ(energy_state.power[CP_ENERGY_FIELD_OFF], "");  // OFF:0 is never, shown empty
    EXPECT_TRUE(energy_state.can_sleep);

    // Any order, commas or blanks between, without regard to case.
    files.write(files.config, "POWERSAVE=monitor:5 sleep:20\r\n");
    ASSERT_TRUE(files.open());

    EXPECT_STREQ(energy_state.power[CP_ENERGY_FIELD_DISK], "");
    EXPECT_STREQ(energy_state.power[CP_ENERGY_FIELD_MONITOR], "5");
    EXPECT_STREQ(energy_state.power[CP_ENERGY_FIELD_SLEEP], "20");
    EXPECT_STREQ(energy_state.power[CP_ENERGY_FIELD_OFF], "");
}

TEST_F(EnergyTest, UnchangedApplyLeavesTheFileAlone)
{
    const std::string config = "REM keep\r\nPOWERSAVE=DISK:10,MONITOR:5\r\n";

    files.write(files.config, config);
    ASSERT_TRUE(files.open());

    EXPECT_EQ(cp_energy_apply(nullptr, nullptr), 0);
    EXPECT_EQ(files.read(files.config), config);
    EXPECT_FALSE(files.exists(files.config_backup));
    EXPECT_EQ(alert_count, 0);
}

TEST_F(EnergyTest, ApplyWritesTheLineAndKeepsTheBackup)
{
    const std::string config = "REM keep\r\nPOWERSAVE=DISK:10\r\n";

    files.write(files.config, config);
    ASSERT_TRUE(files.open());

    strcpy(energy_state.power[CP_ENERGY_FIELD_DISK], "");
    strcpy(energy_state.power[CP_ENERGY_FIELD_SLEEP], "20");

    ASSERT_EQ(cp_energy_apply(nullptr, nullptr), 0);

    EXPECT_EQ(files.read(files.config), "REM keep\r\nPOWERSAVE=SLEEP:20\r\n");
    EXPECT_EQ(files.read(files.config_backup), config);
}

TEST_F(EnergyTest, DefaultsRemoveTheLine)
{
    const std::string config = "REM keep\r\nPOWERSAVE=DISK:10\r\n";

    files.write(files.config, config);
    ASSERT_TRUE(files.open());

    strcpy(energy_state.power[CP_ENERGY_FIELD_DISK], "");

    ASSERT_EQ(cp_energy_apply(nullptr, nullptr), 0);

    EXPECT_EQ(files.read(files.config), "REM keep\r\n");
    EXPECT_EQ(files.read(files.config_backup), config);
}

TEST_F(EnergyTest, InvalidMinutesWriteNothing)
{
    const std::string config = "REM keep\r\nPOWERSAVE=DISK:10\r\n";

    files.write(files.config, config);
    ASSERT_TRUE(files.open());

    strcpy(energy_state.power[CP_ENERGY_FIELD_DISK], "1441");
    EXPECT_EQ(cp_energy_apply(nullptr, nullptr), 1);

    strcpy(energy_state.power[CP_ENERGY_FIELD_DISK], "10");
    strcpy(energy_state.power[CP_ENERGY_FIELD_MONITOR], "abc");
    EXPECT_EQ(cp_energy_apply(nullptr, nullptr), 1);

    EXPECT_EQ(alert_count, 2);
    EXPECT_EQ(files.read(files.config), config);
    EXPECT_FALSE(files.exists(files.config_backup));
}

TEST_F(EnergyTest, ASleepTimeIsRefusedWhenTheComputerCannotSleep)
{
    const std::string config = "REM keep\r\n";

    power_flags = 0;  // the kernel's answer is read at open
    files.write(files.config, config);
    ASSERT_TRUE(files.open());

    EXPECT_FALSE(energy_state.can_sleep);

    strcpy(energy_state.power[CP_ENERGY_FIELD_SLEEP], "10");
    EXPECT_EQ(cp_energy_apply(nullptr, nullptr), 1);
    EXPECT_EQ(alert_count, 1);
    EXPECT_EQ(files.read(files.config), config);
    EXPECT_FALSE(files.exists(files.config_backup));
}

TEST_F(EnergyTest, SyncCopiesTheFields)
{
    files.write(files.config, "REM keep\r\nPOWERSAVE=DISK:10\r\n");
    ASSERT_TRUE(files.open());

    sap_object objs[20];

    ASSERT_EQ(cp_energy_build(nullptr, &cat, 0, objs, 20), 11);
    strcpy(energy_state.fields[CP_ENERGY_FIELD_MONITOR].text, "30");
    cp_energy_sync(nullptr, &cat, 0, objs, 11);
    EXPECT_STREQ(energy_state.power[CP_ENERGY_FIELD_MONITOR], "30");
}