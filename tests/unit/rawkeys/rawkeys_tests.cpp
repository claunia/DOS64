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
 * @file rawkeys_tests.cpp
 * @brief Tests of the queue of raw key events and of the state the keys nobody read are typed in (D089, D363).
 */

#include <gtest/gtest.h>

#include <kbd/layout.h>
#include <kbd/scancode.h>

#include <dos64/syscalls.h>

#include <vector>

#include "console/rawkeys.h"

namespace
{

constexpr uint16_t up(uint8_t key) { return static_cast<uint16_t>(key | DOS64_KEYBOARD_RELEASED); }

constexpr uint8_t KEY_F = 0x21, KEY_PERIOD = 0x34, KEY_C = 0x2E;

struct Queue
{
    rawkeys q{};

    explicit Queue(uint32_t state = 0) { rawkeys_reset(&q, state); }

    void add(std::initializer_list<uint16_t> events)
    {
        for(uint16_t e : events) EXPECT_TRUE(rawkeys_add(&q, e));
    }

    std::vector<uint16_t> read(size_t count)
    {
        std::vector<uint16_t> out(count);

        out.resize(rawkeys_read(&q, out.data(), count));
        return out;
    }

    std::vector<uint16_t> take(uint32_t *state)
    {
        std::vector<uint16_t> out(RAWKEYS_SIZE);

        out.resize(rawkeys_take(&q, out.data(), out.size(), state));
        return out;
    }
};

}  // namespace

TEST(RawKeys, ModifiersFollowTheirKeys)
{
    uint32_t s = rawkeys_state(0, KEY_LEFT_SHIFT);

    EXPECT_EQ(s, static_cast<uint32_t>(KBD_LEFT_SHIFT));
    EXPECT_EQ(rawkeys_state(s, up(KEY_LEFT_SHIFT)), 0u);

    s = rawkeys_state(0, KEY_RIGHT_CTRL);
    EXPECT_EQ(s, static_cast<uint32_t>(KBD_RIGHT_CTRL_DOWN | KBD_CTRL));
    s = rawkeys_state(s, KEY_LEFT_CTRL);
    s = rawkeys_state(s, up(KEY_RIGHT_CTRL));
    EXPECT_EQ(s, static_cast<uint32_t>(KBD_LEFT_CTRL_DOWN | KBD_CTRL));

    s = rawkeys_state(0, KEY_RIGHT_ALT);
    EXPECT_EQ(s, static_cast<uint32_t>(KBD_RIGHT_ALT_DOWN | KBD_ALT));
    EXPECT_EQ(rawkeys_state(s, up(KEY_RIGHT_ALT)), 0u);
}

TEST(RawKeys, LocksToggleOncePerPress)
{
    uint32_t s = rawkeys_state(KBD_NUM_LOCK, KEY_CAPS_LOCK);

    EXPECT_EQ(s, static_cast<uint32_t>(KBD_NUM_LOCK | KBD_CAPS_LOCK | KBD_CAPS_LOCK_DOWN));

    // A held key repeats its press.
    s = rawkeys_state(s, KEY_CAPS_LOCK);
    EXPECT_EQ(s & KBD_CAPS_LOCK, static_cast<uint32_t>(KBD_CAPS_LOCK));

    s = rawkeys_state(s, up(KEY_CAPS_LOCK));
    s = rawkeys_state(s, KEY_CAPS_LOCK);
    s = rawkeys_state(s, up(KEY_CAPS_LOCK));
    EXPECT_EQ(s, static_cast<uint32_t>(KBD_NUM_LOCK));

    s = rawkeys_state(s, KEY_NUM_LOCK);
    s = rawkeys_state(s, KEY_SCROLL_LOCK);
    EXPECT_EQ(s, static_cast<uint32_t>(KBD_SCROLL_LOCK | KBD_NUM_LOCK_DOWN | KBD_SCROLL_LOCK_DOWN));
}

TEST(RawKeys, OtherKeysAndBitsStayAsTheyWere)
{
    const uint32_t s = KBD_INSERT | KBD_KANA_LOCK | KBD_LEFT_SHIFT;

    EXPECT_EQ(rawkeys_state(s, KEY_F), s);
    EXPECT_EQ(rawkeys_state(s, up(KEY_F)), s);
    EXPECT_EQ(rawkeys_state(s, KEY_ENTER), s);
    EXPECT_EQ(rawkeys_state(s, up(KEY_LEFT_SHIFT)), static_cast<uint32_t>(KBD_INSERT | KBD_KANA_LOCK));
    EXPECT_EQ(rawkeys_state_bits() & (KBD_INSERT | KBD_KANA_LOCK | KBD_PAUSED), 0u);
}

TEST(RawKeys, ReadsInOrder)
{
    Queue q;

    q.add({KEY_F, up(KEY_F), KEY_ENTER});

    EXPECT_EQ(q.read(2), (std::vector<uint16_t>{KEY_F, up(KEY_F)}));
    EXPECT_EQ(q.read(8), (std::vector<uint16_t>{KEY_ENTER}));
    EXPECT_TRUE(q.read(8).empty());
}

TEST(RawKeys, FullQueueDropsTheNewEvents)
{
    Queue q;

    for(unsigned i = 0; i < RAWKEYS_SIZE; i++) EXPECT_TRUE(rawkeys_add(&q.q, static_cast<uint16_t>(KEY_F)));

    EXPECT_FALSE(rawkeys_add(&q.q, KEY_ENTER));
    EXPECT_EQ(q.read(RAWKEYS_SIZE + 1).size(), static_cast<size_t>(RAWKEYS_SIZE));
}

TEST(RawKeys, UnreadKeysComeWithTheStateTheyWereTypedIn)
{
    // "f.COM": the program read the shifted F and the period, and Shift went down again for C before it ended.
    Queue q(KBD_NUM_LOCK);

    q.add({KEY_LEFT_SHIFT, KEY_F, up(KEY_F), up(KEY_LEFT_SHIFT), KEY_PERIOD, up(KEY_PERIOD), KEY_LEFT_SHIFT, KEY_C,
           up(KEY_C)});

    EXPECT_EQ(q.read(6).size(), 6u);

    uint32_t state = 0;

    EXPECT_EQ(q.take(&state), (std::vector<uint16_t>{KEY_LEFT_SHIFT, KEY_C, up(KEY_C)}));
    EXPECT_EQ(state, static_cast<uint32_t>(KBD_NUM_LOCK));
    EXPECT_TRUE(q.read(8).empty());
}

TEST(RawKeys, UnreadKeysAfterAHeldShift)
{
    // Shift went down and was read; the key it shifts was not.
    Queue q;

    q.add({KEY_RIGHT_SHIFT, KEY_C, up(KEY_C), up(KEY_RIGHT_SHIFT)});
    EXPECT_EQ(q.read(1).size(), 1u);

    uint32_t state = 0;

    EXPECT_EQ(q.take(&state), (std::vector<uint16_t>{KEY_C, up(KEY_C), up(KEY_RIGHT_SHIFT)}));
    EXPECT_EQ(state, static_cast<uint32_t>(KBD_RIGHT_SHIFT));
}

TEST(RawKeys, LocksReadBeforeTheUnreadKeys)
{
    // Caps Lock was pressed and read: the unread letters are typed with it on, which the read toggled.
    Queue q;

    q.add({KEY_CAPS_LOCK, up(KEY_CAPS_LOCK), KEY_C, up(KEY_C)});
    EXPECT_EQ(q.read(2).size(), 2u);

    uint32_t state = 0;

    EXPECT_EQ(q.take(&state).size(), 2u);
    EXPECT_EQ(state, static_cast<uint32_t>(KBD_CAPS_LOCK));
}

TEST(RawKeys, NothingUnreadKeepsTheState)
{
    Queue    q(KBD_SCROLL_LOCK);
    uint32_t state = 0;

    q.add({KEY_LEFT_ALT});
    EXPECT_EQ(q.read(4).size(), 1u);
    EXPECT_TRUE(q.take(&state).empty());
    EXPECT_EQ(state, static_cast<uint32_t>(KBD_SCROLL_LOCK | KBD_LEFT_ALT_DOWN | KBD_ALT));
}