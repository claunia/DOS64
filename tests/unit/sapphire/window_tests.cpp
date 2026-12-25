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
 * @file window_tests.cpp
 * @brief Unit tests for Sapphire's event queue: key events, mouse presses, releases, moves and double clicks.
 */

#include <gtest/gtest.h>

#include <sapphire/window.h>

namespace
{

TEST(SapphireEventQueue, KeyEvents)
{
    sap_event_queue *q = sap_event_queue_new();
    ASSERT_NE(q, nullptr);

    EXPECT_TRUE(sap_event_queue_empty(q));

    sap_event_queue_key(q, 0x41, SAP_MOD_SHIFT, 10, 20);
    EXPECT_FALSE(sap_event_queue_empty(q));

    sap_event e;
    sap_event_queue_next(q, &e);
    EXPECT_EQ(e.kind, SAP_EVENT_KEY);
    EXPECT_EQ(e.key, 0x41);
    EXPECT_EQ(e.modifiers, SAP_MOD_SHIFT);
    EXPECT_EQ(e.x, 10);
    EXPECT_EQ(e.y, 20);

    EXPECT_TRUE(sap_event_queue_empty(q));

    sap_event_queue_free(q);
}

TEST(SapphireEventQueue, MousePressAndRelease)
{
    sap_event_queue *q = sap_event_queue_new();
    ASSERT_NE(q, nullptr);

    sap_event_queue_press(q, 100, 50, SAP_MOUSE_LEFT, 0, 1000);
    sap_event_queue_release(q, 100, 50, 0, 0);

    sap_event e;
    sap_event_queue_next(q, &e);
    EXPECT_EQ(e.kind, SAP_EVENT_MOUSE);
    EXPECT_EQ(e.x, 100);
    EXPECT_EQ(e.y, 50);
    EXPECT_EQ(e.buttons, SAP_MOUSE_LEFT);
    EXPECT_EQ(e.key, 0);  /* Not a double click. */

    sap_event_queue_next(q, &e);
    EXPECT_EQ(e.kind, SAP_EVENT_MOUSE);
    EXPECT_EQ(e.buttons, 0);

    EXPECT_TRUE(sap_event_queue_empty(q));

    sap_event_queue_free(q);
}

TEST(SapphireEventQueue, DoubleClick)
{
    sap_event_queue *q = sap_event_queue_new();
    ASSERT_NE(q, nullptr);

    /* First press. */
    sap_event_queue_press(q, 100, 50, SAP_MOUSE_LEFT, 0, 1000);
    sap_event_queue_release(q, 100, 50, 0, 0);

    /* Second press soon after, near the first: a double click. */
    sap_event_queue_press(q, 102, 52, SAP_MOUSE_LEFT, 0, 1200);

    sap_event e;
    sap_event_queue_next(q, &e);  /* First press. */
    EXPECT_EQ(e.key, 0);

    sap_event_queue_next(q, &e);  /* Release. */
    EXPECT_EQ(e.kind, SAP_EVENT_MOUSE);

    sap_event_queue_next(q, &e);  /* Second press: double click. */
    EXPECT_EQ(e.kind, SAP_EVENT_MOUSE);
    EXPECT_EQ(e.key, 0x8000);  /* Double-click marker. */

    sap_event_queue_free(q);
}

TEST(SapphireEventQueue, NoDoubleClickWhenFarOrSlow)
{
    sap_event_queue *q = sap_event_queue_new();
    ASSERT_NE(q, nullptr);

    /* First press. */
    sap_event_queue_press(q, 100, 50, SAP_MOUSE_LEFT, 0, 1000);
    sap_event_queue_release(q, 100, 50, 0, 0);

    /* Second press too far away: not a double click. */
    sap_event_queue_press(q, 200, 50, SAP_MOUSE_LEFT, 0, 1200);

    sap_event e;
    sap_event_queue_next(q, &e);
    sap_event_queue_next(q, &e);
    sap_event_queue_next(q, &e);
    EXPECT_EQ(e.key, 0);  /* Not a double click. */

    sap_event_queue_free(q);

    /* Too slow. */
    q = sap_event_queue_new();
    ASSERT_NE(q, nullptr);

    sap_event_queue_press(q, 100, 50, SAP_MOUSE_LEFT, 0, 1000);
    sap_event_queue_release(q, 100, 50, 0, 0);
    sap_event_queue_press(q, 100, 50, SAP_MOUSE_LEFT, 0, 2000);  /* 1000ms later, over the 400ms threshold. */

    sap_event_queue_next(q, &e);
    sap_event_queue_next(q, &e);
    sap_event_queue_next(q, &e);
    EXPECT_EQ(e.key, 0);  /* Not a double click. */

    sap_event_queue_free(q);
}

TEST(SapphireEventQueue, DoubleClickThresholdConfigurable)
{
    sap_event_queue *q = sap_event_queue_new();
    ASSERT_NE(q, nullptr);

    sap_event_queue_double_click(q, 100);  /* 100ms threshold. */

    sap_event_queue_press(q, 100, 50, SAP_MOUSE_LEFT, 0, 1000);
    sap_event_queue_release(q, 100, 50, 0, 0);
    sap_event_queue_press(q, 100, 50, SAP_MOUSE_LEFT, 0, 1150);  /* 150ms later, over the 100ms threshold. */

    sap_event e;
    sap_event_queue_next(q, &e);
    sap_event_queue_next(q, &e);
    sap_event_queue_next(q, &e);
    EXPECT_EQ(e.key, 0);  /* Not a double click: too slow for the 100ms threshold. */

    sap_event_queue_free(q);
}

TEST(SapphireEventQueue, MouseMove)
{
    sap_event_queue *q = sap_event_queue_new();
    ASSERT_NE(q, nullptr);

    sap_event_queue_move(q, 10, 10, 0, 0);
    sap_event_queue_move(q, 20, 20, SAP_MOUSE_LEFT, 0);

    /* Same position: no event. */
    sap_event_queue_move(q, 20, 20, SAP_MOUSE_LEFT, 0);

    sap_event e;
    sap_event_queue_next(q, &e);
    EXPECT_EQ(e.kind, SAP_EVENT_MOUSE);
    EXPECT_EQ(e.x, 10);
    EXPECT_EQ(e.y, 10);

    sap_event_queue_next(q, &e);
    EXPECT_EQ(e.x, 20);
    EXPECT_EQ(e.y, 20);
    EXPECT_EQ(e.buttons, SAP_MOUSE_LEFT);

    EXPECT_TRUE(sap_event_queue_empty(q));

    sap_event_queue_free(q);
}

TEST(SapphireEventQueue, QueueFullDropsEvents)
{
    sap_event_queue *q = sap_event_queue_new();
    ASSERT_NE(q, nullptr);

    /* Fill the queue (16 events). */
    for(int i = 0; i < 20; i++) sap_event_queue_key(q, (uint16_t)(0x41 + i), 0, 0, 0);

    /* Only 16 fit. */
    int count = 0;
    sap_event e;

    while(!sap_event_queue_empty(q))
    {
        sap_event_queue_next(q, &e);
        count++;
    }

    EXPECT_EQ(count, 16);

    sap_event_queue_free(q);
}

TEST(SapphireEventQueue, ThirdPressStartsAnotherPair)
{
    sap_event_queue *q = sap_event_queue_new();
    ASSERT_NE(q, nullptr);

    /* First press and release. */
    sap_event_queue_press(q, 100, 50, SAP_MOUSE_LEFT, 0, 1000);
    sap_event_queue_release(q, 100, 50, 0, 0);

    /* Second press: double click. */
    sap_event_queue_press(q, 100, 50, SAP_MOUSE_LEFT, 0, 1200);
    sap_event_queue_release(q, 100, 50, 0, 0);

    /* Third press: starts a new pair, not a triple click. */
    sap_event_queue_press(q, 100, 50, SAP_MOUSE_LEFT, 0, 1400);

    sap_event e;
    sap_event_queue_next(q, &e);  /* First press. */
    EXPECT_EQ(e.key, 0);
    sap_event_queue_next(q, &e);  /* Release. */
    sap_event_queue_next(q, &e);  /* Second press: double click. */
    EXPECT_EQ(e.key, 0x8000);
    sap_event_queue_next(q, &e);  /* Release. */
    sap_event_queue_next(q, &e);  /* Third press: new pair. */
    EXPECT_EQ(e.key, 0);

    sap_event_queue_free(q);
}

}  // namespace
