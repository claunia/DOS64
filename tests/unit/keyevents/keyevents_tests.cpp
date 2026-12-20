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
 * @file keyevents_tests.cpp
 * @brief Tests of the queue of key events a program takes in key event mode (D252).
 */

#include <gtest/gtest.h>

#include "console/keyevents.h"

namespace
{

struct Queue
{
    keyevents q{};

    Queue() { keyevents_reset(&q); }

    dos64_key_event next()
    {
        dos64_key_event e{};

        EXPECT_EQ(keyevents_read(&q, &e, 1), 1u);
        return e;
    }
};

}  // namespace

TEST(KeyEvents, PressAndReleaseCarryWhatTheKeyGave)
{
    Queue    k;
    uint16_t a = 0x1E61;

    EXPECT_FALSE(keyevents_waiting(&k.q));
    keyevents_key(&k.q, 0x1E, false, DOS64_KEY_LEFT_SHIFT, 100, &a, 1);
    keyevents_key(&k.q, 0x1E, true, 0, 130, nullptr, 0);
    EXPECT_TRUE(keyevents_waiting(&k.q));

    dos64_key_event down = k.next(), up = k.next();

    EXPECT_EQ(down.key, 0x1E);
    EXPECT_EQ(down.flags, 0);
    EXPECT_EQ(down.word, 0x1E61);
    EXPECT_EQ(down.shifts, (uint32_t)DOS64_KEY_LEFT_SHIFT);
    EXPECT_EQ(down.time, 100u);
    EXPECT_EQ(up.key, 0x1E);
    EXPECT_EQ(up.flags, DOS64_KEY_EVENT_RELEASED);
    EXPECT_EQ(up.word, 0);
    EXPECT_EQ(up.time, 130u);
    EXPECT_FALSE(keyevents_waiting(&k.q));
}

TEST(KeyEvents, APressOfAHeldKeyIsARepeat)
{
    Queue k;

    keyevents_key(&k.q, 0xC8, false, 0, 1, nullptr, 0);  // Up arrow, an E0 key.
    keyevents_key(&k.q, 0xC8, false, 0, 2, nullptr, 0);
    keyevents_key(&k.q, 0x39, false, 0, 3, nullptr, 0);  // Another key meanwhile is its own.
    keyevents_key(&k.q, 0xC8, false, 0, 4, nullptr, 0);
    keyevents_key(&k.q, 0xC8, true, 0, 5, nullptr, 0);
    keyevents_key(&k.q, 0xC8, false, 0, 6, nullptr, 0);

    EXPECT_EQ(k.next().flags, 0);
    EXPECT_EQ(k.next().flags, DOS64_KEY_EVENT_REPEAT);
    EXPECT_EQ(k.next().flags, 0);
    EXPECT_EQ(k.next().flags, DOS64_KEY_EVENT_REPEAT);
    EXPECT_EQ(k.next().flags, DOS64_KEY_EVENT_RELEASED);
    EXPECT_EQ(k.next().flags, 0) << "pressed anew after its release";
}

TEST(KeyEvents, MoreKeyWordsFollowAsEventsWithoutAKey)
{
    Queue    k;
    uint16_t words[] = {0x1A5E, 0x1071};  // A dead circumflex and a q it does not combine with.

    keyevents_key(&k.q, 0x10, false, 0, 9, words, 2);

    dos64_key_event first = k.next(), more = k.next();

    EXPECT_EQ(first.key, 0x10);
    EXPECT_EQ(first.word, 0x1A5E);
    EXPECT_EQ(more.key, 0);
    EXPECT_EQ(more.flags, DOS64_KEY_EVENT_CHARACTER);
    EXPECT_EQ(more.word, 0x1071);
    EXPECT_EQ(more.time, 9u);
}

TEST(KeyEvents, AFullQueueDropsTheNewEventsAndKeepsItsOrder)
{
    Queue           k;
    dos64_key_event events[KEYEVENTS_SIZE + 8];

    for(uint32_t i = 0; i < KEYEVENTS_SIZE + 5; i++)
        keyevents_key(&k.q, (uint8_t)(i % 100 + 1), true, 0, i, nullptr, 0);

    EXPECT_EQ(k.q.dropped, 5u);
    ASSERT_EQ(keyevents_read(&k.q, events, KEYEVENTS_SIZE + 8), (size_t)KEYEVENTS_SIZE);

    for(uint32_t i = 0; i < KEYEVENTS_SIZE; i++) ASSERT_EQ(events[i].time, i);

    // It takes events again once read, across the end of its array.
    keyevents_key(&k.q, 1, false, 0, 1000, nullptr, 0);
    EXPECT_EQ(k.next().time, 1000u);

    keyevents_reset(&k.q);
    EXPECT_FALSE(keyevents_waiting(&k.q));
    keyevents_key(&k.q, 1, false, 0, 1, nullptr, 0);
    EXPECT_EQ(k.next().flags, 0) << "a reset forgets the keys that were held";
}