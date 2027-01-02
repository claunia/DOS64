// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * This file is part of DOS64.
 * Copyright (c) 2027 Natalia Portillo.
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
 * @file unityfixture.c
 * @brief Tests the fixtures and the memory check of the SDK's Unity, printing "unityfixture: ok" when all is well.
 *
 * One test leaks a block on purpose: the program checks that Unity reports it.
 */
#include <stdio.h>
#include <string.h>
#include <unity/unity_fixture.h>

static char *text;
static void *leaked;

TEST_GROUP(Memory);

TEST_SETUP(Memory)
{
    UnityMalloc_StartTest();
    text = malloc(16);
}

TEST_TEAR_DOWN(Memory)
{
    free(text);
    UnityMalloc_EndTest();
}

TEST(Memory, IsSetUpForEachTest)
{
    TEST_ASSERT_NOT_NULL(text);
    strcpy(text, "DOS64");
    TEST_ASSERT_EQUAL_STRING("DOS64", text);
}

TEST(Memory, CanBeMadeToRunOut)
{
    UnityMalloc_MakeMallocFailAfterCount(0);
    TEST_ASSERT_NULL(malloc(1));
}

TEST(Memory, LeftBehindIsReported)
{
    leaked = malloc(8);
}

TEST_GROUP_RUNNER(Memory)
{
    RUN_TEST_CASE(Memory, IsSetUpForEachTest);
    RUN_TEST_CASE(Memory, CanBeMadeToRunOut);
    RUN_TEST_CASE(Memory, LeftBehindIsReported);
}

static void run_all(void) { RUN_TEST_GROUP(Memory); }

int main(int argc, const char *argv[])
{
    const int failures = UnityMain(argc, argv, run_all);

    if(failures != 1 || Unity.NumberOfTests != 3)
    {
        printf("unityfixture: wrong counts\n");
        return 1;
    }

    printf("unityfixture: ok\n");
    return 0;
}