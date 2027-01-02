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
 * @file unitytest.c
 * @brief Tests the SDK's Unity on DOS64, printing "unitytest: ok" when all is well.
 *
 * One test is meant to fail, and one to be ignored: the program checks that Unity counts them.
 */
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <unity/unity.h>

static int prepared;

void setUp(void) { ++prepared; }

void tearDown(void) { }

static void test_integers(void)
{
    TEST_ASSERT_EQUAL_INT(1, prepared);
    TEST_ASSERT_EQUAL_INT64(INT64_C(0x123456789), INT64_C(0x123456788) + 1);
    TEST_ASSERT_EQUAL_HEX64(UINT64_MAX, (uint64_t)-1);
    TEST_ASSERT_EQUAL_PTR(&prepared, &prepared);
    TEST_ASSERT_INT_WITHIN(2, 100, 101);
}

static void test_floating_point(void)
{
    TEST_ASSERT_EQUAL_FLOAT(0.5f, 1.0f / 2.0f);
    TEST_ASSERT_EQUAL_DOUBLE(0.3, 0.1 + 0.2);
}

static void test_strings_and_arrays(void)
{
    const int first[]  = { 1, 2, 3 };
    const int second[] = { 1, 2, 3 };

    TEST_ASSERT_EQUAL_STRING("DOS64", "DOS64");
    TEST_ASSERT_EQUAL_INT_ARRAY(first, second, 3);
    TEST_ASSERT_EQUAL_MEMORY(first, second, sizeof(first));
}

static void test_meant_to_fail(void) { TEST_ASSERT_EQUAL_INT(4, 5); }

static void test_meant_to_be_ignored(void) { TEST_IGNORE_MESSAGE("meant to be ignored"); }

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_integers);
    prepared = 0;
    RUN_TEST(test_floating_point);
    RUN_TEST(test_strings_and_arrays);
    RUN_TEST(test_meant_to_fail);
    RUN_TEST(test_meant_to_be_ignored);

    const int failures = UNITY_END();

    if(failures != 1 || Unity.NumberOfTests != 5 || Unity.TestIgnores != 1 || prepared != 4)
    {
        printf("unitytest: wrong counts\n");
        return 1;
    }

    printf("unitytest: ok\n");
    return 0;
}