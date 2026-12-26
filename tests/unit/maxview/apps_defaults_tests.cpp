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
 * @file apps_defaults_tests.cpp
 * @brief Unit tests for MAXVIEW's programs list defaults (D343): Sapphire programs (.APP/.ACC) take no
 *        parameters, period, so they run at once; DOS programs keep ViewMAX's asking.
 */

#include <cstring>

#include <gtest/gtest.h>

#include "apps.h"

/* items.c's wildcard match is not exercised here; the linker only needs it to exist. */
extern "C" bool fs_wildcard_match(const char *pattern, const char *name)
{
    (void)pattern; (void)name;
    return false;
}

namespace
{

const app *find_by_name(const app_list *l, const char *name)
{
    for(int i = 0; i < l->count; i++)
        if(!strcmp(l->list[i].name, name)) return &l->list[i];

    return nullptr;
}

TEST(MaxviewAppsDefaults, SapphireProgramsTakeNoParameters)
{
    app_list l;

    apps_defaults(&l);

    const app *app_entry = find_by_name(&l, "*.APP");
    const app *acc_entry = find_by_name(&l, "*.ACC");

    ASSERT_NE(app_entry, nullptr);
    ASSERT_NE(acc_entry, nullptr);
    EXPECT_FALSE(app_entry->parameters);
    EXPECT_FALSE(acc_entry->parameters);
}

TEST(MaxviewAppsDefaults, DosProgramsKeepAskingForParameters)
{
    app_list l;

    apps_defaults(&l);

    for(const char *name : {"*.EXE", "*.COM", "*.BAT", "*.BTM"})
    {
        const app *entry = find_by_name(&l, name);

        ASSERT_NE(entry, nullptr) << name;
        EXPECT_TRUE(entry->parameters) << name;
    }
}

TEST(MaxviewAppsDefaults, ParseKindSetsParametersAndRoundTrips)
{
    app  a;
    char line[APPS_NAME + 64];

    /* M: no parameters; P: asks for them. */
    ASSERT_TRUE(apps_parse("(M:-1,-1) *.APP ~", &a));
    EXPECT_FALSE(a.parameters);
    EXPECT_STREQ(a.name, "*.APP");

    ASSERT_TRUE(apps_parse("(P:-1,-1) *.EXE ~", &a));
    EXPECT_TRUE(a.parameters);

    /* What is written reads back the same. */
    ASSERT_TRUE(apps_parse("(M:3,3) PAINT.APP ~", &a));
    apps_format(&a, line, sizeof(line));

    app b;

    ASSERT_TRUE(apps_parse(line, &b));
    EXPECT_FALSE(b.parameters);
    EXPECT_STREQ(b.name, "PAINT.APP");
    EXPECT_EQ(b.app_icon, 3);
    EXPECT_EQ(b.doc_icon, 3);
}

}  // namespace
