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
 * @file accessories_tests.cpp
 * @brief Unit tests for the host's accessory list (D402): accessories.c's names and filtering.
 *
 * The directory scan (accessories_scan.c) needs dos64_find_* and is verified in a booted VM.
 */

#include <gtest/gtest.h>

#include <cstdio>
#include <cstring>

#include <dos64/syscalls.h>

#include "accessories.h"

namespace
{

class AccessoriesTest : public ::testing::Test
{
protected:
    accessories_list list;

    void SetUp() override { std::memset(&list, 0, sizeof(list)); }
};

TEST_F(AccessoriesTest, NameEndsInAccWithoutCase)
{
    EXPECT_TRUE(accessory_name_is("CLOCK.ACC"));
    EXPECT_TRUE(accessory_name_is("calc.acc"));
    EXPECT_TRUE(accessory_name_is("Calc.Acc"));
    EXPECT_TRUE(accessory_name_is("MYTOOL.ACC"));

    EXPECT_FALSE(accessory_name_is("CLOCK.APP"));
    EXPECT_FALSE(accessory_name_is("CLOCK.AC"));
    EXPECT_FALSE(accessory_name_is("CLOCK.ACCS"));
    EXPECT_FALSE(accessory_name_is("ACC"));
    EXPECT_FALSE(accessory_name_is(".ACC"));
    EXPECT_FALSE(accessory_name_is(""));
    EXPECT_FALSE(accessory_name_is(nullptr));
}

TEST_F(AccessoriesTest, FileOkRejectsWhatIsNotAnAccessory)
{
    /* Directories, hidden, system and volume entries are not offered, whatever their name. */
    EXPECT_FALSE(accessory_file_ok("CLOCK.ACC", DOS64_ATTR_DIRECTORY));
    EXPECT_FALSE(accessory_file_ok("CLOCK.ACC", DOS64_ATTR_HIDDEN));
    EXPECT_FALSE(accessory_file_ok("CLOCK.ACC", DOS64_ATTR_SYSTEM));
    EXPECT_FALSE(accessory_file_ok("CLOCK.ACC", DOS64_ATTR_VOLUME));
    EXPECT_FALSE(accessory_file_ok("SUBDIR.ACC", DOS64_ATTR_DIRECTORY | DOS64_ATTR_ARCHIVE));

    /* Names that are not .ACC files are not offered. */
    EXPECT_FALSE(accessory_file_ok("MAXVIEW.APP", 0));
    EXPECT_FALSE(accessory_file_ok("READ.ME", 0));
    EXPECT_FALSE(accessory_file_ok("..", DOS64_ATTR_DIRECTORY));

    /* A plain file, read-only or archived, is offered. */
    EXPECT_TRUE(accessory_file_ok("CLOCK.ACC", 0));
    EXPECT_TRUE(accessory_file_ok("CLOCK.ACC", DOS64_ATTR_ARCHIVE));
    EXPECT_TRUE(accessory_file_ok("calc.acc", DOS64_ATTR_READ_ONLY | DOS64_ATTR_ARCHIVE));

    EXPECT_FALSE(accessory_file_ok(nullptr, 0));
}

TEST_F(AccessoriesTest, AddCopiesNamesInOrder)
{
    EXPECT_TRUE(accessories_add(&list, "CLOCK.ACC"));
    EXPECT_TRUE(accessories_add(&list, "CALC.ACC"));

    EXPECT_EQ(list.count, 2);
    EXPECT_STREQ(list.names[0], "CLOCK.ACC");
    EXPECT_STREQ(list.names[1], "CALC.ACC");
}

TEST_F(AccessoriesTest, AddStopsAtTheMaximum)
{
    char name[ACCESSORY_NAME_MAX];

    for(int i = 0; i < ACCESSORIES_MAX; i++)
    {
        std::snprintf(name, sizeof(name), "ACC%02d.ACC", i);
        EXPECT_TRUE(accessories_add(&list, name));
    }

    EXPECT_EQ(list.count, ACCESSORIES_MAX);
    EXPECT_FALSE(accessories_add(&list, "ONE.ACC"));
    EXPECT_EQ(list.count, ACCESSORIES_MAX);
}

TEST_F(AccessoriesTest, AddRejectsNamesTooLong)
{
    char name[ACCESSORY_NAME_MAX + 8];
    std::memset(name, 'A', sizeof(name) - 1);
    name[sizeof(name) - 1] = '\0';
    /* Keep the .ACC ending so only the length rejects it. */
    std::memcpy(name + sizeof(name) - 5, ".ACC", 4);

    EXPECT_FALSE(accessories_add(&list, name));
    EXPECT_EQ(list.count, 0);

    EXPECT_FALSE(accessories_add(&list, nullptr));
    EXPECT_FALSE(accessories_add(nullptr, "CLOCK.ACC"));
}

TEST_F(AccessoriesTest, ClearEmptiesTheList)
{
    EXPECT_TRUE(accessories_add(&list, "CLOCK.ACC"));
    accessories_clear(&list);

    EXPECT_EQ(list.count, 0);
    EXPECT_STREQ(list.names[0], "");

    accessories_clear(nullptr); /* no crash */
}

} /* namespace */
